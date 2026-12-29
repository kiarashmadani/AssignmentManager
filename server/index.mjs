import { mkdirSync } from 'node:fs';
import { dirname } from 'node:path';
import webpush from 'web-push';
import { ReminderStore } from './store.mjs';
import { createReminderService } from './service.mjs';
process.umask(0o077);

for (const name of ['VAPID_PUBLIC_KEY', 'VAPID_PRIVATE_KEY', 'VAPID_SUBJECT', 'APP_URL', 'ALLOWED_ORIGINS'])
  if (!process.env[name]) throw new Error('Missing required configuration: ' + name);
const appUrl = new URL(process.env.APP_URL);
if (appUrl.protocol !== 'https:' && appUrl.hostname !== 'localhost') throw new Error('APP_URL must use HTTPS');
const origins = process.env.ALLOWED_ORIGINS.split(',').map(x => new URL(x.trim()).origin);
if (!origins.includes(appUrl.origin)) throw new Error('APP_URL origin must be allowed');
const path = process.env.DB_PATH || './data/reminders.sqlite';
mkdirSync(dirname(path), { recursive: true, mode: 0o700 });
webpush.setVapidDetails(process.env.VAPID_SUBJECT, process.env.VAPID_PUBLIC_KEY, process.env.VAPID_PRIVATE_KEY);
const store = new ReminderStore(path);
const service = createReminderService({ store, publicKey: process.env.VAPID_PUBLIC_KEY,
  origins, appUrl: appUrl.href, send: (...args) => webpush.sendNotification(...args) });
const timer = setInterval(() => service.tick().catch(e => console.error('Reminder worker failed:', e.code ?? e.name)), 10000);
service.server.listen(Number(process.env.PORT || 8080), process.env.HOST || '127.0.0.1', () => console.log('MashghBan reminder service listening'));
for (const signal of ['SIGTERM', 'SIGINT']) process.once(signal, () => {
  clearInterval(timer);
  service.server.close(() => { store.close(); process.exit(0); });
});
