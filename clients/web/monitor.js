// Monitor (UI-SPEC 6): the eyes small on the left; on the right the trace panels, each with its
// key, its y axis (Range, Zero), up, down and remove, one time window, saccades and blinks shaded
// and other programs' events as ticks. The layout (the panels, their axes, the hidden lines) is this
// browser's own, kept in localStorage by profile: it starts as the profile's panels and is never
// written to the engine, so it never ends up in a profile.
import { S, rpc, bus, isIdle } from "./state.js";
import { h, fmt, css } from "./ui.js";
import { setImages } from "./images.js";
import { EyeImage } from "./eyeimage.js";

const WINDOWS = [2, 5, 10];
const HIDDEN = "openiris2.monitor_hidden", WINDOW = "openiris2.monitor_window";
let windowS = Number(localStorage.getItem(WINDOW)) || 10;
const hidden = new Set(JSON.parse(localStorage.getItem(HIDDEN) || "[]"));

let thumbsHost, panelsHost, addHost; const thumbs = {};
let kinds = [], panels = [], lines = {}, axes = {}, produced = [], profileLines = {};
let charts = [], traces = null; const lastView = {}, evs = [];

export function initMonitor(el) {
  thumbsHost = h("div", { class: "thumbs" }); panelsHost = h("div"); addHost = h("div", { class: "addwrap" });
  const win = h("select", { title: "How much time the panels show", onchange: (e) => { windowS = Number(e.target.value); localStorage.setItem(WINDOW, windowS); redraw(); } },
    WINDOWS.map((w) => h("option", { value: w, textContent: `${w} s`, selected: w === windowS })));
  el.append(h("h2", {}, "Monitor"), h("div", { class: "cols" }, thumbsHost,
    h("div", {}, h("div", { class: "toolbar" }, "Time window", win), panelsHost, addHost)));
  bus.on("images", (m) => {
    if (S.tab !== "monitor") return;
    for (const e of m.eyes || []) {
      if (!thumbs[e.eye]) {
        thumbs[e.eye] = new EyeImage(e.eye);
        thumbsHost.append(thumbs[e.eye].root);
        [...thumbsHost.children].sort((a, b) => (a.dataset.eye < b.dataset.eye ? 1 : -1)).forEach((n) => thumbsHost.append(n));
      }
      thumbs[e.eye].update(e, m);
    }
  });
  bus.on("event", (e) => { evs.push(e); if (evs.length > 1500) evs.shift(); });
  poll();
}

// ---- what the engine says of the panels ------------------------------------------------------
const layoutKey = () => "openiris2.monitor_layout." + (S.profile.current || "");
const saveLayout = () => { localStorage.setItem(layoutKey(), JSON.stringify({ panels, axes })); build(); };
// The lines a panel plots: a kind's, from its declaration (`{eye}` is each eye), else the engine's for a
// panel the profile itself has (an output by its ID).
function linesOf(id) {
  const k = kinds.find((x) => x.id === id);
  if (!k) return profileLines[id] || [];
  return k.lines.flatMap((l) => (l.eye === "" ? ["left", "right"] : [l.eye]).map((eye) => ({
    column: l.column.replace("{eye}", eye), eye, label: l.label || (eye === "left" ? "Left eye" : "Right eye") })));
}
export async function loadPanels() {
  const [m, o] = await Promise.all([rpc.call("monitor.panels"), rpc.call("outputs.produced").catch(() => ({ outputs: [] }))]);
  produced = o.outputs || []; kinds = m.kinds || []; profileLines = m.lines || {};
  let mine = null; try { mine = JSON.parse(localStorage.getItem(layoutKey())); } catch { /* none kept */ }
  panels = mine?.panels || m.panels || []; axes = mine?.axes || (mine ? {} : m.axes || {});
  lines = Object.fromEntries(panels.map((id) => [id, linesOf(id)]));
  build();
}
export async function showMonitor() {
  setImages({ rate: 5, format: "raw", eyes: ["left", "right"], sample: "full" });
  try { const r = await rpc.call("events.recent", {}); evs.length = 0; evs.push(...(r.events || [])); } catch { /* the stream fills it */ }
  build();
}
const setPanels = (list) => { panels = list; lines = Object.fromEntries(panels.map((id) => [id, linesOf(id)])); axes = Object.fromEntries(Object.entries(axes).filter(([id]) => panels.includes(id))); saveLayout(); };
const setAxes = (all) => { axes = all; saveLayout(); };

// ---- the panels --------------------------------------------------------------------------------
const kindOf = (id) => kinds.find((k) => k.id === id) || { id, title: id, units: "", help: "" };

// Colors say whose a line is: an eye's own (its second number lighter), both eyes white, every
// other line teal, pink and violet in turn.
function colorLines(list) {
  const seen = { left: 0, right: 0 }; let other = 0;
  return list.map((l) => ({ ...l, color: l.eye === "left" || l.eye === "right"
    ? css(`--${l.eye}${seen[l.eye]++ % 2 ? "-light" : ""}`) : l.eye === "both" ? css("--both") : css(["--teal", "--pink", "--violet"][other++ % 3]) }));
}
function build() {
  panelsHost.replaceChildren(); charts = [];
  panels.forEach((id, i) => {
    const kind = kindOf(id), ls = colorLines(lines[id] || []);
    const c = { id, kind, lines: ls, canvas: h("canvas"), head: h("div", { class: "phead" }) };
    panelsHost.append(h("div", { class: "panel" }, c.head, c.canvas)); charts.push(c); head(c, i);
  });
  buildAdd();
}
function head(c, i) {
  const ax = axes[c.id] || {}, key = [];
  for (const l of c.lines) if (!key.some((k) => k.label === l.label)) key.push(l);   // a name once, e.g. two lines of Velocity
  const toggle = (label, text, on, fn, tip) => h("button", { class: "mini" + (on ? " on" : ""), textContent: text, title: tip, onclick: fn });
  c.head.replaceChildren(
    h("span", { class: "title", textContent: c.kind.title, title: c.kind.help || "" }), h("span", { class: "units", textContent: c.kind.units || "" }),
    h("span", { class: "key" }, key.map((l) => h("button", { class: hidden.has(l.label) ? "off" : "", title: "Hide or show on every panel", onclick: () => flip(l.label) },
      h("i", { style: { borderColor: l.color } }), l.label))),
    h("span", { class: "grow" }),
    toggle("range", "Range", ax.span != null, () => axis(c, "span"), "Keep the span shown: the middle follows the data"),
    toggle("zero", "Zero", ax.center != null, () => axis(c, "center"), "Keep the middle shown: the span fits the data"),
    ...(ax.span != null ? [h("button", { class: "mini", textContent: "−", title: "Zoom out", onclick: () => zoom(c, 1.5) }), h("button", { class: "mini", textContent: "+", title: "Zoom in", onclick: () => zoom(c, 1 / 1.5) })] : []),
    h("button", { class: "mini", textContent: "▲", disabled: i === 0, title: "Move up", onclick: () => move(i, -1) }),
    h("button", { class: "mini", textContent: "▼", disabled: i === panels.length - 1, title: "Move down", onclick: () => move(i, 1) }),
    h("button", { class: "mini", textContent: "✕", title: "Remove", onclick: () => setPanels(panels.filter((_, j) => j !== i)) }));
}
function flip(label) {
  hidden.has(label) ? hidden.delete(label) : hidden.add(label);
  localStorage.setItem(HIDDEN, JSON.stringify([...hidden]));
  charts.forEach((c, i) => head(c, i)); redraw();
}
function move(i, d) { const l = [...panels]; [l[i], l[i + d]] = [l[i + d], l[i]]; setPanels(l); }
function axis(c, part) {   // on: keep what is shown now; off: back to fitting the data
  const all = { ...axes }, a = { ...(all[c.id] || {}) }, v = lastView[c.id];
  if (a[part] != null) delete a[part]; else if (v) a[part] = part === "span" ? v.hi - v.lo : (v.hi + v.lo) / 2;
  Object.keys(a).length ? (all[c.id] = a) : delete all[c.id]; setAxes(all);
}
function zoom(c, f) { const all = { ...axes }; all[c.id] = { ...all[c.id], span: all[c.id].span * f }; setAxes(all); }

function buildAdd() {   // the kinds whose measure is being produced (an output by its ID needs the engine to name its lines: not yet)
  const kindItems = kinds.filter((k) => produced.includes(k.output) && !panels.includes(k.id)), others = [];
  const menu = h("div", { class: "addmenu", hidden: true },
    kindItems.map((k) => h("div", { class: "item", title: k.help, onclick: () => add(k.id) }, h("span", { textContent: k.title }), h("small", { textContent: k.units }))),
    others.length ? h("div", { class: "groupname", textContent: "Other outputs" }) : "",
    others.map((o) => h("div", { class: "item", onclick: () => add(o) }, h("span", { class: "mono", textContent: o }))));
  const add = (id) => { menu.hidden = true; setPanels([...panels, id]); };
  addHost.replaceChildren(menu, h("button", { textContent: "+ Add panel", disabled: !kindItems.length && !others.length,
    onclick: (e) => { e.stopPropagation(); menu.hidden = !menu.hidden; } }));
}
document.addEventListener("click", () => { const m = document.querySelector(".addmenu"); if (m) m.hidden = true; });

// ---- traces and events -----------------------------------------------------------------------------
async function poll() {
  if (S.tab === "monitor" && charts.length && !isIdle() && !document.hidden) {
    const cols = [...new Set(charts.flatMap((c) => c.lines.map((l) => l.column)))];
    try { traces = await rpc.call("traces.recent", { seconds: windowS + 1, max_points: 2000, columns: cols }); redraw(); }
    catch { /* the next poll tries again */ }
  }
  setTimeout(poll, 250);
}
const redraw = () => charts.forEach((c, i) => drawChart(c, i === charts.length - 1));

// The plot is in the set's time (time: the real time of each measurement, the mean of the cameras'), 0 being the newest row's. Each event carries
// its `time` in it: a saccade or blink from its start to its end (or, without a start in view, its duration back), one still going to the
// newest row, but a start whose end never came (the pupil was lost, the video looped) is dropped after a while; a mark from another program is a tick.
function collect(now) {
  const spans = [], ticks = [], open = [NaN, NaN, NaN, NaN];   // saccade L, R, blink L, R
  for (const ev of evs) {
    if (!(ev.time >= now - windowS - 2)) continue;   // not recent, or no time: not placed
    const saccade = ev.type?.startsWith("saccade_"), blink = ev.type?.startsWith("blink_");
    if (saccade || blink) {
      if (!ev.data || typeof ev.data !== "object") continue;
      const eye = ev.data.eye === "right" ? 1 : 0, slot = (blink ? 2 : 0) + eye;
      if (ev.type.endsWith("_start")) open[slot] = ev.time;
      else { spans.push({ t0: Number.isNaN(open[slot]) ? ev.time - (ev.data.duration_s || 0) : open[slot], t1: ev.time, blink, eye }); open[slot] = NaN; }
      continue;
    }
    if (["state", "settings", "command", "core"].includes(ev.source) || ev.source.includes(".")) continue;   // the engine's own bookkeeping, analysis steps
    ticks.push({ t: ev.time, text: ev.message });
  }
  open.forEach((t, i) => { if (!Number.isNaN(t) && now - t < (i >= 2 ? 2 : 0.5)) spans.push({ t0: t, t1: now, blink: i >= 2, eye: i % 2 }); });
  return { spans, ticks };
}

// Velocity is each eye's speed, from its position lines (the app does the same, by the panel's id).
function values(c, line) {
  const T = traces.time, col = (n) => traces.columns[n];
  if (c.id !== "velocity") return col(line.column) || [];
  const xy = c.lines.filter((l) => l.eye === line.eye).map((l) => col(l.column));
  if (xy.length < 2 || !xy[0] || !xy[1]) return [];
  return T.map((t, i) => (i && xy[0][i] != null && xy[0][i - 1] != null && xy[1][i] != null && xy[1][i - 1] != null && t > T[i - 1])
    ? Math.hypot(xy[0][i] - xy[0][i - 1], xy[1][i] - xy[1][i - 1]) / (t - T[i - 1]) : null);
}
function drawChart(c, bottom) {
  const cv = c.canvas, dpr = devicePixelRatio || 1, w = cv.clientWidth, hh = bottom ? 132 : 110;   // the bottom one is taller by the time axis
  if (cv.width !== Math.round(w * dpr) || cv.height !== hh * dpr) { cv.width = Math.round(w * dpr); cv.height = hh * dpr; cv.style.height = hh + "px"; cv.style.aspectRatio = "auto"; }
  const g = cv.getContext("2d"); g.setTransform(dpr, 0, 0, dpr, 0, 0); g.clearRect(0, 0, w, hh);
  if (!traces?.time?.length) return;
  const now = traces.time[traces.time.length - 1];   // the newest row's time: 0 on the axis
  if (!Number.isFinite(now)) return;
  const t0 = now - windowS, L = 44, plotH = bottom ? hh - 22 : hh;
  const X = (t) => L + ((t - t0) / windowS) * (w - L - 4);
  const shown = [...new Map(c.lines.filter((l) => !hidden.has(l.label)).map((l) => [`${c.id === "velocity" ? l.label : l.column}`, l])).values()];
  const ser = shown.map((l) => ({ l, y: values(c, l) }));
  const inView = (i) => traces.time[i] >= t0;
  const data = ser.flatMap(({ y }) => y.filter((v, i) => v != null && inView(i)));
  const ax = axes[c.id] || {};
  let lo, hi;
  if (data.length) {
    const sorted = [...data].sort((a, b) => a - b), median = sorted[sorted.length >> 1];
    let mid = ax.center, span = ax.span;
    if (span == null) {   // fits the data (around the fixed middle, if there is one)
      const dlo = sorted[0], dhi = sorted[sorted.length - 1];
      span = mid != null ? 2 * Math.max(Math.abs(dhi - mid), Math.abs(mid - dlo)) * 1.08 : (dhi - dlo) * 1.16;
    }
    if (mid == null) mid = ax.span != null ? median : (sorted[0] + sorted[sorted.length - 1]) / 2;
    if (!(span > 1e-9)) span = 2;
    lo = mid - span / 2; hi = mid + span / 2; lastView[c.id] = { lo, hi };
  } else if (lastView[c.id]) ({ lo, hi } = lastView[c.id]); else return;
  const Y = (v) => plotH - 4 - ((v - lo) / (hi - lo)) * (plotH - 10);
  g.font = "10px system-ui"; g.fillStyle = css("--mute"); g.strokeStyle = css("--line"); g.lineWidth = 1;
  const dec = Math.abs(hi - lo) < 10 ? 1 : 0;
  for (const v of [lo, (lo + hi) / 2, hi]) { g.beginPath(); g.moveTo(L, Y(v)); g.lineTo(w, Y(v)); g.stroke(); g.fillText(fmt(v, dec), 2, Y(v) + 3); }
  // Saccades and blinks as shaded spans, unless every line of that eye here is hidden; events as ticks.
  const { spans, ticks } = collect(now);
  const eyeShaded = [0, 1].map((e) => { const mine = c.lines.filter((l) => l.eye === (e ? "right" : "left")); return !mine.length || mine.some((l) => !hidden.has(l.label)); });
  for (const sp of spans) {
    if (!eyeShaded[sp.eye]) continue;
    const x0 = X(sp.t0), x1 = Math.max(x0 + 1, X(sp.t1));
    g.fillStyle = sp.blink ? "rgba(0,0,0,.35)" : "rgba(255,255,255,.07)"; g.fillRect(Math.max(L, x0), 0, x1 - Math.max(L, x0), plotH);
  }
  for (const tk of ticks) {
    const x = X(tk.t); if (x < L || x > w) continue;
    g.strokeStyle = "rgba(245,165,36,.7)"; g.beginPath(); g.moveTo(x, 0); g.lineTo(x, plotH); g.stroke();
    if (c === charts[0]) { g.fillStyle = "#f5a524"; g.fillText(tk.text, x + 4, 12); }
  }
  for (const { l, y } of ser) {
    g.strokeStyle = l.color; g.lineWidth = 1.4; g.beginPath(); let pen = false;
    y.forEach((v, i) => {
      if (v == null || !inView(i)) { pen = false; return; }
      pen ? g.lineTo(X(traces.time[i]), Y(v)) : g.moveTo(X(traces.time[i]), Y(v)); pen = true;
    });
    g.stroke();
  }
  if (bottom) {   // the time axis, labeled once, under the last panel: 0 is now
    g.fillStyle = css("--mute"); g.textAlign = "center";
    const step = windowS <= 2 ? 0.5 : windowS <= 5 ? 1 : 2;
    for (let s = 0; s <= windowS + 1e-9; s += step) g.fillText(s === windowS ? "0 s" : `−${fmt(windowS - s, step < 1 ? 1 : 0)}`, X(t0 + s), hh - 6);
    g.textAlign = "start";
  }
}
