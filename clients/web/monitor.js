// Monitor (UI-SPEC 6): the eyes small on the left; on the right the trace panels, each with its
// key, its y axis (Range, Zero), up, down and remove, one time window, saccades and blinks shaded
// and other programs' events as ticks. The layout (the panels, their axes, the hidden lines) is this
// browser's own, kept in localStorage by profile: it starts as the profile's panels and is never
// written to the engine, so it never ends up in a profile.
import { S, rpc, bus, isIdle } from "./state.js";
import { h, fmt, css } from "./ui.js";
import { setImages } from "./images.js";
import { EyeImage } from "./eyeimage.js";

const WINDOWS = [2, 5, 10, 20], HISTORY = 60;   // the engine keeps 60 s of the live traces (kTraceHistorySeconds)
const HIDDEN = "openiris2.monitor_hidden", WINDOW = "openiris2.monitor_window";
let windowS = Number(localStorage.getItem(WINDOW)) || 10;
const hidden = new Set(JSON.parse(localStorage.getItem(HIDDEN) || "[]"));

let thumbsHost, panelsHost, addHost; const thumbs = {};
let offered = [], info = {}, panels = [], lines = {}, axes = {}, produced = [], profileLines = {};
// Paused (UI-SPEC 6.1, D592): the window [viewEnd - viewSpan, viewEnd] of the set time, dragged back and zoomed by the wheel; `origin` (the newest row's time
// when it was paused) is the axis's 0. Resume drops all of it.
let paused = false, origin = 0, viewEnd = 0, viewSpan = 10, pauseBtn, hint, asked = "";
const spanS = () => (paused ? viewSpan : windowS);
let charts = [], traces = null; const lastView = {}, evs = [];

export function initMonitor(el) {
  thumbsHost = h("div", { class: "thumbs" }); panelsHost = h("div"); addHost = h("div", { class: "addwrap" });
  const win = h("select", { title: "How much time the panels show", onchange: (e) => { windowS = Number(e.target.value); localStorage.setItem(WINDOW, windowS); viewSpan = windowS; redraw(); poll1(); } },
    WINDOWS.map((w) => h("option", { value: w, textContent: `${w} s`, selected: w === windowS })));
  pauseBtn = h("button", { title: "Freeze the panels; then drag to scroll back, the wheel zooms", onclick: () => setPaused(!paused) }, "Pause");
  hint = h("div", { class: "units", hidden: true, textContent: "Paused: drag to scroll back, the wheel zooms, double click for the window again. 0 is when it was paused." });
  el.append(h("h2", {}, "Monitor"), h("div", { class: "cols" }, thumbsHost,
    h("div", {}, h("div", { class: "toolbar" }, pauseBtn, "Time window", win), hint, panelsHost, addHost)));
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

function setPaused(on) {
  paused = on; pauseBtn.textContent = on ? "Resume" : "Pause"; pauseBtn.classList.toggle("on", on); hint.hidden = !on; asked = "";
  if (on) { origin = viewEnd = traces?.time?.length ? traces.time[traces.time.length - 1] : 0; viewSpan = windowS; }
  poll1();
}
// Dragging scrolls back in time and the wheel zooms the span (pausing a live plot first); a double click gives the window back.
function interact(c, cv) {
  const L = 44, geo = (e) => { const r = cv.getBoundingClientRect(); return { w: r.width, frac: Math.min(1, Math.max(0, (e.clientX - r.left - L) / Math.max(1, r.width - L - 4))) }; };
  const clamp = () => { viewEnd = Math.min(origin, Math.max(origin - HISTORY + viewSpan, viewEnd)); };
  let last = null;
  cv.addEventListener("pointerdown", (e) => { last = e.clientX; cv.setPointerCapture(e.pointerId); });
  cv.addEventListener("pointermove", (e) => {
    if (last == null) return;
    const dx = e.clientX - last; if (Math.abs(dx) < 1) return; last = e.clientX;
    if (!paused) { setPaused(true); return; }
    viewEnd -= dx / Math.max(1, geo(e).w - L - 4) * viewSpan; clamp(); poll1();
  });
  cv.addEventListener("pointerup", () => { last = null; });
  cv.addEventListener("dblclick", () => { if (paused) { viewSpan = windowS; clamp(); poll1(); } });
  cv.addEventListener("wheel", (e) => {
    e.preventDefault();
    if (!paused) setPaused(true);
    const { frac } = geo(e), at = viewEnd - viewSpan * (1 - frac);   // the time under the pointer stays put
    viewSpan = Math.min(HISTORY, Math.max(0.05, viewSpan * Math.pow(1.25, e.deltaY > 0 ? 1 : -1)));
    viewEnd = at + viewSpan * (1 - frac); clamp(); poll1();
  }, { passive: false });
}

// ---- what the engine says of the panels ------------------------------------------------------
const layoutKey = () => "openiris2.monitor_layout." + (S.profile.current || "");
const saveLayout = () => { localStorage.setItem(layoutKey(), JSON.stringify({ panels, axes })); build(); };
// The lines a panel plots, from the engine: its own for a panel in the profile, else the offered panel's. Titles, units and lines all come
// from the output definitions (D589), the same as the app's.
const linesOf = (id) => profileLines[id] || offered.find((o) => o.id === id)?.lines || [];
export async function loadPanels() {
  const [m, o] = await Promise.all([rpc.call("monitor.panels"), rpc.call("outputs.produced").catch(() => ({ outputs: [] }))]);
  produced = o.outputs || []; offered = m.offered || []; info = m.info || {}; profileLines = m.lines || {};
  let mine = null; try { mine = JSON.parse(localStorage.getItem(layoutKey())); } catch { /* none kept */ }
  panels = (mine?.panels || m.panels || []).filter((id) => infoOf(id)); axes = mine?.axes || (mine ? {} : m.axes || {});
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
const infoOf = (id) => info[id] || offered.find((o) => o.id === id);

// Colors say whose a line is: an eye's own (its second number lighter), both eyes white, every
// other line teal, pink and violet in turn.
function colorLines(list) {
  const seen = { left: 0, right: 0 }; let other = 0;
  return list.map((l) => ({ ...l, color: l.eye === "left" || l.eye === "right"
    ? css(`--${l.eye}${seen[l.eye]++ % 2 ? "-light" : ""}`) : l.eye === "both" ? css("--both") : css(["--teal", "--pink", "--violet"][other++ % 3]) }));
}
function build() {
  panelsHost.replaceChildren(); charts = [];
  // Positions in the image's pixels: degrees need a calibration (a one-point one is enough).
  if (!produced.includes("oi/eye/angles") && panels.some((id) => infoOf(id)?.units === "px"))
    panelsHost.append(h("div", { class: "units", textContent: "In image pixels. A one-point calibration is enough to get a rough approximation in degrees." }));
  panels.forEach((id, i) => {
    const kind = infoOf(id), ls = colorLines(lines[id] || []);
    const c = { id, kind, lines: ls, canvas: h("canvas"), head: h("div", { class: "phead" }) };
    interact(c, c.canvas);
    panelsHost.append(h("div", { class: "panel" }, c.head, c.canvas)); charts.push(c); head(c, i);
  });
  buildAdd();
}
function head(c, i) {
  const ax = axes[c.id] || {}, key = [];
  for (const l of c.lines) if (!key.some((k) => k.label === l.label)) key.push(l);   // a name once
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

function buildAdd() {   // what the outputs being produced offer, grouped by the family they are measured in
  const items = offered.filter((o) => !panels.includes(o.id)), groups = [...new Set(items.map((o) => o.group))];
  const menu = h("div", { class: "addmenu", hidden: true }, groups.flatMap((g) => [
    h("div", { class: "groupname", textContent: g }),
    ...items.filter((o) => o.group === g).map((o) => h("div", { class: "item", title: o.help, onclick: () => add(o.id) }, h("span", { textContent: o.title }), h("small", { textContent: o.units })))]));
  const add = (id) => { menu.hidden = true; setPanels([...panels, id]); };
  addHost.replaceChildren(menu, h("button", { textContent: "+ Add panel", disabled: !items.length,
    onclick: (e) => { e.stopPropagation(); menu.hidden = !menu.hidden; } }));
}
document.addEventListener("click", () => { const m = document.querySelector(".addmenu"); if (m) m.hidden = true; });

// ---- traces and events -----------------------------------------------------------------------------
async function fetchTraces() {
  const cols = [...new Set(charts.flatMap((c) => c.lines.map((l) => l.column)))];
  const body = paused ? { from: viewEnd - viewSpan, until: viewEnd, max_points: 2000, columns: cols } : { seconds: windowS + 1, max_points: 2000, columns: cols };
  const key = paused ? JSON.stringify(body) : "";
  if (paused && key === asked) return;   // the same window as the last time: nothing new while paused
  asked = key;
  try { traces = await rpc.call("traces.recent", body); redraw(); }
  catch { asked = ""; /* the next poll tries again */ }
}
const poll1 = () => { if (S.tab === "monitor" && charts.length && !isIdle()) fetchTraces(); };
async function poll() {
  if (S.tab === "monitor" && charts.length && !isIdle() && !document.hidden) await fetchTraces();
  setTimeout(poll, 250);
}
const redraw = () => charts.forEach((c, i) => drawChart(c, i === charts.length - 1));

// The plot is in the set's time (time: the real time of each measurement, the mean of the cameras'), 0 being the newest row's. Each event carries
// its `time` in it: a saccade or blink from its start to its end (or, without a start in view, its duration back), one still going to the
// newest row, but a start whose end never came (the pupil was lost, the video looped) is dropped after a while; a mark from another program is a tick.
function collect(now) {
  const spans = [], ticks = [], open = [NaN, NaN, NaN, NaN];   // saccade L, R, blink L, R
  for (const ev of evs) {
    if (!(ev.time >= (paused ? viewEnd - viewSpan : now - windowS) - 2)) continue;   // not recent, or no time: not placed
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

const values = (c, line) => traces.columns[line.column] || [];
function drawChart(c, bottom) {
  const cv = c.canvas, dpr = devicePixelRatio || 1, w = cv.clientWidth, hh = bottom ? 132 : 110;   // the bottom one is taller by the time axis
  if (cv.width !== Math.round(w * dpr) || cv.height !== hh * dpr) { cv.width = Math.round(w * dpr); cv.height = hh * dpr; cv.style.height = hh + "px"; cv.style.aspectRatio = "auto"; }
  const g = cv.getContext("2d"); g.setTransform(dpr, 0, 0, dpr, 0, 0); g.clearRect(0, 0, w, hh);
  if (!traces?.time?.length) return;
  const now = paused ? origin : traces.time[traces.time.length - 1];   // the newest row's time (paused: when it was paused): 0 on the axis
  if (!Number.isFinite(now)) return;
  const span = spanS(), t0 = paused ? viewEnd - viewSpan : now - windowS, L = 44, plotH = bottom ? hh - 22 : hh;
  const X = (t) => L + ((t - t0) / span) * (w - L - 4);
  const shown = [...new Map(c.lines.filter((l) => !hidden.has(l.label)).map((l) => [l.column, l])).values()];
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
  } else if (lastView[c.id]) ({ lo, hi } = lastView[c.id]);
  else {   // nothing to draw: say why (not when every line is hidden, but has data)
    if (c.lines.some((l) => values(c, l).some((v) => v != null))) return;
    g.fillStyle = css("--mute"); g.font = "11px system-ui";
    const why = !c.lines.length ? `No step produces ${c.kind.title}.` : "No data yet.";
    g.fillText(c.id.startsWith("oi/eye/angles") && c.lines.length ? why + " A one-point calibration is enough to get a rough approximation in degrees." : why, 12, 18);
    return;
  }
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
    const step = span <= 2 ? 0.5 : span <= 5 ? 1 : span <= 10 ? 2 : span <= 20 ? 5 : span <= 40 ? 10 : 15, end = t0 + span - now;   // end: 0, or before it
    for (let v = Math.ceil((end - span) / step) * step; v <= end + 1e-9; v += step) g.fillText(Math.abs(v) < 1e-9 ? "0 s" : `−${fmt(-v, step < 1 ? 1 : 0)}`, X(now + v), hh - 6);
    g.textAlign = "start";
  }
}
