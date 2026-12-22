// Autopilot Service Worker.
//
// Версия кэша привязана к прошивке: при любом обновлении статики меняйте
// CACHE_NAME (даже если FW_VERSION не менялся), иначе браузер продолжит
// отдавать старый app shell. API и WebSocket не кэшируются принципиально.
const CACHE_NAME = 'autopilot-2.3.7-3';
// В precache только оболочка. Тяжёлые и редкие файлы (uPlot, иконки 512,
// widget) кэшируются по мере обращения — первая загрузка быстрее.
const STATIC_ASSETS = [
  '/', '/index.html',
  '/css/tokens.css', '/css/tokens.generated.css', '/css/components.css',
  '/js/app.js', '/js/ux.js', '/js/ux-v3.js', '/js/qr.js', '/js/menu.js', '/js/gestures.js', '/js/tab-swipe.js', '/js/swipe-delete.js', '/js/pull-refresh.js', '/js/session-widget.js', '/js/storage-status.js', '/js/hmi-service.js', '/js/device-settings.js',
  '/offline.html', '/manifest.json',
  '/icons/icon-192.png'
];

// Установка: скачиваем оболочку приложения и сразу активируемся.
// cache: 'reload' обходит старый HTTP-кэш браузера после OTA.
self.addEventListener('install', (e) => {
  e.waitUntil(
    caches.open(CACHE_NAME)
      .then((cache) => cache.addAll(STATIC_ASSETS.map((url) => new Request(url, { cache: 'reload' }))))
      .then(() => self.skipWaiting())
  );
});

// Активация: удаляем кэши предыдущих версий прошивки.
self.addEventListener('activate', (e) => {
  e.waitUntil(
    caches.keys()
      .then((keys) => Promise.all(
        keys.filter((k) => k !== CACHE_NAME).map((k) => caches.delete(k))
      ))
      .then(() => self.clients.claim())
  );
});

self.addEventListener('fetch', (e) => {
  const url = new URL(e.request.url);

  // API и WebSocket — только сеть. При офлайне отдаём понятную ошибку,
  // чтобы интерфейс не «висел» на ожидании.
  if (url.pathname.startsWith('/api/') || url.pathname.startsWith('/ws')) {
    e.respondWith(fetch(e.request).catch(() =>
      new Response(JSON.stringify({ error: 'offline' }), {
        status: 503,
        headers: { 'Content-Type': 'application/json' }
      })
    ));
    return;
  }

  // Навигация: мгновенно отдаём сохранённую оболочку, а свежую версию
  // загружаем в фоне. При первом открытии сети ещё нет кэшированного ответа.
  if (e.request.mode === 'navigate') {
    const cached = caches.match('/').then((r) => r || caches.match('/index.html'));
    const network = fetch(e.request).then((resp) => {
      if (!resp.ok) return resp;
      const clone = resp.clone();
      return caches.open(CACHE_NAME)
        .then((cache) => cache.put('/', clone))
        .then(() => resp);
    });
    e.waitUntil(network.catch(() => undefined));
    e.respondWith(
      cached.then((response) => response || network)
        .catch(() => caches.match('/offline.html'))
    );
    return;
  }

  // Статика: отдаём из кэша сразу и обновляем в фоне. no-cache заставляет
  // браузер перепроверить файл по ETag, поэтому после OTA оболочка обновится
  // без ручной очистки данных сайта.
  if (e.request.method !== 'GET') return;
  const cached = caches.match(e.request);
  const network = fetch(e.request, { cache: 'no-cache' }).then((resp) => {
    if (!resp.ok) return resp;
    const clone = resp.clone();
    return caches.open(CACHE_NAME)
      .then((cache) => cache.put(e.request, clone))
      .then(() => resp);
  }).catch(() => cached.then((response) =>
    response || caches.match('/offline.html')
  ));
  // waitUntil вызывается синхронно в обработчике fetch: фоновое обновление
  // должно завершить запись в кэш, даже если ответ уже отдан из кэша.
  e.waitUntil(network.then(() => undefined));
  e.respondWith(cached.then((response) => response || network));
});

// Push-уведомления (например, от Telegram-моста или внешнего сервиса).
self.addEventListener('push', (e) => {
  let data = { title: 'Autopilot', body: 'Событие' };
  try { if (e.data) data = e.data.json(); } catch (_) {
    if (e.data) data.body = e.data.text();
  }
  e.waitUntil(self.registration.showNotification(data.title || 'Autopilot', {
    body: data.body || 'Событие',
    icon: '/icons/icon-192.png',
    badge: '/icons/icon-192.png',
    vibrate: [200, 100, 200],
    tag: data.tag || 'autopilot',
    requireInteraction: data.critical === true
  }));
});

// Клик по уведомлению открывает (или фокусирует) приложение.
self.addEventListener('notificationclick', (e) => {
  e.notification.close();
  e.waitUntil(
    self.clients.matchAll({ type: 'window', includeUncontrolled: true }).then((list) => {
      for (const c of list) if ('focus' in c) return c.focus();
      return self.clients.openWindow('/');
    })
  );
});
