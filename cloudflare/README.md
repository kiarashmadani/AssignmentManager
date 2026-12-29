# Cloudflare reminder service

This is the hosted alternative to the Node/SQLite service in `server/`.
It implements the same device API and uses the approved shared message catalogue.
The Qt client and service worker need no Cloudflare credentials.

## Runtime

- A Worker receives device snapshots and bearer credentials over HTTPS.
- D1 persists subscriptions, language, reminder jobs and request rate limits.
- A Cron Trigger runs every minute and reserves up to 50 due reminders.
- A Queue delivers one reminder per consumer invocation. The established
  Web Push library generates the encrypted request and Workers fetch sends it.
  Small consumer batches keep encryption work separate from scheduler work.
- Atomic leases prevent concurrent sends. Snapshot revisions invalidate queued
  work after edits. Temporary failures retry; expired subscriptions are removed.
- Reminders more than five minutes late expire. There is no exact-second
  delivery guarantee: cron, queues, the push provider and device conditions apply.

## Development and checks

Requires Node 24 LTS. In this directory:

    npm ci
    npm run check
    npm test
    npm run build

Tests run the real Worker and D1 runtime locally, including Web Push encryption
with generated test keys and a mocked provider. They do not notify real devices.

For local browser development, copy `.dev.vars.example` to `.dev.vars` and supply
development VAPID keys. Run `npm run dev` and apply the migration to local D1 using
the cf CLI. Override the allowed origin and app URL for the local client.

## Deployment

Use the official cf CLI and `cloudflare.config.ts`. No Wrangler configuration
is needed. Authenticate with `npx cf auth login` and verify the account email.
The account also needs a free workers.dev subdomain.

The first database has been provisioned as `mashghban-reminders`; its ID is in
the config. For a different account, create a new D1 database and update the ID.
Apply migrations before exposing the API:

    npx cf d1 migrations apply <database-id> --dir migrations

Create VAPID keys once and retain them across deployments. Store both
`VAPID_PUBLIC_KEY` and `VAPID_PRIVATE_KEY` in a local ignored JSON file, such as
`.dev.vars.production.json`. Never commit that file or rotate keys on redeploy:
existing browser subscriptions use the original public key.

    npm run deploy -- --secrets-file .dev.vars.production.json

The CLI provisions the named delivery queue when needed and configures its
consumer and cron. Check the deployment output for partial trigger failures.
Use the dashboard Workers Logs to inspect `reminders_queued` and `push_delivery`;
logs omit tokens, subscription URLs, course names and notification contents.

The production app is https://kiarashmadani.github.io/AssignmentManager/ and
the API is https://mashghban-reminders.mashghban.workers.dev. APP_URL preserves
the application path; ALLOWED_ORIGINS contains only the origin. If hosting
changes, update these values and VAPID_SUBJECT in the config before deploying.
The source notifications-config.js points to this API. An optional nonempty
GitHub repository variable NOTIFICATIONS_API_URL overrides it. Run the Pages
workflow from the branch that contains the notification client. Verify `/v1/config` with the allowed Origin
header before enabling reminders on an iPhone Home Screen installation.

Workers, D1 and Queues have free allowances. This setup does not subscribe to a
paid plan. Allowances still limit capacity; monitor usage in the account dashboard.
Queues consume multiple operations per push, including retries.
