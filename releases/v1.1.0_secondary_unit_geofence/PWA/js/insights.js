/* Insights: a few numbers that help an owner decide, plus two single-series column charts.
   Columns: <= 24 px wide, 4 px rounded tops, hairline grid, hover tooltip, table view. */
(function () {
  const SSD = window.SSD;
  const median = (a) => { if (!a.length) return null; const s = [...a].sort((x, y) => x - y), m = s.length >> 1; return s.length % 2 ? s[m] : (s[m - 1] + s[m]) / 2; };

  SSD.computeInsights = function (events, days) {
    const cutoff = days ? Date.now() / 1000 - days * 86400 : 0;
    const inRange = events.filter((e) => SSD.when(e) >= cutoff);
    const derived = SSD.derive(events);
    const alerts = inRange.filter((e) => e.type === "DANGER_CONFIRMED").map((e) => ({ e, d: SSD.alertOf(e, derived) }));
    const real = alerts.filter((a) => a.d.status !== "CANCELLED");
    const bySrc = (s) => real.filter((a) => (a.d.both ? "BOTH" : a.e.src) === s).length;
    const smsDelays = real.map((a) => a.d.smsDelay).filter((x) => x != null);
    const ackDelays = real.map((a) => a.d.ackDelay).filter((x) => x != null);
    const smsOk = real.reduce((n, a) => n + a.d.smsOk, 0), smsTotal = real.reduce((n, a) => n + a.d.smsTotal, 0);
    // per day (last 14 days) and per hour of day
    const today = new Date(); today.setHours(0, 0, 0, 0);
    const perDay = Array.from({ length: 14 }, (_, i) => {
      const start = today.getTime() / 1000 - (13 - i) * 86400;
      return { label: SSD.fmt.dayLabel(start + 3600), short: new Date(start * 1000).getDate() + "", value: 0, start };
    });
    for (const a of alerts.filter((x) => x.d.status !== "CANCELLED")) {
      const t = SSD.when(a.e), i = perDay.findIndex((d) => t >= d.start && t < d.start + 86400);
      if (i >= 0) perDay[i].value++;
    }
    const perHour = Array.from({ length: 24 }, (_, h) => ({ label: (h % 12 || 12) + (h < 12 ? " AM" : " PM"), short: h % 6 === 0 ? (h % 12 || 12) + (h < 12 ? "a" : "p") : "", value: 0 }));
    for (const a of real) perHour[new Date(SSD.when(a.e) * 1000).getHours()].value++;
    const places = new Map();
    for (const a of real) {
      const name = a.e.lat != null ? SSD.town(a.e.lat, a.e.lon) || "Outside known towns" : "No location";
      places.set(name, (places.get(name) || 0) + 1);
    }
    return {
      total: real.length, cancelled: alerts.length - real.length, button: bySrc("BUTTON"), vv: bySrc("VOICE_VIBRATION"), both: bySrc("BOTH"),
      smsMedian: median(smsDelays), ackMedian: median(ackDelays), smsRate: smsTotal ? smsOk / smsTotal : null, smsTotal,
      located: real.length ? real.filter((a) => a.e.lat != null).length / real.length : null,
      linkLosses: inRange.filter((e) => e.type === "BAND_DISCONNECTED").length, gsmLosses: inRange.filter((e) => e.type === "GSM_LOST").length,
      perDay, perHour, places: [...places.entries()].sort((a, b) => b[1] - a[1]).slice(0, 6), allEvents: inRange.length
    };
  };

  function tile(icon, label, value, note, hero) {
    return `<div class="tile${hero ? " hero" : ""}"><div class="tile-top">${SSD.icon(icon)}<span class="tile-label">${label}</span></div>` +
      `<div class="tile-value">${value}</div>${note ? `<div class="tile-note">${note}</div>` : ""}</div>`;
  }

  function columns(host, tableHost, rows, name) {
    const w = Math.max(host.clientWidth, 280), h = host.clientHeight || 200, padL = 28, padB = 22, padT = 18;
    const max = Math.max(1, ...rows.map((r) => r.value));
    const top = max <= 4 ? max : Math.ceil(max / 2) * 2;
    const band = (w - padL) / rows.length, bw = Math.min(24, band * 0.62);
    const y = (v) => h - padB - (v / top) * (h - padB - padT);
    let s = `<svg viewBox="0 0 ${w} ${h}" role="img" aria-label="${name}">`;
    for (const g of [0, top / 2, top]) {
      if (g !== Math.round(g)) continue;
      s += `<line class="grid" x1="${padL}" x2="${w}" y1="${y(g)}" y2="${y(g)}"/><text class="axis" x="${padL - 6}" y="${y(g) + 3.5}" text-anchor="end">${g}</text>`;
    }
    const maxIdx = rows.reduce((bi, r, i) => (r.value > rows[bi].value ? i : bi), 0);
    rows.forEach((r, i) => {
      const cx = padL + band * i + band / 2, x = cx - bw / 2, y0 = h - padB, y1 = y(r.value), rad = Math.min(4, (y0 - y1) / 2);
      s += `<rect class="bar-hit" x="${padL + band * i}" y="${padT}" width="${band}" height="${h - padB - padT}" data-i="${i}" tabindex="0" aria-label="${r.label}: ${r.value}"/>`;
      if (r.value > 0) s += `<path class="bar" data-i="${i}" d="M${x} ${y0} V${y1 + rad} Q${x} ${y1} ${x + rad} ${y1} H${x + bw - rad} Q${x + bw} ${y1} ${x + bw} ${y1 + rad} V${y0} Z"/>`;
      if (r.short) s += `<text class="axis" x="${cx}" y="${h - 6}" text-anchor="middle">${r.short}</text>`;
      if (i === maxIdx && r.value > 0) s += `<text class="val" x="${cx}" y="${y1 - 5}" text-anchor="middle">${r.value}</text>`;
    });
    s += "</svg>";
    host.innerHTML = s + '<div class="tooltip" hidden></div>';
    const tip = host.querySelector(".tooltip");
    const show = (i, evt) => {
      const r = rows[i];
      tip.hidden = false;
      tip.innerHTML = `<b>${r.value}</b>${SSD.esc(r.label)}`;
      const box = host.getBoundingClientRect(), cx = padL + band * i + band / 2;
      tip.style.left = Math.min(Math.max((cx / w) * box.width, 60), box.width - 60) + "px";
      tip.style.top = (y(r.value) / h) * box.height - 8 + "px";
      host.querySelectorAll(".bar").forEach((b) => b.classList.toggle("hl", b.dataset.i == i));
    };
    host.querySelectorAll(".bar-hit").forEach((hit) => {
      hit.addEventListener("pointerenter", () => show(+hit.dataset.i));
      hit.addEventListener("focus", () => show(+hit.dataset.i));
      hit.addEventListener("pointerleave", () => { tip.hidden = true; });
      hit.addEventListener("blur", () => { tip.hidden = true; });
    });
    tableHost.innerHTML = `<div class="table-scroll"><table><thead><tr><th>${name.includes("hour") ? "Hour" : "Day"}</th><th>Alerts</th></tr></thead><tbody>` +
      rows.map((r) => `<tr><td>${SSD.esc(r.label)}</td><td>${r.value}</td></tr>`).join("") + "</tbody></table></div>";
  }

  SSD.renderInsights = function (events, days) {
    const k = SSD.computeInsights(events, days);
    const f = SSD.fmt;
    document.getElementById("tiles").innerHTML =
      tile("siren", "Confirmed alerts", k.total, k.cancelled ? `${k.cancelled} false alarm${k.cancelled > 1 ? "s" : ""} not counted` : "No false alarms recorded", true) +
      tile("circle-dot", "Panic button", k.button, "Path B") +
      tile("mic", "Voice + vibration", k.vv, "Path A") +
      tile("shield-alert", "Both pathways", k.both, "A and B in one alert") +
      tile("ban", "False alarms", k.cancelled, "Marked by the owner") +
      tile("message-square", "Time to SMS", k.smsMedian == null ? "-" : f.dur(k.smsMedian), "Median, alert to SMS accepted") +
      tile("check-check", "Time to acknowledge", k.ackMedian == null ? "-" : f.dur(k.ackMedian), "Median, alert to someone responding") +
      tile("send", "SMS delivered", k.smsRate == null ? "-" : Math.round(k.smsRate * 100) + "%", k.smsTotal ? `${k.smsTotal} messages attempted` : "No SMS yet") +
      tile("watch", "Band out of range", k.linkLosses, "Times the link dropped") +
      tile("circle-alert", "Network outages", k.gsmLosses, "Mobile network lost") +
      tile("map-pin", "Alerts with location", k.located == null ? "-" : Math.round(k.located * 100) + "%", "GPS or cell position recorded");
    columns(document.getElementById("chartDays"), document.getElementById("tableDays"), k.perDay, "Confirmed alerts per day");
    columns(document.getElementById("chartHours"), document.getElementById("tableHours"), k.perHour, "Alerts by hour of day");
    const max = k.places.length ? k.places[0][1] : 1;
    document.getElementById("places").innerHTML = k.places.length
      ? k.places.map(([n, c]) => `<li><span>${SSD.esc(n)}</span><b>${c}</b><span class="bar-row"><i style="width:${(c / max) * 100}%"></i></span></li>`).join("")
      : `<li class="empty">${SSD.icon("map-pin")}<span>No alerts with a location in this period.</span></li>`;
  };
})();
