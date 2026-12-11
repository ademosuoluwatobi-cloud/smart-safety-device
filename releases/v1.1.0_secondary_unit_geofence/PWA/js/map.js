/* Location map, built on Leaflet 1.9.4 (served from the secondary unit, so it works without internet).
   Street tiles: OpenStreetMap, loaded by the phone when it has internet. Without internet the map
   still shows the position, accuracy, route and scale on a plain background, and a note says why.
   The live position from the secondary unit is drawn on top and the view follows it until the user drags the map. */
(function () {
  const SSD = window.SSD;
  const MAX_Z = 19, MAX_DOTS = 400;
  const st = { map: null, host: null, tiles: null, tileOk: false, noteTimer: null, follow: true, fitted: false,
    route: null, dots: null, alerts: null, places: null, placeSig: "", accCircle: null, liveMarker: null, sig: "", alertSig: "", data: null };
  const css = (n) => getComputedStyle(document.documentElement).getPropertyValue(n).trim() || "#0A8F82";
  const real = (p) => p && isFinite(p.lat) && isFinite(p.lon) && !(Math.abs(p.lat) < 1e-4 && Math.abs(p.lon) < 1e-4);

  function note(show) {
    let n = st.host.querySelector(".map-note");
    if (!show) { if (n) n.remove(); return; }
    if (n) return;
    n = document.createElement("div");
    n.className = "map-note";
    n.innerHTML = SSD.icon("wifi-off") + "<span><strong>No street map on this connection.</strong> The position, accuracy circle and route are still drawn to scale. " +
      "Street maps load when this phone has internet: open the app at the secondary unit's Wi-Fi address (LCD page APP), or use Open in Google Maps below.</span>";
    st.host.appendChild(n);
  }

  function ensure(host) {
    if (st.map && st.host === host) return;
    st.host = host;
    host.innerHTML = "";
    const map = (st.map = L.map(host, { zoomControl: false, maxZoom: MAX_Z, minZoom: 2, worldCopyJump: true, attributionControl: true }));
    map.attributionControl.setPrefix(false);
    L.control.scale({ imperial: false, position: "bottomleft" }).addTo(map);
    st.tiles = L.tileLayer("https://tile.openstreetmap.org/{z}/{x}/{y}.png", {
      maxZoom: MAX_Z, attribution: '© <a href="https://www.openstreetmap.org/copyright" target="_blank" rel="noopener">OpenStreetMap</a> contributors'
    });
    st.tiles.on("tileload", () => { st.tileOk = true; if (SSD.tiles) SSD.tiles.mark(true); note(false); });
    st.tiles.on("tileerror", () => { if (!st.tileOk) { if (SSD.tiles) SSD.tiles.mark(false); note(true); } });
    if (!window.SSD_NO_TILES) st.tiles.addTo(map);
    // if no tile has loaded after 6 s, say why instead of showing an empty grey box
    st.noteTimer = setTimeout(() => { if (!st.tileOk) { if (SSD.tiles) SSD.tiles.mark(false); note(true); } }, window.SSD_NO_TILES ? 0 : 6000);
    st.places = L.layerGroup().addTo(map);
    st.route = L.layerGroup().addTo(map);
    st.dots = L.layerGroup().addTo(map);
    st.alerts = L.layerGroup().addTo(map);
    map.on("dragstart", () => { st.follow = false; document.dispatchEvent(new CustomEvent("ssd-map-follow", { detail: false })); });
    map.setView([9.08, 8.68], 5);   // Nigeria overview until there is a position (not a position claim)
  }

  function drawTrack(points) {
    const last = points[points.length - 1];
    const sig = points.length + ":" + (last ? last.uid || last.t : "");
    if (sig === st.sig) return;
    st.sig = sig;
    st.route.clearLayers(); st.dots.clearLayers();
    const brand = css("--brand"), warn = css("--warn"), surface = css("--surface");
    const gps = points.filter((p) => p.loc !== "CELL").map((p) => [p.lat, p.lon]);
    if (gps.length > 1) {
      L.polyline(gps, { color: surface, weight: 7, opacity: 0.85, interactive: false }).addTo(st.route);
      L.polyline(gps, { color: brand, weight: 4, opacity: 1, interactive: false }).addTo(st.route);
    }
    for (const p of points.slice(-MAX_DOTS)) {
      const cell = p.loc === "CELL";
      L.circleMarker([p.lat, p.lon], cell ? { radius: 9, color: warn, weight: 2, dashArray: "3 3", fill: false } : { radius: 4, color: surface, weight: 2, fillColor: brand, fillOpacity: 1 })
        .bindTooltip(`${SSD.fmt.dayLabel(p.t)} ${SSD.fmt.time(p.t)} · ${cell ? "approximate (cell)" : "GPS ±" + (p.acc || "?") + " m"}<br>${SSD.fmt.decimal(p.lat, p.lon)}`)
        .addTo(st.dots);
    }
  }

  function drawAlerts(alerts) {
    const sig = alerts.map((a) => a.uid || a.seq).join(",");
    if (sig === st.alertSig) return;
    st.alertSig = sig;
    st.alerts.clearLayers();
    for (const a of alerts) {
      L.marker([a.lat, a.lon], { icon: L.divIcon({ className: "alert-pin", html: "<i>!</i>", iconSize: [22, 20], iconAnchor: [11, 18] }), zIndexOffset: 500 })
        .bindTooltip(`Alert: ${SSD.TRIGGER[a.src] || a.src} · ${SSD.fmt.dayLabel(SSD.when(a))} ${SSD.fmt.time(SSD.when(a))}`)
        .addTo(st.alerts);
    }
  }

  // Saved places: a thin circle with the name. Safe zones (geofences) are drawn solid and green.
  function drawPlaces(places) {
    const sig = places.map((p) => [p.name, p.lat, p.lon, p.radius, p.zone].join("|")).join(";");
    if (sig === st.placeSig) return;
    st.placeSig = sig;
    st.places.clearLayers();
    const good = css("--safe"), muted = css("--muted");
    for (const p of places) {
      const c = p.zone ? good : muted;
      L.circle([p.lat, p.lon], { radius: p.radius, color: c, weight: p.zone ? 2 : 1, dashArray: p.zone ? null : "4 4", fillColor: c, fillOpacity: p.zone ? 0.10 : 0.04, interactive: true })
        .bindTooltip(`${SSD.esc(p.name)}<br>${p.zone ? "Safe zone" : "Place"} · ${p.radius} m`, { direction: "top" })
        .addTo(st.places);
    }
  }

  function drawLive(live) {
    if (!live) {
      if (st.accCircle) { st.accCircle.remove(); st.accCircle = null; }
      if (st.liveMarker) { st.liveMarker.remove(); st.liveMarker = null; }
      return;
    }
    const stale = live.source !== "GPS" || !live.fresh, ll = [live.lat, live.lon];
    const color = stale ? css("--warn") : css("--info");
    const acc = live.accuracyM || 0;
    if (acc > 0) {
      if (!st.accCircle) st.accCircle = L.circle(ll, { radius: acc, color, weight: 1, opacity: 0.5, fillColor: color, fillOpacity: 0.12, interactive: false }).addTo(st.map);
      st.accCircle.setLatLng(ll).setRadius(acc).setStyle({ color, fillColor: color });
    } else if (st.accCircle) { st.accCircle.remove(); st.accCircle = null; }
    const icon = L.divIcon({ className: "live-pin" + (stale ? " stale" : ""), html: "<i></i>", iconSize: [22, 22], iconAnchor: [11, 11] });
    if (!st.liveMarker) st.liveMarker = L.marker(ll, { icon, zIndexOffset: 1000, keyboard: false }).addTo(st.map);
    else st.liveMarker.setLatLng(ll).setIcon(icon);
    st.liveMarker.unbindTooltip().bindTooltip((stale ? "Last known position" : "Position now") + "<br>" + SSD.fmt.decimal(live.lat, live.lon));
  }

  function fitAll(points, live) {
    const ll = points.map((p) => [p.lat, p.lon]);
    if (live) ll.push([live.lat, live.lon]);
    if (!ll.length) return false;
    if (ll.length === 1 || L.latLngBounds(ll).getNorthEast().distanceTo(L.latLngBounds(ll).getSouthWest()) < 30) st.map.setView(ll[ll.length - 1], 18, { animate: false });
    else st.map.fitBounds(ll, { padding: [40, 40], maxZoom: 18, animate: false });
    return true;
  }

  function draw(refit) {
    const data = st.data, host = st.host;
    const points = data.points.filter(real), live = real(data.live) ? data.live : null;
    let empty = host.querySelector(".map-empty");
    if (!points.length && !live) {
      if (!empty) {
        empty = document.createElement("div");
        empty.className = "map-empty";
        empty.innerHTML = "<div>" + SSD.icon("map-pin-off") + "<p><strong>No positions in this period</strong></p><p class=\"hint\">The secondary unit saves a point when the GPS has a fix: every 15 m of movement, every few minutes while still, and at every alert.</p></div>";
        host.appendChild(empty);
      }
    } else if (empty) empty.remove();
    drawPlaces((data.places || []).filter(real));
    drawTrack(points);
    drawAlerts(data.alerts.filter(real));
    drawLive(live);
    if (refit || !st.fitted) st.fitted = fitAll(points, live);
    else if (st.follow && live) {
      const p = st.map.latLngToContainerPoint([live.lat, live.lon]), size = st.map.getSize();
      if (Math.abs(p.x - size.x / 2) > 2 || Math.abs(p.y - size.y / 2) > 2) st.map.panTo([live.lat, live.lon], { animate: true, duration: 0.5 });
    }
  }

  SSD.map = {
    render(host, data, refit) {
      ensure(host);
      st.data = data;
      if (refit) { st.follow = true; st.map.invalidateSize(); }
      draw(refit);
    },
    zoom(delta) { if (st.map) st.map.setZoom(Math.max(2, Math.min(MAX_Z, st.map.getZoom() + delta))); },
    fit() { if (!st.map || !st.data) return; st.follow = true; fitAll(st.data.points.filter(real), real(st.data.live) ? st.data.live : null); },
    follow() {
      if (!st.map || !st.data) return;
      st.follow = true;
      const live = real(st.data.live) ? st.data.live : null;
      if (live) st.map.setView([live.lat, live.lon], Math.max(st.map.getZoom(), 17));
    },
    following() { return st.follow; },
    tilesOk() { return st.tileOk; },
    redraw() { if (st.map) st.map.invalidateSize(); }
  };
})();
