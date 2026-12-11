/* Smart Safety app controller. Never shows "connected" or "delivered" unless the source confirms it. */
(function () {
  const SSD = window.SSD, $ = (id) => document.getElementById(id), f = SSD.fmt, esc = SSD.esc, I = SSD.icon;
  const S = { T: null, state: null, link: null, lastLiveAt: 0, events: [], track: [], lastSeq: 0, lastTrackSeq: 0, tag: "",
    view: "status", evType: "all", places: [], editIdx: -1, regShown: false, evRange: 7, evShow: 300, mapRange: 24, insRange: 30, clockSent: false, settings: null, notifiedSeq: 0, falseFor: 0 };

  /* ---------------- navigation ---------------- */
  const NAV = [["status", "Status", "shield"], ["events", "Events", "history"], ["map", "Map", "map"], ["insights", "Insights", "chart-column"], ["device", "Devices", "cpu"]];
  const navHtml = (withSettings) => NAV.concat(withSettings ? [["settings", "Settings", "settings"]] : [])
    .map(([id, label, icon]) => `<a class="tab" href="#${id}" data-go="${id}" id="tab-${id}${withSettings ? "-r" : ""}">${I(icon)}<span>${label}</span></a>`).join("");
  $("tabbar").innerHTML = navHtml(false);
  $("railNav").innerHTML = navHtml(true);
  const VIEWS = ["status", "events", "map", "insights", "device", "settings"];

  function route() {
    const v = VIEWS.includes(location.hash.slice(1)) ? location.hash.slice(1) : "status";
    S.view = v;
    VIEWS.forEach((n) => { $("view-" + n).hidden = n !== v; });
    document.querySelectorAll(".tab").forEach((t) => (t.dataset.go === v ? t.setAttribute("aria-current", "page") : t.removeAttribute("aria-current")));
    if (v === "events") renderEvents();
    if (v === "map") { renderMap(true); loadPlaces(); }
    if (v === "insights") SSD.renderInsights(S.events, S.insRange);
    if (v === "device") renderDevice();
    if (v === "settings") loadSettings();
    gpsCheckLoop();
    window.scrollTo(0, 0);
  }

  /* ---------------- GPS check (Devices page, on the secondary unit's network only) ----------------
     Shows exactly what the GPS module is sending and why the secondary unit does or does not use a fix. */
  let gpsTimer = null;
  function gpsCheckLoop() {
    clearTimeout(gpsTimer);
    const on = S.view === "device" && S.T && S.T.kind === "device" && S.T.gps;
    $("gpsCheck").hidden = !on;
    if (!on) return;
    S.T.gps().then(renderGps).catch(() => { $("gpsCheckBody").innerHTML = `<p class="help">The secondary unit did not answer. It may be updating; retrying.</p>`; })
      .finally(() => { gpsTimer = setTimeout(gpsCheckLoop, 2000); });
  }
  function renderGps(g) {
    const Q = { 0: "No fix", 1: "GPS fix", 2: "DGPS fix", 4: "RTK", 5: "RTK float", 6: "Estimated" };
    const secs = (ms) => (ms == null || ms < 0 ? "never" : ms < 1500 ? "just now" : Math.round(ms / 1000) + " s ago");
    const hasPos = g.moduleLat != null;
    const place = hasPos ? SSD.town(g.moduleLat, g.moduleLon) : "";
    let verdict, tone;
    if (!g.wired) { verdict = "No data from the GPS. Check GPS TX to GPIO16 (RX2), GPS RX to GPIO17 (TX2), 5 V and GND."; tone = "bad"; }
    else if (g.checksumFailed > g.checksumOk && g.checksumOk < 10) { verdict = "Data arrives but most sentences are corrupted. Check the baud rate (9600) and the wiring."; tone = "bad"; }
    else if (g.accepted) { verdict = "Working. The secondary unit is using this fix."; tone = "good"; }
    else if (!hasPos || g.quality === 0) { verdict = "The module has no fix yet. It needs open sky: outdoors or at a window. The first fix can take 5 to 15 minutes."; tone = "warn"; }
    else { verdict = "The module reports a position but the secondary unit is not using it: " + g.reason + "."; tone = "warn"; }
    const row = (k, v, sub) => `<div class="row"><dt>${k}</dt><dd>${v}${sub ? `<small>${sub}</small>` : ""}</dd></div>`;
    $("gpsCheckMeta").textContent = g.utc ? "GPS time " + g.utc + " UTC" : "Live from the GPS module";
    $("gpsCheckBody").innerHTML = `<p class="gps-verdict" data-tone="${tone}">${esc(verdict)}</p><dl class="gps-kv">` +
      row("Data from module", g.wired ? "Receiving" : "None", (g.chars || 0) + " characters · last data " + secs(g.lastDataAgoMs) + " · " + esc(g.pins)) +
      row("Sentences", (g.checksumOk || 0) + " good", (g.checksumFailed || 0) + " corrupted · " + (g.sentencesWithFix || 0) + " with a fix") +
      row("Fix", esc(Q[g.quality] || "Quality " + g.quality), (g.sats == null ? "- satellites" : g.sats + " satellites") + " · HDOP " + (g.hdop == null ? "-" : g.hdop)) +
      row("Module position", hasPos ? `<span class="mono">${f.decimal(g.moduleLat, g.moduleLon)}</span>` : "None", hasPos ? `${place ? "Near " + esc(place) + " · " : ""}<a class="link" href="${f.mapsUrl(g.moduleLat, g.moduleLon)}" target="_blank" rel="noopener">check on Google Maps</a> · ${secs(g.moduleFixAgeMs)}` : "") +
      row("Used by the secondary unit", g.accepted ? "Yes" : "No", g.accepted ? "" : esc(g.reason)) +
      row("Saved points", String(g.pointsSaved || 0), "Since the secondary unit started · " + (g.jumpsRejected || 0) + " sudden jumps held back") + `</dl>` +
      `<div class="nmea"><span class="kicker">Raw sentences from the module</span><pre>${esc([g.rmc, g.gga, g.gsa].filter(Boolean).join("\n") || "Nothing received yet")}</pre></div>`;
  }

  /* ---------------- toast ---------------- */
  let toastTimer;
  function toast(msg) { const t = $("toast"); t.textContent = msg; t.hidden = false; clearTimeout(toastTimer); toastTimer = setTimeout(() => (t.hidden = true), 3200); }

  /* ---------------- Telegram status of one event ----------------
     Only these event types are sent to Telegram (fw 1.2.0). "Sent" = Telegram accepted it. Events logged
     before the bot and chats were set up were never sent, so they get no Telegram label. */
  const TG_TYPES = new Set(["DANGER_CONFIRMED", "BOTH_PATHWAYS_CONFIRMED", "LOCATION_UPDATE_SMS", "ALERT_ACKNOWLEDGED", "ALERT_CANCELLED", "ZONE_ENTER", "ZONE_EXIT", "SYSTEM_START"]);
  function syncOf(e) {
    if (!S.T || !TG_TYPES.has(e.type)) return "local";
    const c = S.state && S.state.cloud;
    if (!c || c.service !== "telegram" || !c.configured || e.device !== S.tag || e.seq <= (c.fromSeq || 0)) return "local";
    if (e.seq <= c.syncedSeq) return "synced";
    return c.state === "FAILED" ? "failed" : c.state === "OFFLINE" ? "offline" : "pending";
  }
  const SYNC_LABEL = { synced: "Sent to Telegram", pending: "Telegram: waiting", failed: "Telegram: failing", offline: "Telegram: no internet", local: "" };
  function tgSummary(c) {                       // one line for the Status page, the Events note and the Devices page
    if (!c || c.service !== "telegram") return ["Not set up", ""];
    if (!c.tokenSet) return ["Not set up", ""];
    if (!c.chats) return ["No chat ID", "warn"];
    if (c.state === "FAILED") return ["Failing", "bad"];
    if (c.state === "OFFLINE") return [c.pendingEvents ? c.pendingEvents + " waiting for internet" : "No internet", "warn"];
    if (c.pendingEvents) return [c.pendingEvents + " to send", "warn"];
    return c.state === "SYNCED" ? ["Ready", "good"] : ["Starting", ""];
  }

  /* ---------------- link chip + banner ---------------- */
  function renderLink() {
    const st = S.state, chip = $("linkChip");
    let mode = "connecting", text = "Connecting";
    if (S.link === "offline") { mode = "offline"; text = "Offline"; }
    else if (S.link === "demo") { mode = "demo"; text = "Demo data"; }
    else if (S.link === "cloud") { mode = "cloud"; text = "Cloud · " + f.ago(st && st._asOf); }
    else if (st) { mode = st.band && st.band.linked ? "live" : "lost"; text = st.band && st.band.linked ? "Live" : "Band lost"; }
    chip.dataset.state = mode;
    $("linkText").textContent = text;
    const off = S.link === "offline";
    $("banner").hidden = !off;
    if (off) {
      $("bannerTitle").textContent = "OFFLINE.";
      $("bannerText").textContent = S.lastLiveAt
        ? `Last received ${f.time(S.lastLiveAt / 1000, true)}. Showing the last known state. ` + (S.T && S.T.kind === "device" ? "Check that this phone is on the secondary unit's Wi-Fi." : "Check the internet connection.")
        : "Nothing received yet.";
    }
    $("plate").classList.toggle("stale", off);
    $("plateTag").textContent = off ? "LAST KNOWN STATE" : S.link === "cloud" ? "CLOUD · NOT LIVE" : S.link === "demo" ? "DEMO" : "LIVE";
  }

  /* ---------------- status view ---------------- */
  const TRIG_LINE = { BUTTON: "The panic button was pressed on the band.", VOICE_VIBRATION: "A voice was heard and the band vibrated within the confirmation window.", BOTH: "Both pathways confirmed: the panic button, and voice with vibration." };
  const STAGE = (a, gsm) => ({
    NONE: "-", RECEIVED: "Secondary unit received the alert", SMS_SENDING: "Sending SMS…",
    SMS_SENT: `SMS sent to ${a.smsOk} of ${a.smsTotal}` + (a.smsDelivered ? ` · delivered to ${a.smsDelivered}` : " · waiting for delivery reports"), SMS_FAILED: "SMS failed" + (gsm && gsm.error ? ": " + gsm.error : ""), SMS_OFF: "SMS off. Logged only"
  }[a.stage] || "-");

  function placeOf(loc) {
    if (!loc || loc.source === "NONE" || loc.lat == null) return { text: "No location yet", src: "NONE" };
    const town = SSD.town(loc.lat, loc.lon) || loc.town;
    const src = loc.source === "CELL" ? "CELL" : loc.fresh ? "GPS" : "OLD";
    return { text: (town ? (src === "CELL" ? "Around " : "Near ") + town : f.coords(loc.lat, loc.lon, 4)), src };
  }

  function renderStatus() {
    const st = S.state;
    const plate = $("plate");
    if (!st) return;
    const a = st.alert || {}, danger = a.active;
    let status = danger ? "DANGER" : st.system || "SAFE";
    if (st._cloud && !danger) status = st.band && st.band.linked ? "SAFE" : "NO_BAND";
    plate.dataset.status = status;
    plate.dataset.live = String(!!a.live);
    const icon = { SAFE: "shield-check", WAITING: "activity", DANGER: "siren", NO_BAND: "watch" }[status] || "shield";
    $("plateIcon").innerHTML = `<use href="#i-${icon}"/>`;
    let word = "Safe", line = "Armed. Both pathways are watching.";
    if (status === "WAITING") {
      word = "Checking";
      line = st.sensors.voice && !st.sensors.vibration ? "Voice heard. Waiting for vibration to confirm." : st.sensors.vibration && !st.sensors.voice ? "Vibration felt. Waiting for voice to confirm." : "One signal detected. Waiting for the other.";
    }
    if (status === "NO_BAND") { word = "Band not linked"; line = st.band && st.band.everSeen ? `Last heard ${f.ago(st.band.lastSeenEpoch)}. Alerts from the band cannot arrive until it is back in range.` : "The secondary unit is on but has not heard from the band yet."; }
    if (status === "DANGER") {
      word = "Danger confirmed";
      line = (TRIG_LINE[a.trigger] || "Danger confirmed by the band.") + (a.live ? "" : " The alert period has ended" + (a.acknowledged ? " and it was acknowledged." : ". Acknowledge to clear it."));
    }
    if (st._cloud) line += ` Last update from the secondary unit ${f.ago(st._asOf)}.`;
    $("plateWord").textContent = word;
    $("plateLine").textContent = line;
    const wearer = st.device && st.device.owner;
    $("plateEyebrow").textContent = (danger ? "Emergency" : "System status") + (wearer ? " · " + wearer : "");
    $("plateFacts").hidden = !danger;
    $("plateFine").hidden = !danger;
    if (danger) {
      const p = placeOf(st.location);
      $("pfTrigger").textContent = SSD.TRIGGER[a.trigger] || a.trigger;
      $("pfTime").textContent = a.epoch ? f.time(a.epoch, true) + " · " + f.ago(a.epoch) : "Time not set";
      $("pfPlace").textContent = p.text + (p.src === "CELL" ? " (approximate)" : p.src === "OLD" ? " (last known)" : "");
      $("pfSms").textContent = STAGE(a, st.gsm);
    }
    const canAct = S.T && S.T.canWrite && S.link !== "offline";
    $("plateActions").hidden = !danger;
    $("ackBtn").hidden = !canAct || a.acknowledged;
    $("falseBtn").hidden = !canAct || !a.seq;
    const loc = st.location;
    $("mapsBtn").hidden = !(loc && loc.lat != null);
    if (loc && loc.lat != null) $("mapsBtn").href = f.mapsUrl(loc.lat, loc.lon);
    if (!danger) $("falseConfirm").hidden = true;
    $("falseConfirmSms").hidden = !(a.smsOk > 0);

    // the essential questions, answered without opening anything
    const b = st.band || {}, g = st.gsm || {}, c = st.cloud || {}, p = placeOf(loc);
    const items = [
      ["radio-tower", "Unit", S.link === "offline" ? ["Offline", "bad"] : S.link === "cloud" ? ["Cloud view", "info"] : ["Live", "good"]],
      ["watch", "Band", !b.linked ? ["Not linked", "bad"] : b.state === "COOLDOWN" ? ["Cooldown", "warn"] : ["Armed", "good"]],
      ["siren", "Emergency", danger ? [a.live ? "Active" : "Needs ack", "bad"] : ["None", "good"]],
      ["map-pin", "Location", p.src === "GPS" ? ["GPS" + (loc.accuracyM ? " ±" + loc.accuracyM + " m" : ""), "good"] : p.src === "CELL" ? ["Approximate", "warn"] : p.src === "OLD" ? ["Last known", "warn"] : ["None yet", "bad"]],
      ["signal", "SMS", g.state === "REGISTERED" ? [g.contacts === 0 ? "No contacts" : (g.operator || "Ready"), g.contacts === 0 ? "warn" : "good"] : g.state === "NO_SIM" ? ["No SIM", "bad"] : g.state ? [g.state === "SEARCHING" ? "Searching" : g.state === "ERROR" ? "Modem error" : "Off", "bad"] : ["-", ""]],
      ["send", "Telegram", tgSummary(c)]
    ];
    $("essentials").innerHTML = items.map(([ic, k, [v, tone]]) => `<li class="ess" data-tone="${tone}"><span class="badge">${I(ic)}</span><span class="txt"><span class="k">${k}</span><span class="v">${esc(v)}</span></span></li>`).join("");

    // pathways
    const sen = st.sensors || {};
    const setSig = (id, on, yes, no) => { const li = $(id); li.dataset.on = String(!!on); li.querySelector("b").textContent = on ? yes : no; };
    setSig("sigVoice", sen.voice, "Detected", "Not detected");
    setSig("sigVib", sen.vibration, "Detected", "Not detected");
    setSig("sigBtn", sen.button, "Pressed", "Not pressed");
    const aOn = sen.voice && sen.vibration, aPart = (sen.voice || sen.vibration) && !aOn;
    const pill = (id, kind, text) => { $(id).dataset.kind = kind; $(id).textContent = text; };
    pill("laneAPill", aOn ? "confirmed" : aPart ? "partial" : "", aOn ? "Confirmed" : aPart ? "Waiting" : "Standby");
    pill("laneBPill", sen.button ? "confirmed" : "", sen.button ? "Confirmed" : "Standby");
    $("laneA").dataset.state = aOn ? "confirmed" : "";
    $("laneB").dataset.state = sen.button ? "confirmed" : "";
    if (S.settings) $("windowHint").textContent = "Both within " + Math.round(S.settings.windowMs / 1000) + " s";

    // location card
    if (!loc || loc.lat == null) {
      $("placeBody").innerHTML = `<div class="empty">${I("satellite")}<strong>No position yet</strong><span>${loc && loc.gpsWired === false && S.T && S.T.kind === "device" ? "The GPS is not sending data. Check its wiring." : "Waiting for a GPS fix or a cell-tower estimate."}</span></div>`;
    } else {
      const badge = p.src === "GPS" ? `${I("satellite")}GPS fix${loc.accuracyM ? " · ±" + loc.accuracyM + " m" : ""}` : p.src === "CELL" ? `${I("radio-tower")}Approximate · cell towers` : `${I("clock")}Last known · ${loc.ageMin} min ago`;
      const addr = SSD.address.cached(loc.lat, loc.lon);
      $("placeBody").innerHTML = `<div class="place"><span class="src-badge" data-src="${p.src}">${badge}</span><div class="place-town">${esc(p.text)}</div>` +
        (addr ? `<div class="place-addr">${esc(addr)}</div>` : "") +
        `<div class="place-coords">${f.coords(loc.lat, loc.lon)}</div><a class="link" href="${f.mapsUrl(loc.lat, loc.lon)}" target="_blank" rel="noopener">Open in Google Maps${I("external-link")}</a>${zoneLine(st)}</div>`;
      if (!addr) SSD.address.lookup(loc.lat, loc.lon).then((t) => { if (t && S.view === "status") renderStatus(); });
    }
    $("recentFeed").innerHTML = S.events.length ? S.events.slice(-4).reverse().map((e) => evItem(e, false)).join("") : `<li class="empty">${I("history")}<span>No events yet.</span></li>`;
    document.querySelectorAll(".tab .count").forEach((n) => n.remove());
    if (danger) document.querySelectorAll('.tab[data-go="status"]').forEach((t) => t.insertAdjacentHTML("beforeend", '<span class="count" aria-label="active alert">!</span>'));
  }

  // safe-zone status from the secondary unit (it decides; the app only shows it)
  function zoneLine(st) {
    const z = st && st.zones;
    if (!z || !z.zones) return "";
    const zp = S.places.find((p) => p.short === z.zone), name = zp ? zp.name : z.zone;
    return z.inside ? `<div class="place-zone" data-in="true">${I("shield-check")}Inside safe zone: ${esc(name)}</div>`
      : `<div class="place-zone" data-in="false">${I("log-out")}Outside every safe zone${name ? " · last: " + esc(name) : ""}</div>`;
  }

  /* ---------------- events ---------------- */
  function subline(e, d) {
    const parts = [];
    if (e.src && e.src !== "NONE" && SSD.meta(e.type).cat !== "message") parts.push(SSD.TRIGGER[e.src]);
    if (e.type === "SMS_SENT" || e.type === "SMS_FAILED") parts.push(e.smsTotal ? `${e.smsOk} of ${e.smsTotal} contacts` : "", e.note);
    else if (e.note && SSD.meta(e.type).cat !== "alert") parts.push(e.note);
    if (d && d.smsTotal) parts.push(`SMS ${d.smsOk}/${d.smsTotal}` + (d.smsDelay != null ? ` in ${f.dur(d.smsDelay)}` : ""));
    if (e.lat != null && (SSD.meta(e.type).cat === "alert" || e.type === "BUTTON_PRESSED")) {
      const tw = SSD.town(e.lat, e.lon);
      parts.push((e.loc === "CELL" ? "≈ " : "") + (tw || f.coords(e.lat, e.lon, 3)));
    }
    return parts.filter(Boolean).join(" · ");
  }
  function evItem(e, detailed, derived) {
    const m = SSD.meta(e.type), d = derived && e.type === "DANGER_CONFIRMED" ? SSD.alertOf(e, derived) : null, t = SSD.when(e);
    const title = e.type === "DANGER_CONFIRMED" ? (d && d.both ? "Both pathways" : SSD.TRIGGER[e.src] || "Danger") + " · danger confirmed" : m.title;
    const chip = d ? `<span class="status-chip" data-s="${d.status}">${d.status === "CANCELLED" ? "False alarm" : d.status.toLowerCase()}</span>` : "";
    let more = "";
    if (detailed) {
      const kv = [["Event ID", e.uid], ["Date", e.noTime || !t ? "Unknown" : f.date(t)], ["Time", e.noTime ? "Not set (the secondary unit had no clock yet)" : t ? f.time(t, true) + (!e.t ? " (worked out from the unit's uptime)" : "") : "-"],
        ["Trigger", SSD.TRIGGER[e.src] || "-"], ["Location", e.lat == null ? "None" : f.coords(e.lat, e.lon)], ["Location source", f.acc(e.loc, e.acc, e.fresh)],
        ["Band link", e.rssi ? e.rssi + " dBm" : "-"], ["GSM signal", e.csq === 99 ? "-" : e.csq + " / 31"],
        ...(SYNC_LABEL[syncOf(e)] ? [["Telegram", SYNC_LABEL[syncOf(e)]]] : [])];
      if (d) kv.splice(4, 0, ["Status", d.status === "CANCELLED" ? "False alarm (cancelled)" : d.status === "ACKNOWLEDGED" ? "Acknowledged" : "Confirmed, not yet acknowledged"],
        ["Response", d.smsTotal ? `SMS ${d.smsOk} of ${d.smsTotal}` + (d.smsDelay != null ? ` after ${f.dur(d.smsDelay)}` : "") + (d.smsDelivered ? ` · delivered ${d.smsDelivered}` : "") : "No SMS"],
        ["Acknowledged after", d.ackDelay != null ? f.dur(d.ackDelay) : "-"]);
      if (e.note) kv.push(["Note", e.note]);
      const actions = [];
      if (e.lat != null) actions.push(`<a class="btn btn-quiet" href="${f.mapsUrl(e.lat, e.lon)}" target="_blank" rel="noopener">${I("external-link")}Open in Maps</a>`);
      if (d && d.status !== "CANCELLED" && S.T && S.T.canWrite && S.link !== "offline" && e.device === S.tag)
        actions.push(S.falseFor === e.seq
          ? `<button class="btn btn-danger-quiet" type="button" data-false-yes="${e.seq}">${I("ban")}Confirm: false alarm</button><button class="btn btn-quiet" type="button" data-false-no>Keep</button>`
          : `<button class="btn btn-quiet" type="button" data-false="${e.seq}">${I("ban")}Mark as false alarm</button>`);
      more = `<details class="ev-more"${S.falseFor === e.seq ? " open" : ""}><summary>Details ${I("chevron-down")}</summary><dl class="kv">${kv.map(([k, v]) => `<div><dt>${k}</dt><dd>${esc(v)}</dd></div>`).join("")}</dl>` +
        (actions.length ? `<div class="ev-actions">${actions.join("")}</div>` : "") + "</details>";
    }
    const sync = detailed && SYNC_LABEL[syncOf(e)] ? `<span class="sync" data-s="${syncOf(e)}">${SYNC_LABEL[syncOf(e)]}</span>` : "";
    return `<li class="ev" data-cat="${m.cat}"><span class="ev-icon">${I(m.icon)}</span><div class="ev-main"><div class="ev-title">${esc(title)}${chip}</div>` +
      `<div class="ev-sub">${esc(subline(e, d))}</div></div><span class="ev-time">${e.noTime || !t ? "time not set" : (!e.t ? "≈" : "") + f.time(t)}${sync}</span>${more}</li>`;
  }
  function renderEvents() {
    const cutoff = S.evRange ? Date.now() / 1000 - S.evRange * 86400 : 0;
    const derived = SSD.derive(S.events);
    const all = S.events.filter((e) => (SSD.when(e) >= cutoff || (e.noTime && !SSD.when(e))) && (S.evType === "all" || SSD.typeGroup(e.type) === S.evType)).reverse();
    const list = all.slice(0, S.evShow);
    const c = S.state && S.state.cloud;
    // how complete this phone's copy is, against what the secondary unit holds right now
    let have = "";
    if (S.T && S.T.kind === "device" && S.state && S.state.lastEventSeq) {
      const first = (S.state.device && S.state.device.firstEventSeq) || 1, last = S.state.lastEventSeq;
      const mine = S.events.filter((e) => e.device === S.tag && e.seq >= first && e.seq <= last).length, total = last - first + 1;
      have = mine >= total ? ` · all ${total} events on the unit are on this phone`
        : S.lastSeq >= last ? ` · all ${mine} saved events are on this phone (${total - mine === 1 ? "1 number was" : total - mine + " numbers were"} never written, usually a restart while saving)`
        : ` · loading: ${mine} of ${total} events from the unit`;
      have += ` <button class="link-btn" type="button" id="reloadAll">Reload all</button>`;
    }
    if (S.pullError) have += `<br>${I("triangle-alert")}Could not read the history from the unit (${esc(S.pullError)}). Retrying every few seconds.`;
    $("syncNote").innerHTML = (S.T && S.T.kind === "device"
      ? (c && c.service === "telegram" && c.configured ? `${I("send")}Saved on the secondary unit and on this phone. Telegram: ${esc(tgSummary(c)[0].toLowerCase())}${c.state === "FAILED" && c.error ? " (" + esc(c.error) + ")" : ""}${c.lastOkEpoch ? " · last message " + f.ago(c.lastOkEpoch) : ""}` : `${I("hard-drive")}Saved on the secondary unit and on this phone. Telegram is not set up (Settings).`)
      : `${I("info")}Demo data`) + have;
    if (!list.length) { $("eventList").innerHTML = `<div class="card empty">${I("history")}<strong>No events in this period</strong><span>Try a longer range, or a different filter.</span></div>`; return; }
    const groups = new Map();
    for (const e of list) { const k = SSD.when(e) ? f.dayLabel(SSD.when(e)) : "Time not set (the unit had no clock yet)"; if (!groups.has(k)) groups.set(k, []); groups.get(k).push(e); }
    $("eventList").innerHTML = [...groups].map(([day, evs]) => `<section class="day"><h2 class="day-head">${esc(day)}</h2><ol class="feed card">${evs.map((e) => evItem(e, true, derived)).join("")}</ol></section>`).join("") +
      (all.length > list.length ? `<div class="more-row"><button class="btn btn-quiet" type="button" id="evMore">Show ${Math.min(300, all.length - list.length)} older events (${all.length - list.length} more)</button></div>` : "");
  }

  /* ---------------- map ---------------- */
  // "Position now": what the secondary unit knows this second, in words, numbers and links
  const dms = (v, pos, neg) => {   // work in tenths of a second so 3.9° prints 3°54′00.0″, never 53′60.0″
    const t = Math.round(Math.abs(v) * 36000), d = Math.floor(t / 36000), m = Math.floor((t % 36000) / 600), sec = ((t % 600) / 10).toFixed(1);
    return `${d}°${String(m).padStart(2, "0")}′${sec.padStart(4, "0")}″${v >= 0 ? pos : neg}`;
  };
  function renderNow() {
    const loc = S.state && S.state.location;
    if (!loc || loc.source === "NONE" || !SSD.realPos(loc.lat, loc.lon)) {
      $("nowMeta").textContent = "";
      $("nowBody").innerHTML = `<div class="empty">${I("satellite")}<strong>No position yet</strong><span>${loc && loc.gpsWired === false && S.T && S.T.kind === "device" ? "The GPS is not sending data. Check its wiring and power." : "Waiting for a GPS fix. Take the GPS antenna outdoors or near a window with open sky; the first fix can take a few minutes."}</span></div>`;
      return;
    }
    const p = placeOf(loc), live = p.src === "GPS";
    const badge = live ? `${I("satellite")}GPS fix${loc.accuracyM ? " · ±" + loc.accuracyM + " m" : ""}` : p.src === "CELL" ? `${I("radio-tower")}Approximate · cell towers` : `${I("clock")}Last known GPS · ${loc.ageMin} min ago`;
    const place = SSD.town(loc.lat, loc.lon) || loc.town || "";
    const cached = SSD.address.cached(loc.lat, loc.lon);
    const addrHtml = cached ? `<div class="now-addr">${esc(cached)}</div>`
      : `<div class="now-addr" data-state="none" id="nowAddr">${navigator.onLine ? "Looking up the street address…" : "Street address needs internet on this phone. The coordinates below are exact."}</div>`;
    const facts = [live && loc.gpsSats ? loc.gpsSats + " satellites" : "", loc.gpsHdop ? "HDOP " + loc.gpsHdop : "",
      loc.epoch ? "Measured " + f.time(loc.epoch, true) : "", p.src === "CELL" ? "Accuracy not reported by the modem: treat as the general area only" : "",
      p.src === "OLD" ? "No GPS fix now (indoors or covered antenna). This is where the last fix was." : ""].filter(Boolean);
    $("nowMeta").textContent = live ? "Live from the secondary unit" : p.src === "CELL" ? "Approximate" : "Not live";
    $("nowBody").innerHTML = `<div class="now"><div class="now-top"><span class="src-badge" data-src="${p.src}">${badge}</span></div>` +
      `<div class="now-place">${esc(place ? (p.src === "CELL" ? "Around " : "Near ") + place : "Position")}</div>${addrHtml}` +
      `<div class="now-coords"><span class="dec">${f.decimal(loc.lat, loc.lon)}</span>` +
      `<button class="btn btn-quiet" type="button" data-copy="${f.decimal(loc.lat, loc.lon)}">${I("copy")}Copy</button>` +
      `<span class="dms">${dms(loc.lat, "N", "S")}  ${dms(loc.lon, "E", "W")}</span></div>` +
      (facts.length ? `<div class="now-facts">${facts.map((x) => `<span>${esc(x)}</span>`).join("")}</div>` : "") +
      `<div class="now-actions"><a class="btn btn-primary" href="${f.mapsUrl(loc.lat, loc.lon)}" target="_blank" rel="noopener">${I("map-pin")}Open in Google Maps</a>` +
      `<a class="btn btn-quiet" href="${f.osmUrl(loc.lat, loc.lon)}" target="_blank" rel="noopener">${I("map")}OpenStreetMap</a>` +
      (SSD.map.following() ? "" : `<button class="btn btn-quiet" type="button" id="nowFollow">${I("locate-fixed")}Follow position</button>`) + `</div></div>`;
    if (!cached) SSD.address.lookup(loc.lat, loc.lon).then((t) => { const n = $("nowAddr"); if (n) { if (t) { n.textContent = t; n.dataset.state = ""; } else if (!navigator.onLine || !SSD.map.tilesOk()) n.textContent = "Street address needs internet on this phone. The coordinates below are exact."; } });
  }

  const stamp = (t) => (f.dayLabel(t) === "Today" ? "" : f.dayLabel(t) + " ") + f.time(t);   // route times carry the day when it is not today
  function renderMap(refit) {
    const cutoff = S.mapRange ? Date.now() / 1000 - S.mapRange * 3600 : 0;
    const mine = (p) => !S.tag || S.T.kind === "cloud" || String(p.uid).startsWith(S.tag + "-T");   // only this unit's points, never an old board's
    const points = S.track.filter((p) => p.t >= cutoff && isFinite(p.lat) && mine(p));
    const alerts = S.events.filter((e) => e.type === "DANGER_CONFIRMED" && e.lat != null && SSD.when(e) >= cutoff && (!S.tag || e.device === S.tag || S.T.kind === "cloud"));
    const loc = S.state && S.state.location;
    const live = loc && loc.source !== "NONE" && SSD.realPos(loc.lat, loc.lon) ? loc : null;
    SSD.map.render($("mapCanvas"), { points, alerts, live, places: S.places }, refit);
    renderNow();
    // route summary: consecutive points grouped by place / nearest town, or by ~100 m square when outside every listed town
    const stops = [];
    for (const p of points) {
      const name = SSD.town(p.lat, p.lon) || f.coords(p.lat, p.lon, 3);
      const last = stops[stops.length - 1];
      if (last && last.name === name) { last.to = p.t; last.n++; }
      else stops.push({ name, from: p.t, to: p.t, n: 1, cell: p.loc === "CELL", lat: p.lat, lon: p.lon });
    }
    for (const a of alerts) { const s = stops.find((x) => SSD.when(a) >= x.from - 60 && SSD.when(a) <= x.to + 60); if (s) s.alert = true; }
    let km = 0;
    const gpsPts = points.filter((p) => p.loc !== "CELL");
    for (let i = 1; i < gpsPts.length; i++) km += SSD.distKm(gpsPts[i - 1].lat, gpsPts[i - 1].lon, gpsPts[i].lat, gpsPts[i].lon);
    $("routeMeta").textContent = points.length ? `${points.length} points · about ${km.toFixed(1)} km` : "";
    $("route").innerHTML = stops.length ? stops.slice(-12).map((s, i, arr) =>
      `<li data-alert="${!!s.alert}"><span class="stop">${s.alert ? "!" : i + 1}</span><div><div class="where">${esc(s.name)}${s.cell ? " (approx.)" : ""}</div><div class="meta">${s.n} point${s.n > 1 ? "s" : ""}${s.alert ? " · alert here" : ""} · <a class="link" href="${f.mapsUrl(s.lat, s.lon)}" target="_blank" rel="noopener">${f.decimal(s.lat, s.lon)} on Google Maps</a></div></div>` +
      `<span class="when">${stamp(s.from)}${s.to - s.from > 120 ? " – " + (f.dayLabel(s.to) === f.dayLabel(s.from) ? f.time(s.to) : f.dayLabel(s.to) + " " + f.time(s.to)) : ""}</span></li>`).join("")
      : `<li class="empty">${I("route")}<span>No movement recorded in this period.</span></li>`;
  }

  /* ---------------- devices ---------------- */
  const ART_BAND = '<svg viewBox="0 0 64 64" fill="none" stroke="currentColor" stroke-width="1.75" stroke-linecap="round" stroke-linejoin="round"><path d="M24 6h16l2 10H22z"/><path d="M22 48h20l-2 10H24z"/><rect x="16" y="16" width="32" height="32" rx="8"/><rect x="21" y="21" width="22" height="22" rx="4"/><path d="M48 28h3v8h-3"/><path d="M27 32h4l2-4 2 8 2-4h2"/></svg>';
  const ART_HUB = '<svg viewBox="0 0 64 64" fill="none" stroke="currentColor" stroke-width="1.75" stroke-linecap="round" stroke-linejoin="round"><rect x="10" y="22" width="44" height="32" rx="7"/><rect x="16" y="28" width="24" height="10" rx="2"/><path d="M46 28v20"/><path d="M16 46h8"/><path d="M44 22V8"/><path d="M38 12a8 8 0 0 1 12 0"/><path d="M35 8a13 13 0 0 1 18 0"/></svg>';
  const bars = (n) => `<span class="bars">${[1, 2, 3, 4].map((i) => `<i class="${i <= n ? "on" : ""}" style="height:${3 + i * 3}px"></i>`).join("")}</span>`;
  const row = (icon, k, v, small) => `<div class="hw-row">${I(icon)}<dt>${k}</dt><dd>${v}${small ? `<small>${small}</small>` : ""}</dd></div>`;
  const RESET_TXT = { "POWER ON": "Switched on (or EN pressed)", "BROWNOUT": "Brown-out: the supply dipped", "CRASH": "Software crash", "WATCHDOG": "Watchdog (program stalled)",
    "SOFTWARE RESTART": "Restarted by the firmware", "RESET PIN": "Reset pin" };
  function renderDevice() {
    const st = S.state;
    if (!st) { $("hwGrid").innerHTML = `<div class="card empty">${I("cpu")}<strong>No device data yet</strong></div>`; return; }
    const b = st.band || {}, g = st.gsm || {}, l = st.location || {}, c = st.cloud || {}, d = st.device || {}, a = st.alert || {};
    const rssiBars = (r) => (!r ? 0 : r > -55 ? 4 : r > -67 ? 3 : r > -78 ? 2 : 1), csqBars = (q) => (q == null || q === 99 ? 0 : q >= 20 ? 4 : q >= 15 ? 3 : q >= 10 ? 2 : q >= 5 ? 1 : 0);
    const faces = ["Digital", "Buddy", "Analog", "Guardian", "Navigator", "Profile"];
    const band = `<article class="card hw"><div class="hw-head"><div class="hw-art">${ART_BAND}</div><div class="hw-title"><span class="kicker">Wearable</span><h2>${esc(d.owner ? d.owner : "Safety band")}</h2>` +
      `<span class="pill" data-kind="${b.linked ? "good" : "bad"}">${b.linked ? "Linked" : "Not linked"}</span></div></div><dl class="hw-rows">` +
      row("radio", "Connection", b.linked ? bars(rssiBars(b.rssi)) + (b.rssi ? b.rssi + " dBm" : "") : "Out of range", b.linked ? "ESP-NOW to the secondary unit" : b.everSeen ? "Last seen " + f.ago(b.lastSeenEpoch) : "Never seen since the secondary unit started") +
      row("shield", "State", esc(b.state ? b.state.replace(/_/g, " ").toLowerCase() : "-"), a.active ? "Alert in progress" : "") +
      row("mic", "Microphone", b.micOk ? "Working" : "No signal", b.micDb != null ? "Level " + Number(b.micDb).toFixed(1) + " dBFS" : "") +
      row("circle-dot", "Panic button", b.buttonOk ? "Ready" : "Check wiring") +
      row("watch", "Watch face", faces[b.face] || "-", b.displayOk === false ? "Display not found" : "") +
      row("settings", "Settings", b.settingsSynced ? "In sync" : "Waiting to sync") +
      row("activity", "Link drops", String(b.linkLosses == null ? "-" : b.linkLosses), "Since the secondary unit started") +
      row("user", "Wearer", d.owner ? esc(d.owner) : "Not registered", d.owner ? "Shown on the band's Profile face" : S.T && S.T.canWrite ? '<button class="link-btn" type="button" id="regOpen">Register the wearer</button>' : "") + "</dl></article>";
    const gpsTxt = l.gpsFix ? `Fix · ${l.gpsSats} satellites` : l.gpsWired === false ? "Not detected" : "Searching sky";
    const hub = `<article class="card hw"><div class="hw-head"><div class="hw-art">${ART_HUB}</div><div class="hw-title"><span class="kicker">Secondary unit</span><h2>${esc(d.name || "Secondary unit")}</h2>` +
      `<span class="pill" data-kind="${S.link === "offline" ? "bad" : S.link === "cloud" ? "info" : "good"}">${S.link === "offline" ? "Unreachable" : S.link === "cloud" ? "Via cloud" : "Reachable"}</span></div></div><dl class="hw-rows">` +
      row("satellite", "GPS", gpsTxt, l.gpsFix ? "HDOP " + l.gpsHdop : l.gpsWired === false ? "Check TX → GPIO16 and power" : "Needs open sky") +
      row("map-pin", "Location", l.source === "GPS" ? (l.fresh ? "GPS" : "Last known GPS") : l.source === "CELL" ? "Approximate (cell)" : "None", l.lat != null ? f.coords(l.lat, l.lon, 4) + (l.ageMin ? " · " + l.ageMin + " min old" : "") : l.cellEnabled === false ? "Cell location off" : "") +
      row("signal", "Mobile network", g.state === "REGISTERED" ? bars(csqBars(g.csq)) + esc(g.operator || "Registered") : esc((g.state || "-").replace("_", " ").toLowerCase()), g.csq != null && g.csq !== 99 ? "Signal " + g.csq + " / 31" : g.error ? esc(g.error) : "") +
      row("message-square", "SMS alerts", g.smsEnabled === false ? "Off" : (g.contacts || 0) + " contact" + (g.contacts === 1 ? "" : "s"), g.contacts ? "WHERE replies " + (g.smsCommands === false ? "off" : "on") + " · call to locate " + (g.callLocate === false ? "off" : "on") : "Add contacts in Settings") +
      row("shield-check", "Safe zones", st.zones ? (st.zones.zones ? st.zones.zones + " zone" + (st.zones.zones === 1 ? "" : "s") + (st.zones.inside ? " · inside" : " · outside") : "None set") : "-", st.zones ? st.zones.places + " saved place" + (st.zones.places === 1 ? "" : "s") : "") +
      row("send", "Telegram", esc(tgSummary(c)[0]), c.error ? esc(c.error) : [c.bot ? esc(c.bot) : "", c.chats ? c.chats + " chat" + (c.chats === 1 ? "" : "s") : "", c.lastOkEpoch ? "last message " + f.ago(c.lastOkEpoch) : ""].filter(Boolean).join(" · ")) +
      row("wifi", "Internet Wi-Fi", c.wifiUp ? esc(c.wifiSsid) : c.wifiSsid ? "Connecting to " + esc(c.wifiSsid) : "Not set", c.wifiUp ? c.ip + " · " + c.wifiRssi + " dBm" : "") +
      row("radio-tower", "Hotspot", esc((st.hotspot && st.hotspot.ssid) || "-"), st.hotspot ? st.hotspot.clients + " phone(s) connected" : "") +
      row("clock", "Clock", st.clock ? f.time(st.clock.epoch, true) : "-", st.clock ? "Source: " + st.clock.source : "") +
      row("hard-drive", "Event log", d.storageBytes != null ? (d.storageBytes / 1024).toFixed(0) + " KB on flash" : "-", "Firmware " + esc(d.firmware || "-")) +
      row("power", "Uptime", d.uptimeMs != null ? f.dur(d.uptimeMs / 1000) : "-", st._cloud ? "Last report " + f.ago(st._asOf) : "") +
      (d.reset ? row("rotate-ccw", "Last restart", RESET_TXT[d.reset] || esc(d.reset), (d.brownouts ? d.brownouts + " brown-out" + (d.brownouts === 1 ? "" : "s") : "No brown-outs") + (d.crashes ? " · " + d.crashes + " crash" + (d.crashes === 1 ? "" : "es") : "") + " since 1.1.1") : "") + "</dl></article>";
    $("hwGrid").innerHTML = band + hub;
  }

  /* ---------------- settings ---------------- */
  const sliders = [["sVoice", "oVoice", (v) => "+" + v + " dB"], ["sVib", "oVib", (v) => v + " pulses"], ["sWin", "oWin", (v) => v + " s"], ["sCool", "oCool", (v) => v + " s"],
    ["sFaceHold", "oFace", (v) => (v / 1000).toFixed(1) + " s"], ["sSosHold", "oSos", (v) => (v / 1000).toFixed(1) + " s"]];
  const showSliders = () => sliders.forEach(([i, o, fn]) => ($(o).textContent = fn($(i).value)));
  function fill(c) {
    S.settings = c;
    $("sOwner").value = c.owner || ""; $("sSmsCmd").checked = c.smsCommands !== false; $("sCallLoc").checked = c.callLocate !== false;
    $("sDeviceName").value = c.deviceName; $("sFace").value = c.face; $("sSms").checked = !!c.smsEnabled; $("sCancelSms").checked = !!c.smsCancelNotice;
    ["sC0", "sC1", "sC2"].forEach((id, i) => ($(id).value = c.contacts[i] || ""));
    $("sVoice").value = c.voiceThresholdDb; $("sVib").value = c.vibMinPulses; $("sWin").value = Math.round(c.windowMs / 1000); $("sCool").value = Math.round(c.cooldownMs / 1000);
    $("sFaceHold").value = c.faceHoldMs; $("sSosHold").value = c.sosHoldMs; $("sDebounce").value = c.debounceMs; $("sHold").value = Math.round(c.dangerHoldMs / 1000);
    $("sCell").checked = !!c.cellLocation; $("sApn").value = c.apn; $("sTrack").value = String(c.trackIntervalS); $("sSsid").value = c.wifiSsid;
    $("sWifiPass").placeholder = c.wifiPassSet ? "Saved. Type to replace" : "Not set";
    $("sTgToken").placeholder = !c.tgTokenSet ? "Not set" : c.tgTokenFrom === "firmware" ? "Set in the firmware (Secrets.h). Type to replace" : "Saved (" + (c.tgTokenHint || "set") + "). Type to replace";
    $("sTgChats").value = c.tgChats || ""; $("sTgClear").checked = false; $("tgClearRow").hidden = c.tgTokenFrom !== "app";
    $("sWifiPass").value = ""; $("sTgToken").value = ""; $("sApPass").value = "";
    showSliders();
  }
  async function loadSettings() {
    const ro = !S.T || !S.T.canWrite;
    $("roNote").hidden = !(S.T && S.T.kind === "cloud");
    $("settingsForm").querySelectorAll("input, select, button").forEach((n) => (n.disabled = ro));
    if (ro) return;
    try { fill(await S.T.getSettings()); } catch (e) { msg("saveMsg", "Could not load settings: " + e.message, "bad"); }
  }
  function msg(id, text, tone) { const m = $(id); m.textContent = text; m.dataset.tone = tone || ""; }
  const PHONE = /^\+\d{8,16}$/;
  const TG_TOKEN = /^\d{5,15}:[A-Za-z0-9_-]{30,50}$/, TG_CHAT = /^(-?\d{5,21}|@[A-Za-z0-9_]{5,32})$/;

  /* ---------------- Telegram: find chat IDs, send a test (the unit does the work, the app asks for the result) ---------------- */
  async function tgRun(kind) {
    if (!S.T || !S.T.tgStart || S.link === "offline") return msg("tgMsg", "Connect to the secondary unit first.", "bad");
    const tok = $("sTgToken").value.trim();
    if (tok && !TG_TOKEN.test(tok)) return msg("tgMsg", "That is not a Telegram bot token. Copy the whole token from @BotFather.", "bad");
    if (kind === "test" && S.settings && $("sTgChats").value.replace(/\s/g, "") !== (S.settings.tgChats || "")) return msg("tgMsg", "Press Save to device first, then send the test.", "bad");
    $("tgFindBtn").disabled = $("tgTestBtn").disabled = true;
    msg("tgMsg", kind === "find" ? "Asking Telegram which chats have written to the bot…" : "Sending a test message…");
    try {
      await S.T.tgStart(kind, tok);
      if (tok) { $("sTgToken").value = ""; fill(await S.T.getSettings()); }
      let r = null;
      for (let i = 0; i < 40; i++) {
        await new Promise((ok) => setTimeout(ok, 1000));
        r = await S.T.tgResult();
        if (!(kind === "find" ? r.findBusy : r.testBusy)) break;
      }
      if (kind === "find") {
        msg("tgMsg", r.findMsg || "No answer yet. Try again.", r.findOk ? "good" : "bad");
        const list = (r.found || []);
        $("tgFound").hidden = !list.length;
        $("tgFound").innerHTML = list.map((c) => `<li><span><b>${esc(c.name || "Chat")}</b> <small>${esc(c.type === "private" ? "person" : c.type || "")} · ${esc(c.id)}</small></span><button class="btn btn-quiet" type="button" data-tg-add="${esc(c.id)}">${I("plus")}Add</button></li>`).join("");
      } else msg("tgMsg", r.testMsg || "No answer yet. Check the Devices page.", r.testOk ? "good" : "bad");
    } catch (e) { msg("tgMsg", e.message, "bad"); }
    $("tgFindBtn").disabled = $("tgTestBtn").disabled = false;
  }
  $("tgFindBtn").addEventListener("click", () => tgRun("find"));
  $("tgTestBtn").addEventListener("click", () => tgRun("test"));
  $("tgFound").addEventListener("click", (e) => {
    const b = e.target.closest("[data-tg-add]");
    if (!b) return;
    const ids = $("sTgChats").value.replace(/\s/g, "").split(",").filter(Boolean);
    if (ids.includes(b.dataset.tgAdd)) return msg("tgMsg", "That chat is already in the list.", "");
    if (ids.length >= 3) return msg("tgMsg", "At most 3 chats. Remove one first.", "bad");
    ids.push(b.dataset.tgAdd);
    $("sTgChats").value = ids.join(", ");
    msg("tgMsg", "Added. Press Save to device to keep it.", "good");
  });
  async function saveSettings(ev) {
    ev.preventDefault();
    if (S.link === "offline") return msg("saveMsg", "Not saved: the secondary unit is not reachable.", "bad");
    const contacts = ["sC0", "sC1", "sC2"].map((id) => $(id).value.replace(/\s/g, ""));
    const bad = contacts.findIndex((c) => c && !PHONE.test(c));
    if (bad >= 0) { $(["sC0", "sC1", "sC2"][bad]).focus(); return msg("saveMsg", `Contact ${bad + 1} must be in international format, like +2348031234567.`, "bad"); }
    if (+$("sSosHold").value < +$("sFaceHold").value + 1000) return msg("saveMsg", "The emergency hold must be at least 1 s longer than the watch-face hold.", "bad");
    const tok = $("sTgToken").value.trim(), chats = $("sTgChats").value.replace(/\s/g, "");
    if (tok && !TG_TOKEN.test(tok)) { $("sTgToken").focus(); return msg("saveMsg", "That is not a Telegram bot token. Copy the whole token from @BotFather (it looks like 110201543:AAHdqTcv…).", "bad"); }
    if (chats && !chats.split(",").filter(Boolean).every((x) => TG_CHAT.test(x))) { $("sTgChats").focus(); return msg("saveMsg", "Chat IDs are numbers such as 512345678 (a group starts with -100), separated by commas.", "bad"); }
    if (chats.split(",").filter(Boolean).length > 3) return msg("saveMsg", "At most 3 Telegram chat IDs.", "bad");
    if ($("sApPass").value && $("sApPass").value.length < 8) return msg("saveMsg", "The hotspot password needs at least 8 characters.", "bad");
    const o = {
      owner: cleanName($("sOwner").value), smsCommands: $("sSmsCmd").checked ? 1 : 0, callLocate: $("sCallLoc").checked ? 1 : 0,
      deviceName: $("sDeviceName").value.trim(), face: $("sFace").value, smsEnabled: $("sSms").checked ? 1 : 0, smsCancelNotice: $("sCancelSms").checked ? 1 : 0,
      contact0: contacts[0], contact1: contacts[1], contact2: contacts[2], voiceThresholdDb: $("sVoice").value, vibMinPulses: $("sVib").value,
      windowMs: $("sWin").value * 1000, cooldownMs: $("sCool").value * 1000, faceHoldMs: $("sFaceHold").value, sosHoldMs: $("sSosHold").value,
      debounceMs: $("sDebounce").value, dangerHoldMs: $("sHold").value * 1000, cellLocation: $("sCell").checked ? 1 : 0, apn: $("sApn").value.trim(),
      trackIntervalS: $("sTrack").value, wifiSsid: $("sSsid").value.trim(), tgChats: chats
    };
    if ($("sWifiPass").value) o.wifiPass = $("sWifiPass").value;
    if (tok) o.tgToken = tok;
    else if ($("sTgClear").checked) o.clearTgToken = 1;
    if ($("sApPass").value) o.apPass = $("sApPass").value;
    $("saveBtn").disabled = true;
    msg("saveMsg", "Saving…");
    try {
      fill(await S.T.saveSettings(o));
      msg("saveMsg", "Saved to the secondary unit. The band applies its changes within a few seconds." + (o.apPass ? " The hotspot restarts: rejoin it with the new password." : ""), "good");
    } catch (e) { msg("saveMsg", "Not saved: " + e.message, "bad"); }
    $("saveBtn").disabled = false;
  }

  /* ---------------- registration: the wearer's name lives on the secondary unit ----------------
     Asked once on a phone that can change settings, when no wearer is registered yet. "Later" waits a day. */
  const cleanName = (v) => String(v || "").replace(/[^A-Za-z0-9 \-_.']/g, "").replace(/\s+/g, " ").trim().slice(0, 19);
  function maybeRegister(force) {
    if (!S.T || !S.T.canWrite || S.link === "offline" || !S.settings) return;
    if (!force && (S.regShown || S.settings.owner || Date.now() - SSD.prefs.get("regLater", 0) < 86400000)) return;
    S.regShown = true;
    $("regName").value = S.settings.owner || "";
    $("regC0").value = (S.settings.contacts && S.settings.contacts[0]) || "";
    msg("regMsg", "");
    $("regSheet").hidden = false;
    setTimeout(() => $("regName").focus(), 50);
  }
  const closeReg = (later) => { $("regSheet").hidden = true; if (later) SSD.prefs.set("regLater", Date.now()); };
  $("regClose").addEventListener("click", () => closeReg(true));
  $("regSheet").addEventListener("click", (e) => { if (e.target.id === "regSheet") closeReg(true); });
  $("regForm").addEventListener("submit", async (e) => {
    e.preventDefault();
    const name = cleanName($("regName").value), c0 = $("regC0").value.replace(/\s/g, "");
    if (name.length < 2) { $("regName").focus(); return msg("regMsg", "Type the wearer's name (letters, digits, space, - . ' only).", "bad"); }
    if (c0 && !PHONE.test(c0)) { $("regC0").focus(); return msg("regMsg", "Use international format, like +2348031234567.", "bad"); }
    const o = { owner: name };
    if (c0) o.contact0 = c0;
    $("regSave").disabled = true; msg("regMsg", "Saving…");
    try {
      const c = await S.T.saveSettings(o);
      S.settings = c; if (S.view === "settings") fill(c);
      closeReg(false); toast("Registered: " + c.owner + ". The band shows it within a few seconds.");
    } catch (err) { msg("regMsg", "Not saved: " + err.message, "bad"); }
    $("regSave").disabled = false;
  });

  /* ---------------- places and safe zones (saved on the secondary unit) ---------------- */
  const PL_MAX = 40;
  // Short name for the 16x2 LCD and the band (13 characters): common words shortened, then the prefix dropped, then whole words kept
  const ABBR = [[/\bUNIVERSITY COLLEGE HOSPITAL\b/g, "UCH"], [/\bUNIVERSITY OF IBADAN\b/g, "UI"], [/\bDEPARTMENT OF\b/g, "DEPT."], [/\bFACULTY OF\b/g, "FAC."],
    [/\bCOMPUTER\b/g, "COMP."], [/\bSCIENCES?\b/g, "SCI."], [/\bTECHNOLOGY\b/g, "TECH."], [/\bENGINEERING\b/g, "ENGR."], [/\bAGRICULTURE\b/g, "AGRIC."],
    [/\bEDUCATION\b/g, "EDU."], [/\bSOCIAL\b/g, "SOC."], [/\bMANAGEMENT\b/g, "MGT."], [/\bMEDICINE\b/g, "MED."], [/\bLIBRARY\b/g, "LIB."],
    [/\bHOSPITAL\b/g, "HOSP."], [/\bARTIFICIAL INTELLIGENCE\b/g, "AI"], [/\bAND\b/g, "&"], [/\bROAD\b/g, "RD"], [/\bSTREET\b/g, "ST"]];
  const plShort = (name) => {
    let t = String(name || "").toUpperCase().replace(/\s+/g, " ").trim();
    for (const [re, r] of ABBR) t = t.replace(re, r);
    if (t.length > 13) t = t.replace(/^(DEPT\.|FAC\.) /, "");
    if (t.length > 13) { const w = t.split(" "); t = ""; for (const x of w) { if ((t ? t.length + 1 : 0) + x.length > 13) break; t += (t ? " " : "") + x; } if (!t) t = w[0].slice(0, 13); }
    return t.replace(/[\s&-]+$/, "");
  };
  const plClean = (v, n) => String(v || "").replace(/[|\r\n,]/g, " ").replace(/\s+/g, " ").trim().slice(0, n);
  // "7.4443, 3.8996", "7.4443 3.8996", Google Maps links with @lat,lon or q=lat,lon
  function parseCoords(t) {
    const m = String(t || "").match(/(-?\d{1,2}\.\d{3,})\s*[,\s]\s*(-?\d{1,3}\.\d{3,})/);
    if (!m) return null;
    const lat = +m[1], lon = +m[2];
    return Math.abs(lat) <= 90 && Math.abs(lon) <= 180 && SSD.realPos(lat, lon) ? { lat, lon } : null;
  }
  const plText = (list) => list.map((p) => [p.name, p.short, p.lat.toFixed(6), p.lon.toFixed(6), p.radius, p.zone ? 1 : 0].join("|")).join("\n") + "\n";
  function setPlaces(items) {
    S.places = (items || []).map((p) => ({ name: p.name, short: p.short, lat: +p.lat, lon: +p.lon, radius: +p.radius, zone: !!p.zone }));
    SSD.userPlaces = S.places;
    if (S.tag) SSD.prefs.set("places:" + S.tag, S.places);
    renderPlaces();
    if (S.view === "map") renderMap(false);
    if (S.view === "status") renderStatus();
  }
  async function loadPlaces() {
    renderPlaces();
    if (!S.T || !S.T.places || S.link === "offline") return;
    try { const r = await S.T.places(); setPlaces(r.items); } catch (e) { /* keeps the phone's copy */ }
  }
  async function savePlaces(list, okText) {
    if (!S.T || !S.T.savePlaces || S.link === "offline") { msg("plMsg", "Not saved: connect to the secondary unit's Wi-Fi first.", "bad"); return false; }
    try { const r = await S.T.savePlaces(plText(list)); setPlaces(r.items); if (okText) toast(okText); return true; }
    catch (e) { msg("plMsg", "Not saved: " + e.message, "bad"); toast("Not saved: " + e.message); return false; }
  }
  function renderPlaces() {
    const can = !!(S.T && S.T.canWrite && S.T.savePlaces && S.link !== "offline");
    const loc = S.state && S.state.location, here = loc && loc.lat != null ? SSD.placeAt(loc.lat, loc.lon) : null;
    const zones = S.places.filter((p) => p.zone).length;
    $("placesMeta").textContent = S.places.length ? `${S.places.length} of ${PL_MAX} · ${zones} safe zone${zones === 1 ? "" : "s"}` : "";
    $("placeAdd").hidden = !can; $("plImportBtn").hidden = !can;
    $("plExport").hidden = !S.places.length;
    $("placeList").innerHTML = S.places.length ? S.places.map((p, i) =>
      `<li data-zone="${p.zone}"><span class="pl-badge">${I(p.zone ? "shield-check" : "map-pin")}</span><div><div class="pl-name">${esc(p.name)}</div>` +
      `<div class="pl-meta">${esc(p.short)} · ${p.radius >= 1000 ? p.radius / 1000 + " km" : p.radius + " m"} · ${p.zone ? "Safe zone" : "Place"}${here === p ? ' · <span class="pl-here">wearer is here</span>' : ""} · <a class="link" href="${f.mapsUrl(p.lat, p.lon)}" target="_blank" rel="noopener">${f.decimal(p.lat, p.lon)}</a></div></div>` +
      (can ? `<div class="pl-acts"><button class="icon-btn" type="button" data-pl-edit="${i}" aria-label="Edit ${esc(p.name)}">${I("settings")}</button><button class="icon-btn" type="button" data-pl-del="${i}" aria-label="Delete ${esc(p.name)}">${I("trash-2")}</button></div>` : "<span></span>") + `</li>`).join("")
      : `<li class="empty">${I("map-pin")}<strong>No places saved yet</strong><span>${can ? "Add the wearer's department, faculty, hall and the streets around campus. Without a saved place, the app shows the nearest town and, with internet, the street address." : "Places are added on the secondary unit's Wi-Fi."}</span></li>`;
  }
  function resetPlaceForm() {
    S.editIdx = -1;
    ["plCoords", "plName", "plShort"].forEach((id) => ($(id).value = ""));
    $("plShort").dataset.auto = "1"; $("plRadius").value = "100"; $("plZone").checked = false;
    $("plFormTitle").textContent = "Add a place"; $("plSave").textContent = "Save place"; $("plCancel").hidden = true; msg("plMsg", "");
  }
  $("plName").addEventListener("input", () => { if ($("plShort").dataset.auto !== "0") $("plShort").value = plShort($("plName").value); });
  $("plShort").addEventListener("input", () => { $("plShort").dataset.auto = $("plShort").value ? "0" : "1"; });
  $("plCancel").addEventListener("click", () => { resetPlaceForm(); $("placeAdd").open = false; });
  $("plHere").addEventListener("click", async () => {
    const loc = S.state && S.state.location;
    if (!loc || loc.source !== "GPS" || !loc.fresh || !SSD.realPos(loc.lat, loc.lon)) { msg("plMsg", "No live GPS fix right now. Step outside with the secondary unit, or paste the coordinates from Google Maps.", "bad"); return; }
    $("plCoords").value = f.decimal(loc.lat, loc.lon);
    if (loc.accuracyM >= 30 && +$("plRadius").value < loc.accuracyM * 2) $("plRadius").value = loc.accuracyM >= 75 ? "250" : "150";
    msg("plMsg", "Position filled in" + (loc.accuracyM ? " (±" + loc.accuracyM + " m)" : "") + ". Type the name.", "good");
    if (!$("plName").value) {
      const a = SSD.address.cached(loc.lat, loc.lon) || (await SSD.address.lookup(loc.lat, loc.lon));
      if (a && !$("plName").value) { $("plName").value = plClean(a.split(",")[0], 31); $("plName").dispatchEvent(new Event("input")); msg("plMsg", "Suggested name from OpenStreetMap. Check it before saving.", "good"); }
    }
    $("plName").focus();
  });
  $("plSave").addEventListener("click", async () => {
    const c = parseCoords($("plCoords").value), name = plClean($("plName").value, 31), short = plClean($("plShort").value, 13).toUpperCase() || plShort(name);
    if (!c) { $("plCoords").focus(); return msg("plMsg", "Paste coordinates like 7.44430, 3.89960 (latitude first), or use the position now.", "bad"); }
    if (name.length < 2) { $("plName").focus(); return msg("plMsg", "Type a name for the place.", "bad"); }
    const list = S.places.slice(), item = { name, short, lat: c.lat, lon: c.lon, radius: +$("plRadius").value, zone: $("plZone").checked };
    const same = list.findIndex((p, i) => i !== S.editIdx && p.name.toLowerCase() === name.toLowerCase());
    if (same >= 0) return msg("plMsg", "A place with this name already exists. Edit that one instead.", "bad");
    if (S.editIdx >= 0) list[S.editIdx] = item; else { if (list.length >= PL_MAX) return msg("plMsg", `The secondary unit keeps up to ${PL_MAX} places. Delete one first.`, "bad"); list.push(item); }
    $("plSave").disabled = true; msg("plMsg", "Saving…");
    const ok = await savePlaces(list, (S.editIdx >= 0 ? "Updated: " : "Saved: ") + name);
    $("plSave").disabled = false;
    if (ok) { resetPlaceForm(); $("placeAdd").open = false; }
  });
  document.addEventListener("click", async (e) => {
    const ed = e.target.closest("[data-pl-edit]"), del = e.target.closest("[data-pl-del]");
    if (e.target.closest("#regOpen")) { maybeRegister(true); return; }
    if (e.target.closest("#evMore")) { S.evShow += 300; renderEvents(); return; }
    if (e.target.closest("#reloadAll")) {           // fetch every event the unit still holds again (nothing is deleted)
      S.lastSeq = 0; S.lastTrackSeq = 0; toast("Reloading everything from the secondary unit…"); pullData(); return;
    }
    if (ed) {
      const i = +ed.dataset.plEdit, p = S.places[i];
      S.editIdx = i; $("plCoords").value = f.decimal(p.lat, p.lon); $("plName").value = p.name; $("plShort").value = p.short; $("plShort").dataset.auto = "0";
      $("plRadius").value = String(p.radius); if ($("plRadius").value !== String(p.radius)) { $("plRadius").insertAdjacentHTML("beforeend", `<option value="${p.radius}">${p.radius} m</option>`); $("plRadius").value = String(p.radius); }
      $("plZone").checked = p.zone; $("plFormTitle").textContent = "Edit " + p.name; $("plSave").textContent = "Save changes"; $("plCancel").hidden = false; msg("plMsg", "");
      $("placeAdd").open = true; $("plName").focus();
    }
    if (del) {
      const i = +del.dataset.plDel, p = S.places[i];
      if (!confirm(`Delete "${p.name}" from the secondary unit?`)) return;
      await savePlaces(S.places.filter((_, k) => k !== i), "Deleted: " + p.name);
      if (S.editIdx === i) resetPlaceForm();
    }
  });
  // CSV: name,short,latitude,longitude,radius_m,safe_zone   (# lines and rows without coordinates are skipped)
  const STARTER = ["Department of Computer Science", "Faculty of Computing", "Faculty of Science", "Faculty of Technology", "Faculty of Arts", "Faculty of Social Sciences",
    "Faculty of Education", "Faculty of Law", "Faculty of Agriculture", "Kenneth Dike Library", "UI Main Gate", "University College Hospital",
    "Agbowo", "Orogun", "Ojoo", "Bodija", "Sango", "Mokola"];
  $("plTemplate").addEventListener("click", () => {
    const rows = ["# Smart Safety places. Fill latitude and longitude from Google Maps (press and hold the spot), then Import list.",
      "# Rows without coordinates are skipped. Radius in metres. safe_zone: yes or no. Up to 40 places.",
      "name,short,latitude,longitude,radius_m,safe_zone"].concat(STARTER.map((n) => `${n},${plShort(n)},,,${/^(Agbowo|Orogun|Ojoo|Bodija|Sango|Mokola)$/.test(n) ? 1000 : n.startsWith("Faculty") ? 250 : 100},no`));
    SSD.exporter.download("smart-safety-places-starter.csv", "text/csv;charset=utf-8", rows.join("\r\n") + "\r\n");
    toast("Starter list downloaded. Fill in the coordinates, then Import list.");
  });
  $("plExport").addEventListener("click", () => {
    const rows = ["name,short,latitude,longitude,radius_m,safe_zone"].concat(S.places.map((p) => [p.name, p.short, p.lat.toFixed(6), p.lon.toFixed(6), p.radius, p.zone ? "yes" : "no"].join(",")));
    SSD.exporter.download(`smart-safety-places-${SSD.exporter.stamp()}.csv`, "text/csv;charset=utf-8", rows.join("\r\n") + "\r\n");
  });
  $("plImportBtn").addEventListener("click", () => $("plFile").click());
  $("plFile").addEventListener("change", async () => {
    const file = $("plFile").files[0]; $("plFile").value = "";
    if (!file) return;
    const text = await file.text();
    const list = S.places.slice(); let added = 0, updated = 0, skipped = 0;
    for (const raw of text.split(/\r?\n/)) {
      const line = raw.trim();
      if (!line || line.startsWith("#") || /^name\s*[,;|]/i.test(line)) continue;
      const c = line.split(line.includes("|") ? "|" : line.includes(";") ? ";" : ",").map((x) => x.trim().replace(/^"|"$/g, ""));
      const name = plClean(c[0], 31), lat = parseFloat(c[2]), lon = parseFloat(c[3]);
      if (name.length < 2 || !isFinite(lat) || !isFinite(lon) || !SSD.realPos(lat, lon) || Math.abs(lat) > 90 || Math.abs(lon) > 180) { skipped++; continue; }
      const item = { name, short: (plClean(c[1], 13) || plShort(name)).toUpperCase(), lat, lon, radius: Math.min(5000, Math.max(10, parseInt(c[4], 10) || 100)), zone: /^(1|y|yes|true)$/i.test(c[5] || "") };
      const k = list.findIndex((p) => p.name.toLowerCase() === name.toLowerCase());
      if (k >= 0) { list[k] = item; updated++; } else if (list.length < PL_MAX) { list.push(item); added++; } else skipped++;
    }
    if (!added && !updated) return toast(`Nothing imported. ${skipped} row${skipped === 1 ? "" : "s"} had no usable coordinates.`);
    await savePlaces(list, `Imported: ${added} new, ${updated} updated` + (skipped ? `, ${skipped} skipped (no coordinates)` : ""));
  });
  resetPlaceForm();

  /* ---------------- notifications (only where the browser really supports them) ---------------- */
  const canNotify = () => "Notification" in window && window.isSecureContext;
  function renderNotify() {
    const p = canNotify() ? Notification.permission : "unavailable";
    $("notifyBtn").hidden = p !== "default";
    $("notifyNote").textContent = p === "unavailable"
      ? "Not available here. Browsers only allow notifications on HTTPS pages; the secondary unit serves the app over its own Wi-Fi without HTTPS. Alerts reach your phone through Telegram and SMS instead."
      : p === "granted" ? "Allowed. A notification appears when a new danger is confirmed while the app is open in the background. Delivery is not guaranteed."
      : p === "denied" ? "Blocked in this browser's site settings." : "Shows a notification when a new danger alert arrives while the app is open.";
  }
  async function notify(e) {
    if (!canNotify() || Notification.permission !== "granted" || !document.hidden || e.seq <= S.notifiedSeq) return;
    S.notifiedSeq = e.seq;
    const body = (SSD.TRIGGER[e.src] || "Danger") + " · " + (e.lat != null ? (SSD.town(e.lat, e.lon) || f.coords(e.lat, e.lon, 3)) : "no location");
    try {
      const reg = navigator.serviceWorker && (await navigator.serviceWorker.getRegistration());
      if (reg) reg.showNotification("⚠ Danger confirmed", { body, icon: "icons/icon-192.png", tag: "ssd-" + e.uid });
      else new Notification("⚠ Danger confirmed", { body, icon: "icons/icon-192.png" });
    } catch (err) { /* the browser refused: nothing is claimed */ }
  }

  /* ---------------- data sync from the source ---------------- */
  let pulling = false;
  async function pullData() {
    if (pulling || !S.state || S.link === "offline") return;
    pulling = true;
    try {
      const st = S.state, uptime = (st.device && st.device.uptimeMs) || 0, now = Date.now() / 1000;
      if (st.lastEventSeq != null && st.lastEventSeq < S.lastSeq && S.T.kind === "device") S.lastSeq = 0;   // unit log was reset
      let guard = 0;
      while ((st.lastEventSeq == null || S.lastSeq < st.lastEventSeq || S.T.kind === "cloud") && guard++ < 40) {
        const r = await S.T.events(S.lastSeq);
        const items = (r.items || []).map((e) => SSD.normEvent(e, S.tag));
        if (!items.length) { if (S.T.kind === "device" && st.lastEventSeq != null) S.lastSeq = Math.max(S.lastSeq, st.lastEventSeq); break; }   // numbers that were never written: do not ask again
        await SSD.db.put("events", items);
        const known = new Set(S.events.map((x) => x.uid));
        for (const it of items) { if (!known.has(it.uid)) S.events.push(it); if (it.type === "DANGER_CONFIRMED") notify(it); }
        S.lastSeq = Math.max(S.lastSeq, ...items.map((i) => i.seq));
        if (S.T.kind === "cloud" || items.length < 80) break;   // the unit sends 80 per page
      }
      SSD.fillTimes(S.events, S.T.kind === "device" ? { tag: S.tag, uptimeMs: uptime, now } : null);
      await SSD.db.setMeta("lastSeq:" + S.tag, S.lastSeq);
      for (let tg = 0; tg < 15 && (st.lastTrackSeq == null || S.lastTrackSeq < st.lastTrackSeq || (S.T.kind === "cloud" && tg === 0)); tg++) {
        const r = await S.T.track(S.T.kind === "cloud" ? 0 : S.lastTrackSeq);
        if (!(r.items || []).length) { if (S.T.kind === "device" && st.lastTrackSeq != null) S.lastTrackSeq = Math.max(S.lastTrackSeq, st.lastTrackSeq); break; }
        const pts = (r.items || []).map(SSD.normPoint).filter((p) => SSD.realPos(p.lat, p.lon) && p.t);   // 0,0 is never stored
        if (pts.length) {
          await SSD.db.put("track", pts);
          const known = new Set(S.track.map((x) => x.uid));
          pts.forEach((p) => { if (!known.has(p.uid)) S.track.push(p); });
          S.track.sort((a, b) => a.t - b.t);
        }
        S.lastTrackSeq = Math.max(S.lastTrackSeq, ...(r.items || []).map((p) => Number(p.seq) || 0));   // 0,0 points are skipped, not refetched
        await SSD.db.setMeta("lastTrackSeq:" + S.tag, S.lastTrackSeq);
        if (S.T.kind === "cloud" || r.items.length < 80) break;
      }
      $("localCount").textContent = S.events.length;
      if (S.view === "events") renderEvents();
      if (S.view === "map") renderMap(false);
      if (S.view === "insights") SSD.renderInsights(S.events, S.insRange);
      if (S.pullError) { S.pullError = ""; if (S.view === "events") renderEvents(); }
    } catch (e) {                                   // retried on the next state update; say so instead of "no events"
      const m = e && e.message ? e.message : String(e);
      if (m !== S.pullError) { S.pullError = m; if (S.view === "events") renderEvents(); }
    }
    pulling = false;
  }

  async function onState(st) {
    const firstForTag = st.device && st.device.tag && st.device.tag !== S.tag;
    S.state = st;
    S.lastLiveAt = Date.now();
    if (S.T.kind !== "demo") { SSD.prefs.set("lastState", st); SSD.prefs.set("lastLiveAt", S.lastLiveAt); }
    if (firstForTag) {
      S.tag = st.device.tag;
      S.lastSeq = await SSD.db.getMeta("lastSeq:" + S.tag, 0);
      S.lastTrackSeq = await SSD.db.getMeta("lastTrackSeq:" + S.tag, 0);
    }
    const owner = st.device && st.device.owner, dname = (st.device && st.device.name) || "Smart Safety";
    $("brandName").textContent = owner || dname;
    $("brandSub").textContent = (owner ? dname + " · " : "") + (S.T.kind === "demo" ? "Demo data" : S.T.kind === "cloud" ? "Cloud view" : (st.device && st.device.tag) || "");
    document.title = ((st.alert && st.alert.active) ? "⚠ " : "") + (owner ? owner + " · Smart Safety" : dname);
    if (firstForTag) { S.places = SSD.prefs.get("places:" + S.tag, []) || []; SSD.userPlaces = S.places; loadPlaces(); }
    if (S.T.kind === "device" && (!S.clockSent || (st.clock && st.clock.source === "none"))) { S.clockSent = true; S.T.setClock().catch(() => (S.clockSent = false)); }
    if (!S.settings && S.T.canWrite) S.T.getSettings().then((c) => { S.settings = c; maybeRegister(); }).catch(() => {});
    renderLink(); renderStatus();
    if (S.view === "device") renderDevice();
    if (S.view === "map" && !pulling) renderMap(false);   // live position every update, not only when a track point is saved
    if (S.view === "map") renderPlaces();
    pullData();
  }
  function onLink(l) { S.link = l; renderLink(); if (S.state) renderStatus(); if (S.view === "device") renderDevice(); if (S.view === "map") renderPlaces(); }

  /* ---------------- wiring ---------------- */
  document.addEventListener("click", async (e) => {
    const cp = e.target.closest("[data-copy]");
    if (cp) {
      const txt = cp.dataset.copy;
      try { await navigator.clipboard.writeText(txt); toast("Copied " + txt); }
      catch (err) { const ta = document.createElement("textarea"); ta.value = txt; document.body.appendChild(ta); ta.select(); try { document.execCommand("copy"); toast("Copied " + txt); } catch (e2) { toast(txt); } ta.remove(); }
      return;
    }
    if (e.target.closest("#nowFollow")) { SSD.map.follow(); renderNow(); return; }
    const go = e.target.closest("[data-go]");
    if (go) { e.preventDefault(); location.hash = go.dataset.go; return; }
    const seg = e.target.closest(".seg button");
    if (seg) {
      seg.parentElement.querySelectorAll("button").forEach((b) => b.setAttribute("aria-pressed", String(b === seg)));
      const id = seg.parentElement.id, v = seg.dataset.v;
      if (id === "evType") { S.evType = v; renderEvents(); }
      if (id === "evRange") { S.evRange = +v; S.evShow = 300; renderEvents(); }
      if (id === "mapRange") { S.mapRange = +v; renderMap(true); }
      if (id === "insRange") { S.insRange = +v; SSD.renderInsights(S.events, S.insRange); }
      return;
    }
    const fa = e.target.closest("[data-false]");
    if (fa) { S.falseFor = +fa.dataset.false; renderEvents(); return; }
    if (e.target.closest("[data-false-no]")) { S.falseFor = 0; renderEvents(); return; }
    const fy = e.target.closest("[data-false-yes]");
    if (fy) {
      try { await S.T.cancel(+fy.dataset.falseYes); toast("Marked as false alarm"); S.falseFor = 0; setTimeout(pullData, 600); }
      catch (err) { toast("Not changed: " + err.message); }
    }
  });
  window.addEventListener("hashchange", route);
  $("ackBtn").addEventListener("click", async () => { $("ackBtn").disabled = true; try { await S.T.ack(); toast("Alert acknowledged"); } catch (e) { toast("Not acknowledged: " + e.message); } $("ackBtn").disabled = false; });
  $("falseBtn").addEventListener("click", () => { $("falseConfirm").hidden = false; });
  $("falseNo").addEventListener("click", () => { $("falseConfirm").hidden = true; });
  $("falseYes").addEventListener("click", async () => {
    try { await S.T.cancel(S.state.alert.seq); $("falseConfirm").hidden = true; toast("Marked as false alarm"); } catch (e) { toast("Not changed: " + e.message); }
  });
  $("settingsForm").addEventListener("submit", saveSettings);
  sliders.forEach(([i]) => $(i).addEventListener("input", showSliders));
  $("smsTestBtn").addEventListener("click", async () => {
    const to = $("sTestTo").value.replace(/\s/g, "");
    if (!PHONE.test(to)) return msg("saveMsg", "Type the test number in international format, like +2348031234567.", "bad");
    try { await S.T.smsTest(to); msg("saveMsg", "Test SMS queued. The result appears in Events as SMS sent or SMS failed.", "good"); }
    catch (e) { msg("saveMsg", "Test not sent: " + e.message, "bad"); }
  });
  $("mapIn").addEventListener("click", () => SSD.map.zoom(1));
  $("mapOut").addEventListener("click", () => SSD.map.zoom(-1));
  $("mapFit").addEventListener("click", () => SSD.map.fit());
  let rT;
  window.addEventListener("resize", () => { clearTimeout(rT); rT = setTimeout(() => { if (S.view === "map") SSD.map.redraw(); if (S.view === "insights") SSD.renderInsights(S.events, S.insRange); }, 200); });

  // phone preferences
  const applyTheme = (t) => (t === "light" || t === "dark" ? document.documentElement.setAttribute("data-theme", t) : document.documentElement.removeAttribute("data-theme"));
  $("pTheme").value = SSD.prefs.get("theme", "system");
  applyTheme($("pTheme").value);
  $("pTheme").addEventListener("change", (e) => { applyTheme(e.target.value); SSD.prefs.set("theme", e.target.value); });
  $("phoneForm").addEventListener("submit", (e) => e.preventDefault());
  $("notifyBtn").addEventListener("click", async () => { try { await Notification.requestPermission(); } catch (e) {} renderNotify(); });
  document.addEventListener("ssd-map-follow", () => { if (S.view === "map") renderNow(); });
  $("trackClear").addEventListener("click", async () => {
    if (!S.T || !S.T.clearTrack || S.link === "offline") return toast("Connect to the secondary unit first.");
    if (!confirm("Delete every saved location point on the secondary unit and on this phone? Events and alerts are kept.")) return;
    try {
      await S.T.clearTrack();
      const gone = S.track.filter((p) => String(p.uid).startsWith(S.tag + "-T")).map((p) => p.uid);
      await SSD.db.remove("track", gone);
      S.track = S.track.filter((p) => !String(p.uid).startsWith(S.tag + "-T"));
      toast("Location history deleted (" + gone.length + " points on this phone).");
      if (S.view === "map") renderMap(true);
    } catch (e) { toast("Not deleted: the secondary unit did not confirm."); }
  });
  $("clearLocal").addEventListener("click", async () => { await SSD.db.clear(); S.events = []; S.track = []; S.lastSeq = 0; S.lastTrackSeq = 0; $("localCount").textContent = "0"; toast("Local copy cleared. It reloads from the secondary unit."); pullData(); });

  // export sheet
  const xFilters = () => ({ from: $("xFrom").value, to: $("xTo").value, type: $("xType").value, trigger: $("xTrigger").value, status: $("xStatus").value });
  const xUpdate = () => { const n = SSD.filterEvents(S.events, xFilters()).length; $("xCount").textContent = `${n} event${n === 1 ? "" : "s"} match` + ($("xTrack").checked ? ` · ${S.track.length} location points` : ""); };
  $("exportOpen").addEventListener("click", () => {
    const first = S.events.length ? SSD.when(S.events[0]) : Date.now() / 1000;
    $("xFrom").value = f.isoDate(first || Date.now() / 1000); $("xTo").value = f.isoDate(Date.now() / 1000);
    $("xHubLink").hidden = !(S.T && S.T.kind === "device");
    $("exportSheet").hidden = false; xUpdate(); $("xCsv").focus();
  });
  ["xFrom", "xTo", "xType", "xTrigger", "xStatus", "xTrack"].forEach((id) => $(id).addEventListener("change", xUpdate));
  const closeSheet = () => { $("exportSheet").hidden = true; $("exportOpen").focus(); };
  $("exportClose").addEventListener("click", closeSheet);
  $("exportSheet").addEventListener("click", (e) => { if (e.target.id === "exportSheet") closeSheet(); });
  document.addEventListener("keydown", (e) => { if (e.key === "Escape" && !$("exportSheet").hidden) closeSheet(); if (e.key === "Escape" && !$("regSheet").hidden) { $("regSheet").hidden = true; SSD.prefs.set("regLater", Date.now()); } });
  const exportName = (ext, kind = "events") => `smart-safety-${kind}-${SSD.exporter.stamp()}.${ext}`;
  const trackInRange = () => { const x = xFilters(), from = x.from ? new Date(x.from + "T00:00:00") / 1000 : 0, to = x.to ? new Date(x.to + "T23:59:59") / 1000 : Infinity; return S.track.filter((p) => p.t >= from && p.t <= to); };
  $("xCsv").addEventListener("click", () => {
    const evs = SSD.filterEvents(S.events, xFilters());
    SSD.exporter.download(exportName("csv"), "text/csv;charset=utf-8", SSD.exporter.toCsv(evs, S.events, syncOf));
    if ($("xTrack").checked && S.track.length) setTimeout(() => SSD.exporter.download(exportName("csv", "locations"), "text/csv;charset=utf-8", SSD.exporter.trackCsv(trackInRange())), 400);
    toast("CSV downloaded");
  });
  $("xJson").addEventListener("click", () => {
    const evs = SSD.filterEvents(S.events, xFilters());
    SSD.exporter.download(exportName("json"), "application/json", SSD.exporter.toJson(evs, S.events, $("xTrack").checked ? trackInRange() : [], { device: S.state && S.state.device, filters: xFilters() }, syncOf));
    toast("JSON downloaded");
  });
  $("xPrint").addEventListener("click", () => {
    const x = xFilters();
    const dv = (S.state && S.state.device) || {};
    SSD.exporter.printReport(SSD.filterEvents(S.events, x), S.events, { device: (dv.owner ? dv.owner + " · " : "") + (dv.name || "Smart Safety"), range: `${x.from || "start"} to ${x.to || "today"}` });
  });

  // welcome (opened away from the secondary unit)
  $("tryDemo").addEventListener("click", () => { SSD.prefs.set("demo", true); location.reload(); });
  $("leaveDemo").addEventListener("click", () => { SSD.prefs.set("demo", false); location.reload(); });

  /* ---------------- start ---------------- */
  (async function boot() {
    renderNotify();
    S.T = await SSD.pickTransport();
    const demo = S.T && S.T.kind === "demo";
    if (demo) SSD.memoryOnly = true;                     // demo data stays out of the real history
    $("leaveDemo").hidden = !SSD.prefs.get("demo", false);
    const last = demo ? null : SSD.prefs.get("lastState", null);
    if (last) { S.state = last; S.lastLiveAt = SSD.prefs.get("lastLiveAt", 0); S.tag = (last.device && last.device.tag) || ""; }
    S.events = SSD.fillTimes(await SSD.db.all("events"), null);
    const allPts = await SSD.db.all("track");
    const bad = allPts.filter((p) => !SSD.realPos(p.lat, p.lon)).map((p) => p.uid);   // clean out 0,0 points left by the old GPS bug
    if (bad.length) await SSD.db.remove("track", bad);
    S.track = allPts.filter((p) => SSD.realPos(p.lat, p.lon)).sort((a, b) => a.t - b.t);
    $("localCount").textContent = S.events.length;
    if (!S.T) {
      if (last) { S.link = "offline"; S.T = { kind: "device", canWrite: false }; route(); renderLink(); renderStatus(); }
      else $("welcome").hidden = false;
      return;
    }
    route();
    if (S.T.kind === "demo" && !window.SSD_DEMO) $("brandSub").textContent = "Demo data";
    if (S.state) { renderLink(); renderStatus(); }
    S.T.start(onState, onLink);
    setInterval(() => { if (S.link === "offline" || S.link === "cloud") renderLink(); }, 10000);
    if ("serviceWorker" in navigator && window.isSecureContext && S.T.kind !== "demo") navigator.serviceWorker.register("sw.js").catch(() => {});
  })();
})();
