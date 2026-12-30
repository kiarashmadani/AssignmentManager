(function (global) {
  'use strict';
  const key = 'mashghban_notifications_v1';
  let saved;
  try { saved = JSON.parse(localStorage.getItem(key) || '{}'); } catch { saved = {}; }
  let state = { enabled: false, ...saved };
  let snapshot = state.snapshot || { language: 'en', assignments: [], reminders: [] };
  let busy = false, dirty = false, mode = 'off', retry;
  const api = (global.MASHGHBAN_NOTIFICATIONS_API || '').replace(/\/$/, '');
  const ios = /iPad|iPhone|iPod/.test(navigator.userAgent) || (navigator.platform === 'MacIntel' && navigator.maxTouchPoints > 1);
  const installed = () => matchMedia('(display-mode: standalone)').matches || navigator.standalone === true;
  let registration;
  let db;
  function database() {
    return db ||= new Promise((resolve, reject) => {
      const request = indexedDB.open('mashghban-push', 1);
      request.onupgradeneeded = () => request.result.createObjectStore('settings');
      request.onsuccess = () => resolve(request.result);
      request.onerror = () => reject(request.error);
    });
  }
  async function persist() {
    localStorage.setItem(key, JSON.stringify({ ...state, snapshot }));
    const databaseHandle = await database();
    await new Promise((resolve, reject) => {
      const tx = databaseHandle.transaction('settings', 'readwrite');
      tx.objectStore('settings').put({ enabled: state.enabled, snapshot }, 'state');
      tx.oncomplete = resolve;
      tx.onerror = () => reject(tx.error);
    });
  }
  function supported() { return global.isSecureContext && 'serviceWorker' in navigator && 'PushManager' in global && 'Notification' in global; }
  async function worker() {
    if (!registration) registration = await navigator.serviceWorker.register('service-worker.js', { scope: './' });
    await navigator.serviceWorker.ready;
    return registration;
  }
  async function request(path, options = {}) {
    const response = await fetch(api + path, { ...options, credentials: 'omit', cache: 'no-store',
      headers: { 'Content-Type': 'application/json', ...(state.token ? { Authorization: 'Bearer ' + state.token } : {}), ...options.headers },
      signal: AbortSignal.timeout(15000) });
    if (!response.ok) { const error = new Error('Reminder request failed'); error.status = response.status; throw error; }
    return response.json();
  }
  async function synchronize() {
    clearTimeout(retry);
    if (busy) { dirty = true; return; }
    if (!api || !supported()) return;
    busy = true;
    try {
      do {
        dirty = false;
        if (!state.enabled) {
          if (state.deviceId && state.token) {
            try { await request('/v1/devices/' + state.deviceId, { method: 'DELETE' }); }
            catch (error) { if (error.status !== 401 && error.status !== 404) throw error; }
            delete state.deviceId; delete state.token;
          }
          await persist(); mode = 'off'; continue;
        }
        if (Notification.permission !== 'granted') { mode = 'permission'; break; }
        mode = 'syncing';
        const reg = await worker();
        const config = await request('/v1/config');
        let subscription = await reg.pushManager.getSubscription();
        const applicationServerKey = Uint8Array.from(atob(config.publicKey.replace(/-/g, '+').replace(/_/g, '/')), c => c.charCodeAt(0));
        const oldKey = subscription?.options?.applicationServerKey;
        if (oldKey && Array.from(new Uint8Array(oldKey)).join(',') !== Array.from(applicationServerKey).join(',')) {
          await subscription.unsubscribe(); subscription = null;
        }
        if (!subscription) subscription = await reg.pushManager.subscribe({ userVisibleOnly: true, applicationServerKey });
        if (!state.deviceId) {
          Object.assign(state, await request('/v1/devices', { method: 'POST', body: '{}' }));
          await persist();
        }
        // Read the latest snapshot after asynchronous registration. Updates
        // during a request trigger another serialized PUT, never an older PUT.
        const body = JSON.stringify({ language: snapshot.language === 'fa' ? 'fa' : 'en',
          assignments: snapshot.assignments, subscription: subscription.toJSON() });
        try { await request('/v1/devices/' + state.deviceId, { method: 'PUT', body }); }
        catch (error) {
          if (error.status === 401) {
            await subscription.unsubscribe();
            delete state.deviceId; delete state.token; dirty = true; await persist(); continue;
          }
          throw error;
        }
        mode = 'ready';
        state.lastSync = Date.now();
        await persist();
      } while (dirty);
    } catch (error) {
      mode = error.status === 400 ? 'invalid' : 'offline';
      retry = setTimeout(synchronize, 30000);
    } finally { busy = false; }
  }
  async function enable() {
    if (ios && !installed()) { mode = 'install'; return; }
    if (!supported()) { mode = 'unsupported'; return; }
    if (!api) { mode = 'unconfigured'; return; }
    try {
      // Request on the original click stack, before any await or network call.
      const permission = await Notification.requestPermission();
      if (permission !== 'granted') { mode = 'permission'; return; }
      state.enabled = true;
      await persist();
      await synchronize();
    } catch { mode = 'offline'; }
  }
  async function disable() {
    state.enabled = false;
    mode = 'off';
    try {
      await persist();
      const reg = await worker();
      const subscription = await reg.pushManager.getSubscription();
      if (subscription) await subscription.unsubscribe();
      await synchronize();
    } catch { mode = 'offline'; retry = setTimeout(synchronize, 30000); }
  }
  const copy = {
    off: ['Notifications are off.', 'اعلان‌ها خاموشن.'],
    install: ['On iPhone/iPad, add MashghBan to your Home Screen, open it there, then enable reminders (iOS 16.4+).', 'روی آیفون یا آیپد، مشق‌بان رو به صفحهٔ اصلی اضافه کن، از همون‌جا بازش کن و یادآوری‌ها رو فعال کن (iOS 16.4 به بعد).'],
    unsupported: ['This browser does not support background push notifications. Use a supported browser over HTTPS.', 'این مرورگر از اعلان پس‌زمینه پشتیبانی نمی‌کنه. با مرورگر پشتیبانی‌شده و HTTPS امتحان کن.'],
    unconfigured: ['Web reminders are not connected to the reminder service yet.', 'یادآوری‌های وب هنوز به سرور یادآوری وصل نیستن.'],
    permission: ['Allow notifications in your browser settings, then try again.', 'مجوز اعلان رو توی تنظیمات مرورگر فعال کن و دوباره امتحان کن.'],
    syncing: ['Synchronizing reminders…', 'در حال همگام‌سازی یادآوری‌ها…'],
    ready: ['Reminders are synchronized and can arrive while the app is closed.', 'یادآوری‌ها همگام شدن و وقتی برنامه بسته‌ست هم می‌رسن.'],
    offline: ['Changes are saved here. Connect to the reminder service to update background reminders.', 'تغییرات اینجا ذخیره شدن. برای به‌روز شدن یادآوری‌های پس‌زمینه به سرور وصل شو.'],
    invalid: ['The reminder service rejected this schedule. Check the service configuration and assignment details.', 'سرور این برنامهٔ یادآوری رو نپذیرفت. تنظیمات اتصال و مشخصات تکلیف‌ها رو بررسی کن.']
  };
  global.MashghBanNotifications = {
    enable, disable,
    enabled: () => state.enabled,
    connected: () => Boolean(state.enabled && supported() && api && (!ios || installed())
      && Notification.permission === 'granted' && mode === 'ready'),
    setSnapshot(value) {
      snapshot = { ...value, language: value.language === 'fa' ? 'fa' : 'en' };
      persist().then(() => { if (state.enabled) synchronize(); }).catch(() => { mode = 'offline'; });
    },
    status(language) {
      const current = ios && !installed() ? 'install' : !supported() ? 'unsupported' : !api ? 'unconfigured' : mode;
      return (copy[current] || copy.off)[language === 'fa' ? 1 : 0];
    }
  };
  addEventListener('online', synchronize);
  addEventListener('focus', () => { if (state.enabled) synchronize(); });
  document.addEventListener('visibilitychange', () => { if (document.visibilityState === 'visible' && state.enabled) synchronize(); });
  if (supported()) worker().then(() => { if (state.enabled || state.deviceId) synchronize(); }).catch(() => { mode = 'unsupported'; });
})(window);
