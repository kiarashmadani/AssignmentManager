import { createHash } from "node:crypto";
import webpush from "web-push";
import { validateSnapshot } from "../../server/reminder-core.mjs";
import type { Job } from "./store";

export function buildDelivery(job: Job, appUrl: string, now = Date.now()) {
	const expiresAt = Math.min(job.at + 300_000, job.deadline);
	const tag = createHash("sha256")
		.update(job.device + ":" + job.id + ":" + job.at)
		.digest("hex")
		.slice(0, 32);
	const target = new URL(appUrl);
	target.searchParams.set("assignment", job.id.split(":")[0]);
	const notification = {
		title: job.title,
		body: job.body,
		lang: job.language,
		dir: job.language === "fa" ? "rtl" : "ltr",
		tag,
		navigate: target.href,
		icon: new URL("icons/app-192.png", appUrl).href,
		data: {
			type: "deadline-reminder",
			url: target.href,
			expiresAt,
			reminderId: job.id,
			at: job.at,
		},
	};
	return {
		payload: JSON.stringify({ web_push: 8030, notification }),
		options: {
			TTL: Math.max(1, Math.floor((expiresAt - now) / 1000)),
			urgency: "high" as const,
			topic: tag,
		},
	};
}
export async function sendPush(job: Job, env: Cloudflare.Env, now = Date.now()) {
	const { payload, options } = buildDelivery(job, env.APP_URL, now);
	// The established Web Push library signs/encrypts; Workers fetch sends it.
	const stored: unknown = JSON.parse(job.subscription);
	const { subscription } = validateSnapshot({ subscription: stored, assignments: [] });
	const details = webpush.generateRequestDetails(subscription, payload, {
		...options,
		vapidDetails: {
			subject: env.VAPID_SUBJECT,
			publicKey: env.VAPID_PUBLIC_KEY,
			privateKey: env.VAPID_PRIVATE_KEY,
		},
	});
	const response = await fetch(details.endpoint, {
		method: "POST",
		headers: details.headers,
		body: details.body,
		redirect: "error",
		signal: AbortSignal.timeout(10_000),
	});
	await response.body?.cancel();
	return response.status;
}
