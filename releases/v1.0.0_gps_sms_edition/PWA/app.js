/* Smart Safety Device PWA. Renders the receiver's state; never invents a "connected" or "delivered" status. */
(function () {
  const $ = (id) => document.getElementById(id);
  const store = {   // localStorage can be missing or blocked: every access is guarded
    get(k, d) { try { const v = localStorage.getItem(k); return v ? JSON.parse(v) : d; } catch (e) { return d; } },
    set(k, v) { try { localStorage.setItem(k, JSON.stringify(v)); } catch (e) { /* not available */ } }
  };

  const T = window.SSDTransport.create();
  const S = {
    state: store.get("ssd-state", null),          // last state received (shown as LAST KNOWN when offline)
    lastLiveAt: store.get("ssd-lastLiveAt", 0),   // phone time of the last good response
    link: null,                                   // "live" | "offline"
    events: store.get("ssd-events", []),
    lastSeq: 0,
    clockSent: false,
    settingsLoaded: false,
    notifiedSeq: 0
  };

  /* ---------------- wording ---------------- */
  const TRIG = { VOICE_VIBRATION: "Voice + vibration", BUTTON: "Manual button", BOTH: "Both pathways", NONE: "None" };
  const SENDER = {
    "IDLE": "Idle", "VOICE_DETECTED/WAITING_FOR_VIBRATION": "Voice heard, waiting for vibration",
    "VIBRATION_DETECTED/WAITING_FOR_VOICE": "Vibration felt, waiting for voice", "DANGER_CONFIRMED": "Danger confirmed",
    "ALERT_SENT": "Alert delivered to receiver", "COOLDOWN": "Cooldown", "UNKNOWN": "Unknown"
  };
  const EV = {
    SMS_QUEUED: ["SMS queued", "info"], SMS_SUBMITTED: ["SMS submitted (delivery unconfirmed)", "info"],
    SMS_FAILED: ["SMS failed", "danger"], SMS_UNCERTAIN: ["SMS outcome uncertain", "danger"],
    SYSTEM_STARTED: ["Receiver started", "info"], SENDER_CONNECTED: ["Sender connected", "link"],
    SENDER_DISCONNECTED: ["Sender disconnected", "link"], VOICE_DETECTED: ["Voice detected", "signal"],
    VIBRATION_DETECTED: ["Vibration detected", "signal"], BUTTON_PRESSED: ["Button pressed", "signal"],
    DANGER_CONFIRMED: ["DANGER CONFIRMED", "danger"], BOTH_PATHWAYS_CONFIRMED: ["BOTH PATHWAYS CONFIRMED", "danger"],
    ALERT_RECEIVED_BY_RECEIVER: ["Alert received by receiver", "info"], DANGER_EVENT_ENDED: ["Danger event ended", "info"],
    ALERT_ACKNOWLEDGED: ["Alert acknowledged", "info"], SETTINGS_CHANGED: ["Settings changed", "info"],
    STATE_MISMATCH: ["Sender and receiver disagreed", "signal"], CLOCK_SET: ["Clock set from phone", "info"]
  };
  const ICONS = {
    SAFE: '<path d="M24 5l15 6v10c0 9.5-6.4 17.2-15 19-8.6-1.8-15-9.5-15-19V11z"/><path d="M17 24l5 5 9-10"/>',
    WAITING: '<circle cx="24" cy="24" r="17"/><path d="M24 14v11l7 4"/>',
    DANGER: '<path d="M24 6L44 41H4z"/><path d="M24 19v10"/><path d="M24 35v.5"/>',
    "NO LINK": '<path d="M8 18a24 24 0 0 1 32 0"/><path d="M14 25a15 15 0 0 1 20 0"/><path d="M20 32a6 6 0 0 1 8 0"/><path d="M6 6l36 36"/>'
  };

  const pad = (n) => String(n).padStart(2, "0");
  const clock = (ms) => { const d = new Date(ms); return pad(d.getHours()) + ":" + pad(d.getMinutes()) + ":" + pad(d.getSeconds()); };
  const dur = (ms) => {
    if (ms < 0) return "-";
    const s = Math.floor(ms / 1000);
    if (s < 60) return s + " s";
    if (s < 3600) return Math.floor(s / 60) + " min " + (s % 60) + " s";
    return Math.floor(s / 3600) + " h " + Math.floor((s % 3600) / 60) + " min";
  };
  const signalWord = (r) => (r === 0 ? "-" : r > -55 ? "Strong" : r > -70 ? "Good" : r > -82 ? "Weak" : "Very weak");
  const esc = (s) => String(s).replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" }[c]));

  /* ---------------- connection chip + banner ---------------- */
  function renderLink() {
    const chip = $("connChip"), txt = $("connText"), st = S.state;
    let mode, label;
    if (S.link === "offline") { mode = "offline"; label = "Offline"; }
    else if (S.link !== "live" || !st) { mode = "connecting"; label = "Connecting"; }
    else if (st.link !== "CONNECTED") { mode = "sender-lost"; label = "Sender lost"; }
    else { mode = T.kind === "demo" ? "demo" : "live"; label = "Connected"; }
    chip.dataset.state = mode;
    txt.textContent = label;

    const offline = S.link !== "live";
    $("offlineBanner").hidden = !offline;
    if (offline) {
      $("bannerTitle").textContent = S.link === "offline" ? "OFFLINE" : "CONNECTING";
      $("bannerText").textContent = S.lastLiveAt
        ? " Last received " + clock(S.lastLiveAt) + ". Showing the last known state. Check that this phone is on the SmartSafety Wi-Fi."
        : " Nothing received yet. Join the SmartSafety Wi-Fi, then open http://192.168.4.1";
    }
    $("stateTag").textContent = offline ? "LAST KNOWN STATE" : T.kind === "demo" ? "DEMO DATA" : "LIVE";
    $("statusPlate").classList.toggle("stale", offline);
    $("brandSub").textContent = T.kind === "demo" ? "Demo: simulated device" : "Personal safety monitor";
  }

  /* ---------------- dashboard ---------------- */
  function setCheck(id, on, onText, offText) {
    const li = $(id);
    li.dataset.on = on ? "true" : "false";
    li.querySelector(".ck-val").textContent = on ? onText : offText;
  }
  function setPill(id, kind, text) { const p = $(id); p.dataset.kind = kind; p.textContent = text; }

  function renderDashboard() {
    const st = S.state;
    if (!st) return;
    $("deviceName").textContent = st.device;
    document.title = st.device;
    const em = st.emergency || {};
    const showDanger = st.danger || em.active;
    let status = st.link !== "CONNECTED" && !em.active ? "NO LINK" : showDanger ? "DANGER" : st.system;
    if (!ICONS[status]) status = "SAFE";
    const plate = $("statusPlate");
    plate.dataset.status = status;
    $("statusIcon").innerHTML = ICONS[status];

    let word = status, line = "";
    if (status === "SAFE") line = "Both pathways on standby. Nothing detected.";
    if (status === "WAITING") {
      word = "WAITING";
      line = st.voice && !st.vibration ? "Voice detected. Waiting for vibration to confirm."
           : st.vibration && !st.voice ? "Vibration detected. Waiting for voice to confirm."
           : "One signal detected. Waiting for confirmation.";
    }
    if (status === "NO LINK") {
      word = "NO LINK";
      line = st.everLinked ? "The receiver is on, but the sender has not reported for " + dur(st.lastPacketAgoMs) + ". Sensor states are unknown."
                           : "The receiver is on, but the sender has not connected yet.";
    }
    const trig = em.active ? em.trigger : st.trigger;
    if (status === "DANGER") {
      word = "DANGER CONFIRMED";
      line = "Source: " + TRIG[trig] + ".";
      if (em.active && st.link !== "CONNECTED") line += " Sender disconnected; its current danger state is unknown. The alert is retained.";
      else if (em.active && !em.live) line += " The sender has ended this event. Acknowledge to clear the alert screen.";
      else if (!em.active) line += " Alert acknowledged. The sender still reports danger.";
    }
    $("statusWord").textContent = word;
    $("statusLine").textContent = line;
    $("statusMeta").hidden = status !== "DANGER";
    if (status === "DANGER") {
      $("metaTrigger").textContent = TRIG[trig];
      $("metaTime").textContent = em.epoch ? clock(em.epoch * 1000) : em.agoMs >= 0 ? dur(em.agoMs) + " ago" : "--:--:--";
      $("metaEvent").textContent = "#" + (em.eventId || 0);
    }
    $("statusActions").hidden = !(em.active && S.link === "live");

    // Pathway lanes: each pathway separately
    const sensorsKnown = S.link === "live" && st.link === "CONNECTED";
    const vc = sensorsKnown && st.voice, vb = sensorsKnown && st.vibration, bt = sensorsKnown && st.button;
    setCheck("chkVoice", vc, "Detected", "Not detected");
    setCheck("chkVib", vb, "Detected", "Not detected");
    setCheck("chkBtn", bt, "Pressed", "Not pressed");
    const aConfirmed = vc && vb, aPartial = (vc || vb) && !aConfirmed;
    setPill("laneAStatus", aConfirmed ? "confirmed" : aPartial ? "partial" : "standby", aConfirmed ? "Confirmed" : aPartial ? "Waiting" : "Standby");
    setPill("laneBStatus", bt ? "confirmed" : "standby", bt ? "Confirmed" : "Standby");
    $("laneA").dataset.state = aConfirmed ? "confirmed" : "";
    $("laneB").dataset.state = bt ? "confirmed" : "";
    $("bothBanner").hidden = !(aConfirmed && bt);
    if (!sensorsKnown) {
      for (const id of ["chkVoice", "chkVib", "chkBtn"]) $(id).querySelector(".ck-val").textContent = "Unknown";
      setPill("laneAStatus", "standby", "Unknown");setPill("laneBStatus", "standby", "Unknown");
    }
    const g=st.gps || {}, m=st.gsm || {};
    $("gpsSummary").textContent = S.link !== "live" ? "GPS: awaiting a live update." : g.fresh ? "GPS fix: " + Number(g.lat).toFixed(6) + ", " + Number(g.lon).toFixed(6) + " · " + g.satellites + " satellites" : g.link ? "GPS connected; waiting for a fix outdoors." : "GPS: no recent valid data. Check power and wiring.";
    $("gpsMap").hidden = !(S.link === "live" && g.fresh && Number.isFinite(g.lat) && Number.isFinite(g.lon));
    if (!$("gpsMap").hidden) $("gpsMap").href = "https://maps.google.com/?q=" + g.lat + "," + g.lon;
    $("gsmSummary").textContent = S.link !== "live" ? "SMS status unknown while offline." : (m.ready ? (m.simReady ? (m.registered ? "GSM registered" : "GSM waiting for network") : "Check SIM / PIN") : "GSM connecting; check module power") + " · " + (m.smsEnabled ? (m.status || "IDLE").replaceAll("_", " ") : "Automatic SMS disabled") + (m.error ? " · " + m.error : "");

    $("stripSender").textContent = st.link === "CONNECTED" ? (SENDER[st.sender.state] || st.sender.state) : "Not connected";
    $("stripSignal").textContent = st.link === "CONNECTED" ? st.rssi + " dBm · " + signalWord(st.rssi) : "-";
    $("stripLast").textContent = st.lastPacketAgoMs >= 0 ? (st.lastPacketAgoMs / 1000).toFixed(1) + " s ago" : "never";
  }

  /* ---------------- events ---------------- */
  function eventTime(e) {
    if (e.epoch > 0) return { text: clock(e.epoch * 1000), approx: false };
    if (e.estMs) return { text: clock(e.estMs), approx: true };
    return { text: "--:--:--", approx: true };
  }
  function eventItem(e) {
    const [title, kind] = EV[e.type] || [e.type, "info"];
    const t = eventTime(e);
    const danger = e.type === "DANGER_CONFIRMED" || e.type === "BOTH_PATHWAYS_CONFIRMED";
    const sub = danger || e.source !== "NONE"
      ? TRIG[e.source] + (e.confirmed ? " · Confirmed" : " · Not confirmed")
      : "Not a danger event";
    return '<li class="tl" data-kind="' + kind + '"><span class="tl-time">' + (t.approx ? "≈" : "") + t.text +
      '</span><span class="tl-rail"><span class="tl-dot"></span></span><div class="tl-body"><div class="tl-title">' +
      esc(title) + '</div><div class="tl-sub">' + esc(sub) + "</div></div></li>";
  }
  function renderEvents() {
    const list = S.events.slice().reverse();
    $("recentList").innerHTML = list.length ? list.slice(0, 5).map(eventItem).join("") : '<li class="empty">No events yet.</li>';
    const onlyDanger = $("dangerOnly").checked;
    const full = onlyDanger ? list.filter((e) => e.type === "DANGER_CONFIRMED" || e.type === "BOTH_PATHWAYS_CONFIRMED") : list;
    $("eventList").innerHTML = full.length ? full.map(eventItem).join("") : '<li class="empty">No events to show.</li>';
  }
  async function pullEvents() {
    const st = S.state;
    if (!st || S.link !== "live") return;
    if (st.lastEventSeq < S.lastSeq) S.lastSeq = 0;   // receiver restarted: its numbering starts again
    if (st.lastEventSeq === S.lastSeq) return;
    try {
      const r = await T.events(S.lastSeq);
      const now = Date.now();
      for (const e of r.events) {
        if (!e.epoch) e.estMs = now - (r.receiverUptimeMs - e.upMs);   // estimate from receiver uptime
        // same receiver event = same number, same uptime stamp, same type (survives app reloads)
        if (!S.events.some((x) => x.seq === e.seq && x.upMs === e.upMs && x.type === e.type)) S.events.push(e);
        S.lastSeq = Math.max(S.lastSeq, e.seq);
        maybeNotify(e);
      }
      S.events = S.events.slice(-300);
      store.set("ssd-events", S.events);
      renderEvents();
    } catch (e) { /* next poll retries */ }
  }

  /* ---------------- device page ---------------- */
  function renderDevice() {
    const st = S.state;
    const f = (k, v, small) => '<div class="fact"><dt>' + k + "</dt><dd>" + v + (small ? "<small>" + small + "</small>" : "") + "</dd></div>";
    if (!st) { $("deviceFacts").innerHTML = f("Status", "No data received yet"); return; }
    const live = S.link === "live";
    const bars = (r) => { const n = r === 0 ? 0 : r > -55 ? 4 : r > -70 ? 3 : r > -82 ? 2 : 1; return '<span class="bars">' + [1, 2, 3, 4].map((i) => '<i class="' + (i <= n ? "on" : "") + '" style="height:' + (3 + i * 3) + 'px"></i>').join("") + "</span>"; };
    const lastEv = S.events.length ? S.events[S.events.length - 1] : null;
    const s = st.sender || {}, r = st.receiver || {};
    $("deviceFacts").innerHTML = [
      f("Device name", esc(st.device)),
      f("Connection", live ? (st.link === "CONNECTED" ? "Connected" : "Receiver reachable, sender lost") : "Offline", live ? "Phone to receiver over Wi-Fi, receiver to sender over ESP-NOW" : "Last received " + (S.lastLiveAt ? clock(S.lastLiveAt) : "never")),
      f("Sender status", st.link === "CONNECTED" ? esc(SENDER[s.state] || s.state) : "Not connected", "Sensors self-check: mic " + (s.micOk ? "OK" : "no signal") + ", button " + (s.buttonOk ? "OK" : "check wiring") + ". Settings " + (s.settingsSynced ? "in sync" : "not yet applied")),
      f("Receiver status", live ? "Running" : "Unreachable", r.clients != null ? r.clients + " phone(s) on its Wi-Fi" : ""),
      f("Signal quality", st.link === "CONNECTED" ? bars(st.rssi) + st.rssi + " dBm · " + signalWord(st.rssi) : "-", "Between sender and receiver"),
      f("Last packet received", st.lastPacketAgoMs >= 0 ? (st.lastPacketAgoMs / 1000).toFixed(1) + " s before last update" : "Never", (s.packets || 0) + " packets this session"),
      f("Last event", lastEv ? esc((EV[lastEv.type] || [lastEv.type])[0]) : "None", lastEv ? eventTime(lastEv).text : ""),
      f("Battery", s.battery != null ? s.battery + " %" : "Not measured", "No battery sensor is fitted in this prototype"),
      f("Firmware", esc(st.firmware)),
      f("Receiver uptime", dur(r.uptimeMs), "Sender uptime " + dur(s.uptimeMs)),
      f("Microphone level", s.micDb != null ? Number(s.micDb).toFixed(1) + " dBFS" : "-", "0 dBFS is the loudest possible signal")
    ].join("");
  }

  /* ---------------- settings ---------------- */
  const sliders = [
    ["sVoice", "oVoice", (v) => "+" + v + " dB"], ["sVib", "oVib", (v) => v + " pulses"],
    ["sWin", "oWin", (v) => v + " s"], ["sCool", "oCool", (v) => v + " s"]
  ];
  function showSliders() { for (const [i, o, fmt] of sliders) $(o).textContent = fmt($(i).value); }
  function fillSettings(c) {
    $("sSmsPhone").value = c.smsPhone || ""; $("sSmsEnabled").checked = !!c.smsEnabled;
    $("sDeviceName").value = c.deviceName; $("sFace").value = c.face;
    $("sVoice").value = c.voiceThresholdDb; $("sVib").value = c.vibMinPulses;
    $("sWin").value = Math.round(c.windowMs / 1000); $("sCool").value = Math.round(c.cooldownMs / 1000);
    $("sDebounce").value = c.debounceMs; $("sLong").value = c.longPressMs; $("sHold").value = Math.round(c.dangerHoldMs / 1000);
    $("windowNote").textContent = Math.round(c.windowMs / 1000) + " s";
    showSliders();
  }
  async function loadSettings() {
    try { fillSettings(await T.getSettings()); S.settingsLoaded = true; } catch (e) { /* retried when live */ }
  }
  async function saveSettings(ev) {
    ev.preventDefault();
    const msg = $("saveMsg");
    if (S.link !== "live") { msg.textContent = "Not saved: the device is offline."; return; }
    const body = {
      smsPhone: $("sSmsPhone").value.trim(), smsEnabled: $("sSmsEnabled").checked ? "1" : "0",
      deviceName: $("sDeviceName").value.trim(), face: $("sFace").value,
      voiceThresholdDb: $("sVoice").value, vibMinPulses: $("sVib").value,
      windowMs: $("sWin").value * 1000, cooldownMs: $("sCool").value * 1000,
      debounceMs: $("sDebounce").value, longPressMs: $("sLong").value, dangerHoldMs: $("sHold").value * 1000
    };
    $("saveBtn").disabled = true;
    msg.textContent = "Saving…";
    try {
      fillSettings(await T.saveSettings(body));
      msg.textContent = T.kind === "demo" ? "Saved in the demo." : "Saved to the receiver. The sender applies detection changes within a few seconds.";
    } catch (e) {
      msg.textContent = "Not saved: " + e.message;
    } finally { $("saveBtn").disabled = false; }
  }

  /* ---------------- theme ---------------- */
  function applyTheme(t) {
    if (t === "light" || t === "dark") document.documentElement.setAttribute("data-theme", t);
    else document.documentElement.removeAttribute("data-theme");
  }

  /* ---------------- notifications (architecture ready, honest about support) ---------------- */
  const Notifier = {
    supported() { return "Notification" in window && window.isSecureContext; },
    permission() { return this.supported() ? Notification.permission : "unavailable"; },
    // Returns true only if the browser accepted the notification for display. Delivery to the user is NOT confirmed.
    async show(title, body) {
      if (this.permission() !== "granted") return false;
      try {
        const reg = navigator.serviceWorker && (await navigator.serviceWorker.getRegistration());
        if (reg) await reg.showNotification(title, { body, icon: "icons/icon-192.png", tag: "ssd-danger", renotify: true });
        else new Notification(title, { body, icon: "icons/icon-192.png" });
        return true;
      } catch (e) { return false; }
    }
  };
  function renderNotify() {
    const p = Notifier.permission(), btn = $("notifyBtn"), note = $("notifyNote");
    btn.hidden = p !== "default";
    note.textContent =
      p === "unavailable" ? "Not available on this connection. Browsers only allow notifications on secure (HTTPS) pages, and the receiver's hotspot serves plain HTTP. Planned for a later stage."
      : p === "granted" ? "Allowed. A notification appears when a new danger is confirmed while this app is open in the background. Delivery is not guaranteed."
      : p === "denied" ? "Blocked in this browser's site settings."
      : "Shows a notification when a new danger is confirmed while this app is open.";
  }
  function maybeNotify(e) {
    if (!["DANGER_CONFIRMED", "BOTH_PATHWAYS_CONFIRMED"].includes(e.type) || e.seq <= S.notifiedSeq || !document.hidden) return;
    S.notifiedSeq = e.seq;
    Notifier.show("⚠ Danger confirmed", e.source === "BUTTON" ? "Manual emergency button activated." : e.source === "BOTH" ? "Both pathways confirmed." : "Voice + vibration detected.");
  }

  /* ---------------- routing ---------------- */
  const VIEWS = ["dashboard", "events", "device", "settings"];
  function route() {
    const v = VIEWS.includes(location.hash.slice(1)) ? location.hash.slice(1) : "dashboard";
    for (const n of VIEWS) {
      $("view-" + n).hidden = n !== v;
      const tab = $("tab-" + n);
      if (n === v) tab.setAttribute("aria-current", "page"); else tab.removeAttribute("aria-current");
    }
    if (v === "settings" && !S.settingsLoaded) loadSettings();
    if (v === "device") renderDevice();
    window.scrollTo(0, 0);
  }

  /* ---------------- wiring it together ---------------- */
  function onState(st) {
    if(S.state && S.state.receiver && st.receiver && st.receiver.uptimeMs < S.state.receiver.uptimeMs) {
      S.lastSeq=0;S.notifiedSeq=0;S.clockSent=false;S.settingsLoaded=false;
    }
    S.state = st;
    S.lastLiveAt = Date.now();
    store.set("ssd-state", st);
    store.set("ssd-lastLiveAt", S.lastLiveAt);
    if (!S.clockSent || (st.receiver && !st.receiver.clockSet)) { S.clockSent = true; T.setClock().catch(() => { S.clockSent = false; }); }
    if (!S.settingsLoaded) loadSettings();
    renderLink(); renderDashboard();
    if (!$("view-device").hidden) renderDevice();
    pullEvents();
  }
  function onLink(l) { S.link = l; renderLink(); renderDashboard(); renderDevice(); }

  document.addEventListener("click", (e) => {
    const go = e.target.closest("[data-go]");
    if (go) { e.preventDefault(); location.hash = go.dataset.go; }
  });
  window.addEventListener("hashchange", route);
  $("ackBtn").addEventListener("click", async () => {
    $("ackBtn").disabled = true;
    try { await T.acknowledge(); } catch (e) { /* stays visible; next poll shows the truth */ }
    $("ackBtn").disabled = false;
  });
  $("smsTestBtn").addEventListener("click", async () => {
    const msg=$("smsTestMsg");
    if(S.link!=="live") {msg.textContent="Receiver offline. Nothing sent.";return;}
    $("smsTestBtn").disabled=true;
    try {const result=await T.testSms();msg.textContent=result.demo?"Demo only. No SMS was sent.":"Test queued for the saved contact. Check SMS status, then confirm receipt on that phone.";}
    catch(e) {msg.textContent="Test not queued: " + e.message;}
    finally {$("smsTestBtn").disabled=false;}
  });
  $("dangerOnly").addEventListener("change", renderEvents);
  $("settingsForm").addEventListener("submit", saveSettings);
  for (const [i] of sliders) $(i).addEventListener("input", showSliders);
  const theme = store.get("ssd-theme", "system");
  $("sTheme").value = theme;
  applyTheme(theme);
  $("sTheme").addEventListener("change", (e) => { applyTheme(e.target.value); store.set("ssd-theme", e.target.value); });
  $("notifyBtn").addEventListener("click", async () => { try { await Notification.requestPermission(); } catch (e) {} renderNotify(); });

  // Service worker: only where browsers allow it (HTTPS or localhost). Not on the plain-HTTP hotspot.
  if ("serviceWorker" in navigator && window.isSecureContext) navigator.serviceWorker.register("sw.js").catch(() => {});

  setInterval(() => { if (S.link === "offline") renderLink(); }, 5000);
  renderLink(); renderDashboard(); renderEvents(); renderNotify(); route();
  T.start(onState, onLink);
})();
