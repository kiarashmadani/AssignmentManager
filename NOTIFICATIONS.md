# Deadline notifications

Implemented on feature/notification for Android, Windows and the WebAssembly
app (including iPhone/iPad Home Screen installations).

- Times: 7 days, 3 days, 24 hours, 6 hours and 1 hour before a deadline.
- Title: Course | Card title, using the user's original text.
- Body: approved messages in notifications/messages.json, with remaining time
  first. Only the exact app locale fa selects Persian; every other locale
  selects English. Language changes replace future reminders.
- Assignment IDs and absolute deadline timestamps are persisted. Existing
  tasks migrate automatically. Completion/deletion cancels pending reminders;
  restoring a task schedules its remaining future milestones.

## Use and native builds

Open Settings and choose Turn on notifications. The glass card shows a green
checkmark and Connected once reminder setup succeeds. If permission or
synchronization needs attention, the card explains why and keeps Turn on
notifications available to retry after changing system/browser settings.

Android uses AlarmManager and a receiver, including reboot/package-update
recovery. Android 13+ notification permission is required; Android 12+ exact
alarm access is needed for precise timing. The app reports the inexact fallback
when that access is missing. Normal app closure does not require a foreground
service. Android Force stop and manufacturer restrictions still apply.

Windows uses native scheduled toasts. Build/install/distribute
MashghBan.Reminders.exe alongside appAssignmentManager.exe. This short-lived
compiled .NET/WinRT bridge registers OS schedules that remain after it exits.
On first use it initializes Windows delivery with a quiet, immediately removed
toast. Windows can accept schedules before this initialization but then fail
to display them, so a missing registration is treated as an error.
The app creates a per-user Start Menu shortcut and notification-click protocol
when reminders are enabled. Windows 10/11 with .NET Framework 4.6+ is required;
building needs .NET Framework Developer Pack/reference assemblies. No
PowerShell policy changes are needed. Notification clicks open the app;
automatic scrolling to a particular card is not implemented.

## Web service setup

For managed Cloudflare hosting without a VPS, use the alternative in
[cloudflare/README.md](cloudflare/README.md). It implements the same API using
Workers, D1, a minute cron and a delivery queue. The setup below documents the
original Node/SQLite option.

Static GitHub Pages hosting cannot run the reminder scheduler. Deploy server/
on an always-running HTTPS host with persistent local storage. Native Android
and Windows notifications do not need this server.

Requires Node.js 24+. From the server directory:

    npm ci
    npm test
    npm run generate-keys

The last command creates an ignored .env file, refuses to overwrite an
existing one and never prints private keys. Configure it:

    VAPID_PUBLIC_KEY=<generated public key>
    VAPID_PRIVATE_KEY=<generated private key>
    VAPID_SUBJECT=mailto:your-real-contact@example.com
    APP_URL=https://kiarashmadani.github.io/AssignmentManager/
    ALLOWED_ORIGINS=https://kiarashmadani.github.io
    DB_PATH=./data/reminders.sqlite
    HOST=127.0.0.1
    PORT=8080

Start with:

    node --env-file=.env index.mjs

For desktop development use HTTP localhost URLs, including exact ports, in
APP_URL and ALLOWED_ORIGINS. Serve the built WASM folder and set its public
notifications-config.js API URL to the local server. HTTP on a LAN IP is not
sufficient for iPhone background Web Push.

For production:

1. Configure a DNS name and HTTPS reverse proxy for the API, forwarding to
   localhost:8080. Keep Node bound to localhost when exposing it through a proxy.
2. Run one scheduler service per database. Keep the SQLite WAL database on
   persistent local storage, with backups of both the database and VAPID keys.
   Do not use a network filesystem for the database.
3. Alternatively, from server/, docker compose up -d --build starts the
   supplied restarting container with persistent storage. The .env file stays
   outside the image. Add the HTTPS reverse proxy in front of localhost:8080.
4. Set the GitHub Actions repository variable NOTIFICATIONS_API_URL to the
   public API HTTPS URL without a trailing slash. The Pages workflow writes
   this public URL into notifications-config.js. Keep private keys on the server.
5. Deploy the web build. On iPhone/iPad, add MashghBan to the Home Screen and
   open that installation, then enable reminders. iOS/iPadOS 16.4+ is required.
   Wait for the Settings status to confirm synchronization before closing.

Example Caddy reverse proxy configuration (replace the hostname):

    reminders.example.com {
        reverse_proxy 127.0.0.1:8080
    }

The Cloudflare API URL is configured in notifications-config.js. A nonempty
NOTIFICATIONS_API_URL repository variable overrides it during a Pages build.
Publishing client changes still requires running the Pages workflow.

## API and stored data

| Method | Path | Purpose |
| --- | --- | --- |
| GET | /v1/config | Public VAPID key |
| POST | /v1/devices | Return deviceId and a private bearer token |
| PUT | /v1/devices/{deviceId} | Replace this device's entire pending schedule |
| DELETE | /v1/devices/{deviceId} | Delete the device, subscription and jobs |

PUT/DELETE require Authorization: Bearer token and an allowed Origin. PUT body:

    {
      "language": "fa",
      "subscription": {
        "endpoint": "https://web.push.apple.com/...",
        "keys": { "p256dh": "...", "auth": "..." }
      },
      "assignments": [
        { "id": "persistent-uuid", "title": "Homework 3", "course": "Signals", "deadline": 1800000000000, "isCompleted": false }
      ]
    }

Only assignment ID, title, course, absolute deadline, completion state,
selected language and subscription are uploaded. Descriptions are not sent.
Device credentials are stored in the browser; the database stores credential
hashes. Treat the database, subscriptions and backups as private user data.
Clearing browser storage loses the credentials; enable reminders again afterward.

The server computes reminder times and copy from the shared message catalogue;
it does not accept arbitrary notification text or target URLs. CORS is not
authentication. Requests, registrations and assignment counts are bounded;
push endpoint hosts are allowlisted to prevent arbitrary outbound requests.
The public reverse proxy should enforce request/body/registration limits too.

## Delivery behavior and validation

SQLite persists schedules across server restarts. A worker runs every 10
seconds, claims jobs with a lease, retries temporary failures and removes
expired subscriptions. Stable tags collapse duplicate delivery after an
uncertain network result or restart. Inactive registrations expire after 180
days; returning installations register again automatically.

Native and web reminders expire after five minutes of lateness so an old
"1 hour left" message does not appear long after it stopped being accurate.
Devices offline longer miss that milestone; subsequent milestones still run.
Permissions, Focus modes, OS limits and connectivity still govern delivery.

Offline edits are saved locally and the UI reports that synchronization is
pending. The service worker checks persisted local cancellation/language state
before showing an incoming reminder. A push already in transit cannot be
recalled: if its deadline claim became stale, a schedule-change notice replaces
it. WebKit requires each received push to produce a visible notification.
Declarative payloads also provide browser-owned display on newer iOS versions
if service-worker processing is unavailable. New or changed server schedules still
require a connection before the app closes. The current targets are Android,
Windows and browsers; native iOS/macOS/Linux adapters are not included.

Tests:

- In server/, npm ci followed by npm test exercises the SQLite/API/worker and
  browser code with a fake push sender. No real device pushes are sent by tests.
- Configure tests/CMakeLists.txt against desktop Qt, then build and run
  tst_notifications. It checks offsets, locale/fallback, migration/persistence,
  and native Windows registration, schedule/cancel, and actual delivery after
  the helper exits using a temporary app identity. The Windows test displays
  one short-lived delivery-check notification and removes its history afterward.
- Before release, validate real HTTPS/iPhone and Android delivery while closed,
  permission denial, language changes, completion/deletion and reboot recovery.
