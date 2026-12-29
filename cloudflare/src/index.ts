import { BadRequest } from "../../server/reminder-core.mjs";
import { D1ReminderStore } from "./store";
import type { Claim } from "./store";
import { sendPush } from "./push";

function configuration(env: Cloudflare.Env) {
	const app = new URL(env.APP_URL);
	const origins = env.ALLOWED_ORIGINS.split(",").map((value) => new URL(value.trim()).origin);
	const local =
		app.protocol === "http:" && ["localhost", "127.0.0.1", "[::1]"].includes(app.hostname);
	if (
		(app.protocol !== "https:" && !local) ||
		!origins.includes(app.origin) ||
		!env.VAPID_PUBLIC_KEY ||
		!env.VAPID_PRIVATE_KEY ||
		!env.VAPID_SUBJECT
	) {
		throw new Error("Incomplete reminder service configuration");
	}
	return origins;
}
async function readJson(request: Request): Promise<{ status: number } | { value: unknown }> {
	if (!request.headers.get("Content-Type")?.startsWith("application/json")) {
		return { status: 415 };
	}
	const reader: ReadableStreamDefaultReader<Uint8Array> | undefined = request.body?.getReader();
	if (!reader) {
		throw new BadRequest("JSON required");
	}
	const chunks: Array<Uint8Array> = [];
	let length = 0;
	for (;;) {
		const { done, value } = await reader.read();
		if (done) {
			break;
		}
		length += value.length;
		if (length > 512_000) {
			await reader.cancel();
			return { status: 413 };
		}
		chunks.push(value);
	}
	const bytes = new Uint8Array(length);
	let position = 0;
	for (const chunk of chunks) {
		bytes.set(chunk, position);
		position += chunk.length;
	}
	try {
		const value: unknown = JSON.parse(new TextDecoder().decode(bytes));
		return { value };
	} catch {
		throw new BadRequest("Invalid JSON");
	}
}
export default {
	async fetch(request, env) {
		const headers = new Headers({
			"Cache-Control": "no-store",
			"X-Content-Type-Options": "nosniff",
		});
		const reply = (status: number, body: unknown) => Response.json(body, { status, headers });
		try {
			const origins = configuration(env),
				origin = request.headers.get("Origin") ?? "";
			if (!origins.includes(origin)) {
				return reply(403, { error: "Origin not allowed" });
			}
			headers.set("Access-Control-Allow-Origin", origin);
			headers.set("Vary", "Origin");
			headers.set("Access-Control-Allow-Headers", "Content-Type, Authorization");
			headers.set("Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS");
			if (request.method === "OPTIONS") {
				return new Response(null, { status: 204, headers });
			}
			const path = new URL(request.url).pathname;
			if (path === "/v1/config" && request.method === "GET") {
				return reply(200, { publicKey: env.VAPID_PUBLIC_KEY });
			}
			const store = new D1ReminderStore(env.DB),
				ip = request.headers.get("CF-Connecting-IP") ?? "local";
			if (!(await store.rateLimit("requests:" + ip, 3000))) {
				return reply(429, { error: "Too many requests" });
			}
			if (path === "/v1/devices" && request.method === "POST") {
				if (!(await store.rateLimit("registrations:" + ip, 100))) {
					return reply(429, { error: "Too many registrations" });
				}
				return reply(201, await store.register());
			}
			const match = /^[/]v1[/]devices[/]([a-f0-9-]{36})$/.exec(path);
			if (!match) {
				return reply(404, { error: "Not found" });
			}
			const id = match[1],
				authorization = request.headers.get("Authorization");
			const token = authorization?.startsWith("Bearer ") ? authorization.slice(7) : undefined;
			if (!(await store.authenticate(id, token))) {
				return reply(401, { error: "Invalid device credentials" });
			}
			if (request.method === "DELETE") {
				await store.remove(id);
				return reply(200, { ok: true });
			}
			if (request.method !== "PUT") {
				return reply(405, { error: "Method not allowed" });
			}
			const body = await readJson(request);
			if ("status" in body) {
				return new Response(null, { status: body.status, headers });
			}
			await store.replace(id, body.value);
			return reply(200, { ok: true, synchronizedAt: Date.now() });
		} catch (error) {
			// oxlint-disable-next-line @nkzw/no-instanceof -- This local error constructor is shared by the validator and this handler.
			if (error instanceof BadRequest) {
				return reply(400, { error: error.message });
			}
			console.error(
				JSON.stringify({
					event: "reminder_request_failed",
					error: error instanceof Error ? error.name : "UnknownError",
				}),
			);
			return reply(500, { error: "Reminder service error" });
		}
	},
	async scheduled(controller, env) {
		configuration(env);
		const store = new D1ReminderStore(env.DB),
			claims = await store.reserve();
		if (claims.length) {
			await env.REMINDER_QUEUE.sendBatch(
				claims.map((body) => ({ body, contentType: "json" as const })),
			);
		}
		if (new Date(controller.scheduledTime).getUTCMinutes() === 0) {
			await store.prune();
		}
		if (claims.length) {
			console.log(JSON.stringify({ event: "reminders_queued", count: claims.length }));
		}
	},
	async queue(batch, env) {
		configuration(env);
		const store = new D1ReminderStore(env.DB);
		for (const message of batch.messages) {
			const job = await store.begin(message.body);
			if (!job) {
				message.ack();
				continue;
			}
			try {
				const status = await sendPush(job, env);
				if (status >= 200 && status < 300) {
					await store.finish(job, "sent");
				} else if (status === 404 || status === 410) {
					await store.remove(job.device, job.revision);
				} else if (status >= 400 && status < 500 && status !== 429) {
					await store.finish(job, "failed");
				} else {
					await store.finish(job, "pending", Date.now() + 60_000);
				}
				console.log(JSON.stringify({ event: "push_delivery", status }));
			} catch (error) {
				await store.finish(job, "pending", Date.now() + 60_000);
				console.warn(
					JSON.stringify({
						event: "push_retry",
						error: error instanceof Error ? error.name : "UnknownError",
					}),
				);
			}
			message.ack();
		}
	},
} satisfies ExportedHandler<Cloudflare.Env, Claim>;
