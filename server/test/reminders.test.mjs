import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { ReminderStore, validateSnapshot, deliverDue, messages } from '../store.mjs';
import { createReminderService } from '../service.mjs';

const subscription = { endpoint: 'https://web.push.apple.com/test', keys: {
  p256dh: Buffer.alloc(65, 4).toString('base64url'), auth: Buffer.alloc(16, 1).toString('base64url') } };
const start = 1800000000000;
const assignment = (deadline = start + 10 * 86400000) => ({ id: 'assignment-1', title: 'Final <&> report', course: 'Signals', deadline });
const snapshot = (language = 'en', assignments = [assignment()]) => ({ language, subscription, assignments });
function fixture(t) {
  const dir = mkdtempSync(join(tmpdir(), 'mashghban-test-'));
  const store = new ReminderStore(join(dir, 'test.sqlite'));
  t.after(() => { try { store.close(); } catch {} rmSync(dir, { recursive: true, force: true }); });
  return { store, dir };
}
test('five exact offsets, title, Persian copy, and English fallback', t => {
  const { store } = fixture(t), { deviceId } = store.register(start);
  store.replace(deviceId, snapshot('fa'), start);
  let jobs = store.db.prepare('SELECT * FROM jobs ORDER BY at').all();
  assert.equal(jobs.length, 5);
  assert.deepEqual(jobs.map(j => j.at), messages.offsets.map(s => assignment().deadline - s * 1000));
  assert.equal(jobs[4].title, 'Signals | Final <&> report');
  assert.equal(jobs[4].body, messages.fa[4]);
  store.replace(deviceId, snapshot('fr'), start);
  jobs = store.db.prepare('SELECT * FROM jobs ORDER BY at').all();
  assert.deepEqual(jobs.map(j => j.body), messages.en);
});
test('saved jobs and credentials survive a server restart', t => {
  const { store, dir } = fixture(t), auth = store.register(start);
  store.replace(auth.deviceId, snapshot(), start);
  store.close();
  const restored = new ReminderStore(join(dir, 'test.sqlite'));
  assert.ok(restored.authenticate(auth.deviceId, auth.token));
  assert.equal(restored.db.prepare('SELECT count(*) AS n FROM jobs').get().n, 5);
  assert.equal(restored.authenticate(auth.deviceId, 'wrong'), false);
  restored.close();
});
test('completion, deletion, language and deadline changes replace pending jobs', t => {
  const { store } = fixture(t), { deviceId } = store.register(start);
  store.replace(deviceId, snapshot(), start);
  store.replace(deviceId, snapshot('fa', [{ ...assignment(), isCompleted: true }]), start);
  assert.equal(store.db.prepare('SELECT count(*) AS n FROM jobs').get().n, 0);
  store.replace(deviceId, snapshot('fa', [assignment(start + 20 * 86400000)]), start);
  assert.equal(store.db.prepare('SELECT count(*) AS n FROM jobs').get().n, 5);
  store.replace(deviceId, snapshot('fa', []), start);
  assert.equal(store.db.prepare('SELECT count(*) AS n FROM jobs').get().n, 0);
});
test('closed-client worker sends once, with correct language, expiry and stable tag', async t => {
  const { store } = fixture(t), { deviceId } = store.register(start);
  store.replace(deviceId, snapshot('fa', [assignment(start + 3601000)]), start);
  const sent = [];
  const send = async (...args) => sent.push(args);
  await deliverDue(store, send, 'https://app.example/', start + 2000);
  await deliverDue(store, send, 'https://app.example/', start + 3000);
  assert.equal(sent.length, 1);
  const payload = JSON.parse(sent[0][1]);
  assert.equal(payload.web_push, 8030);
  assert.equal(payload.notification.body, messages.fa[4]);
  assert.equal(payload.notification.dir, 'rtl');
  assert.equal(payload.notification.data.reminderId, 'assignment-1:4');
  assert.equal(new URL(payload.notification.navigate).origin, 'https://app.example');
  assert.ok(sent[0][2].TTL <= 300);
});
test('transient failure retries; expired subscriptions are removed', async t => {
  const { store } = fixture(t), { deviceId } = store.register(start);
  store.replace(deviceId, snapshot('en', [assignment(start + 3601000)]), start);
  let attempts = 0;
  await deliverDue(store, async () => { attempts++; throw { statusCode: 503 }; }, 'https://app.example/', start + 2000);
  await deliverDue(store, async () => { attempts++; }, 'https://app.example/', start + 3000);
  assert.equal(attempts, 1);
  await deliverDue(store, async () => { attempts++; throw { statusCode: 410 }; }, 'https://app.example/', start + 20000);
  assert.equal(attempts, 2);
  assert.equal(store.db.prepare('SELECT count(*) AS n FROM devices').get().n, 0);
});
test('overdue and stale jobs never send; active leases prevent a second worker sending', async t => {
  const { store } = fixture(t), { deviceId } = store.register(start);
  store.replace(deviceId, snapshot('en', [assignment(start + 3601000)]), start);
  assert.ok(store.claim(start + 2000));
  assert.equal(store.claim(start + 2000), undefined);
  let sent = 0;
  await deliverDue(store, async () => sent++, 'https://app.example/', start + 400000);
  assert.equal(sent, 0);
});
test('invalid schedules and arbitrary network endpoints are rejected atomically', t => {
  const { store } = fixture(t), { deviceId } = store.register(start);
  store.replace(deviceId, snapshot(), start);
  for (const endpoint of ['http://web.push.apple.com/test', 'https://127.0.0.1/test', 'https://evil.example/test', 'https://web.push.apple.com@evil.example/test'])
    assert.throws(() => validateSnapshot({ ...snapshot(), subscription: { ...subscription, endpoint } }, start));
  assert.throws(() => store.replace(deviceId, snapshot('en', [assignment(), assignment()]), start));
  assert.equal(store.db.prepare('SELECT count(*) AS n FROM jobs').get().n, 5);
});
test('HTTP registration, authorization, origin checks, sync and deletion', async t => {
  const { store } = fixture(t);
  const app = createReminderService({ store, publicKey: 'test-key', origins: ['https://app.example'], appUrl: 'https://app.example/', send: async () => {} });
  await new Promise(resolve => app.server.listen(0, '127.0.0.1', resolve));
  t.after(() => new Promise(resolve => { app.server.closeAllConnections(); app.server.close(resolve); }));
  const base = 'http://127.0.0.1:' + app.server.address().port;
  const headers = { Origin: 'https://app.example', 'Content-Type': 'application/json' };
  assert.equal((await fetch(base + '/v1/config')).status, 403);
  const registration = await fetch(base + '/v1/devices', { method: 'POST', headers, body: '{}' });
  assert.equal(registration.status, 201);
  const { deviceId, token } = await registration.json();
  assert.equal((await fetch(base + '/v1/devices/' + deviceId, { method: 'PUT', headers, body: '{}' })).status, 401);
  headers.Authorization = 'Bearer ' + token;
  assert.equal((await fetch(base + '/v1/devices/' + deviceId, { method: 'PUT', headers, body: JSON.stringify(snapshot('fa', [assignment(Date.now() + 864000000)])) })).status, 200);
  assert.equal((await fetch(base + '/v1/devices/' + deviceId, { method: 'DELETE', headers })).status, 200);
  assert.equal(store.db.prepare('SELECT count(*) AS n FROM jobs').get().n, 0);
});
