/* Communication layer. The UI only talks to a transport object, so the link can change
   (secondary unit over Wi-Fi, Google Sheets cloud, a future Bluetooth/LoRa link) without touching the UI.
   Every transport: kind, canWrite, start(onState,onLink), events(after), track(after),
   getSettings(), saveSettings(obj), ack(), cancel(seq), smsTest(to), setClock().
   Optional: places(), savePlaces(text) (secondary unit only). */
(function () {
  const SSD = window.SSD;
  const TIMEOUT = 3000;

  async function req(url, opts = {}, timeout = TIMEOUT) {
    const ctl = new AbortController();
    const t = setTimeout(() => ctl.abort(), timeout);
    try {
      const r = await fetch(url, { cache: "no-store", ...opts, signal: ctl.signal });
      const text = await r.text();
      let j = {};
      try { j = JSON.parse(text); } catch (e) {
        // A cut-off answer used to be read as "nothing there", which hid the whole event history
        if (r.ok) throw new Error("the unit sent an incomplete answer");
      }
      if (!r.ok || j.ok === false) throw new Error(j.error || "HTTP " + r.status);
      return j;
    } finally { clearTimeout(t); }
  }
  const form = (o) => ({ method: "POST", headers: { "Content-Type": "application/x-www-form-urlencoded" }, body: new URLSearchParams(o).toString() });

  /* ---------------- the secondary unit (local Wi-Fi) ---------------- */
  class HubTransport {
    constructor() { this.kind = "device"; this.canWrite = true; this.fails = 0; this.link = null; }
    start(onState, onLink) {
      const tick = async () => {
        try {
          const s = await req("/api/state");
          this.fails = 0;
          if (this.link !== "live") { this.link = "live"; onLink("live"); }
          onState(s);
        } catch (e) {
          if (++this.fails >= 2 && this.link !== "offline") { this.link = "offline"; onLink("offline"); }
        }
        setTimeout(tick, 1000);
      };
      tick();
    }
    async events(after) { return req("/api/events?limit=80&after=" + after, {}, 10000); }
    async track(after) { return req("/api/track?limit=80&after=" + after, {}, 10000); }
    getSettings() { return req("/api/settings"); }
    saveSettings(o) { return req("/api/settings", form(o), 8000); }
    ack() { return req("/api/ack", form({})); }
    cancel(seq) { return req("/api/cancel", form({ seq })); }
    smsTest(to) { return req("/api/sms-test", form({ to })); }
    setClock() { return req("/api/time", form({ epoch: Math.floor(Date.now() / 1000), tz: -new Date().getTimezoneOffset() })); }
    gps() { return req("/api/gps", {}, 4000); }
    clearTrack() { return req("/api/track/clear", form({}), 8000); }
    places() { return req("/api/places", {}, 5000); }
    savePlaces(text) { return req("/api/places", form({ text }), 8000); }
  }

  /* ---------------- Google Sheets (anywhere, read-only) ---------------- */
  class CloudTransport {
    constructor(url, key) { this.kind = "cloud"; this.canWrite = false; this.url = url; this.key = key; this.cache = null; this.link = null; }
    async pull() {
      const u = this.url + (this.url.includes("?") ? "&" : "?") + "key=" + encodeURIComponent(this.key) + "&limit=2000";
      const j = await req(u, {}, 20000);
      this.cache = j;
      return j;
    }
    toState(j) {
      const st = (j.status && j.status[0]) || {};
      const events = (j.events || []).map((e) => SSD.normEvent(e));
      const lastDanger = [...events].reverse().find((e) => e.type === "DANGER_CONFIRMED");
      const lastSeen = st["Last seen"] ? Math.floor(new Date(st["Last seen"]).getTime() / 1000) : 0;
      const alertActive = st["Alert active"] === true || st["Alert active"] === "TRUE";
      const lat = st.Latitude === "" ? null : st.Latitude, lon = st.Longitude === "" ? null : st.Longitude;
      return {
        _cloud: true, _asOf: lastSeen,
        device: { name: st.Name || "Smart Safety Device", owner: st.Wearer || "", battery: st["Unit battery (%)"] === "" || st["Unit battery (%)"] == null ? null : st["Unit battery (%)"], tag: st.Device || "", firmware: st.Firmware || "" },
        system: alertActive ? "DANGER" : st["Band linked"] === true || st["Band linked"] === "TRUE" ? "SAFE" : "NO_BAND",
        band: { linked: st["Band linked"] === true || st["Band linked"] === "TRUE", state: st["Band state"] || "UNKNOWN", battery: st["Band battery (%)"] === "" ? null : st["Band battery (%)"], everSeen: true },
        sensors: { voice: false, vibration: false, button: false },
        alert: { active: alertActive, live: alertActive, trigger: st.Trigger || "NONE", seq: lastDanger ? lastDanger.seq : 0, epoch: lastDanger ? lastDanger.t : 0, stage: "NONE", smsOk: 0, smsTotal: 0 },
        location: { source: st["Location source"] || "NONE", fresh: st["Fresh fix"] === true || st["Fresh fix"] === "TRUE", lat, lon, accuracyM: Number(st["Accuracy (m)"]) || 0, town: SSD.town(lat, lon) },
        gsm: { state: st.GSM || "OFF", csq: st["GSM signal"] === "" ? 99 : st["GSM signal"], operator: st.Operator || "" },
        cloud: { configured: true, state: "SYNCED", lastOkEpoch: lastSeen }, lastEventSeq: events.length ? events[events.length - 1].seq : 0
      };
    }
    start(onState, onLink) {
      const tick = async () => {
        try {
          const j = await this.pull();
          if (this.link !== "cloud") { this.link = "cloud"; onLink("cloud"); }
          onState(this.toState(j));
        } catch (e) { if (this.link !== "offline") { this.link = "offline"; onLink("offline"); } }
        setTimeout(tick, 30000);
      };
      tick();
    }
    async events(after) { const j = this.cache || (await this.pull()); const items = (j.events || []).filter((e) => e.seq > after); return { items, syncedSeq: Infinity, deviceTag: "" }; }
    async track() { const j = this.cache || (await this.pull()); return { items: j.track || [], syncedSeq: Infinity }; }
    async getSettings() { throw new Error("Settings can only be changed on the secondary unit's network"); }
    async saveSettings() { throw new Error("Settings can only be changed on the secondary unit's network"); }
    async ack() { throw new Error("Acknowledge from the secondary unit's network or on the unit itself"); }
    async cancel() { throw new Error("Not available from the cloud view"); }
    async smsTest() { throw new Error("Not available from the cloud view"); }
    async setClock() { return { ok: true }; }
  }

  /* ---------------- demo (only when explicitly chosen; everything is labelled DEMO) ---------------- */
  class DemoTransport {
    constructor() {
      this.kind = "demo"; this.canWrite = true; this.tag = "SSD-DEMO"; this.seq = 0; this.tseq = 0;
      this.events_ = []; this.track_ = []; this.t0 = Date.now(); this.acked = 0; this.cancelled = new Set(); this.phase = "";
      this.places_ = [];
      this.settings = { owner: "", smsCommands: true, callLocate: true, deviceName: "Smart Safety Device", face: 0, faceHoldMs: 700, sosHoldMs: 3000, voiceThresholdDb: 18, vibMinPulses: 3, windowMs: 5000,
        debounceMs: 30, cooldownMs: 10000, dangerHoldMs: 30000, smsEnabled: true, smsCancelNotice: true, contacts: ["+2348031234567", "+2348123456789", ""],
        apn: "web.gprs.mtnnigeria.net", cellLocation: true, trackIntervalS: 120, tzMin: 60, wifiSsid: "Home-Fibre", wifiPassSet: true,
        sheetsUrl: "https://script.google.com/macros/s/DEMO/exec", sheetsKeySet: true, apPassSet: true };
      this.history();
    }
    add(type, t, extra = {}) {
      if (t > Date.now() / 1000 + 1) return 0;            // never invent events in the future
      const e = { seq: ++this.seq, uid: this.tag + "-" + this.seq, t: Math.floor(t), up: 0, type, src: "NONE", band: 0, lat: null, lon: null, acc: 0, loc: "NONE",
        fresh: true, rssi: -40 - Math.round(Math.random() * 10), csq: 18 + Math.round(Math.random() * 8), bat: null, smsOk: 0, smsTotal: 0, ref: 0, delay: -1, note: "", ...extra };
      if (e.lat == null && this.pos) Object.assign(e, { lat: this.pos[0], lon: this.pos[1], acc: 6, loc: "GPS" });
      this.events_.push(e);
      return e.seq;
    }
    point(t, lat, lon, loc = "GPS") { if (t > Date.now() / 1000) return; this.pos = [lat, lon]; this.track_.push({ seq: ++this.tseq, uid: this.tag + "-T" + this.tseq, t: Math.floor(t), lat, lon, acc: loc === "GPS" ? 5 + Math.round(Math.random() * 6) : 0, loc, spd: 0, sats: 8 }); }
    history() {
      // Fourteen days of a plausible routine in Abuja: home (Gwarinpa) -> work (Central Area) -> home
      const now = Date.now() / 1000, day = 86400, home = [9.1105, 7.4017], work = [9.0563, 7.4985], mall = [9.0332, 7.4866];
      const route = (a, b, n) => Array.from({ length: n + 1 }, (_, i) => [a[0] + (b[0] - a[0]) * i / n + Math.sin(i) * 0.002, a[1] + (b[1] - a[1]) * i / n + Math.cos(i) * 0.002]);
      const alertsPlan = { 12: "BUTTON", 10: "VOICE_VIBRATION", 7: "BUTTON", 5: "BOTH", 3: "VOICE_VIBRATION", 1: "BUTTON" };
      for (let d = 13; d >= 0; d--) {
        const base = now - d * day - (now % day) + 5 * 3600;   // ~6 AM local
        this.add("SYSTEM_START", base, { note: "fw 1.0.0" });
        this.add("GPS_FIX", base + 60, { note: "9 satellites" });
        this.add("BAND_CONNECTED", base + 30);
        route(home, work, 8).forEach((p, i) => this.point(base + 2 * 3600 + i * 240, p[0], p[1]));
        if (d % 3 === 0) route(work, mall, 4).forEach((p, i) => this.point(base + 11 * 3600 + i * 300, p[0], p[1]));
        route(work, home, 8).forEach((p, i) => this.point(base + 12 * 3600 + i * 240, p[0], p[1]));
        if (d % 4 === 1) this.add("VOICE_DETECTED", base + 9 * 3600);
        const trig = alertsPlan[d];
        if (trig) {
          const t = base + (d % 2 ? 14.5 : 3.2) * 3600, p = d % 2 ? work : route(home, work, 8)[3];
          this.point(t, p[0], p[1]);
          const s = this.add("DANGER_CONFIRMED", t, { src: trig, band: 14 - d });
          this.add("ALERT_RECEIVED", t, { src: trig, ref: s, delay: 0 });
          const smsDelay = 7 + (d * 3) % 14;
          this.add("SMS_SENT", t + smsDelay, { src: trig, ref: s, delay: smsDelay, smsOk: d === 7 ? 1 : 2, smsTotal: 2, note: "alert ...4567" });
          if (d === 10) this.add("ALERT_CANCELLED", t + 95, { ref: s, note: "false alarm, by app" });
          else this.add("ALERT_ACKNOWLEDGED", t + 40 + d * 23, { src: trig, ref: s, delay: 40 + d * 23, note: "by app" });
          this.add("DANGER_ENDED", t + 30, { src: trig, ref: s, delay: 30 });
        }
        if (d === 6) { this.add("GSM_LOST", base + 8 * 3600); this.add("GSM_REGISTERED", base + 8 * 3600 + 420, { note: "MTN NG" }); }
      }
      this.events_.sort((a, b) => a.t - b.t || a.seq - b.seq);
      const renumber = new Map(this.events_.map((e, i) => [e.seq, i + 1]));   // keep references valid after sorting
      this.events_.forEach((e) => { e.seq = renumber.get(e.seq); e.ref = e.ref ? renumber.get(e.ref) : 0; e.uid = this.tag + "-" + e.seq; });
      this.seq = this.events_.length;
    }
    // A 70-second live story: calm, voice heard, vibration confirms -> alert, SMS out, ends, calm.
    snapshot() {
      const s = ((Date.now() - this.t0) / 1000) % 70, now = Math.floor(Date.now() / 1000);
      let ph = "calm", stage = "NONE", smsOk = 0;
      if (s >= 10 && s < 14) ph = "voice";
      else if (s >= 14 && s < 42) { ph = "alert"; stage = s < 15 ? "RECEIVED" : s < 21 ? "SMS_SENDING" : "SMS_SENT"; smsOk = s < 21 ? 0 : 2; }
      else if (s >= 42 && s < 55) ph = "cool";
      if (ph !== this.phase) {
        if (ph === "voice") this.add("VOICE_DETECTED", now);
        if (ph === "alert") {
          this.add("VIBRATION_DETECTED", now);
          this.liveSeq = this.add("DANGER_CONFIRMED", now, { src: "VOICE_VIBRATION", band: 99 });
          this.add("ALERT_RECEIVED", now, { src: "VOICE_VIBRATION", ref: this.liveSeq, delay: 0 });
          this.liveT = now; this.smsLogged = false;
        }
        if (ph === "cool") this.add("DANGER_ENDED", now, { src: "VOICE_VIBRATION", ref: this.liveSeq, delay: now - this.liveT });
        this.phase = ph;
      }
      if (ph === "alert" && smsOk && !this.smsLogged) { this.smsLogged = true; this.add("SMS_SENT", now, { src: "VOICE_VIBRATION", ref: this.liveSeq, delay: now - this.liveT, smsOk: 2, smsTotal: 2, note: "alert ...4567" }); }
      const alertShown = (ph === "alert" || ph === "cool") && this.acked !== this.liveSeq && !this.cancelled.has(this.liveSeq);
      const pos = this.pos || [9.0563, 7.4985];
      return {
        zones: { places: this.places_.length, zones: this.places_.filter((p) => p.zone).length, inside: false, zone: "" },
        device: { name: this.settings.deviceName, owner: this.settings.owner, battery: 82, batteryMv: 8010, tag: this.tag, firmware: "1.0.0 (demo)", uptimeMs: Date.now() - this.t0 + 3.6e6, freeHeap: 141000, storageBytes: 48210 },
        clock: { epoch: now, source: "NTP", tzMin: 60 },
        system: alertShown ? "DANGER" : ph === "voice" ? "WAITING" : "SAFE",
        band: { linked: true, everSeen: true, lastSeenAgoMs: 400, lastSeenEpoch: now, rssi: -44, state: ph === "voice" ? "WAITING_FOR_VIBRATION" : ph === "alert" ? "ALERT_SENT" : ph === "cool" ? "COOLDOWN" : "IDLE",
          battery: null, micOk: true, vibrationOk: true, buttonOk: true, displayOk: true, face: this.settings.face, micDb: -61.5, packets: 5120, linkLosses: 2, settingsSynced: true },
        sensors: { voice: ph === "voice" || ph === "alert", vibration: ph === "alert", button: false },
        alert: { active: alertShown, live: ph === "alert", acknowledged: false, eventId: 99, seq: this.liveSeq || 0, uid: this.tag + "-" + (this.liveSeq || 0), trigger: "VOICE_VIBRATION",
          voice: true, vibration: true, button: false, epoch: this.liveT || now, agoMs: (now - (this.liveT || now)) * 1000, stage, smsOk, smsTotal: 2 },
        location: { source: "GPS", fresh: true, lat: pos[0], lon: pos[1], accuracyM: 6, ageMin: 0, epoch: now, town: SSD.town(pos[0], pos[1]), gpsSats: 9, gpsHdop: 1.1, gpsWired: true, gpsFix: true, cellEnabled: true },
        gsm: { state: "REGISTERED", csq: 21, bars: 4, operator: "MTN NG", sim: true, error: "", smsEnabled: true, smsCommands: this.settings.smsCommands, callLocate: this.settings.callLocate, contacts: 2 },
        cloud: { configured: true, state: "SYNCED", pendingEvents: 0, pendingTrack: 0, syncedSeq: this.seq, lastOkEpoch: now - 12, error: "", wifiSsid: "Home-Fibre", wifiUp: true, wifiRssi: -58, ip: "192.168.1.44" },
        hotspot: { ssid: "SmartSafety-DEMO", clients: 1 }, lastEventSeq: this.seq, lastTrackSeq: this.tseq
      };
    }
    start(onState, onLink) { onLink("demo"); const tick = () => { onState(this.snapshot()); setTimeout(tick, 1000); }; tick(); }
    async events(after) { return { items: this.events_.filter((e) => e.seq > after), syncedSeq: this.seq, deviceTag: this.tag }; }
    async track(after) { return { items: this.track_.filter((p) => p.seq > after), syncedSeq: this.tseq }; }
    async getSettings() { return JSON.parse(JSON.stringify(this.settings)); }
    async saveSettings(o) {
      for (const [k, v] of Object.entries(o)) {
        if (/^contact\d$/.test(k)) this.settings.contacts[+k.slice(-1)] = v;
        else if (k in this.settings) this.settings[k] = typeof this.settings[k] === "number" ? Number(v) : typeof this.settings[k] === "boolean" ? v === "1" || v === true : v;
      }
      this.add("SETTINGS_CHANGED", Date.now() / 1000);
      return this.getSettings();
    }
    async ack() { this.acked = this.liveSeq; this.add("ALERT_ACKNOWLEDGED", Date.now() / 1000, { ref: this.liveSeq, src: "VOICE_VIBRATION", delay: Math.floor(Date.now() / 1000) - this.liveT, note: "by app" }); return { ok: true }; }
    async cancel(seq) { this.cancelled.add(Number(seq)); this.add("ALERT_CANCELLED", Date.now() / 1000, { ref: Number(seq), note: "false alarm, by app" }); return { ok: true }; }
    async smsTest() { return { ok: true, queued: true }; }
    async setClock() { return { ok: true }; }
    async places() { return { ok: true, items: this.places_ }; }
    async savePlaces(text) {
      this.places_ = text.split("\n").map((l) => l.split("|")).filter((f) => f.length >= 5 && f[0]).slice(0, 40)
        .map((f) => ({ name: f[0], short: (f[1] || f[0]).toUpperCase().slice(0, 13), lat: +f[2], lon: +f[3], radius: +f[4], zone: f[5] === "1" }));
      this.add("SETTINGS_CHANGED", Date.now() / 1000);
      return this.places();
    }
  }

  SSD.transports = { HubTransport, CloudTransport, DemoTransport };

  // Which source? On the secondary unit -> live unit. Otherwise saved cloud keys -> cloud. Otherwise demo only if chosen.
  SSD.pickTransport = async function () {
    if (window.SSD_DEMO || SSD.prefs.get("demo", false)) return new DemoTransport();
    if (location.protocol === "http:" || location.hostname === "localhost") {
      try { const s = await req("/api/state", {}, 2500); if (s && s.device && s.device.tag) return new HubTransport(); } catch (e) { /* not on a secondary unit */ }
    }
    const cloud = SSD.prefs.get("cloud", null);
    if (cloud && cloud.url && cloud.key) return new CloudTransport(cloud.url, cloud.key);
    return null;
  };
  SSD.testCloud = async (url, key) => { const t = new CloudTransport(url, key); await t.pull(); return true; };
})();
