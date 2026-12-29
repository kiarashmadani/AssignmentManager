# MashghBan Web Push reminder service

See [NOTIFICATIONS.md](../NOTIFICATIONS.md) for API, local setup, Docker/HTTPS
deployment, public URL configuration, delivery behavior and validation.

Node.js 24+ is required. Run npm ci, npm test and npm run generate-keys here.
Configure the generated private .env file, then start with:

    node --env-file=.env index.mjs

Production needs an always-running host, persistent SQLite storage and HTTPS.
The static Pages deployment cannot run this service.
