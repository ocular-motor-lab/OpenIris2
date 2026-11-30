// An eye's image with what the steps found drawn over it (their declared overlays, in the order the
// steps run) and, while a subject parameter is in use, its preview. The image is the engine's gray
// pixels; the marks are drawn on a canvas of the screen's resolution over it. A coordinate names a
// pixel's center: pixel (i, j) is camera pixel (x + i*step, y + j*step).
import { S, prefs } from "./state.js";
import { h } from "./ui.js";
import { decode, layoutFor } from "./sample.js";

const rgba = (hex) => {   // "#RRGGBB" or "#RRGGBBAA"
  const n = parseInt(hex.slice(1, 7), 16), a = hex.length > 7 ? parseInt(hex.slice(7, 9), 16) / 255 : 1;
  return `rgba(${n >> 16},${(n >> 8) & 255},${n & 255},${a.toFixed(3)})`;
};

export class EyeImage {
  constructor(eye, caption) {
    this.eye = eye; this.image = h("canvas"); this.over = h("canvas", { class: "over" }); this.pix = null; this.last = null;
    this.root = h("figure", { "data-eye": eye }, h("div", { class: "stack" }, this.image, this.over), h("figcaption", {}, caption ?? `${eye} eye`));
  }
  // `previews`: the settings whose previews to draw: the one in use, and the pinned ones.
  async update(e, m, previews = []) {
    const n = e.columns * e.rows, bin = atob(e.data), img = new ImageData(e.columns, e.rows);
    this.pix = new Uint8Array(n);
    for (let i = 0; i < n; i++) { const v = bin.charCodeAt(i); this.pix[i] = v; img.data[i * 4] = img.data[i * 4 + 1] = img.data[i * 4 + 2] = v; img.data[i * 4 + 3] = 255; }
    this.image.width = e.columns; this.image.height = e.rows; this.image.getContext("2d").putImageData(img, 0, 0);
    this.last = { e, m };
    let found = null;
    if (m.sample?.fields) {
      const l = await layoutFor(m.sample.layout).catch(() => null);
      if (l) found = { values: decode(m.sample, l), views: l.views, layout: l };
    }
    this.found = found; this.paint(previews);
  }
  paint(previews = []) {
    if (!this.last) return;
    const { e } = this.last, dpr = devicePixelRatio || 1, w = this.over.clientWidth || e.columns, hh = w * e.rows / e.columns;
    if (this.over.width !== Math.round(w * dpr)) { this.over.width = Math.round(w * dpr); this.over.height = Math.round(hh * dpr); }
    const g = this.over.getContext("2d"); g.setTransform(1, 0, 0, 1, 0, 0); g.clearRect(0, 0, this.over.width, this.over.height);
    const k = (w / e.columns) * dpr;                                             // image pixels to canvas pixels
    const at = (px, py) => [((px - e.x) / e.step + 0.5) * k, ((py - e.y) / e.step + 0.5) * k];
    const inst = this.found ? this.found.views.indexOf(this.eye) : -1;
    const get = (output, field) => { const i = this.found?.values[output]?.[inst]; return i ? (field ? i.fields[field] : i) : undefined; };
    for (const p of previews) drawPreview(g, p, this, e, k, at, get);
    const missing = [];
    for (const mark of S.marks || []) if (inst >= 0 && !prefs.hidden.has(mark.group)) drawMark(g, mark, get, at, k / e.step, missing, this.found.layout);
    g.font = `${12 * dpr}px system-ui`; g.fillStyle = "#e8e8e8";
    missing.forEach((t, i) => g.fillText(t, 8 * dpr, (18 + i * 16) * dpr));
  }
}

// ---- marks ----------------------------------------------------------------------------------
function stroke(g, color, width, draw) {   // a dark edge under the color, so a mark shows on any image
  g.lineJoin = "round"; g.strokeStyle = "rgba(0,0,0,.75)"; g.lineWidth = width + 2.5; draw(); g.stroke();
  g.strokeStyle = rgba(color); g.lineWidth = width; draw(); g.stroke();
}
function drawMark(g, mark, get, at, scale, missing, layout) {
  const dpr = devicePixelRatio || 1, color = mark.color || "#ffffff";
  const owner = mark.output, field = mark.field || "";
  if (mark.mark === "cross") {
    const p = get(owner, field);
    if (!p || Number.isNaN(p.x) || Number.isNaN(p.y)) { if (mark.missing && get(owner)) missing.push(mark.missing); return; }
    const [x, y] = at(p.x, p.y), r = 7 * dpr;
    stroke(g, color, 1.5 * dpr, () => { g.beginPath(); g.moveTo(x - r, y); g.lineTo(x + r, y); g.moveTo(x, y - r); g.lineTo(x, y + r); });
  } else if (mark.mark === "contour") {   // radial: radius i at 2π i / n; unseen angles are small faint dots
    const c = get(owner, field); if (!c || !c.n) return;
    const pts = c.radii.map((r, i) => [r, i * 2 * Math.PI / c.n]), seen = pts.filter(([r]) => !Number.isNaN(r));
    stroke(g, color, 2 * dpr, () => {
      g.beginPath();
      pts.forEach(([r, a], i) => {
        const [r2, a2] = pts[(i + 1) % pts.length];
        if (Number.isNaN(r) || Number.isNaN(r2)) return;
        const [x1, y1] = at(c.x + r * Math.cos(a), c.y + r * Math.sin(a)), [x2, y2] = at(c.x + r2 * Math.cos(a2), c.y + r2 * Math.sin(a2));
        g.moveTo(x1, y1); g.lineTo(x2, y2);
      });
    });
    if (seen.length) {
      const mean = seen.reduce((s, [r]) => s + r, 0) / seen.length; g.fillStyle = "rgba(248,113,113,.63)";
      for (const [r, a] of pts) if (Number.isNaN(r)) { const [x, y] = at(c.x + mean * Math.cos(a), c.y + mean * Math.sin(a)); g.beginPath(); g.arc(x, y, 1.2 * dpr, 0, 7); g.fill(); }
    }
  } else if (mark.mark === "shape") {   // the fitted pupil shape: r(θ) = radius + Σ (cosines cos kθ + sines sin kθ), orders 2 up, closed about its center
    const c = get(owner, field), r0 = get(owner, mark.size), ca = get(owner, mark.cosines), sa = get(owner, mark.sines);
    if (!c || Number.isNaN(c.x) || Number.isNaN(c.y) || r0 === undefined || Number.isNaN(r0) || !ca || !sa) return;
    stroke(g, color, 2 * dpr, () => {
      g.beginPath();
      for (let i = 0; i <= 96; ++i) {
        const t = i * 2 * Math.PI / 96; let r = r0;
        for (let k = 0; k < Math.min(ca.length, sa.length); ++k) r += ca[k] * Math.cos((k + 2) * t) + sa[k] * Math.sin((k + 2) * t);
        const [x, y] = at(c.x + r * Math.cos(t), c.y + r * Math.sin(t));
        if (i) g.lineTo(x, y); else g.moveTo(x, y);
      }
    });
  } else if (mark.mark === "ellipse") {
    const el = get(owner, field); if (!el || Number.isNaN(el.x) || Number.isNaN(el.major) || Number.isNaN(el.minor)) return;
    const [x, y] = at(el.x, el.y);
    stroke(g, color, 2 * dpr, () => { g.beginPath(); g.ellipse(x, y, el.major / 2 * scale, el.minor / 2 * scale, (Number.isNaN(el.angle) ? 0 : el.angle) * Math.PI / 180, 0, 2 * Math.PI); });
  } else if (mark.mark === "outline") {   // a closed polygon, its label above its first point (a face's score)
    const poly = (get(owner, field) || []).filter((q) => !Number.isNaN(q.x) && !Number.isNaN(q.y));
    if (poly.length < 3) { if (mark.missing && get(owner)) missing.push(mark.missing); return; }
    const pts = poly.map((q) => at(q.x, q.y));
    stroke(g, color, 1.5 * dpr, () => { g.beginPath(); pts.forEach(([x, y], i) => (i ? g.lineTo(x, y) : g.moveTo(x, y))); g.closePath(); });
    if (mark.label) { g.font = `${12 * dpr}px system-ui`; g.fillStyle = rgba(color); g.fillText(mark.label, pts[0][0], pts[0][1] - 8 * dpr); }
  } else if (mark.mark === "square") {   // a turned square: its center, its side and its turn (radians) from the outputs
    const c = get(owner, field), side = mark.size ? get(owner, mark.size) : NaN, turn = mark.angle ? get(owner, mark.angle) : 0;
    if (!c || Number.isNaN(c.x) || Number.isNaN(side)) return;
    const co = side * Math.cos(Number.isNaN(turn) ? 0 : turn), si = side * Math.sin(Number.isNaN(turn) ? 0 : turn);
    const pts = [[-0.5, -0.5], [0.5, -0.5], [0.5, 0.5], [-0.5, 0.5]].map(([u, v]) => at(co * u - si * v + c.x, si * u + co * v + c.y));
    g.strokeStyle = rgba(color); g.lineWidth = dpr; g.beginPath(); pts.forEach(([x, y], i) => (i ? g.lineTo(x, y) : g.moveTo(x, y))); g.closePath(); g.stroke();
  } else if (mark.mark === "spot") {   // a ring the reflection's size, with its label beside it
    const [listId, itemField] = field.includes(".") ? field.split(".") : [null, field];
    const spots = listId ? (get(owner, listId) || []).map((it) => ({ p: it[itemField], it })) : [{ p: get(owner, field), it: null }];
    const def = layout.defs.get(owner), listDef = def?.fields.find((f) => f.id === listId);
    for (const { p, it } of spots) {
      if (!p || Number.isNaN(p.x) || Number.isNaN(p.y)) continue;
      let size = NaN, text = mark.label || "";
      if (mark.size && it) size = it[mark.size.split(".").pop()]; else if (mark.size) size = get(owner, mark.size);
      if (mark.item_label && it) {
        const lf = mark.item_label.split(".").pop(), v = it[lf], vals = listDef?.items.find((i) => i.id === lf)?.values || [];
        if (v >= 0) text = vals[v] ?? String(v);
      }
      const [x, y] = at(p.x, p.y), r = Math.max(4 * dpr, (Number.isNaN(size) ? 0 : size) * scale * 0.5 + 3 * dpr);
      stroke(g, color, 1.5 * dpr, () => { g.beginPath(); g.arc(x, y, r, 0, 2 * Math.PI); });
      if (text) { g.font = `${12 * dpr}px system-ui`; g.fillStyle = rgba(color); g.fillText(text, x + r + 3 * dpr, y + 4 * dpr); }
    }
  }
  // The lights and the 3D eye aren't drawn by this page: the engine works their places out from the rig and the models.
}

// ---- previews: what a subject parameter shows while it is in use -----------------------------
const valueOf = (path, eye) => S.settings.get(`${path}.${eye}`)?.value ?? S.settings.get(path)?.value;
function blur(pix, w, hgt, radius) {   // a binomial kernel of that radius, separably
  if (!radius) return pix;
  let k = [1]; for (let i = 0; i < 2 * radius; i++) k = k.map((v, j) => v + (k[j - 1] ?? 0)).concat([1]);
  const sum = k.reduce((a, b) => a + b, 0), r = radius, tmp = new Float32Array(pix.length), out = new Uint8Array(pix.length);
  for (let y = 0; y < hgt; y++) for (let x = 0; x < w; x++) { let s = 0; for (let j = -r; j <= r; j++) s += k[j + r] * pix[y * w + Math.min(w - 1, Math.max(0, x + j))]; tmp[y * w + x] = s / sum; }
  for (let y = 0; y < hgt; y++) for (let x = 0; x < w; x++) { let s = 0; for (let j = -r; j <= r; j++) s += k[j + r] * tmp[Math.min(hgt - 1, Math.max(0, y + j)) * w + x]; out[y * w + x] = Math.round(s / sum); }
  return out;
}
function drawPreview(g, setting, view, e, k, at, get) {
  const p = setting.preview, color = rgba(p.color || "#4C8DFF82"), eye = view.eye;
  if (p.tint) {   // the pixels a gray level selects
    const levelPath = p.level ?? setting.base, level = valueOf(levelPath, eye), r = p.blur ? valueOf(p.blur, eye) : 0;
    if (level == null || !view.pix) return;
    const px = blur(view.pix, e.columns, e.rows, r || 0), img = new ImageData(e.columns, e.rows);
    const m = /rgba\((\d+),(\d+),(\d+),([\d.]+)\)/.exec(color), a = Math.round(parseFloat(m[4]) * 255);
    for (let i = 0; i < px.length; i++) {
      const on = p.tint === "above" ? px[i] >= level : px[i] < level;
      if (on) { img.data[i * 4] = +m[1]; img.data[i * 4 + 1] = +m[2]; img.data[i * 4 + 2] = +m[3]; img.data[i * 4 + 3] = a; }
    }
    const tmp = h("canvas"); tmp.width = e.columns; tmp.height = e.rows; tmp.getContext("2d").putImageData(img, 0, 0);
    g.imageSmoothingEnabled = false; g.drawImage(tmp, 0, 0, e.columns * k, e.rows * k);
    return;
  }
  const centers = () => {   // where circles go: a point output, or each glint; else the image's middle
    if (!p.center) return [[e.columns * k / 2, e.rows * k / 2]];
    const v = get(p.center, "center") ?? get(p.center, "glints");
    const pts = Array.isArray(v) ? v.map((it) => it.position) : v ? [v] : [];
    return pts.filter((q) => q && !Number.isNaN(q.x)).map((q) => at(q.x, q.y));
  };
  const toRadius = (v, size) => (size === "diameter" ? v / 2 : size === "area" ? Math.sqrt(v / Math.PI) : v) / e.step * k;
  const ring = (cx, cy, r, bold) => { g.strokeStyle = color; g.lineWidth = (bold ? 2.5 : 1.2) * (devicePixelRatio || 1); g.globalAlpha = bold ? 1 : 0.5; g.beginPath(); g.arc(cx, cy, r, 0, 2 * Math.PI); g.stroke(); g.globalAlpha = 1; };
  if (p.circle) { for (const [cx, cy] of centers()) ring(cx, cy, toRadius(setting.value, p.circle.size), true); }
  else if (p.range) {   // the smallest and largest accepted: the end being changed is bold, the other faint
    const end = (spec, own) => own ? setting.value : valueOf(spec.setting, eye);
    const ownIsMin = !p.range.min.setting;
    const lo = end(p.range.min, !p.range.min.setting), hi = end(p.range.max, !p.range.max.setting);
    for (const [cx, cy] of centers()) { if (lo != null) ring(cx, cy, toRadius(lo, p.range.min.size), ownIsMin); if (hi != null) ring(cx, cy, toRadius(hi, p.range.max.size), !ownIsMin); }
  }
}
