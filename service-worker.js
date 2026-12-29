'use strict';
self.addEventListener('install', () => self.skipWaiting());
self.addEventListener('activate', event => event.waitUntil(self.clients.claim()));
async function localState() {
  return new Promise(resolve => {
    const open = indexedDB.open('mashghban-push', 1);
    open.onupgradeneeded = () => open.result.createObjectStore('settings');
    open.onerror = () => resolve(null);
    open.onsuccess = () => {
      const db = open.result;
      const request = db.transaction('settings').objectStore('settings').get('state');
      request.onsuccess = () => { resolve(request.result); db.close(); };
      request.onerror = () => { resolve(null); db.close(); };
    };
  });
}
self.addEventListener('push', event => event.waitUntil((async () => {
  if (!event.data) return;
  let payload;
  try { payload = event.data.json(); } catch { return; }
  const message = payload.notification;
  if (payload.web_push !== 8030 || message?.data?.type !== 'deadline-reminder' || !message.title || !message.body) return;
  const state = await localState();
  let changed = state?.enabled === false || message.data?.expiresAt <= Date.now();
  // An already-in-flight push cannot be recalled. Always show a visible
  // result, as required by WebKit, rather than lose the push subscription.
  // Replace stale deadline claims with a brief schedule-change notice.
  if (state?.snapshot && message.data?.reminderId) {
    const reminder = state.snapshot.reminders.find(r => r.id === message.data.reminderId && r.at === message.data.at);
    if (!reminder) changed = true;
    else {
      message.title = reminder.title; message.body = reminder.body;
      message.lang = reminder.language;
      message.dir = reminder.language === 'fa' ? 'rtl' : 'ltr';
    }
  }
  if (changed) {
    message.lang = state?.snapshot?.language === 'fa' ? 'fa' : 'en';
    message.dir = message.lang === 'fa' ? 'rtl' : 'ltr';
    message.body = message.lang === 'fa'
      ? 'یادآوری این تکلیف تغییر کرده؛ برنامه رو باز کن تا همه‌چی به‌روز بشه.'
      : 'This reminder has changed. Open MashghBan to bring everything up to date.';
    message.tag = 'mashghban-schedule-update';
  }
  const target = new URL(message.data?.url || './', self.registration.scope);
  if (target.origin !== self.location.origin) return;
  await self.registration.showNotification(message.title, {
    body: message.body, lang: message.lang, dir: message.dir,
    tag: message.tag, icon: new URL('icons/app-192.png', self.registration.scope).href,
    data: { url: target.href }, timestamp: Date.now()
  });
})()));
self.addEventListener('notificationclick', event => {
  event.notification.close();
  event.waitUntil((async () => {
    const target = new URL(event.notification.data?.url || './', self.registration.scope);
    if (target.origin !== self.location.origin) return;
    const windows = await self.clients.matchAll({ type: 'window', includeUncontrolled: true });
    for (const client of windows) {
      if (client.url.startsWith(self.registration.scope)) { await client.focus(); return; }
    }
    await self.clients.openWindow(target.href);
  })());
});
