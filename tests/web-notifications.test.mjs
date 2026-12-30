import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import vm from 'node:vm';

const workerSource = readFileSync(new URL('../service-worker.js', import.meta.url), 'utf8');
async function push(message, state) {
  const listeners = {}, shown = [];
  const context = {
    URL, Date,
    self: { addEventListener: (name, fn) => listeners[name] = fn,
      registration: { scope: 'https://app.example/', showNotification: async (...args) => shown.push(args) },
      location: { origin: 'https://app.example' } },
    indexedDB: { open() {
      const request = {};
      queueMicrotask(() => { request.result = { close() {}, transaction: () => ({ objectStore: () => ({ get() {
        const result = {}; queueMicrotask(() => { result.result = state; result.onsuccess(); }); return result;
      } }) }) }; request.onsuccess(); });
      return request;
    } }
  };
  vm.runInNewContext(workerSource, context);
  let work;
  listeners.push({ data: { json: () => message }, waitUntil: promise => work = promise });
  await work;
  return shown;
}
const reminder = () => ({ web_push: 8030, notification: {
  title: 'Signals | Homework', body: 'Old English', lang: 'en',
  data: { type: 'deadline-reminder', expiresAt: Date.now() + 300000, reminderId: 'task:4', at: 1800000000000, url: 'https://app.example/?assignment=task' } } });
test('closed web app uses persisted Persian text after a language change', async () => {
  const result = await push(reminder(), { enabled: true, snapshot: { reminders: [{ id: 'task:4', at: 1800000000000, title: 'سیگنال | تمرین', body: 'یه ساعت مونده!', language: 'fa' }] } });
  assert.equal(result.length, 1);
  assert.equal(result[0][0], 'سیگنال | تمرین');
  assert.equal(result[0][1].body, 'یه ساعت مونده!');
  assert.equal(result[0][1].dir, 'rtl');
});
test('in-flight canceled/expired pushes show a schedule notice, preserving WebKit visible-push requirements', async () => {
  const canceled = await push(reminder(), { enabled: true, snapshot: { language: 'fa', reminders: [] } });
  assert.equal(canceled.length, 1);
  assert.ok(canceled[0][1].body.includes('تغییر کرده'));
  assert.equal((await push(reminder(), { enabled: false }))[0][1].tag, 'mashghban-schedule-update');
  const expired = reminder(); expired.notification.data.expiresAt = Date.now() - 1;
  assert.ok((await push(expired, null))[0][1].body.includes('has changed'));
});
test('push cannot direct a click to a different website', async () => {
  const malicious = reminder(); malicious.notification.data.url = 'https://evil.example';
  assert.equal((await push(malicious, null)).length, 0);
});

const browserSource = readFileSync(new URL('../web-notifications.js', import.meta.url), 'utf8');
function browser({ ios = false, standalone = true, api = 'https://reminders.example' } = {}) {
  const storage = new Map(), persisted = new Map(), requests = [], order = [];
  const sub = { toJSON: () => ({ endpoint: 'https://web.push.apple.com/test', keys: {} }), unsubscribe: async () => true };
  const reg = { pushManager: { getSubscription: async () => sub } };
  const context = { URL, Date, Uint8Array, AbortSignal, Promise,
    atob: value => Buffer.from(value, 'base64').toString('binary'),
    setTimeout: (fn, delay) => { const timer = setTimeout(fn, delay); timer.unref(); return timer; }, clearTimeout,
    isSecureContext: true, PushManager: {}, MASHGHBAN_NOTIFICATIONS_API: api,
    matchMedia: () => ({ matches: standalone }), addEventListener() {},
    document: { addEventListener() {}, visibilityState: 'visible' },
    Notification: { permission: 'default', requestPermission: async () => { order.push('permission'); context.Notification.permission = 'granted'; return 'granted'; } },
    navigator: { userAgent: ios ? 'iPhone' : 'test', platform: 'test', maxTouchPoints: 1,
      serviceWorker: { register: async () => { order.push('worker'); return reg; }, ready: Promise.resolve(reg) } },
    localStorage: { getItem: key => storage.get(key), setItem: (key, value) => storage.set(key, value) },
    indexedDB: { open() {
      const request = {};
      queueMicrotask(() => { request.result = { transaction() {
        const tx = { objectStore: () => ({ put(value, key) { persisted.set(key, value); queueMicrotask(() => tx.oncomplete?.()); } }) };
        return tx;
      } }; request.onsuccess(); }); return request;
    } },
    fetch: async (url, options) => {
      requests.push({ url, ...options });
      const body = url.endsWith('/v1/config') ? { publicKey: Buffer.alloc(65, 4).toString('base64url') }
        : url.endsWith('/v1/devices') ? { deviceId: 'test-device', token: 'test-token' } : { ok: true };
      return { ok: true, json: async () => body };
    }
  };
  context.window = context;
  vm.runInNewContext(browserSource, context);
  return { client: context.MashghBanNotifications, context, requests, order, persisted };
}
test('browser requests permission on the click stack and sends app language with device credentials', async () => {
  const b = browser();
  b.client.setSnapshot({ language: 'fa', assignments: [{ id: 'one' }], reminders: [] });
  const before = b.order.length;
  const enabling = b.client.enable();
  assert.equal(b.order[before], 'permission');
  await enabling;
  await new Promise(resolve => setImmediate(resolve));
  const put = b.requests.find(r => r.method === 'PUT');
  assert.equal(JSON.parse(put.body).language, 'fa');
  assert.equal(put.headers.Authorization, 'Bearer test-token');
  assert.equal(b.persisted.get('state').snapshot.language, 'fa');
  b.client.setSnapshot({ language: 'fr', assignments: [], reminders: [] });
  await new Promise(resolve => setImmediate(resolve));
  const updates = b.requests.filter(r => r.method === 'PUT');
  assert.equal(JSON.parse(updates.at(-1).body).language, 'en');
  await b.client.disable();
  assert.ok(b.requests.some(r => r.method === 'DELETE'));
  assert.equal(b.persisted.get('state').enabled, false);
});
test('iOS installation and missing server are explained before requesting permission', async () => {
  const b = browser({ ios: true, standalone: false });
  await b.client.enable();
  assert.ok(b.client.status('en').includes('Home Screen'));
  assert.ok(!b.order.includes('permission'));
  const unconfigured = browser({ api: '' });
  await unconfigured.client.enable();
  assert.ok(unconfigured.client.status('en').includes('not connected'));
  assert.ok(!unconfigured.order.includes('permission'));
});

test('connection is confirmed only after sync succeeds and clears on permission or service failure', async () => {
  const b = browser();
  assert.equal(b.client.connected(), false);
  const fetch = b.context.fetch;
  let finishSync;
  const syncGate = new Promise(resolve => { finishSync = resolve; });
  b.context.fetch = async (url, options) => {
    if (options.method === 'PUT') await syncGate;
    return fetch(url, options);
  };
  const enabling = b.client.enable();
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(b.client.enabled(), true);
  assert.equal(b.client.connected(), false, 'permission alone does not confirm a connection');
  finishSync();
  await enabling;
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(b.client.connected(), true);

  b.context.Notification.permission = 'denied';
  assert.equal(b.client.connected(), false);
  b.context.Notification.permission = 'granted';
  assert.equal(b.client.connected(), true);

  b.context.fetch = async () => { throw new Error('Service unavailable'); };
  b.client.setSnapshot({ language: 'en', assignments: [], reminders: [] });
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(b.client.enabled(), true);
  assert.equal(b.client.connected(), false, 'failed sync must not leave a green connection');

  b.context.fetch = fetch;
  await b.client.enable();
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(b.client.connected(), true);
  await b.client.disable();
  assert.equal(b.client.connected(), false);
});
