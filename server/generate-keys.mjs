import webpush from 'web-push';
import { writeFileSync } from 'node:fs';
// Private key material is written only to a local ignored file, never logs.
const { publicKey, privateKey } = webpush.generateVAPIDKeys();
writeFileSync('.env', 'VAPID_PUBLIC_KEY=' + publicKey + '\nVAPID_PRIVATE_KEY=' + privateKey +
  '\nVAPID_SUBJECT=mailto:replace-me@example.com\nAPP_URL=https://app.mashghban.ir/\nALLOWED_ORIGINS=https://app.mashghban.ir\nDB_PATH=./data/reminders.sqlite\nHOST=127.0.0.1\nPORT=8080\n', { mode: 0o600, flag: 'wx' });
console.log('Created .env. Configure the contact address and hosting before starting. Keep this file private and backed up.');
