/* Service worker (active only where browsers allow it: HTTPS or localhost).
   Caches the app shell so the app opens without a connection. Live data is never cached,
   so an old answer can never look live. */
const CACHE = "smart-safety-v4";
const SHELL = ["./", "index.html", "app.css", "vendor/leaflet.css", "vendor/leaflet.js", "manifest.json", "js/icons.js", "js/store.js", "js/transport.js", "js/map.js",
  "js/insights.js", "js/export.js", "js/app.js", "fonts/archivo-var.woff2", "fonts/geist-mono-500.woff2", "fonts/geist-mono-600.woff2",
  "icons/logo.svg", "icons/icon-192.png", "icons/icon-512.png", "icons/maskable-512.png"];
self.addEventListener("install", (e) => e.waitUntil(caches.open(CACHE).then((c) => c.addAll(SHELL)).then(() => self.skipWaiting())));
self.addEventListener("activate", (e) => e.waitUntil(caches.keys().then((k) => Promise.all(k.filter((n) => n !== CACHE).map((n) => caches.delete(n)))).then(() => self.clients.claim())));
self.addEventListener("fetch", (e) => {
  const url = new URL(e.request.url);
  if (e.request.method !== "GET" || url.pathname.startsWith("/api/") || url.hostname.endsWith("google.com") || url.hostname.endsWith("googleusercontent.com") || url.hostname.includes("openstreetmap")) return;
  e.respondWith(fetch(e.request).then((r) => { const copy = r.clone(); caches.open(CACHE).then((c) => c.put(e.request, copy)); return r; })
    .catch(() => caches.match(e.request).then((m) => m || caches.match("index.html"))));
});
self.addEventListener("notificationclick", (e) => {
  e.notification.close();
  e.waitUntil(self.clients.matchAll({ type: "window" }).then((cs) => (cs[0] ? cs[0].focus() : self.clients.openWindow("./"))));
});
