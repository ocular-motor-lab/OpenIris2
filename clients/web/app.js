import { Rpc } from "./rpc.js";

const $ = (id) => document.getElementById(id);
const rpc = new Rpc(`ws://${location.host}/rpc`);
const S = { status: {}, settings: new Map(), adjust: [], panels: [], kinds: [], axes: {}, editing: new Set(), calibrationFetch: 0 };
const WINDOW_S = 10;

// ---- small helpers ------------------------------------------------------------------------
const fmt = (v, d = 1) => (v === null || v === undefined || Number.isNaN(v)) ? "–" : Number(v).toFixed(d);
function banner(text) {
  const b = $("banner"); b.textContent = text; b.classList.add("show");
  clearTimeout(banner.t); banner.t = setTimeout(() => b.classList.remove("show"), 6000);
}
const guard = (p) => p.catch((e) => { banner(e.message); throw e; });
const color = (eye) => eye === "left" ? "var(--left)" : eye === "right" ? "var(--right)" : "var(--ink)";
const cssVar = (name) => getComputedStyle(document.documentElement).getPropertyValue(name).trim();

// ---- connection ---------------------------------------------------------------------------
rpc.onclose = (why) => {
  $("dot").classList.remove("on"); $("conn").textContent = why || "disconnected"; $("toggle").disabled = $("load").disabled = true;
  setTimeout(start, 2000);
};

async function start() {
  try { await rpc.connect(); } catch { $("conn").textContent = "no bridge; retrying…"; return setTimeout(start, 2000); }
  const hello = await rpc.call("remote.hello", { client: "openiris2-web", role: "interface" });
  $("dot").classList.add("on"); $("conn").textContent = `${hello.host} · ${hello.openiris.version ?? hello.openiris}`;
  await rpc.call("remote.subscribe", { events: true, settings: true, changes: true, status: 4,
                                       images: { rate: 5, format: "raw" } });
  await Promise.all([loadProfiles(), loadProfileState(), loadSettings(), loadCalibration()]);
  $("load").disabled = false; updateState();
}

// ---- status -------------------------------------------------------------------------------
rpc.on("status", (s) => { S.status = s; updateState(); });
function updateState() {
  const s = S.status, st = s.state || "–";
  const badge = $("state"); badge.textContent = st; badge.className = "badge " + st;
  const idle = st === "idle";
  $("toggle").disabled = !s.state; $("toggle").textContent = idle ? "Start tracking" : "Stop tracking";
  $("toggle").dataset.act = idle ? "tracking.start" : "tracking.stop";
  const lat = s.latency_ms || {};
  $("stats").innerHTML = `<span>Rate <b>${fmt(s.live_rate_hz, 0)} Hz</b></span>`
    + `<span>Latency <b>${fmt(lat.median, 2)}</b> ms (p99 ${fmt(lat.p99, 2)})</span>`
    + `<span>Frames <b>${s.live_processed ?? "–"}</b></span><span>Source <b>${s.source ?? "–"}</b></span>`
    + `<span>Clients <b>${s.clients ?? "–"}</b></span>` + (s.recording ? `<span><b style="color:var(--bad)">● recording</b></span>` : "")
    + (s.error ? `<span style="color:var(--bad)">${s.error}</span>` : "");
  applyGating();
}
$("toggle").onclick = () => guard(rpc.call($("toggle").dataset.act, {}));

// ---- profiles -----------------------------------------------------------------------------
async function loadProfiles() {
  const list = await rpc.call("profile.list"), sel = $("profiles"), now = (await rpc.call("profile.status")).current;
  sel.replaceChildren(...list.map((p) => Object.assign(document.createElement("option"), { value: p.name, textContent: p.name, title: p.description, selected: p.name === now })));
}
$("load").onclick = async () => {
  try { const r = await rpc.call("profile.load", { name: $("profiles").value }); if (r.problems?.length) banner(r.problems.join("; ")); }
  catch (e) { banner(e.message); }
};
async function loadProfileState() {
  const [p, m] = await Promise.all([rpc.call("profile.status"), rpc.call("monitor.panels")]);
  S.adjust = p.adjust || []; S.panels = p.monitor_panels || []; S.kinds = m.kinds || []; S.axes = m.axes || {};
  if (p.current) [...$("profiles").options].forEach((o) => (o.selected = o.value === p.current));
  buildMonitor();
}

// ---- monitor ------------------------------------------------------------------------------
function panelLines(kind) {
  return kind.lines.flatMap((l) => (l.eye === "" ? ["left", "right"] : [l.eye]).map((eye) => ({
    column: l.column.replace("{eye}", eye), eye, label: l.label || (l.eye === "" ? eye : "") })));
}
function buildMonitor() {
  const host = $("monitor"); host.replaceChildren(); S.charts = [];
  for (const id of S.panels) {
    const kind = S.kinds.find((k) => k.id === id) || { id, title: id, units: "", lines: [{ column: id, eye: "", label: "" }] };
    const canvas = document.createElement("canvas"), head = document.createElement("small");
    head.textContent = `${kind.title}${kind.units ? " (" + kind.units + ")" : ""}`;
    const div = document.createElement("div"); div.className = "panel"; div.append(head, canvas); host.append(div);
    S.charts.push({ kind, canvas, lines: panelLines(kind) });
  }
}
async function pollTraces() {
  if (S.charts?.length && S.status.state && S.status.state !== "idle" && !document.hidden) {
    const cols = [...new Set(S.charts.flatMap((c) => c.lines.map((l) => l.column)))];
    try {
      const t = await rpc.call("traces.recent", { max_points: 800, columns: cols });
      for (const c of S.charts) drawChart(c, t);
    } catch { /* the next poll tries again */ }
  }
  setTimeout(pollTraces, 250);
}
function series(c, line, t) {
  if (c.kind.id === "velocity") {  // speed from the position columns: one line per eye
    const x = t.columns[`${line.eye}_pupil_center_x`], y = t.columns[`${line.eye}_pupil_center_y`];
    if (!x || !y) return [];
    return t.t.map((tt, i) => (i && x[i] != null && x[i - 1] != null && y[i] != null && y[i - 1] != null && tt > t.t[i - 1])
      ? Math.hypot(x[i] - x[i - 1], y[i] - y[i - 1]) / (tt - t.t[i - 1]) : null);
  }
  return t.columns[line.column] || [];
}
function drawChart(c, t) {
  const cv = c.canvas, dpr = devicePixelRatio || 1, w = cv.clientWidth, h = 110;
  if (cv.width !== w * dpr || cv.height !== h * dpr) { cv.width = w * dpr; cv.height = h * dpr; cv.style.height = h + "px"; }
  const g = cv.getContext("2d"); g.setTransform(dpr, 0, 0, dpr, 0, 0); g.clearRect(0, 0, w, h);
  if (!t || !t.t || !t.t.length) return;
  const tmax = t.t[t.t.length - 1], tmin = tmax - WINDOW_S;
  const lines = (c.kind.id === "velocity" ? ["left", "right"].map((e) => ({ eye: e, column: e })) : c.lines).map((l) => ({ l, y: series(c, l, t) }));
  let lo = Infinity, hi = -Infinity;
  for (const { y } of lines) y.forEach((v, i) => { if (v != null && t.t[i] >= tmin) { lo = Math.min(lo, v); hi = Math.max(hi, v); } });
  if (!isFinite(lo)) return;
  const ax = S.axes[c.kind.id];
  if (ax?.span) { const mid = ax.center ?? (lo + hi) / 2; lo = mid - ax.span / 2; hi = mid + ax.span / 2; }
  else if (hi - lo < 1e-9) { lo -= 1; hi += 1; } else { const p = (hi - lo) * 0.08; lo -= p; hi += p; }
  const X = (tt) => ((tt - tmin) / WINDOW_S) * (w - 40) + 38, Y = (v) => h - 4 - ((v - lo) / (hi - lo)) * (h - 10);
  g.font = "10px system-ui"; g.fillStyle = cssVar("--mute"); g.strokeStyle = cssVar("--line"); g.lineWidth = 1;
  for (const v of [lo, (lo + hi) / 2, hi]) { g.beginPath(); g.moveTo(38, Y(v)); g.lineTo(w, Y(v)); g.stroke(); g.fillText(fmt(v, Math.abs(hi - lo) < 10 ? 1 : 0), 2, Y(v) + 3); }
  for (const { l, y } of lines) {
    g.strokeStyle = l.eye === "left" ? cssVar("--left") : l.eye === "right" ? cssVar("--right") : cssVar("--ink");
    g.lineWidth = 1.4; g.beginPath(); let pen = false;
    y.forEach((v, i) => {
      if (v == null || t.t[i] < tmin) { pen = false; return; }
      pen ? g.lineTo(X(t.t[i]), Y(v)) : g.moveTo(X(t.t[i]), Y(v)); pen = true;
    });
    g.stroke();
  }
}

// ---- eye images ---------------------------------------------------------------------------
const eyeCanvas = {};
rpc.on("images", (m) => {
  for (const e of m.eyes || []) {
    let cv = eyeCanvas[e.eye];
    if (!cv) {
      cv = eyeCanvas[e.eye] = document.createElement("canvas");
      const fig = document.createElement("figure"), cap = document.createElement("figcaption");
      cap.textContent = e.eye; fig.append(cv, cap); $("eyes").append(fig);
      [...$("eyes").children].sort((a, b) => a.textContent < b.textContent ? -1 : 1).forEach((n) => $("eyes").append(n));
    }
    const bin = atob(e.data), img = new ImageData(e.columns, e.rows), n = e.columns * e.rows;
    for (let i = 0; i < n; i++) { const v = bin.charCodeAt(i); img.data.set([v, v, v, 255], i * 4); }
    cv.width = e.columns; cv.height = e.rows;
    const g = cv.getContext("2d"); g.putImageData(img, 0, 0);
    const sx = m.sample?.[`${e.eye}_pupil_center_x`], sy = m.sample?.[`${e.eye}_pupil_center_y`];
    if (sx != null && sy != null) {  // a coordinate names a pixel's center
      const px = (sx - e.x) / e.step + 0.5, py = (sy - e.y) / e.step + 0.5;
      g.strokeStyle = "#ff3b30"; g.lineWidth = 1; g.beginPath();
      g.moveTo(px - 6, py); g.lineTo(px + 6, py); g.moveTo(px, py - 6); g.lineTo(px, py + 6); g.stroke();
    }
  }
});

// ---- settings -----------------------------------------------------------------------------
const rank = { idle: 0, tracking: 1, recording: 2 };
const editable = (s) => (rank[S.status.state] ?? 0) >= 0 && (s.live === "recording" || (s.live === "tracking" && S.status.state !== "recording") || (s.live === "idle" && S.status.state === "idle") || !s.live);
function applyGating() { for (const [path, s] of S.settings) { const inp = s.input; if (inp) inp.disabled = !editable(s); } }

async function loadSettings() {
  const d = await rpc.call("settings.describe");
  S.settings = new Map(d.settings.map((s) => [s.path, s])); S.schema = d.schema;
  const host = $("settings"); host.replaceChildren();
  const adjust = new Set(S.adjust);
  const sections = new Map();
  for (const s of d.settings) {
    const name = adjust.has(s.base) ? "Adjust" : s.path.split(".")[0];
    if (!sections.has(name)) sections.set(name, []);
    sections.get(name).push(s);
  }
  const order = ["Adjust", ...[...sections.keys()].filter((k) => k !== "Adjust").sort()];
  for (const name of order.filter((n) => sections.has(n))) {
    const head = Object.assign(document.createElement("div"), { className: "group", textContent: name });
    host.append(head);
    for (const s of sections.get(name)) host.append(settingRow(s));
  }
  applyFilter(); applyGating();
}
function settingRow(s) {
  const row = document.createElement("div"); row.className = "setting"; row.title = s.help || ""; row.dataset.key = (s.path + " " + (s.label || "")).toLowerCase();
  const label = document.createElement("label"); label.textContent = s.eye ? `${s.label} (${s.eye})` : (s.label || s.path);
  const units = document.createElement("span"); units.className = "u"; units.textContent = s.units || "";
  let inp, slider = false;
  const num = s.type === "int" || s.type === "double";
  if (s.type === "bool") { inp = Object.assign(document.createElement("input"), { type: "checkbox" }); }
  else if (s.type === "choice") { inp = document.createElement("select"); for (const c of s.choices) inp.append(Object.assign(document.createElement("option"), { value: c, textContent: c })); }
  else if (num && s.range) { slider = true; inp = Object.assign(document.createElement("input"), { type: "range", min: s.range[0], max: s.range[1], step: s.type === "int" ? 1 : (s.range[1] - s.range[0]) / 500 }); }
  else if (num) { inp = Object.assign(document.createElement("input"), { type: "number", step: s.type === "int" ? 1 : "any" }); }
  else { inp = Object.assign(document.createElement("input"), { type: "text" }); }
  s.input = inp; s.row = row; s.units_el = units; s.label_el = label;
  const send = (v) => rpc.call("settings.set", { path: s.path, value: v }).catch((e) => { banner(e.message); showValue(s, s.value); });
  const read = () => s.type === "bool" ? inp.checked : num ? Number(inp.value) : inp.value;
  if (slider) {
    inp.onpointerdown = () => { S.editing.add(s.path); rpc.call("settings.begin_edit", { path: s.path }).catch(() => {}); };
    inp.oninput = () => { units.textContent = `${fmt(inp.value, s.type === "int" ? 0 : 2)} ${s.units || ""}`; send(Number(inp.value)); };
    inp.onchange = () => { S.editing.delete(s.path); rpc.call("settings.end_edit", { path: s.path }).catch(() => {}); };
  } else inp.onchange = () => send(read());
  row.append(label, inp, units); showValue(s, s.value);
  return row;
}
function showValue(s, v) {
  s.value = v; if (!s.input || S.editing.has(s.path)) return;
  if (s.type === "bool") s.input.checked = !!v; else s.input.value = v ?? "";
  if (s.input.type === "range") s.units_el.textContent = `${fmt(v, s.type === "int" ? 0 : 2)} ${s.units || ""}`;
  s.row.classList.toggle("changed", s.profile !== undefined && s.profile !== null ? v !== s.profile : v !== s.default);
}
function applyFilter() {
  const q = $("filter").value.trim().toLowerCase();
  for (const s of S.settings.values()) s.row.style.display = !q || s.row.dataset.key.includes(q) ? "" : "none";
}
$("filter").oninput = applyFilter;
rpc.on("settings", (m) => {
  if (m.schema !== S.schema) { loadSettings(); return; }
  for (const [path, v] of Object.entries(m.values || {})) { const s = S.settings.get(path); if (s) showValue(s, v); }
});

// ---- events, calibration, changes ---------------------------------------------------------
rpc.on("event", (e) => {
  const log = $("log"), d = document.createElement("div"), t = document.createElement("span");
  t.className = "t"; t.textContent = fmt(e.time, 2) + "  ";
  d.append(t, `${e.source}${e.type ? ":" + e.type : ""}  ${e.message}`); d.title = e.data ? JSON.stringify(e.data) : "";
  const stick = log.scrollTop + log.clientHeight >= log.scrollHeight - 4;
  log.append(d); while (log.children.length > 300) log.firstChild.remove();
  if (stick) log.scrollTop = log.scrollHeight;
});
async function loadCalibration() {
  try {
    const c = await rpc.call("calibration.status");
    $("calibration").textContent = c && Object.keys(c).length ? JSON.stringify(c) : "No calibration running.";
  } catch (e) { $("calibration").textContent = e.message; }
}
rpc.on("changed", (m) => {
  const topics = m.topics || [];
  if (topics.includes("calibration")) loadCalibration();
  if (topics.some((x) => ["profile", "steps", "source", "plugins.on"].includes(x))) loadProfileState().then(loadSettings);
  if (topics.some((x) => ["profile", "plugins.on"].includes(x))) loadProfiles();
});

start(); pollTraces();
