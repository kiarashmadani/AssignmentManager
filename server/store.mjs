import { DatabaseSync } from 'node:sqlite';
import { createHash, randomBytes, randomUUID } from 'node:crypto';
import { readFileSync } from 'node:fs';

export const messages = JSON.parse(readFileSync(new URL('../notifications/messages.json', import.meta.url), 'utf8'));
const digest = value => createHash('sha256').update(value).digest('hex');
const locale = language => language === 'fa' ? 'fa' : 'en';
export class BadRequest extends Error {}

export function validateSnapshot(body, now = Date.now()) {
  if (!body || !Array.isArray(body.assignments) || body.assignments.length > 1000) throw new BadRequest('Invalid assignments');
  const sub = body.subscription;
  let endpoint;
  try { endpoint = new URL(sub?.endpoint); } catch { throw new BadRequest('Invalid subscription'); }
  const host = endpoint.hostname;
  if (endpoint.protocol !== 'https:' || endpoint.port || endpoint.username || endpoint.password || endpoint.hash ||
      !(host === 'fcm.googleapis.com' || host === 'updates.push.services.mozilla.com' || host === 'web.push.apple.com' || host.endsWith('.notify.windows.com')))
    throw new BadRequest('Unsupported push endpoint');
  const decodeKey = (key, length) => typeof key === 'string' && /^[A-Za-z0-9_-]+$/.test(key) && Buffer.from(key, 'base64url').length === length;
  if (!decodeKey(sub.keys?.p256dh, 65) || !decodeKey(sub.keys?.auth, 16)) throw new BadRequest('Invalid subscription keys');
  const ids = new Set();
  const assignments = body.assignments.map(a => {
    if (!a || typeof a.id !== 'string' || !/^[a-zA-Z0-9-]{1,64}$/.test(a.id) || ids.has(a.id) ||
        typeof a.title !== 'string' || !a.title.trim() || a.title.length > 200 ||
        typeof a.course !== 'string' || !a.course.trim() || a.course.length > 120 ||
        !Number.isSafeInteger(a.deadline) || a.deadline > now + 5 * 366 * 86400000 || a.deadline < 0) throw new BadRequest('Invalid assignment');
    ids.add(a.id);
    return { id: a.id, title: a.title, course: a.course, deadline: a.deadline, isCompleted: Boolean(a.isCompleted) };
  });
  return { language: locale(body.language), subscription: { endpoint: endpoint.href, keys: { p256dh: sub.keys.p256dh, auth: sub.keys.auth } }, assignments };
}

export class ReminderStore {
  constructor(path) {
    this.db = new DatabaseSync(path);
    this.db.exec('PRAGMA journal_mode = WAL; PRAGMA foreign_keys = ON; PRAGMA busy_timeout = 5000;');
    this.db.exec(
      'CREATE TABLE IF NOT EXISTS devices (id TEXT PRIMARY KEY, token TEXT NOT NULL, subscription TEXT, language TEXT NOT NULL, updated INTEGER NOT NULL);' +
      'CREATE TABLE IF NOT EXISTS jobs (device TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE, id TEXT NOT NULL, at INTEGER NOT NULL, deadline INTEGER NOT NULL, title TEXT NOT NULL, body TEXT NOT NULL, language TEXT NOT NULL, state TEXT NOT NULL DEFAULT \'pending\', available INTEGER NOT NULL, attempts INTEGER NOT NULL DEFAULT 0, PRIMARY KEY(device,id,at));' +
      'CREATE INDEX IF NOT EXISTS ready_jobs ON jobs(state,available);');
  }
  register(now = Date.now()) {
    if (this.db.prepare('SELECT count(*) AS n FROM devices').get().n >= 10000) throw new BadRequest('Device capacity reached');
    const id = randomUUID(), token = randomBytes(32).toString('base64url');
    this.db.prepare('INSERT INTO devices VALUES (?, ?, NULL, ?, ?)').run(id, digest(token), 'en', now);
    return { deviceId: id, token };
  }
  authenticate(id, token) {
    if (typeof token !== 'string' || token.length > 200) return false;
    return Boolean(this.db.prepare('SELECT id FROM devices WHERE id=? AND token=?').get(id, digest(token)));
  }
  replace(id, raw, now = Date.now()) {
    const body = validateSnapshot(raw, now);
    this.db.exec('BEGIN IMMEDIATE');
    try {
      this.db.prepare('UPDATE devices SET subscription=?, language=?, updated=? WHERE id=?').run(JSON.stringify(body.subscription), body.language, now, id);
      this.db.prepare("DELETE FROM jobs WHERE device=? AND state!='sent'").run(id);
      const insert = this.db.prepare('INSERT OR IGNORE INTO jobs (device,id,at,deadline,title,body,language,available) VALUES (?,?,?,?,?,?,?,?)');
      for (const a of body.assignments) {
        if (a.isCompleted) continue;
        messages.offsets.forEach((seconds, i) => {
          const at = a.deadline - seconds * 1000;
          if (at <= now) return;
          insert.run(id, a.id + ':' + i, at, a.deadline, a.course + ' | ' + a.title, messages[body.language][i], body.language, at);
        });
      }
      this.db.exec('COMMIT');
    } catch (e) { this.db.exec('ROLLBACK'); throw e; }
  }
  remove(id) { this.db.prepare('DELETE FROM devices WHERE id=?').run(id); }
  claim(now = Date.now()) {
    this.db.exec('BEGIN IMMEDIATE');
    try {
      this.db.prepare('DELETE FROM jobs WHERE at + 300000 <= ? OR deadline <= ?').run(now, now);
      const job = this.db.prepare("SELECT jobs.*, devices.subscription FROM jobs JOIN devices ON devices.id=jobs.device WHERE state IN ('pending','sending') AND available<=? ORDER BY at LIMIT 1").get(now);
      if (job) this.db.prepare("UPDATE jobs SET state='sending',available=?,attempts=attempts+1 WHERE device=? AND id=? AND at=?").run(now + 60000, job.device, job.id, job.at);
      this.db.exec('COMMIT');
      return job;
    } catch (e) { this.db.exec('ROLLBACK'); throw e; }
  }
  finish(job, state, next = 0) {
    this.db.prepare('UPDATE jobs SET state=?,available=? WHERE device=? AND id=? AND at=?').run(state, next, job.device, job.id, job.at);
  }
  current(job) {
    return this.db.prepare('SELECT 1 FROM jobs WHERE device=? AND id=? AND at=? AND body=?').get(job.device, job.id, job.at, job.body);
  }
  prune(now = Date.now()) {
    this.db.prepare('DELETE FROM devices WHERE updated < ?').run(now - 180 * 86400000);
  }
  close() { this.db.close(); }
}

export async function deliverDue(store, send, appUrl, now = Date.now()) {
  const started = Date.now();
  let count = 0;
  for (; count < 50; ++count) {
    const currentTime = now + Date.now() - started;
    const job = store.claim(currentTime);
    if (!job) break;
    if (!store.current(job)) continue;
    const expiresAt = Math.min(job.at + 300000, job.deadline);
    const tag = digest(job.device + ':' + job.id + ':' + job.at).slice(0, 32);
    const target = new URL(appUrl);
    target.searchParams.set('assignment', job.id.split(':')[0]);
    const notification = { title: job.title, body: job.body,
      lang: job.language, dir: job.language === 'fa' ? 'rtl' : 'ltr', tag,
      navigate: target.href, icon: new URL('icons/app-192.png', appUrl).href,
      data: { type: 'deadline-reminder', url: target.href, expiresAt, reminderId: job.id, at: job.at } };
    // Declarative Web Push lets newer WebKit show this notification even
    // without running JS. Older engines use the service-worker fallback.
    const payload = { web_push: 8030, notification };
    try {
      await send(JSON.parse(job.subscription), JSON.stringify(payload), { TTL: Math.max(1, Math.floor((expiresAt - currentTime) / 1000)), urgency: 'high', topic: tag, timeout: 10000 });
      store.finish(job, 'sent');
    } catch (e) {
      if (e.statusCode === 404 || e.statusCode === 410) store.remove(job.device);
      else if (e.statusCode >= 400 && e.statusCode < 500 && e.statusCode !== 429) store.finish(job, 'failed');
      else store.finish(job, 'pending', currentTime + Math.min(120000, 10000 * 2 ** Math.min(job.attempts, 4)));
    }
  }
  return count;
}
