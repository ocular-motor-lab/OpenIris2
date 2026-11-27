// Monitor: the eyes small on the left, the trace panels of the profile on the right.
import { S, rpc, bus, isIdle } from "./state.js";
import { h, fmt, css, eyeColor } from "./ui.js";
import { drawImage, setImages } from "./images.js";

const WINDOW_S = 10;
let panelsHost, thumbsHost, charts = [], kinds = [], axes = {}; const thumbs = {};

export function initMonitor(el) {
  thumbsHost = h("div", { class: "thumbs" }); panelsHost = h("div");
  el.append(h("h2", {}, "Monitor"), h("div", { class: "cols" }, thumbsHost, panelsHost));
  bus.on("images", (m) => {
    if (S.tab !== "monitor") return;
    for (const e of m.eyes || []) {
      if (!thumbs[e.eye]) {
        thumbs[e.eye] = h("canvas");
        thumbsHost.append(h("figure", { "data-eye": e.eye }, thumbs[e.eye], h("figcaption", {}, `${e.eye} eye`)));
        [...thumbsHost.children].sort((a, b) => (a.dataset.eye < b.dataset.eye ? 1 : -1)).forEach((n) => thumbsHost.append(n));
      }
      drawImage(thumbs[e.eye], e, m.sample, e.eye);
    }
  });
  bus.on("profile", build);
  poll();
}
export async function loadPanels() {
  const m = await rpc.call("monitor.panels"); kinds = m.kinds || []; axes = m.axes || {}; build();
}
export const showMonitor = () => { build(); setImages({ rate: 5, format: "raw", eyes: ["left", "right"] }); };

// A line names its trace column; `{eye}` stands for each eye, "both" and one eye's are fixed.
function panelLines(kind) {
  return kind.lines.flatMap((l) => (l.eye === "" ? ["left", "right"] : [l.eye]).map((eye) => ({
    column: l.column.replace("{eye}", eye), eye })));
}
function build() {
  panelsHost.replaceChildren(); charts = [];
  for (const id of S.profile.monitor_panels || []) {
    const kind = kinds.find((k) => k.id === id) || { id, title: id, units: "", lines: [{ column: id, eye: "", label: "" }] };
    const canvas = h("canvas"), head = h("small", { textContent: `${kind.title}${kind.units ? " (" + kind.units + ")" : ""}` });
    panelsHost.append(h("div", { class: "panel" }, head, canvas));
    charts.push({ kind, canvas, lines: panelLines(kind) });
  }
}
async function poll() {
  if (S.tab === "monitor" && charts.length && !isIdle() && !document.hidden) {
    const cols = [...new Set(charts.flatMap((c) => c.lines.map((l) => l.column)))];
    try {
      const t = await rpc.call("traces.recent", { max_points: 800, columns: cols });
      for (const c of charts) draw(c, t);
    } catch { /* the next poll tries again */ }
  }
  setTimeout(poll, 250);
}
function series(c, line, t) {
  if (c.kind.id === "velocity") {   // speed from the position columns
    const x = t.columns[`${line.eye}_pupil_center_x`], y = t.columns[`${line.eye}_pupil_center_y`];
    if (!x || !y) return [];
    return t.t.map((tt, i) => (i && x[i] != null && x[i - 1] != null && y[i] != null && y[i - 1] != null && tt > t.t[i - 1])
      ? Math.hypot(x[i] - x[i - 1], y[i] - y[i - 1]) / (tt - t.t[i - 1]) : null);
  }
  return t.columns[line.column] || [];
}
function draw(c, t) {
  const cv = c.canvas, dpr = devicePixelRatio || 1, w = cv.clientWidth, hh = 110;
  if (cv.width !== w * dpr || cv.height !== hh * dpr) { cv.width = w * dpr; cv.height = hh * dpr; cv.style.height = hh + "px"; cv.style.aspectRatio = "auto"; }
  const g = cv.getContext("2d"); g.setTransform(dpr, 0, 0, dpr, 0, 0); g.clearRect(0, 0, w, hh);
  if (!t?.t?.length) return;
  const tmax = t.t[t.t.length - 1], tmin = tmax - WINDOW_S;
  const lines = (c.kind.id === "velocity" ? ["left", "right"].map((e) => ({ eye: e, column: e })) : c.lines).map((l) => ({ l, y: series(c, l, t) }));
  let lo = Infinity, hi = -Infinity;
  for (const { y } of lines) y.forEach((v, i) => { if (v != null && t.t[i] >= tmin) { lo = Math.min(lo, v); hi = Math.max(hi, v); } });
  if (!isFinite(lo)) return;
  const ax = axes[c.kind.id];
  if (ax?.span) { const mid = ax.center ?? (lo + hi) / 2; lo = mid - ax.span / 2; hi = mid + ax.span / 2; }
  else if (hi - lo < 1e-9) { lo -= 1; hi += 1; } else { const p = (hi - lo) * 0.08; lo -= p; hi += p; }
  const X = (tt) => ((tt - tmin) / WINDOW_S) * (w - 40) + 38, Y = (v) => hh - 4 - ((v - lo) / (hi - lo)) * (hh - 10);
  g.font = "10px system-ui"; g.fillStyle = css("--mute"); g.strokeStyle = css("--line"); g.lineWidth = 1;
  for (const v of [lo, (lo + hi) / 2, hi]) { g.beginPath(); g.moveTo(38, Y(v)); g.lineTo(w, Y(v)); g.stroke(); g.fillText(fmt(v, Math.abs(hi - lo) < 10 ? 1 : 0), 2, Y(v) + 3); }
  for (const { l, y } of lines) {
    g.strokeStyle = eyeColor(l.eye); g.lineWidth = 1.4; g.beginPath(); let pen = false;
    y.forEach((v, i) => {
      if (v == null || t.t[i] < tmin) { pen = false; return; }
      pen ? g.lineTo(X(t.t[i]), Y(v)) : g.moveTo(X(t.t[i]), Y(v)); pen = true;
    });
    g.stroke();
  }
}
