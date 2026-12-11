/* Communication layer. The app only talks to a "transport" object, so the link can change later
   (Wi-Fi to a cloud server, Bluetooth, LoRa gateway...) without touching the UI code.

   Interface every transport implements:
     start(onState, onLink)   onState(stateJson) on every update, onLink("live" | "offline")
     events(afterSeq)         -> Promise<{events: [...], receiverUptimeMs}>
     getSettings() / saveSettings(obj) -> Promise<settings>
     acknowledge()            -> Promise<{ok}>
     setClock()               -> Promise
     kind                     "device" | "demo"
*/
(function () {
  const POLL_MS = 1000;      // state poll period
  const TIMEOUT_MS = 2500;   // a request slower than this counts as a failure
  const FAILS_OFFLINE = 2;   // consecutive failures before we say OFFLINE

  async function req(path, opts = {}) {
    const ctl = new AbortController();
    const t = setTimeout(() => ctl.abort(), TIMEOUT_MS);
    try {
      const r = await fetch(path, { cache: "no-store", ...opts, signal: ctl.signal });
      if (!r.ok) { const err = await r.json().catch(() => ({})); throw new Error(err.error || "HTTP " + r.status); }
      return await r.json();
    } finally { clearTimeout(t); }
  }
  const form = (obj) => ({ method: "POST", headers: { "Content-Type": "application/x-www-form-urlencoded" }, body: new URLSearchParams(obj).toString() });

  /* ---------- the real receiver, served from http://192.168.4.1 ---------- */
  class HttpTransport {
    constructor(base = "") { this.base = base; this.kind = "device"; this.fails = 0; this.link = null; }
    start(onState, onLink) {
      const tick = async () => {
        try {
          const s = await req(this.base + "/api/state");
          this.fails = 0;
          if (this.link !== "live") { this.link = "live"; onLink("live"); }
          onState(s);
        } catch (e) {
          this.fails++;
          if (this.fails >= FAILS_OFFLINE && this.link !== "offline") { this.link = "offline"; onLink("offline"); }
        }
        this.timer = setTimeout(tick, POLL_MS);
      };
      tick();
    }
    events(after) { return req(this.base + "/api/events?after=" + after); }
    getSettings() { return req(this.base + "/api/settings"); }
    saveSettings(obj) { return req(this.base + "/api/settings", form(obj)); }
    testSms() { return req(this.base + "/api/sms/test", form({})); }
    acknowledge() { return req(this.base + "/api/ack", form({})); }
    setClock() {
      return req(this.base + "/api/time", form({ epoch: Math.floor(Date.now() / 1000), tz: -new Date().getTimezoneOffset() }));
    }
  }

  /* ---------- demo: a simulated device, used when the app is not opened from the receiver ---------- */
  class DemoTransport {
    constructor() {
      this.kind = "demo";
      this.t0 = Date.now();
      this.evs = [];
      this.seq = 0;
      this.settings = { deviceName: "Smart Safety Device", face: 1, longPressMs: 800, voiceThresholdDb: 18, vibMinPulses: 3,
        windowMs: 5000, debounceMs: 30, cooldownMs: 10000, dangerHoldMs: 30000, tzOffsetMin: 60, smsPhone: "", smsEnabled: false };
      this.acked = 0;
      this.lastPhase = "";
      this.log("SYSTEM_STARTED"); this.log("CLOCK_SET"); this.log("SENDER_CONNECTED");
    }
    log(type, source = "NONE", confirmed = false) {
      this.evs.push({ seq: ++this.seq, epoch: Math.floor(Date.now() / 1000), upMs: Date.now() - this.t0, type, source, confirmed });
    }
    // A 64-second story that loops: voice+vibration alarm, a quiet spell, a button alarm upgraded to BOTH.
    snapshot() {
      const s = ((Date.now() - this.t0) / 1000) % 64;
      let p = { phase: "idle", voice: false, vib: false, btn: false, danger: false, trig: "NONE", state: "IDLE", ev: 0 };
      if (s >= 5 && s < 8) p = { ...p, phase: "voice", voice: true, state: "VOICE_DETECTED/WAITING_FOR_VIBRATION" };
      else if (s >= 8 && s < 22) p = { ...p, phase: "dangerA", voice: true, vib: true, danger: true, trig: "VOICE_VIBRATION", state: s < 9 ? "DANGER_CONFIRMED" : "ALERT_SENT", ev: 1 };
      else if (s >= 22 && s < 30) p = { ...p, phase: "cool", state: "COOLDOWN" };
      else if (s >= 36 && s < 41) p = { ...p, phase: "dangerB", btn: true, danger: true, trig: "BUTTON", state: "ALERT_SENT", ev: 2 };
      else if (s >= 41 && s < 52) p = { ...p, phase: "dangerBoth", voice: true, vib: true, btn: true, danger: true, trig: "BOTH", state: "ALERT_SENT", ev: 2 };
      else if (s >= 52 && s < 60) p = { ...p, phase: "cool2", state: "COOLDOWN" };
      if (p.phase !== this.lastPhase) {
        if ((p.danger && !String(this.lastPhase).startsWith("danger")) || p.phase === "dangerBoth") this.acked = 0;
        const prev = this.lastPhase;
        if (p.phase === "voice") this.log("VOICE_DETECTED");
        if (p.phase === "dangerA") { this.log("VIBRATION_DETECTED"); this.log("DANGER_CONFIRMED", "VOICE_VIBRATION", true); this.log("ALERT_RECEIVED_BY_RECEIVER", "VOICE_VIBRATION", true); }
        if (p.phase === "dangerB") { this.log("BUTTON_PRESSED"); this.log("DANGER_CONFIRMED", "BUTTON", true); this.log("ALERT_RECEIVED_BY_RECEIVER", "BUTTON", true); }
        if (p.phase === "dangerBoth") { this.log("VOICE_DETECTED"); this.log("VIBRATION_DETECTED"); this.log("BOTH_PATHWAYS_CONFIRMED", "BOTH", true); }
        if ((p.phase === "cool" || p.phase === "cool2") && prev) this.log("DANGER_EVENT_ENDED", prev === "dangerA" ? "VOICE_VIBRATION" : "BOTH", true);
        if (p.danger && !String(prev).startsWith("danger")) this.emStart = Date.now();
        this.lastPhase = p.phase;
      }
      const emActive = p.danger ? this.acked !== p.ev : (this.emLatched && this.acked !== this.emLatched);
      if (p.danger) this.emLatched = p.ev;
      const emTrig = p.danger ? p.trig : (this.emLatched === 1 ? "VOICE_VIBRATION" : "BOTH");
      const system = p.danger ? "DANGER" : p.phase === "voice" ? "WAITING" : "SAFE";
      return {
        device: this.settings.deviceName, firmware: "1.0.0 (demo)",
        gps: { fresh: false, link: false, satellites: 0 },
        gsm: { ready: false, simReady: false, registered: false, smsEnabled: false, status: "DEMO_NO_SMS", error: "" }, link: "CONNECTED", everLinked: true,
        lastPacketAgoMs: 120 + Math.round(Math.random() * 500), rssi: -38 - Math.round(Math.random() * 6),
        system, voice: p.voice, vibration: p.vib, button: p.btn, danger: p.danger, trigger: p.trig,
        emergency: { active: emActive && !!this.emLatched, live: p.danger, eventId: this.emLatched || 0, trigger: emTrig,
          voice: emTrig !== "BUTTON", vibration: emTrig !== "BUTTON", button: emTrig !== "VOICE_VIBRATION",
          epoch: Math.floor((this.emStart || Date.now()) / 1000), agoMs: Date.now() - (this.emStart || Date.now()) },
        sender: { state: p.state, uptimeMs: Date.now() - this.t0 + 42000, micDb: -58 + (p.voice ? 22 : Math.random() * 3), battery: null,
          micOk: true, vibrationOk: true, buttonOk: true, settingsSynced: true, packets: Math.floor((Date.now() - this.t0) / 1000) },
        receiver: { uptimeMs: Date.now() - this.t0 + 61000, freeHeap: 182344, face: this.settings.face, clockSet: true, clients: 1, battery: null },
        epoch: Math.floor(Date.now() / 1000), lastEventSeq: this.seq
      };
    }
    start(onState, onLink) {
      onLink("live");
      const tick = () => { onState(this.snapshot()); this.timer = setTimeout(tick, 1000); };
      tick();
    }
    async events(after) { return { events: this.evs.filter((e) => e.seq > after), receiverUptimeMs: Date.now() - this.t0 }; }
    async getSettings() { return { ...this.settings }; }
    async saveSettings(obj) {
      for (const k of Object.keys(obj)) this.settings[k] = (k === "deviceName" || k === "smsPhone") ? String(obj[k]) : k === "smsEnabled" ? String(obj[k]) === "1" : Number(obj[k]);
      this.log("SETTINGS_CHANGED");
      return { ...this.settings };
    }
    async testSms() { return { ok: true, demo: true }; }
    async acknowledge() { this.acked = this.emLatched || 0; this.log("ALERT_ACKNOWLEDGED", "NONE", true); return { ok: true }; }
    async setClock() { return { ok: true }; }
  }

  window.SSDTransport = {
    create() {
      const h = location.hostname;
      const onDevice = h === "192.168.4.1" || h === "safety.local" || new URLSearchParams(location.search).has("device");
      return onDevice ? new HttpTransport("") : new DemoTransport();
    }
  };
})();
