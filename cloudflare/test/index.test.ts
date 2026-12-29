import { env } from "cloudflare:workers";
import {
	applyD1Migrations,
	createExecutionContext,
	createMessageBatch,
	createScheduledController,
	getQueueResult,
} from "cloudflare:test";
import type { D1Migration } from "cloudflare:test";
import { beforeAll, beforeEach, afterEach, expect, it, vi } from "vite-plus/test";
import { createECDH, randomBytes } from "node:crypto";
import worker from "../src/index";
import { D1ReminderStore } from "../src/store";
import type { Claim, Job } from "../src/store";
import { buildDelivery } from "../src/push";
import { messages } from "../../server/reminder-core.mjs";

declare global {
	namespace Cloudflare {
		interface Env {
			TEST_MIGRATIONS: Array<D1Migration>;
		}
	}
}
const start = 1_800_000_000_000;
const ecdh = createECDH("prime256v1");
const subscription = {
	endpoint: "https://web.push.apple.com/test",
	keys: {
		p256dh: ecdh.generateKeys().toString("base64url"),
		auth: randomBytes(16).toString("base64url"),
	},
};
const assignment = (deadline = start + 10 * 86_400_000) => ({
	id: "assignment-1",
	title: "Final report",
	course: "Signals",
	deadline,
	isCompleted: false,
});
const snapshot = (language = "en", assignments = [assignment()]) => ({
	language,
	subscription,
	assignments,
});
const store = () => new D1ReminderStore(env.DB);
const jobs = () =>
	env.DB.prepare("SELECT * FROM jobs ORDER BY at").all<
		Job & { state: string; available: number }
	>();
beforeAll(async () => {
	await applyD1Migrations(env.DB, env.TEST_MIGRATIONS);
});
beforeEach(async () => {
	await env.DB.batch([
		env.DB.prepare("DELETE FROM jobs"),
		env.DB.prepare("DELETE FROM devices"),
		env.DB.prepare("DELETE FROM request_rates"),
	]);
});
afterEach(() => {
	vi.restoreAllMocks();
});
async function ready(language = "fa") {
	const now = Date.now(),
		s = store(),
		auth = await s.register(now - 2000);
	await s.replace(auth.deviceId, snapshot(language, [assignment(now + 3_599_000)]), now - 2000);
	const claims = await s.reserve(now);
	return { s, auth, claim: claims[0], now };
}
async function consume(claim: Claim) {
	const batch = createMessageBatch("mashghban-reminders-delivery", [
		{ id: "delivery-1", timestamp: Date.now(), attempts: 1, body: claim },
	]);
	const ctx = createExecutionContext();
	await worker.queue(batch, env);
	return getQueueResult(batch, ctx);
}

it("stores five exact reminders, Persian copy and English fallback, with persistent credentials", async () => {
	const s = store(),
		auth = await s.register(start);
	await s.replace(auth.deviceId, snapshot("fa"), start);
	let rows = (await jobs()).results;
	expect(rows.map((j) => j.at)).toEqual(
		messages.offsets.map((offset) => assignment().deadline - offset * 1000),
	);
	expect(rows.map((j) => j.body)).toEqual(messages.fa);
	expect(rows[4].title).toBe("Signals | Final report");
	await s.replace(auth.deviceId, snapshot("de"), start);
	rows = (await jobs()).results;
	expect(rows.map((j) => j.body)).toEqual(messages.en);
	expect(await new D1ReminderStore(env.DB).authenticate(auth.deviceId, auth.token)).toBe(true);
	expect(await s.authenticate(auth.deviceId, "wrong")).toBe(false);
});
it("replaces a thousand assignments atomically without exceeding D1 parameter limits", async () => {
	const s = store(),
		{ deviceId } = await s.register(start);
	const assignments = Array.from({ length: 1000 }, (_, i) => ({
		...assignment(),
		id: "assignment-" + i,
	}));
	await s.replace(deviceId, snapshot("en", assignments), start);
	expect((await jobs()).results).toHaveLength(5000);
	await expect(
		s.replace(
			deviceId,
			{ ...snapshot(), subscription: { ...subscription, endpoint: "https://example.com/private" } },
			start,
		),
	).rejects.toThrow();
	expect((await jobs()).results).toHaveLength(5000);
	await s.replace(deviceId, snapshot("en", [{ ...assignment(), isCompleted: true }]), start);
	expect((await jobs()).results).toHaveLength(0);
});
it("leases each due job once and recovers interrupted delivery", async () => {
	const { s, claim, now } = await ready();
	expect(await s.reserve(now)).toHaveLength(0);
	expect(await s.begin(claim, now)).toBeTruthy();
	expect(await s.begin(claim, now)).toBeNull();
	const renewed = (await s.reserve(now + 120_001))[0];
	expect(renewed.lease).not.toBe(claim.lease);
	expect(await s.begin(claim, now + 120_001)).toBeNull();
	const job = await s.begin(renewed, now + 120_001);
	expect(job?.attempts).toBe(2);
	await s.finish(job!, "sent");
	expect(await s.reserve(now + 130_000)).toHaveLength(0);
});
it("rejects old queue claims after edits and protects renewed subscriptions from old 410s", async () => {
	const { s, auth, claim, now } = await ready();
	await s.replace(auth.deviceId, snapshot("en", [assignment(now + 7_200_000)]), now);
	expect(await s.begin(claim, now)).toBeNull();
	await s.remove(auth.deviceId, claim.revision);
	expect(await s.authenticate(auth.deviceId, auth.token)).toBe(true);
	await s.remove(auth.deviceId);
	expect((await jobs()).results).toHaveLength(0);
});
it("preserves already sent reminders across sync and prunes expired jobs", async () => {
	const { s, auth, claim, now } = await ready();
	const job = await s.begin(claim, now);
	await s.finish(job!, "sent");
	await s.replace(auth.deviceId, snapshot("fa", [assignment(now + 3_599_000)]), now - 2000);
	expect(await s.reserve(now + 1000)).toHaveLength(0);
	await s.prune(now + 300_001);
	expect((await jobs()).results).toHaveLength(0);
});
it("enforces persistent rate limits and resets them next hour", async () => {
	const s = store();
	expect(await s.rateLimit("ip", 1, start)).toBe(true);
	expect(await s.rateLimit("ip", 1, start)).toBe(false);
	expect(await s.rateLimit("other", 1, start)).toBe(true);
	expect(await s.rateLimit("ip", 1, start + 3_600_000)).toBe(true);
});
it("signs and encrypts real Web Push in workerd and acknowledges duplicate claims", async () => {
	const { claim } = await ready();
	const send = vi.spyOn(globalThis, "fetch").mockResolvedValue(new Response(null, { status: 201 }));
	const result = await consume(claim);
	expect(result.explicitAcks).toEqual(["delivery-1"]);
	expect(send).toHaveBeenCalledOnce();
	const [endpoint, options] = send.mock.calls[0];
	expect(endpoint).toBe(subscription.endpoint);
	expect(options?.headers).toHaveProperty("Content-Encoding", "aes128gcm");
	expect(options?.body).toBeTruthy();
	expect(options?.redirect).toBe("error");
	expect((await jobs()).results[0].state).toBe("sent");
	await consume(claim);
	expect(send).toHaveBeenCalledOnce();
});
it("cron queues due reminders once and leaves future reminders alone", async () => {
	const now = Date.now(),
		s = store(),
		{ deviceId } = await s.register(now - 2000);
	await s.replace(deviceId, snapshot("en", [assignment(now + 3_599_000)]), now - 2000);
	const sendBatch = vi.fn().mockResolvedValue(undefined);
	const schedulerEnv = { ...env, REMINDER_QUEUE: { ...env.REMINDER_QUEUE, sendBatch } };
	const controller = createScheduledController({ scheduledTime: now });
	await worker.scheduled(controller, schedulerEnv);
	await worker.scheduled(controller, schedulerEnv);
	expect(sendBatch).toHaveBeenCalledOnce();
	expect(sendBatch.mock.calls[0][0]).toMatchObject([
		{ body: { device: deviceId, id: "assignment-1:4" }, contentType: "json" },
	]);
	expect((await jobs()).results[0].state).toBe("queued");
});
it("does not send an overdue or canceled reminder even when its queue message arrives", async () => {
	const { s, auth, claim, now } = await ready();
	expect(await s.begin(claim, now + 300_001)).toBeNull();
	await s.replace(auth.deviceId, snapshot("fa", []), now);
	const send = vi.spyOn(globalThis, "fetch");
	await consume(claim);
	expect(send).not.toHaveBeenCalled();
});
it("retries transient provider errors and removes expired subscriptions", async () => {
	const { s, claim } = await ready();
	const send = vi.spyOn(globalThis, "fetch").mockResolvedValue(new Response(null, { status: 503 }));
	await consume(claim);
	const row = (await jobs()).results[0];
	expect(row.state).toBe("pending");
	expect(row.available).toBeGreaterThan(Date.now());
	send.mockResolvedValue(new Response(null, { status: 410 }));
	const next = (await s.reserve(row.available))[0];
	await consume(next);
	expect((await jobs()).results).toHaveLength(0);
});
it("builds the iOS payload with localized text, title, expiry and stable tag", async () => {
	const { s, claim, now } = await ready();
	const job = (await s.begin(claim, now))!;
	const delivery = buildDelivery(job, env.APP_URL, now);
	const body = JSON.parse(delivery.payload);
	expect(body.web_push).toBe(8030);
	expect(body.notification.body).toBe(messages.fa[4]);
	expect(body.notification.title).toBe("Signals | Final report");
	expect(body.notification.dir).toBe("rtl");
	expect(new URL(body.notification.navigate).origin).toBe(new URL(env.APP_URL).origin);
	expect(delivery.options.TTL).toBeLessThanOrEqual(300);
	expect(delivery.options.topic).toHaveLength(32);
});
const call = (path: string, method = "GET", token?: string, body?: string) =>
	worker.fetch(
		new Request("https://worker.example" + path, {
			method,
			headers: {
				Origin: new URL(env.APP_URL).origin,
				"Content-Type": "application/json",
				...(token ? { Authorization: "Bearer " + token } : null),
			},
			body,
		}),
		env,
	);
it("serves the client API with CORS, bearer authorization, size limits and deletion", async () => {
	expect((await call("/v1/config", "OPTIONS")).status).toBe(204);
	expect((await call("/v1/config")).headers.get("Access-Control-Allow-Origin")).toBe(
		"https://kiarashmadani.github.io",
	);
	const registered = await call("/v1/devices", "POST");
	expect(registered.status).toBe(201);
	const auth = await registered.json<{ deviceId: string; token: string }>();
	const path = "/v1/devices/" + auth.deviceId;
	expect((await call(path, "PUT", "wrong", "{}")).status).toBe(401);
	expect(
		(
			await call(
				path,
				"PUT",
				auth.token,
				JSON.stringify(snapshot("fa", [assignment(Date.now() + 86_400_000)])),
			)
		).status,
	).toBe(200);
	expect((await call(path, "PUT", auth.token, "x".repeat(512_001))).status).toBe(413);
	expect((await call(path, "DELETE", auth.token)).status).toBe(200);
	expect((await jobs()).results).toHaveLength(0);
	expect(
		(
			await worker.fetch(
				new Request("https://worker.example/v1/config", {
					headers: { Origin: "https://evil.example" },
				}),
				env,
			)
		).status,
	).toBe(403);
});
