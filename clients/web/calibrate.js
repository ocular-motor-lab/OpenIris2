// Calibrate (UI-SPEC 12): the procedures of the calibrations in use, run and stopped through the
// engine; the models in effect, with save, load, clear and a reset each; the gaze field with the
// targets and where the eyes look; the eyes small. The engine times a run (settling, collecting);
// this page shows the targets in a window of its own, as a remote interface does (ENGINE-SPEC 5.11).
// Not in this page: placing the eye model by hand, fitting from eye movements, the fixations of a
// file, the cameras' calibration.
import { S, rpc, bus, isIdle } from "./state.js";
import { h, fmt, css, toast, ask } from "./ui.js";
import { setImages } from "./images.js";
import { EyeImage } from "./eyeimage.js";
import { settingRow } from "./drawer.js";

let list = null, status = { active: false }, points = null, pointsKey = null, busy = false;
let camLine, procBox, optionsBox, progBox, resultBox, modelsBox, pathInput, fileNote, legend, field, thumbsHost, presentCheck;
const thumbs = {}, trail = { left: [], right: [], both: [] };
const card = (title, ...kids) => h("section", { class: "card" }, h("h2", {}, title), ...kids);

export function initCalibrate(el) {
  camLine = h("div", { class: "mute" }); procBox = h("div"); optionsBox = h("details", {}, h("summary", {}, "Options")); progBox = h("div"); resultBox = h("div", { class: "result" });
  presentCheck = h("input", { type: "checkbox", checked: true });
  modelsBox = h("div"); fileNote = h("div", { class: "mute" });
  pathInput = h("input", { type: "text", placeholder: "A calibration file on the engine's computer", title: "A path on the computer the engine runs on" });
  const files = h("div", { class: "pathrow" }, pathInput,
    h("button", { textContent: "Save", onclick: save }), h("button", { textContent: "Load", onclick: load }), h("button", { textContent: "Clear the calibration", onclick: () => models({}) }));
  legend = h("div", { class: "legend" }); field = h("canvas", { class: "field" }); thumbsHost = h("div", { class: "thumbs", style: { flexDirection: "row", marginTop: "10px" } });
  el.append(h("h2", {}, "Calibrate"), h("div", { class: "calcols" },
    h("div", { class: "stack-y" }, card("Cameras", camLine),
      card("Procedures", procBox, optionsBox, h("label", { class: "mute" }, presentCheck, " Show the targets in this window"), progBox, resultBox),
      card("Models in effect", modelsBox, files, fileNote)),
    card("Gaze", legend, field, thumbsHost)));
  bus.on("images", (m) => {
    if (S.tab !== "calibrate") return;
    for (const e of m.eyes || []) {
      if (!thumbs[e.eye]) { thumbs[e.eye] = new EyeImage(e.eye); thumbsHost.append(thumbs[e.eye].root); [...thumbsHost.children].sort((a, b) => (a.dataset.eye < b.dataset.eye ? 1 : -1)).forEach((n) => thumbsHost.append(n)); }
      thumbs[e.eye].update(e, m);
    }
  });
  bus.on("changed", (m) => { const t = m.topics || []; if (t.includes("calibration") || t.includes("steps")) loadList(); });
  bus.on("settings.loaded", options);
  addEventListener("keydown", (e) => { if (e.key === "Escape" && status.active && presenter.on) stopRun(); });
  document.addEventListener("fullscreenchange", () => { if (presenter.on && !document.fullscreenElement && status.active) stopRun(); });
  poll(); fieldLoop();
}

export function showCalibrate() {
  setImages({ rate: 5, format: "raw", eyes: ["left", "right"], sample: "full" });
  loadList().then(fetchPoints);
}

// ---- the engine's lists ---------------------------------------------------------------------------
async function loadList() {
  try { list = await rpc.call("calibration.list"); } catch (e) { procBox.textContent = e.message; return; }
  const known = [...new Set((list.cameras || []).map((c) => c.calibration))];
  camLine.textContent = known.length ? `Cameras: ${known.join(", ")}` : "";
  procedures(); options(); modelsList();
}
const targetsOf = (p) => p.targets?.length > 0;

function procedures() {
  const rows = [], other = [];
  for (const c of list.calibrations || []) {
    for (const p of c.procedures) {
      const hand = p.by_hand || p.refines;   // placing by hand, fitting from eye movements: not in this page
      const run1 = h("button", { class: p.id === "grid" ? "primary" : "", textContent: p.name, disabled: status.active || !p.ready || hand || busy,
        title: hand ? "Not in the web client yet" : p.ready ? "" : (p.why || "Not ready"), onclick: () => run(c, p) });
      const row = h("div", { class: "proc" }, run1, h("p", { textContent: p.description || "" }),
        !p.ready && !hand ? h("p", { class: "why", textContent: p.why || "Not ready" }) : "", hand ? h("p", { class: "why", textContent: "Not in the web client yet." }) : "");
      (hand ? other : rows).push(row);
    }
  }
  procBox.replaceChildren(...rows, ...(other.length ? [h("details", {}, h("summary", {}, "Other ways"), ...other)] : []));
}
function options() {   // where and how the targets go: the grid procedure's settings, and which eyes see them
  if (!list) return;
  const paths = new Set(["calibration.target_eyes", "rig.screen.distance", "rig.screen.width"]);
  for (const c of list.calibrations || []) for (const p of c.procedures) for (const k of ["amplitude_setting", "aspect_setting", "count_setting", "repeats_setting"]) if (p[k]) paths.add(p[k]);
  const rows = [...paths].map((p) => S.settings.get(p)).filter(Boolean).map((s) => settingRow(s));
  optionsBox.replaceChildren(h("summary", {}, "Options"), ...rows);
}

// ---- running ---------------------------------------------------------------------------------------
async function run(c, p) {
  if (presentCheck.checked && targetsOf(p)) presenter.open();   // from the click, so the browser lets it fill the screen
  busy = true;
  try { await rpc.call("calibration.start", { component: c.name, procedure: p.id }); } catch (e) { toast(e.message); presenter.close(); }
  busy = false; status = await rpc.call("calibration.status").catch(() => status); progress(); procedures(); bus.emit("calstatus");
}
export async function stopRun() {
  try { await rpc.call("calibration.stop", {}); } catch (e) { toast(e.message); }
  presenter.close(); status = await rpc.call("calibration.status").catch(() => status); progress(); procedures(); bus.emit("calstatus");
}
export const calibrating = () => !!status.active;
export async function runFirst() {   // the first calibration's first procedure that shows targets
  if (!list) await loadList();
  const c = (list?.calibrations || []).find((x) => x.procedures.some((p) => targetsOf(p) && p.ready));
  const p = c?.procedures.find((q) => targetsOf(q) && q.ready);
  return c && p ? run(c, p) : toast("Nothing to calibrate in this profile");
}

async function poll() {
  if (!isIdle()) {
    const was = status.active;
    try { status = await rpc.call("calibration.status"); } catch { /* the next poll tries again */ }
    if (was && !status.active) { await loadList(); fetchPoints(); }
    if (was !== !!status.active) { procedures(); bus.emit("calstatus"); }
    presenter.update(status); if (S.tab === "calibrate") { progress(); }
  } else if (status.active) { status = { active: false }; presenter.close(); }
  setTimeout(poll, 250);
}
function progress() {
  const s = status;
  if (s.active) {
    const seen = s.seen_by === "left" || s.seen_by === "right" ? ` · ${s.seen_by} eye` : "";
    const pass = s.passes > 1 ? `Pass ${s.pass + 1} of ${s.passes} · ` : "";
    progBox.replaceChildren(h("div", { textContent: s.targets > 0 ? `${pass}Target ${s.target + 1} of ${s.targets} · ${s.phase}${seen}` : `${s.name}: ${s.phase}` }),
      h("div", { class: "bar" }, h("i", { style: { width: `${Math.round((s.progress || 0) * 100)}%` } })), h("button", { textContent: "Stop", onclick: stopRun }));
    resultBox.replaceChildren();
  } else {
    progBox.replaceChildren();
    const r = s.result;
    resultBox.className = "result" + (r?.replaced ? " old" : "") + (r && !r.ok ? " bad" : "");
    // The headline is the estimate (PLUGINS-SPEC 8.8.6), what the calibration does on frames it was not fitted on; the fit's own error beside it, and
    // when it could not be estimated, why.
    const est = r?.ok ? r.estimate : null, estimated = !!est?.estimated;
    resultBox.replaceChildren(...(r ? [r.time ? h("div", { class: "mute", textContent: `${r.time}, ${r.procedure || ""}` }) : "", h("div", { textContent: estimated ? est.summary : r.message || "" }),
      estimated ? h("div", { class: "mute", textContent: `On its own targets: ${r.message || ""}` }) : est ? h("div", { class: "mute", textContent: `Not estimated: ${est.why}` }) : "",
      r.replaced ? h("div", { class: "mute", textContent: `No longer in effect: replaced by ${r.replaced}` }) : ""] : []));
  }
}

// ---- models ------------------------------------------------------------------------------------------
const title = (id) => { const t = id.split("/").pop().replace(/_/g, " "); return t[0].toUpperCase() + t.slice(1); };
// The eye model's second stage (PLUGINS-SPEC 8.5.3): its error on targets left out, beside the model's own error said above it, and when it
// was not fitted or adds more than its limit.
function secondStageText(stage) {
  if (!stage) return "";
  const held = [], trouble = [];
  let order = "";
  for (const k of ["left", "right"]) {
    const v = stage[k]; if (!v) continue;
    order = v.order;
    if (!v.applied) { trouble.push(`second stage (${v.order}) not applied on the ${k} eye: ${v.why}`); continue; }
    if (v.held_out_deg != null) held.push(`${k} ${fmt(v.held_out_deg, 2)}°`);
    if (v.large) trouble.push(`the second stage adds up to ${fmt(v.max_correction_deg, 2)}° on the ${k} eye: the model is wrong here`);
  }
  return [held.length && `second stage ${order}, on targets left out: ${held.join(", ")}`, ...trouble].filter(Boolean).join(" · ");
}
// The eye model's second stage after a fit (PLUGINS-SPEC 8.5.3), per eye from what the record holds: whether it is applied (or why not) and per target the model's
// error, the stage's on the targets it was fitted on and on the one left out, and what it adds there. Of the model in effect, so it stays while it is.
function secondStageTable(m) {
  const eyes = ["left", "right"].filter((k) => m.values?.[k]?.second_stage);
  if (m.id !== "oi/eye/model" || !eyes.length) return "";
  const deg = (v, d = 2) => (v === null || v === undefined ? "–" : `${fmt(v, d)}°`), sign = (v) => `${v >= 0 ? "+" : ""}${fmt(v, 2)}`;
  const blocks = eyes.map((k) => {
    const st = m.values[k].second_stage, name = `${k === "left" ? "Left" : "Right"} eye`, each = st.per_target || [];
    if (!each.length) return h("div", {}, h("div", { class: "warn", textContent: `${name} · ${st.order}: not applied: ${st.why}` }));
    const head = h("div", { class: st.applied ? "good" : "warn", textContent: `${name} · ${st.order}, penalty ${Number(st.lambda.toPrecision(3))} · ${st.applied ? "applied" : "not applied"}` });
    const row = (cells, cls = "") => h("tr", { class: cls }, cells.map((c, i) => (c && c.el) ? h(i ? "td" : "th", { class: c.cls, textContent: c.text }) : h(i ? "td" : "th", { textContent: c })));
    const rows = each.map((t) => {
      const worse = t.held_out_deg != null && t.held_out_deg > t.model_deg;   // left out, the stage did worse than the model alone
      return row([`${sign(t.h)}, ${sign(t.v)}°`, deg(t.model_deg), deg(t.fitted_deg), { el: true, cls: worse ? "warn" : "", text: deg(t.held_out_deg) }, `${sign(t.correction_h)}, ${sign(t.correction_v)}°`]);
    });
    const r = st.rms_deg || {};
    rows.push(row(["All, rms", deg(r.model), deg(r.fitted), deg(r.held_out), `up to ${deg(st.max_correction_deg)}`], "mute"));
    return h("div", {}, head, st.applied ? "" : h("small", { textContent: st.why }),
      h("small", { class: "mute", textContent: "Targets as this eye sees them (parallax: the center is not 0° for each eye); the center is shown again last, a target of its own." }),
      h("table", { class: "stage" }, h("tr", {}, ["Target", "Model's error", "Stage, fitted", "Stage, left out", "Adds (h, v)"].map((t) => h("th", { textContent: t }))), rows),
      st.large ? h("div", { class: "warn", textContent: `${name}: the model is wrong here: the stage adds up to ${deg(st.max_correction_deg)} in the range the targets covered.` }) : "");
  });
  return h("details", { open: true, class: "stagebox" }, h("summary", { textContent: "Second stage" }), blocks);
}
// The estimate of a model's error on frames it was not fitted on (PLUGINS-SPEC 8.8.6), of the model in effect: how it was made, a row per target (each eye's error
// there, and whether it was scored by extrapolation), the totals, and with passes each pass's.
function estimateTable(m) {
  const est = m.quality?.estimate; if (!est) return "";
  if (!est.estimated) return h("small", { class: "mute", textContent: `Error not estimated: ${est.why}` });
  const keys = ["left", "right", "both"].filter((k) => est.error_deg?.[k] !== undefined);
  const deg = (v) => (v === null || v === undefined ? "–" : `${fmt(v, 2)}°`), sign = (v) => `${v >= 0 ? "+" : ""}${fmt(v, 1)}`;
  const row = (cells, cls = "") => h("tr", { class: cls }, cells.map((c, i) => h(i ? "td" : "th", { textContent: c })));
  const rows = (est.per_target || []).map((t) => row([`${sign(t.h)}, ${sign(t.v)}°`, ...keys.map((k) => deg(t[`${k}_deg`])), t.extrapolated ? "extrapolated" : ""]));
  rows.push(row(["All, rms", ...keys.map((k) => deg(est.error_deg[k])), ""], "mute"), row(["Largest", ...keys.map((k) => deg(est.max_deg?.[k])), ""], "mute"));
  const passes = (est.per_pass || []).map((p) => `${p.pass + 1}: ${keys.map((k) => deg(p[`${k}_deg`])).join(", ")}`).join(" · ");
  return h("details", { open: true, class: "stagebox" }, h("summary", { textContent: "Estimated error" }),
    h("small", { class: "mute", textContent: `${est.label}.` }), est.note ? h("div", { class: "warn", textContent: est.note }) : "",
    h("small", { class: "mute", textContent: "Targets as shown, from between the eyes. Each is scored on the median of the frames collected there, against where that eye should look." }),
    h("table", { class: "stage" }, h("tr", {}, ["Target", ...keys, ""].map((t) => h("th", { textContent: t }))), rows),
    passes ? h("small", { class: "mute", textContent: `Each pass left out (${keys.join(", ")}): ${passes}` }) : "");
}
function modelsList() {
  const ms = list?.models || [];
  modelsBox.replaceChildren(...(ms.length ? ms.map((m) => {
    const e = m.quality?.error_deg;
    const q = e ? `on its own targets: ${["left", "right"].filter((k) => e[k] != null).map((k) => `${k} ${fmt(e[k], 2)}°`).join(", ")}` : m.source === "typed" ? "typed in" : "";
    const est = m.quality?.estimate?.estimated ? m.quality.estimate.summary : "";
    const stage = secondStageText(m.quality?.second_stage);
    return h("div", { class: "model" }, h("div", { class: "grow" }, h("div", { textContent: title(m.id) }),
      h("small", { textContent: [m.by, m.time && `at ${m.time}`, m.source].filter(Boolean).join(" · ") }), est ? h("small", { textContent: est }) : "", q ? h("small", { textContent: q }) : "",
      stage ? h("small", { textContent: stage }) : "", estimateTable(m), secondStageTable(m)),
      h("button", { class: "reset", textContent: "↺", title: "Forget this model", style: { display: "inline-block" }, onclick: () => models({ id: m.id }) }));
  }) : [h("div", { class: "mute", textContent: "No model in effect: uncalibrated." })]));
}
async function models(params) {
  try { await rpc.call("models.reset", params); points = null; await loadList(); } catch (e) { toast(e.message); }
}
async function save() {
  const file = pathInput.value.trim(); if (!file) return toast("Type the path of a file on the engine's computer");
  try { const r = await rpc.call("calibration.save", { file }); fileNote.textContent = `Saved ${r.models.length} models and ${r.runs.length} runs to ${r.file}`; } catch (e) { toast(e.message); }
}
async function load() {
  const file = pathInput.value.trim(); if (!file) return toast("Type the path of a file on the engine's computer");
  try {
    const c = await rpc.call("calibration.check", { file });
    let params = { file };
    if (c.problems?.length) {   // the steps in use can't use it: change to its steps, or not at all
      const body = h("div", {}, h("p", { textContent: "This calibration can't be used by the steps in use:" }), h("ul", {}, c.problems.map((d) => h("li", { textContent: typeof d === "string" ? d : JSON.stringify(d) }))));
      const buttons = [{ label: "Cancel", value: "no" }];
      if (isIdle()) buttons.push({ label: "Use its steps", value: "use", primary: true });
      const choice = await ask("Can't use it", body, buttons); if (!choice || choice === "no") return;
      params.pipeline = choice;
    }
    const r = await rpc.call("calibration.load", params); fileNote.textContent = `Loaded ${(r.models || c.models || []).length} models from ${file}${r.note ? ", " + r.note : ""}`; points = null; await loadList(); fetchPoints();
  } catch (e) { toast(e.message); }
}

// ---- the gaze field -------------------------------------------------------------------------------------
async function fetchPoints() {
  const key = list?.models?.map((m) => m.run || m.fitted_at).join();
  if (!key || key === pointsKey) return;
  try { points = (await rpc.call("calibration.points")).targets || null; pointsKey = key; } catch { points = null; }
}
const COLUMNS = ["left", "right"].flatMap((e) => [`${e}_gaze_angles_h`, `${e}_gaze_angles_v`]).concat(["gaze_conjugate_angles_h", "gaze_conjugate_angles_v"]);
async function fieldLoop() {
  if (S.tab === "calibrate" && !isIdle() && !document.hidden) {
    try {
      const t = await rpc.call("traces.recent", { seconds: 0.7, max_points: 80, columns: COLUMNS });
      for (const [k, h, v] of [["left", "left_gaze_angles_h", "left_gaze_angles_v"], ["right", "right_gaze_angles_h", "right_gaze_angles_v"], ["both", "gaze_conjugate_angles_h", "gaze_conjugate_angles_v"]]) {
        const a = t.columns?.[h] || [], b = t.columns?.[v] || [];
        trail[k] = a.map((x, i) => [x, b[i]]).filter(([x, y]) => x != null && y != null);
      }
    } catch { /* the next one */ }
    drawField();
  }
  setTimeout(fieldLoop, 100);
}
const screenMm = () => { const w = S.settings.get("rig.screen.width")?.value; return w > 0 ? w : innerWidth * 25.4 / 96; };   // 0: as the display reports it; a page can only say CSS pixels
function drawField() {
  const cv = field, dpr = devicePixelRatio || 1, w = cv.clientWidth, hh = cv.clientHeight || w * 0.75;
  if (cv.width !== Math.round(w * dpr) || cv.height !== Math.round(hh * dpr)) { cv.width = Math.round(w * dpr); cv.height = Math.round(hh * dpr); }
  const g = cv.getContext("2d"); g.setTransform(dpr, 0, 0, dpr, 0, 0); g.clearRect(0, 0, w, hh);
  const grid = (list?.calibrations || []).flatMap((c) => c.procedures).find((p) => p.targets?.length > 1);
  const all = (grid?.targets || []).concat(status.at ? [status.at] : []);
  const R = Math.max(15, Math.ceil(Math.max(0, ...all.flat().map(Math.abs)) * 1.4)), cx = w / 2, cy = hh / 2, k = Math.min(w, hh * 4 / 3) / (2 * R) * 0.95;
  const X = (x) => cx + x * k, Y = (y) => cy - y * k;
  g.strokeStyle = css("--line"); g.fillStyle = css("--mute"); g.font = "10px system-ui"; g.lineWidth = 1;
  g.beginPath(); g.moveTo(X(-R), Y(0)); g.lineTo(X(R), Y(0)); g.moveTo(X(0), Y(-R * 0.75)); g.lineTo(X(0), Y(R * 0.75)); g.stroke();
  for (const d of [-R / 2, R / 2]) { g.fillText(`${d}°`, X(d) - 8, Y(0) + 12); g.fillText(`${d}°`, X(0) + 4, Y(d) + 3); }
  const dist = S.settings.get("rig.screen.distance")?.value || 600, hx = Math.atan(screenMm() / 2 / dist) * 180 / Math.PI, hy = Math.atan(screenMm() / 2 * (innerHeight / innerWidth) / dist) * 180 / Math.PI;
  g.setLineDash([4, 4]); g.strokeRect(X(-hx), Y(hy), 2 * hx * k, 2 * hy * k); g.setLineDash([]);   // the screen, as this window shows it
  const calibrated = (list?.models || []).length > 0 && !status.result?.replaced;
  if (points && calibrated && !status.active) {   // every frame collected, where the fit puts it, at its target
    for (const t of points) for (const [key, eye] of [["left", "left"], ["right", "right"], ["both", "both"]]) {
      g.fillStyle = eye === "both" ? css("--both") : css(`--${eye}`);
      for (const q of t[key] || []) { g.globalAlpha = 0.5; g.beginPath(); g.arc(X(q[0]), Y(q[1]), 1.6, 0, 7); g.fill(); }
    }
    g.globalAlpha = 1;
  }
  for (const [tx, ty] of grid?.targets || []) {   // the targets as rings, the one shown filled
    const now = status.active && status.at && status.at[0] === tx && status.at[1] === ty;
    g.strokeStyle = css("--mute"); g.fillStyle = css("--accent"); g.beginPath(); g.arc(X(tx), Y(ty), 7, 0, 7); now ? g.fill() : g.stroke();
  }
  // The estimated error beside each target (PLUGINS-SPEC 8.8.6), of the calibration in effect: the larger eye's, from fits that left it out; a star where it was scored by extrapolation.
  const est = (list?.models || []).map((m) => m.quality?.estimate).find((e) => e?.estimated);
  if (est && !status.active) {
    g.font = "10px system-ui"; g.fillStyle = css("--mute"); g.textAlign = "center";
    for (const t of est.per_target || []) {
      const worst = Math.max(...["left_deg", "right_deg", "both_deg"].map((k) => t[k]).filter((v) => typeof v === "number"));
      if (Number.isFinite(worst)) g.fillText(`${fmt(worst, 2)}°${t.extrapolated ? "*" : ""}`, X(t.h), Y(t.v) + 19);
    }
    g.textAlign = "left";
    g.fillText(`Estimated error beside each target${est.per_target?.some((t) => t.extrapolated) ? "; * extrapolated" : ""}`, 8, hh - 8);
  }
  const shown = [];
  for (const eye of ["left", "right", "both"]) {
    const pts = trail[eye]; if (!pts.length) continue;
    const col = eye === "both" ? css("--both") : css(`--${eye}`); g.strokeStyle = col; g.fillStyle = col; g.lineWidth = 1.2; g.beginPath();
    pts.forEach(([x, y], i) => (i ? g.lineTo(X(x), Y(y)) : g.moveTo(X(x), Y(y)))); g.stroke();
    const [x, y] = pts[pts.length - 1]; g.beginPath(); g.arc(X(x), Y(y), 4, 0, 7); g.fill(); shown.push([eye, x, y, col]);
  }
  legend.replaceChildren(...["left", "right", "both"].map((eye) => {
    const s = shown.find((q) => q[0] === eye), col = eye === "both" ? css("--both") : css(`--${eye}`);
    return h("span", {}, h("i", { style: { background: col } }), eye, s ? h("span", { class: "mono mute", textContent: `  ${fmt(s[1], 1)}°, ${fmt(s[2], 1)}°` }) : "");
  }), ...(shown.length ? [] : [h("span", { class: "mute", textContent: "Not calibrated" })]));
}

// ---- the targets, in a window of this page ---------------------------------------------------------------
const presenter = {
  on: false, el: null, cv: null, since: 0, key: "", st: null,
  open() {
    if (!this.el) { this.cv = h("canvas"); this.el = h("div", { id: "presenter" }, this.cv); document.body.append(this.el); }
    this.on = true; this.el.classList.add("show"); this.since = performance.now();
    this.el.requestFullscreen?.().catch(() => {});   // where the browser doesn't allow it, the page's own window is covered
    requestAnimationFrame(() => this.draw());
  },
  close() { if (!this.on) return; this.on = false; this.el.classList.remove("show"); if (document.fullscreenElement) document.exitFullscreen().catch(() => {}); },
  update(st) {
    this.st = st;
    const key = `${st.target}/${st.phase}`; if (key !== this.key) { this.key = key; this.since = performance.now(); }
    if (this.on && !st.active) this.close();
  },
  draw() {
    if (!this.on) return;
    const cv = this.cv, dpr = devicePixelRatio || 1, w = innerWidth, hh = innerHeight, st = this.st || {};
    if (cv.width !== Math.round(w * dpr)) { cv.width = Math.round(w * dpr); cv.height = Math.round(hh * dpr); }
    const g = cv.getContext("2d"); g.setTransform(dpr, 0, 0, dpr, 0, 0);
    const lum = st.background ?? 0.5, bg = Math.round(lum * 255); g.fillStyle = `rgb(${bg},${bg},${bg})`; g.fillRect(0, 0, w, hh);
    const dark = lum > 0.6, outer = dark ? "#000" : "#fff", inner = dark ? "#fff" : "#000";
    if (st.active && st.at) {
      // Fick angles of the line of sight to the target: x = d tan h, y = d tan v / cos h, from the middle of the screen.
      const [ah, av] = st.at.map((d) => d * Math.PI / 180), dist = S.settings.get("rig.screen.distance")?.value || 600, mmpx = screenMm() / w;
      let x = w / 2 + (dist * Math.tan(ah)) / mmpx, y = hh / 2 - (dist * Math.tan(av) / Math.cos(ah)) / mmpx, off = false;
      if (x < 0 || x > w || y < 0 || y > hh) { off = true; x = Math.min(w, Math.max(0, x)); y = Math.min(hh, Math.max(0, y)); }
      const settle = 0.6, t = (performance.now() - this.since) / 1000, base = 22;
      const r = st.phase === "settling" ? base * (1 + 1.2 * Math.max(0, 1 - t / settle)) : base;   // shrinks on the way, holds while collecting
      g.fillStyle = outer; g.beginPath(); g.arc(x, y, r, 0, 7); g.fill(); g.fillStyle = inner; g.beginPath(); g.arc(x, y, base * 0.22, 0, 7); g.fill();
      g.fillStyle = dark ? "#000" : "#fff"; g.font = "13px system-ui";
      if (off) g.fillText(`Off the screen: ${st.at[0]}°, ${st.at[1]}°`, 16, 40);
      g.fillText("Esc stops", 16, hh - 16);
      if (!(S.settings.get("rig.screen.width")?.value > 0)) g.fillText("Screen width unknown (rig.screen.width): angles use this browser's pixel size", 16, 20);
    }
    requestAnimationFrame(() => this.draw());
  },
};
