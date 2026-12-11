/* Data layer: local event history in IndexedDB (falls back to memory), event vocabulary,
   derived alert status, formatting. The phone keeps its own copy, so history and export
   keep working when the secondary unit or the internet is out of reach. */
(function () {
  const SSD = (window.SSD = window.SSD || {});

  /* ---------------- IndexedDB ---------------- */
  const DB_NAME = "smart-safety", DB_VER = 1;
  let dbp = null;
  const mem = { events: new Map(), track: new Map(), meta: new Map() };
  function open() {
    if (SSD.memoryOnly) return Promise.resolve(null);   // demo data never touches the real local history
    if (dbp) return dbp;
    dbp = new Promise((resolve) => {
      try {
        const r = indexedDB.open(DB_NAME, DB_VER);
        r.onupgradeneeded = () => {
          const d = r.result;
          if (!d.objectStoreNames.contains("events")) d.createObjectStore("events", { keyPath: "uid" });
          if (!d.objectStoreNames.contains("track")) d.createObjectStore("track", { keyPath: "uid" });
          if (!d.objectStoreNames.contains("meta")) d.createObjectStore("meta", { keyPath: "k" });
        };
        r.onsuccess = () => resolve(r.result);
        r.onerror = () => resolve(null);
        r.onblocked = () => resolve(null);
      } catch (e) { resolve(null); }
    });
    return dbp;
  }
  async function tx(store, mode, fn) {
    const d = await open();
    if (!d) return fn(null);
    return new Promise((resolve) => {
      try {
        const t = d.transaction(store, mode);
        const res = fn(t.objectStore(store));
        t.oncomplete = () => resolve(res && res.result !== undefined ? res.result : res);
        t.onerror = t.onabort = () => resolve(null);
      } catch (e) { resolve(null); }
    });
  }
  SSD.db = {
    async put(store, items) {
      if (!items.length) return;
      const d = await open();
      if (!d) { items.forEach((i) => mem[store].set(i.uid, i)); return; }
      await tx(store, "readwrite", (s) => { items.forEach((i) => s.put(i)); });
    },
    async all(store) {
      const d = await open();
      if (!d) return [...mem[store].values()];
      return new Promise((resolve) => {
        try {
          const r = d.transaction(store).objectStore(store).getAll();
          r.onsuccess = () => resolve(r.result || []);
          r.onerror = () => resolve([]);
        } catch (e) { resolve([]); }
      });
    },
    async getMeta(k, dflt) {
      const d = await open();
      if (!d) return mem.meta.has(k) ? mem.meta.get(k) : dflt;
      return new Promise((resolve) => {
        try {
          const r = d.transaction("meta").objectStore("meta").get(k);
          r.onsuccess = () => resolve(r.result ? r.result.v : dflt);
          r.onerror = () => resolve(dflt);
        } catch (e) { resolve(dflt); }
      });
    },
    async setMeta(k, v) {
      const d = await open();
      if (!d) { mem.meta.set(k, v); return; }
      await tx("meta", "readwrite", (s) => s.put({ k, v }));
    },
    async remove(store, uids) {
      if (!uids.length) return;
      const d = await open();
      if (!d) { uids.forEach((u) => mem[store].delete(u)); return; }
      await tx(store, "readwrite", (s) => { uids.forEach((u) => s.delete(u)); });
    },
    async clear() {
      const d = await open();
      for (const s of ["events", "track", "meta"]) { mem[s].clear(); if (d) await tx(s, "readwrite", (st) => st.clear()); }
    }
  };
  SSD.prefs = {   // tiny per-phone preferences; storage may be blocked, so every access is guarded
    get(k, d) { try { const v = localStorage.getItem("ssd-" + k); return v == null ? d : JSON.parse(v); } catch (e) { return d; } },
    set(k, v) { try { localStorage.setItem("ssd-" + k, JSON.stringify(v)); } catch (e) { /* not available */ } }
  };

  /* ---------------- vocabulary ---------------- */
  // cat: alert | message | signal | location | connection | system      icon: Lucide id
  SSD.EVENTS = {
    DANGER_CONFIRMED: { title: "Danger confirmed", cat: "alert", icon: "siren" },
    BOTH_PATHWAYS_CONFIRMED: { title: "Both pathways confirmed", cat: "alert", icon: "shield-alert" },
    ALERT_RECEIVED: { title: "Alert received by secondary unit", cat: "alert", icon: "radio-tower" },
    DANGER_ENDED: { title: "Alert period ended", cat: "alert", icon: "shield-check" },
    ALERT_ACKNOWLEDGED: { title: "Alert acknowledged", cat: "alert", icon: "check-check" },
    ALERT_CANCELLED: { title: "Marked as false alarm", cat: "alert", icon: "ban" },
    SMS_SENT: { title: "SMS sent", cat: "message", icon: "message-square" },
    SMS_FAILED: { title: "SMS failed", cat: "message", icon: "message-square-x" },
    LOCATION_UPDATE_SMS: { title: "Location update sent", cat: "message", icon: "send" },
    SMS_DELIVERED: { title: "SMS delivered (network report)", cat: "message", icon: "check-check" },
    LOCATION_REQUESTED: { title: "Location requested by a contact", cat: "message", icon: "map-pin" },
    VOICE_DETECTED: { title: "Voice detected", cat: "signal", icon: "mic" },
    VIBRATION_DETECTED: { title: "Vibration detected", cat: "signal", icon: "vibrate" },
    BUTTON_PRESSED: { title: "Panic button pressed", cat: "signal", icon: "circle-dot" },
    GPS_FIX: { title: "GPS fix acquired", cat: "location", icon: "satellite" },
    GPS_LOST: { title: "GPS fix lost", cat: "location", icon: "map-pin-off" },
    BAND_CONNECTED: { title: "Band connected", cat: "connection", icon: "watch" },
    BAND_DISCONNECTED: { title: "Band out of range", cat: "connection", icon: "watch" },
    GSM_REGISTERED: { title: "Mobile network connected", cat: "connection", icon: "signal" },
    GSM_LOST: { title: "Mobile network lost", cat: "connection", icon: "circle-alert" },
    WIFI_CONNECTED: { title: "Wi-Fi connected", cat: "connection", icon: "wifi" },
    WIFI_LOST: { title: "Wi-Fi lost", cat: "connection", icon: "wifi-off" },
    SYSTEM_START: { title: "Secondary unit started", cat: "system", icon: "power" },
    SETTINGS_CHANGED: { title: "Settings changed", cat: "system", icon: "settings" },
    CLOCK_SET: { title: "Clock set", cat: "system", icon: "clock" },
    LOW_BATTERY: { title: "Low battery", cat: "system", icon: "battery-warning" },
    STATE_MISMATCH: { title: "Band and secondary unit disagreed", cat: "system", icon: "git-compare" },
    ZONE_ENTER: { title: "Entered a safe zone", cat: "location", icon: "log-in" },
    ZONE_EXIT: { title: "Left a safe zone", cat: "location", icon: "log-out" }
  };
  SSD.meta = (type) => SSD.EVENTS[type] || { title: type, cat: "system", icon: "info" };
  SSD.TRIGGER = { BUTTON: "Panic button", VOICE_VIBRATION: "Voice + vibration", BOTH: "Both pathways", NONE: "" };
  SSD.typeGroup = (type) => {   // filter groups used by Events, Export
    const c = SSD.meta(type).cat;
    return c === "connection" || c === "location" ? "system" : c;
  };

  /* ---------------- derived alert status ----------------
     A DANGER_CONFIRMED entry is CONFIRMED, then ACKNOWLEDGED (someone looked) or CANCELLED (false alarm).
     Response = SMS result and timings, taken from the follow-up entries that refer to it. */
  SSD.derive = function (events) {
    const byKey = new Map();
    for (const e of events) if (e.type === "DANGER_CONFIRMED") byKey.set(e.device + "#" + e.seq, { status: "CONFIRMED", smsOk: 0, smsTotal: 0, smsDelivered: 0, smsDelay: null, ackDelay: null, both: false, ended: false });
    for (const e of events) {
      if (!e.ref) continue;
      const d = byKey.get(e.device + "#" + e.ref);
      if (!d) continue;
      if (e.type === "ALERT_CANCELLED") d.status = "CANCELLED";
      else if (e.type === "ALERT_ACKNOWLEDGED") { if (d.status === "CONFIRMED") d.status = "ACKNOWLEDGED"; if (d.ackDelay == null && e.delay >= 0) d.ackDelay = e.delay; }
      else if (e.type === "SMS_SENT" && e.smsTotal) { d.smsOk = Math.max(d.smsOk, e.smsOk); d.smsTotal = e.smsTotal; if (d.smsDelay == null && e.delay >= 0) d.smsDelay = e.delay; }
      else if (e.type === "SMS_FAILED" && e.smsTotal) { d.smsTotal = e.smsTotal; }
      else if (e.type === "SMS_DELIVERED") { d.smsDelivered = Math.max(d.smsDelivered + 1, e.smsOk || 0); }
      else if (e.type === "BOTH_PATHWAYS_CONFIRMED") d.both = true;
      else if (e.type === "DANGER_ENDED") d.ended = true;
    }
    return byKey;
  };
  SSD.alertOf = (e, derived) => derived.get(e.device + "#" + e.seq);

  /* ---------------- normalise records from any source ---------------- */
  SSD.normEvent = function (e, device) {
    return {
      uid: e.uid, seq: Number(e.seq) || 0, device: e.device || device || (e.uid ? String(e.uid).replace(/-\d+$/, "") : ""),
      t: Number(e.t) || 0, up: Number(e.up) || 0, type: e.type, src: e.src || "NONE", band: Number(e.band) || 0,
      lat: e.lat == null || e.lat === "" ? null : Number(e.lat), lon: e.lon == null || e.lon === "" ? null : Number(e.lon),
      acc: Number(e.acc) || 0, loc: e.loc || "NONE", fresh: e.fresh !== false, rssi: Number(e.rssi) || 0,
      csq: e.csq == null ? 99 : Number(e.csq), bat: e.bat == null || e.bat === "" ? null : Number(e.bat),
      smsOk: Number(e.smsOk) || 0, smsTotal: Number(e.smsTotal) || 0, ref: Number(e.ref) || 0,
      delay: e.delay == null || e.delay === "" ? -1 : Number(e.delay), note: e.note || "", estT: e.estT || 0
    };
  };
  SSD.realPos = (lat, lon) => lat != null && lon != null && isFinite(lat) && isFinite(lon) && !(Math.abs(lat) < 1e-4 && Math.abs(lon) < 1e-4);
  SSD.normPoint = (p) => ({ uid: p.uid, t: Number(p.t) || 0, lat: Number(p.lat), lon: Number(p.lon), acc: Number(p.acc) || 0, loc: p.loc || "GPS", spd: Number(p.spd) || 0, sats: Number(p.sats) || 0 });
  SSD.when = (e) => e.t || e.estT || 0;   // seconds; estT = estimated from secondary unit uptime when its clock was not set

  /* Times for events logged before the secondary unit's clock was set (after every power-up, until GPS,
     internet or this phone sets it). Each event carries the unit's uptime ("up", ms since that start).
     Events are split into power-up runs (a SYSTEM_START, or uptime going backwards, starts a new run).
     Inside a run, one event with a real time fixes the time of all the others: t = ref.t - (ref.up - up) / 1000.
     The current run can also use the live uptime and this phone's clock. Anything still unknown keeps its
     place in the order (after the event before it) and is shown as "time not set". */
  SSD.fillTimes = (events, live) => {
    const byDev = new Map();
    for (const e of events) {
      if (!e.t) { e.estT = 0; e.noTime = false; }
      if (!byDev.has(e.device)) byDev.set(e.device, []);
      byDev.get(e.device).push(e);
    }
    for (const [dev, list] of byDev) {
      list.sort((a, b) => a.seq - b.seq);
      const runs = [];
      let run = [], prevUp = -1;
      for (const e of list) {
        if (run.length && (e.type === "SYSTEM_START" || (e.up && e.up < prevUp))) { runs.push(run); run = []; }
        run.push(e); if (e.up) prevUp = e.up;
      }
      if (run.length) runs.push(run);
      runs.forEach((r, i) => {
        const ref = r.find((e) => e.t > 0 && e.up > 0);
        const isLive = live && dev === live.tag && i === runs.length - 1 && live.uptimeMs > 0;
        for (const e of r) {
          if (e.t || !e.up) continue;
          if (ref) e.estT = Math.round(ref.t - (ref.up - e.up) / 1000);
          else if (isLive && e.up <= live.uptimeMs) e.estT = Math.round(live.now - (live.uptimeMs - e.up) / 1000);
        }
      });
      let last = 0;
      for (const e of list) { const w = e.t || e.estT; if (w) last = w; else { e.estT = last; e.noTime = true; } }
    }
    return events.sort((a, b) => SSD.when(a) - SSD.when(b) || a.seq - b.seq);
  };

  /* ---------------- formatting (12-hour clock, Nigerian day-month order) ---------------- */
  const pad = (n) => String(n).padStart(2, "0");
  const DAYS = ["Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"], MONTHS = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"];
  SSD.fmt = {
    time(sec, withSec) {
      if (!sec) return "--:--";
      const d = new Date(sec * 1000), h = d.getHours() % 12 || 12;
      return h + ":" + pad(d.getMinutes()) + (withSec ? ":" + pad(d.getSeconds()) : "") + " " + (d.getHours() < 12 ? "AM" : "PM");
    },
    date(sec) { if (!sec) return ""; const d = new Date(sec * 1000); return DAYS[d.getDay()] + " " + d.getDate() + " " + MONTHS[d.getMonth()] + " " + d.getFullYear(); },
    dayLabel(sec) {
      const d = new Date(sec * 1000), today = new Date(); today.setHours(0, 0, 0, 0);
      const diff = Math.round((today - new Date(d.getFullYear(), d.getMonth(), d.getDate())) / 86400000);
      if (diff === 0) return "Today";
      if (diff === 1) return "Yesterday";
      return DAYS[d.getDay()] + " " + d.getDate() + " " + MONTHS[d.getMonth()];
    },
    isoDate(sec) { const d = new Date(sec * 1000); return d.getFullYear() + "-" + pad(d.getMonth() + 1) + "-" + pad(d.getDate()); },
    ago(sec) {
      if (!sec) return "never";
      const s = Math.max(0, Math.round(Date.now() / 1000 - sec));
      if (s < 10) return "just now";
      if (s < 60) return s + " s ago";
      if (s < 3600) return Math.round(s / 60) + " min ago";
      if (s < 86400) return Math.round(s / 3600) + " h ago";
      return Math.round(s / 86400) + " days ago";
    },
    dur(s) {
      if (s == null || s < 0) return "-";
      if (s < 60) return Math.round(s) + " s";
      if (s < 3600) return Math.floor(s / 60) + " min " + Math.round(s % 60) + " s";
      return Math.floor(s / 3600) + " h " + Math.floor((s % 3600) / 60) + " min";
    },
    coords(lat, lon, dp = 5) { return lat == null ? "-" : Math.abs(lat).toFixed(dp) + "°" + (lat >= 0 ? "N" : "S") + "  " + Math.abs(lon).toFixed(dp) + "°" + (lon >= 0 ? "E" : "W"); },
    acc(src, acc, fresh) {
      if (src === "CELL") return "Approximate (cell towers)";
      if (src === "GPS") return (fresh === false ? "Last known GPS" : "GPS") + (acc ? " · ±" + acc + " m" : "");
      return "No location";
    },
    mapsUrl(lat, lon) { return "https://www.google.com/maps/search/?api=1&query=" + lat.toFixed(6) + "%2C" + lon.toFixed(6); },   // Google Maps URLs: no API key
    osmUrl(lat, lon) { return "https://www.openstreetmap.org/?mlat=" + lat.toFixed(6) + "&mlon=" + lon.toFixed(6) + "#map=18/" + lat.toFixed(6) + "/" + lon.toFixed(6); },
    decimal(lat, lon) { return lat.toFixed(6) + ", " + lon.toFixed(6); }
  };

  /* ---------------- nearest town (same table as the secondary unit) ---------------- */
  const TOWNS = [["Abuja", 9.0765, 7.3986], ["Gwagwalada", 8.9408, 7.0832], ["Suleja", 9.1806, 7.1794], ["Lagos", 6.5244, 3.3792], ["Ikeja", 6.6018, 3.3515],
    ["Ibadan", 7.3775, 3.947], ["Ogbomosho", 8.1335, 4.2402], ["Abeokuta", 7.1475, 3.3619], ["Ijebu Ode", 6.8194, 3.9173], ["Kano", 12.0022, 8.592],
    ["Port Harcourt", 4.8156, 7.0498], ["Benin City", 6.335, 5.6037], ["Kaduna", 10.5105, 7.4165], ["Zaria", 11.0855, 7.7199], ["Enugu", 6.4584, 7.5464],
    ["Onitsha", 6.1413, 6.8029], ["Awka", 6.2104, 7.0719], ["Aba", 5.1066, 7.3667], ["Umuahia", 5.525, 7.4922], ["Owerri", 5.4836, 7.0333], ["Jos", 9.8965, 8.8583],
    ["Ilorin", 8.4966, 4.5426], ["Warri", 5.5167, 5.75], ["Asaba", 6.198, 6.7319], ["Uyo", 5.0377, 7.9128], ["Calabar", 4.9757, 8.3417], ["Yenagoa", 4.9267, 6.2676],
    ["Maiduguri", 11.8311, 13.151], ["Sokoto", 13.0059, 5.2476], ["Bauchi", 10.3158, 9.8442], ["Akure", 7.2571, 5.2058], ["Osogbo", 7.7827, 4.5418],
    ["Ado-Ekiti", 7.6211, 5.2214], ["Makurdi", 7.7322, 8.5391], ["Minna", 9.5836, 6.5463], ["Lokoja", 7.8023, 6.7333], ["Abakaliki", 6.3249, 8.1137],
    ["Lafia", 8.4939, 8.515], ["Jalingo", 8.8833, 11.3667], ["Yola", 9.2035, 12.4954], ["Gombe", 10.2897, 11.1673], ["Damaturu", 11.747, 11.9608],
    ["Dutse", 11.7594, 9.3392], ["Katsina", 12.9908, 7.6018], ["Gusau", 12.1628, 6.6614], ["Birnin Kebbi", 12.4539, 4.1975], ["Ferrol", 43.4832, -8.2369], ["A Coruña", 43.3623, -8.4115]];
  SSD.distKm = (a1, o1, a2, o2) => {
    const d = Math.PI / 180, x = (o2 - o1) * d * Math.cos(((a1 + a2) / 2) * d), y = (a2 - a1) * d;
    return 6371 * Math.sqrt(x * x + y * y);
  };
  // Named places checked before towns. Same table and radii as Cities.h on the device.
  // Coordinates: Wikipedia infobox for each place. Radius = how far from that point the name is used.
  const PLACES = [["UCH Ibadan", 7.402053, 3.902249, 0.5], ["University of Ibadan", 7.44167, 3.90000, 1.8]];
  // Places saved on the secondary unit (departments, faculties, streets...) come first: SSD.userPlaces
  // = [{name, short, lat, lon, radius, zone}], loaded by the app. The smallest match relative to radius wins.
  SSD.userPlaces = [];
  SSD.placeAt = (lat, lon) => {
    let best = null, br = 1;
    for (const p of SSD.userPlaces) { const r = (SSD.distKm(lat, lon, p.lat, p.lon) * 1000) / p.radius; if (r <= br) { br = r; best = p; } }
    return best;
  };
  SSD.town = (lat, lon, maxKm = 35) => {
    if (lat == null) return "";
    const up = SSD.placeAt(lat, lon);
    if (up) return up.name;
    for (const [n, a, o, r] of PLACES) if (SSD.distKm(lat, lon, a, o) <= r) return n;
    let best = "", bd = maxKm;
    for (const [n, a, o] of TOWNS) { const dd = SSD.distKm(lat, lon, a, o); if (dd < bd) { bd = dd; best = n; } }
    return best;
  };

  /* ---------------- street address (only when this phone has internet) ----------------
     OpenStreetMap Nominatim reverse lookup: at most one request every 1.5 s, results cached on this phone
     per ~11 m square, so walking around asks only when the position really changes. */
  let lastGeoAt = 0, geoBusy = null;
  const geoKey = (lat, lon) => lat.toFixed(4) + "," + lon.toFixed(4);
  SSD.address = {
    cached(lat, lon) { const c = SSD.prefs.get("addr", {}); return c[geoKey(lat, lon)] || ""; },
    async lookup(lat, lon) {
      if (lat == null || !navigator.onLine) return "";
      const k = geoKey(lat, lon), cache = SSD.prefs.get("addr", {});
      if (cache[k]) return cache[k];
      if (geoBusy || Date.now() - lastGeoAt < 1500) return "";
      lastGeoAt = Date.now();
      const ctl = new AbortController(), timer = setTimeout(() => ctl.abort(), 7000);
      geoBusy = fetch(`https://nominatim.openstreetmap.org/reverse?format=jsonv2&zoom=18&addressdetails=1&accept-language=en&lat=${lat.toFixed(6)}&lon=${lon.toFixed(6)}`, { signal: ctl.signal })
        .then((r) => (r.ok ? r.json() : null))
        .then((j) => {
          if (!j || !j.address) return "";
          const a = j.address;
          const parts = [j.name && j.name !== a.road ? j.name : "", [a.house_number, a.road].filter(Boolean).join(" "),
            a.neighbourhood || a.quarter || a.suburb || "", a.city || a.town || a.village || a.county || "", a.state || ""];
          const seen = new Set(), txt = parts.filter((x) => x && !seen.has(x) && seen.add(x)).join(", ");
          if (txt) { const keys = Object.keys(cache); if (keys.length > 300) delete cache[keys[0]]; cache[k] = txt; SSD.prefs.set("addr", cache); }
          return txt;
        })
        .catch(() => "")
        .finally(() => { clearTimeout(timer); geoBusy = null; });
      return geoBusy;
    }
  };

  /* ---------------- can this phone load street-map images right now? ----------------
     navigator.onLine is true on the device's own hotspot even though it has no internet,
     so the app tries one real map image and remembers the answer for 60 s. */
  let tileProbe = { ok: null, at: 0, busy: false };
  SSD.tiles = {
    known() { return Date.now() - tileProbe.at < 60000 ? tileProbe.ok : null; },
    mark(ok) { if (ok || !tileProbe.ok) tileProbe = { ok, at: Date.now(), busy: false }; },   // set by the map from real tile loads
    probe(onDone) {
      if (tileProbe.busy || window.SSD_NO_TILES) { if (window.SSD_NO_TILES) { tileProbe = { ok: false, at: Date.now(), busy: false }; } return; }
      tileProbe.busy = true;
      const img = new Image(), timer = setTimeout(() => done(false), 6000);
      const done = (ok) => { if (!tileProbe.busy) return; clearTimeout(timer); tileProbe = { ok, at: Date.now(), busy: false }; if (onDone) onDone(ok); };
      img.onload = () => done(true);
      img.onerror = () => done(false);
      img.src = "https://tile.openstreetmap.org/0/0/0.png?probe=" + Math.floor(Date.now() / 60000);
    }
  };
  SSD.esc = (s) => String(s == null ? "" : s).replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
  SSD.icon = (id, cls = "i") => '<svg class="' + cls + '" aria-hidden="true"><use href="#i-' + id + '"/></svg>';
})();
