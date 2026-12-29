import { bindings, defineConfig, triggers } from "cf/config";
import * as entrypoint from "./src/index.ts" with { type: "cf-worker" };
import type { Claim } from "./src/store";

export default defineConfig({
	worker: {
		name: "mashghban-reminders",
		compatibilityDate: "2026-12-29",
		compatibilityFlags: ["nodejs_compat"],
		workersDev: true,
		previewUrls: false,
		entrypoint,
		triggers: [
			triggers.scheduled({ schedule: "* * * * *" }),
			triggers.queue({
				name: "mashghban-reminders-delivery",
				maxBatchSize: 1,
				maxBatchTimeout: 1,
				maxRetries: 3,
				retryDelay: 30,
			}),
		],
		observability: {
			enabled: true,
			logs: { enabled: true },
			traces: { enabled: true, headSamplingRate: 0.05 },
			issues: { enabled: true },
		},
		env: {
			DB: bindings.d1({ name: "mashghban-reminders", id: "3540c86d-65c8-4610-b710-a3c4bf70ff99" }),
			REMINDER_QUEUE: bindings.queue<Claim>({ name: "mashghban-reminders-delivery" }),
			APP_URL: bindings.text("https://kiarashmadani.github.io/AssignmentManager/"),
			ALLOWED_ORIGINS: bindings.text("https://kiarashmadani.github.io"),
			VAPID_SUBJECT: bindings.text("https://kiarashmadani.github.io/AssignmentManager/"),
			VAPID_PUBLIC_KEY: bindings.secret(),
			VAPID_PRIVATE_KEY: bindings.secret(),
		},
	},
});
