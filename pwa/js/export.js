/* Export: CSV (Excel / Google Sheets / Power BI), JSON (backup, developers), printable report.
   Works offline: it reads the phone's local copy. One analysis-ready row per event. */
(function () {
  const SSD = window.SSD;
  const COLUMNS = ["event_id", "seq", "device", "date", "time", "timestamp_utc", "type", "category", "title", "trigger", "alert_status",
    "sms_result", "seconds_to_sms", "seconds_to_acknowledge", "location_source", "location_fresh", "latitude", "longitude", "accuracy_m",
    "nearest_town", "maps_link", "band_event", "seconds_after_alert", "band_link_dbm", "gsm_signal_0_31", "refers_to",
    "note", "telegram", "time_estimated"];

  SSD.filterEvents = function (events, f) {
    const from = f.from ? new Date(f.from + "T00:00:00").getTime() / 1000 : 0;
    const to = f.to ? new Date(f.to + "T23:59:59").getTime() / 1000 : Infinity;
    const derived = SSD.derive(events);
    return events.filter((e) => {
      const t = SSD.when(e);
      if (t < from || t > to) return false;
      if (f.type && f.type !== "all" && SSD.typeGroup(e.type) !== f.type) return false;
      if (f.trigger && f.trigger !== "all" && e.src !== f.trigger) return false;
      if (f.status && f.status !== "all") {
        const d = e.type === "DANGER_CONFIRMED" ? SSD.alertOf(e, derived) : null;
        if (!d || d.status !== f.status) return false;
      }
      return true;
    });
  };

  function rows(events, all, syncOf) {
    const derived = SSD.derive(all);
    return events.map((e) => {
      const m = SSD.meta(e.type), d = e.type === "DANGER_CONFIRMED" ? SSD.alertOf(e, derived) : null, t = e.noTime ? 0 : SSD.when(e);
      return {
        event_id: e.uid, seq: e.seq, device: e.device, date: t ? SSD.fmt.isoDate(t) : "", time: t ? SSD.fmt.time(t, true) : "",
        timestamp_utc: t ? new Date(t * 1000).toISOString() : "", type: e.type, category: m.cat, title: m.title,
        trigger: e.src === "NONE" ? "" : e.src, alert_status: d ? d.status : "",
        sms_result: d && d.smsTotal ? d.smsOk + "/" + d.smsTotal : "", seconds_to_sms: d && d.smsDelay != null ? d.smsDelay : "",
        seconds_to_acknowledge: d && d.ackDelay != null ? d.ackDelay : "", location_source: e.loc === "NONE" ? "" : e.loc,
        location_fresh: e.loc === "NONE" ? "" : e.fresh ? "yes" : "last known", latitude: e.lat == null ? "" : e.lat, longitude: e.lon == null ? "" : e.lon,
        accuracy_m: e.acc || "", nearest_town: SSD.town(e.lat, e.lon), maps_link: e.lat == null ? "" : SSD.fmt.mapsUrl(e.lat, e.lon),
        band_event: e.band || "", seconds_after_alert: e.delay >= 0 ? e.delay : "", band_link_dbm: e.rssi || "", gsm_signal_0_31: e.csq === 99 ? "" : e.csq,
        refers_to: e.ref ? e.device + "-" + e.ref : "", note: e.note, telegram: ({ synced: "sent", pending: "waiting", failed: "failing", offline: "no internet" })[syncOf(e)] || "",
        time_estimated: e.noTime ? "not set" : !e.t && e.estT ? "yes (from uptime)" : ""
      };
    });
  }

  function download(name, mime, text) {
    const blob = new Blob([text], { type: mime });
    const url = URL.createObjectURL(blob);
    const a = document.createElement("a");
    a.href = url; a.download = name; document.body.appendChild(a); a.click(); a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 4000);
  }
  const csvCell = (v) => { const s = String(v == null ? "" : v); return /[",\n\r]/.test(s) ? '"' + s.replace(/"/g, '""') + '"' : s; };

  SSD.exporter = {
    COLUMNS,
    toCsv(events, all, syncOf) {
      const r = rows(events, all, syncOf);
      return "﻿" + [COLUMNS.join(","), ...r.map((o) => COLUMNS.map((c) => csvCell(o[c])).join(","))].join("\r\n") + "\r\n";
    },
    trackCsv(points) {
      const cols = ["point_id", "date", "time", "timestamp_utc", "latitude", "longitude", "accuracy_m", "source", "speed_kmh", "satellites", "nearest_town", "maps_link"];
      return "﻿" + [cols.join(","), ...points.map((p) => [p.uid, SSD.fmt.isoDate(p.t), SSD.fmt.time(p.t, true), new Date(p.t * 1000).toISOString(), p.lat, p.lon,
        p.acc || "", p.loc, p.spd, p.sats, SSD.town(p.lat, p.lon), SSD.fmt.mapsUrl(p.lat, p.lon)].map(csvCell).join(","))].join("\r\n") + "\r\n";
    },
    toJson(events, all, points, meta, syncOf) {
      return JSON.stringify({ format: "smart-safety-export/1", exported_at: new Date().toISOString(), device: meta.device, filters: meta.filters,
        event_count: events.length, events: rows(events, all, syncOf), location_history: points || [] }, null, 2);
    },
    download,
    stamp() { const d = new Date(), p = (n) => String(n).padStart(2, "0"); return d.getFullYear() + p(d.getMonth() + 1) + p(d.getDate()) + "-" + p(d.getHours()) + p(d.getMinutes()); },
    printReport(events, all, meta) {
      const k = SSD.computeInsights(events, 0), r = rows(events, all, () => "");
      const host = document.getElementById("printReport");
      host.innerHTML = `<h1>${SSD.esc(meta.device)} - event report</h1><p>${SSD.esc(meta.range)} · generated ${SSD.esc(new Date().toLocaleString())}</p>` +
        `<p>Confirmed alerts: <b>${k.total}</b> (button ${k.button}, voice + vibration ${k.vv}, both ${k.both}) · false alarms: ${k.cancelled} · ` +
        `median time to SMS: ${k.smsMedian == null ? "-" : SSD.fmt.dur(k.smsMedian)} · median time to acknowledge: ${k.ackMedian == null ? "-" : SSD.fmt.dur(k.ackMedian)}</p>` +
        `<table><thead><tr><th>Date</th><th>Time</th><th>Event</th><th>Trigger</th><th>Status</th><th>Location</th><th>SMS</th></tr></thead><tbody>` +
        r.map((o) => `<tr><td>${o.date}</td><td>${o.time}</td><td>${SSD.esc(o.title)}</td><td>${SSD.esc(SSD.TRIGGER[o.trigger] || "")}</td><td>${o.alert_status}</td>` +
          `<td>${o.latitude !== "" ? SSD.esc((o.nearest_town ? o.nearest_town + " " : "") + Number(o.latitude).toFixed(5) + ", " + Number(o.longitude).toFixed(5) + (o.location_source === "CELL" ? " (approx.)" : "")) : ""}</td><td>${o.sms_result}</td></tr>`).join("") +
        "</tbody></table>";
      window.print();
    }
  };
})();
