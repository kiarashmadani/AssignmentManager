import { Buffer } from 'node:buffer';
import messages from '../notifications/messages.json' with { type: 'json' };
export { messages };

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

