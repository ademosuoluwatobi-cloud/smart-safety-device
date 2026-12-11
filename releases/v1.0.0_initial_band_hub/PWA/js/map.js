/* Location history map. Pure SVG + Web Mercator maths, no library.
   Positions, route and scale are always drawn to scale. OpenStreetMap tiles are added
   underneath only when the phone has internet (on the hub's hotspot there is none). */
(function () {
  const SSD = window.SSD;
  const TILE = 256, NS = "http://www.w3.org/2000/svg";
  const view = { z: null, cx: null, cy: null, el: null, data: null };

  const project = (lat, lon, z) => {
    const s = TILE * Math.pow(2, z), r = Math.PI / 180;
    const x = ((lon + 180) / 360) * s;
    const y = (0.5 - Math.log(Math.tan(Math.PI / 4 + (lat * r) / 2)) / (2 * Math.PI)) * s;
    return [x, y];
  };
  const niceMeters = (m) => {
    const steps = [5, 10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000, 50000, 100000];
    let best = steps[0];
    for (const s of steps) if (s <= m) best = s;
    return best;
  };

  function fit(points, w, h) {
    if (!points.length) return;
    let la0 = 90, la1 = -90, lo0 = 180, lo1 = -180;
    for (const p of points) { la0 = Math.min(la0, p.lat); la1 = Math.max(la1, p.lat); lo0 = Math.min(lo0, p.lon); lo1 = Math.max(lo1, p.lon); }
    let z = 17;
    for (; z > 3; z--) {
      const [x0, y0] = project(la1, lo0, z), [x1, y1] = project(la0, lo1, z);
      if (x1 - x0 < w - 90 && y1 - y0 < h - 90) break;
    }
    const [cx, cy] = project((la0 + la1) / 2, (lo0 + lo1) / 2, z);
    Object.assign(view, { z, cx, cy });
  }

  function el(tag, attrs, parent) {
    const n = document.createElementNS(NS, tag);
    for (const k in attrs) n.setAttribute(k, attrs[k]);
    if (parent) parent.appendChild(n);
    return n;
  }

  function draw() {
    const host = view.el, data = view.data;
    host.innerHTML = "";
    const w = host.clientWidth || 600, h = host.clientHeight || 400;
    const pts = data.points;
    if (!pts.length) {
      host.innerHTML = '<div class="map-empty"><div>' + SSD.icon("map-pin-off") +
        "<p><strong>No positions in this period</strong></p><p class=\"hint\">The hub records a point every few minutes once the GPS has a fix, and at every alert.</p></div></div>";
      return;
    }
    if (view.z == null) fit(pts, w, h);
    const z = view.z, ox = view.cx - w / 2, oy = view.cy - h / 2;
    const svg = el("svg", { viewBox: `0 0 ${w} ${h}`, role: "presentation" }, host);

    // tiles (online only) or a quiet grid
    const online = navigator.onLine && !window.SSD_NO_TILES;
    if (online) {
      const n = Math.pow(2, z), tx0 = Math.floor(ox / TILE), ty0 = Math.floor(oy / TILE);
      for (let tx = tx0; tx * TILE < ox + w; tx++) for (let ty = ty0; ty * TILE < oy + h; ty++) {
        if (ty < 0 || ty >= n) continue;
        const wx = ((tx % n) + n) % n;
        const img = el("image", { href: `https://tile.openstreetmap.org/${z}/${wx}/${ty}.png`, x: tx * TILE - ox, y: ty * TILE - oy, width: TILE, height: TILE, class: "tile", opacity: 0.9 }, svg);
        img.addEventListener("error", () => img.remove());
      }
    } else {
      for (let gx = (-ox % 64 + 64) % 64; gx < w; gx += 64) el("line", { x1: gx, y1: 0, x2: gx, y2: h, stroke: "var(--line)", "stroke-width": 1 }, svg);
      for (let gy = (-oy % 64 + 64) % 64; gy < h; gy += 64) el("line", { x1: 0, y1: gy, x2: w, y2: gy, stroke: "var(--line)", "stroke-width": 1 }, svg);
    }

    const P = (p) => { const [x, y] = project(p.lat, p.lon, z); return [x - ox, y - oy]; };
    // route in time order
    const gps = pts.filter((p) => p.loc !== "CELL");
    if (gps.length > 1) {
      el("polyline", { points: gps.map((p) => P(p).join(",")).join(" "), fill: "none", stroke: "var(--surface)", "stroke-width": 6, "stroke-linecap": "round", "stroke-linejoin": "round", opacity: 0.8 }, svg);
      el("polyline", { points: gps.map((p) => P(p).join(",")).join(" "), fill: "none", stroke: "var(--brand)", "stroke-width": 3, "stroke-linecap": "round", "stroke-linejoin": "round" }, svg);
    }
    // recorded positions
    for (const p of pts) {
      const [x, y] = P(p);
      const g = el("g", {}, svg);
      if (p.loc === "CELL") el("circle", { cx: x, cy: y, r: 9, fill: "none", stroke: "var(--warn)", "stroke-width": 2, "stroke-dasharray": "3 3" }, g);
      else el("circle", { cx: x, cy: y, r: 4, fill: "var(--brand)", stroke: "var(--surface)", "stroke-width": 2 }, g);
      el("title", {}, g).textContent = `${SSD.fmt.dayLabel(p.t)} ${SSD.fmt.time(p.t)} · ${p.loc === "CELL" ? "approximate (cell)" : "GPS ±" + (p.acc || "?") + " m"}`;
    }
    // alerts
    for (const a of data.alerts) {
      const [x, y] = P(a);
      const g = el("g", { class: "alert-mark" }, svg);
      el("path", { d: `M${x} ${y - 13} L${x + 9} ${y + 3} L${x - 9} ${y + 3} Z`, fill: "var(--danger)", stroke: "var(--surface)", "stroke-width": 2, "stroke-linejoin": "round" }, g);
      el("rect", { x: x - 1, y: y - 7, width: 2, height: 5, fill: "#fff" }, g);
      el("title", {}, g).textContent = `Alert: ${SSD.TRIGGER[a.src] || a.src} · ${SSD.fmt.dayLabel(a.t)} ${SSD.fmt.time(a.t)}`;
    }
    // latest position
    const last = pts[pts.length - 1];
    const [lx, ly] = P(last);
    el("circle", { cx: lx, cy: ly, r: 14, fill: "var(--ink)", opacity: 0.12 }, svg);
    el("circle", { cx: lx, cy: ly, r: 7, fill: "var(--ink)", stroke: "var(--surface)", "stroke-width": 3 }, svg);

    // scale bar + attribution
    const lat = last.lat, mpp = (156543.03392 * Math.cos((lat * Math.PI) / 180)) / Math.pow(2, z);
    const m = niceMeters(mpp * 110), px = m / mpp;
    const scale = document.createElement("div");
    scale.className = "map-scale";
    scale.innerHTML = (m >= 1000 ? m / 1000 + " km" : m + " m") + `<i style="width:${px.toFixed(0)}px"></i>`;
    host.appendChild(scale);
    if (online) {
      const at = document.createElement("div");
      at.className = "map-attr";
      at.innerHTML = '© <a href="https://www.openstreetmap.org/copyright" target="_blank" rel="noopener">OpenStreetMap</a> contributors';
      host.appendChild(at);
    }
  }

  function attachPan(host) {
    if (host._pan) return;
    host._pan = true;
    let start = null;
    host.addEventListener("pointerdown", (e) => { start = [e.clientX, e.clientY, view.cx, view.cy]; host.setPointerCapture(e.pointerId); });
    host.addEventListener("pointermove", (e) => {
      if (!start || view.z == null) return;
      view.cx = start[2] - (e.clientX - start[0]);
      view.cy = start[3] - (e.clientY - start[1]);
      draw();
    });
    const end = () => { start = null; };
    host.addEventListener("pointerup", end);
    host.addEventListener("pointercancel", end);
  }

  SSD.map = {
    render(host, data, refit) {
      view.el = host;
      view.data = data;
      if (refit) view.z = null;
      attachPan(host);
      draw();
    },
    zoom(delta) {
      if (view.z == null) return;
      const nz = Math.max(3, Math.min(18, view.z + delta)), f = Math.pow(2, nz - view.z);
      view.cx *= f; view.cy *= f; view.z = nz;
      draw();
    },
    fit() { view.z = null; draw(); },
    redraw() { if (view.el && view.data) draw(); }
  };
})();
