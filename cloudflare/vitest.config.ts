import { cloudflareTest, readD1Migrations } from "@cloudflare/vitest-plugin";
import { defineConfig } from "vite-plus";
import webpush from "web-push";
const keys = webpush.generateVAPIDKeys();

export default defineConfig({
	plugins: [
		cloudflareTest({
			config: true,
			miniflare: {
				bindings: {
					TEST_MIGRATIONS: await readD1Migrations("migrations"),
					VAPID_PUBLIC_KEY: keys.publicKey,
					VAPID_PRIVATE_KEY: keys.privateKey,
				},
			},
		}),
	],
});
