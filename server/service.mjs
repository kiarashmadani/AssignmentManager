import { createServer } from 'node:http';
import { BadRequest, deliverDue } from './store.mjs';

export function createReminderService({ store, publicKey, origins, appUrl, send }) {
  const rates = new Map();
  let running = false;
  async function tick() {
    if (running) return;
    running = true;
    try { await deliverDue(store, send, appUrl); store.prune(); }
    finally { running = false; }
  }
  const server = createServer(async (req, res) => {
    const origin = req.headers.origin;
    res.setHeader('Cache-Control', 'no-store');
    res.setHeader('X-Content-Type-Options', 'nosniff');
    if (!origins.includes(origin)) { res.writeHead(403).end(); return; }
    res.setHeader('Access-Control-Allow-Origin', origin);
    res.setHeader('Vary', 'Origin');
    res.setHeader('Access-Control-Allow-Headers', 'Content-Type, Authorization');
    res.setHeader('Access-Control-Allow-Methods', 'GET, POST, PUT, DELETE, OPTIONS');
    const reply = (code, body) => { res.writeHead(code, { 'Content-Type': 'application/json' }); res.end(JSON.stringify(body)); };
    if (req.method === 'OPTIONS') { res.writeHead(204).end(); return; }
    const ip = req.socket.remoteAddress;
    const now = Date.now();
    if (rates.size > 10000) for (const [key, value] of rates) if (value.reset < now) rates.delete(key);
    const rate = rates.get(ip) ?? { count: 0, registrations: 0, reset: now + 3600000 };
    if (rate.reset < now) Object.assign(rate, { count: 0, registrations: 0, reset: now + 3600000 });
    rates.set(ip, rate);
    if (++rate.count > 3000) { reply(429, { error: 'Too many requests' }); return; }
    try {
      if (req.url === '/v1/config' && req.method === 'GET') { reply(200, { publicKey }); return; }
      if (req.url === '/v1/devices' && req.method === 'POST') {
        if (++rate.registrations > 100) { reply(429, { error: 'Too many registrations' }); return; }
        reply(201, store.register()); return;
      }
      const match = /^\/v1\/devices\/([a-f0-9-]{36})$/.exec(req.url);
      if (!match) { reply(404, { error: 'Not found' }); return; }
      const id = match[1], token = req.headers.authorization?.replace(/^Bearer /, '');
      if (!store.authenticate(id, token)) { reply(401, { error: 'Invalid device credentials' }); return; }
      if (req.method === 'DELETE') { store.remove(id); reply(200, { ok: true }); return; }
      if (req.method !== 'PUT') { reply(405, { error: 'Method not allowed' }); return; }
      if (!req.headers['content-type']?.startsWith('application/json')) { reply(415, { error: 'JSON required' }); return; }
      let bytes = 0, chunks = [];
      for await (const chunk of req) {
        bytes += chunk.length;
        if (bytes > 512000) { reply(413, { error: 'Request too large' }); return; }
        chunks.push(chunk);
      }
      let body;
      try { body = JSON.parse(Buffer.concat(chunks).toString('utf8')); } catch { throw new BadRequest('Invalid JSON'); }
      store.replace(id, body);
      reply(200, { ok: true, synchronizedAt: Date.now() });
    } catch (e) {
      reply(e instanceof BadRequest ? 400 : 500, { error: e instanceof BadRequest ? e.message : 'Reminder service error' });
      if (!(e instanceof BadRequest)) console.error('Reminder service request failed:', e.code ?? e.name);
    }
  });
  server.requestTimeout = 15000;
  server.headersTimeout = 10000;
  return { server, tick };
}
