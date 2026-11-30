// The side drawer: every setting (live), and the events.
import { rpc, S, bus } from "./state.js";
import { $, h, fmt, toast } from "./ui.js";

export function openDrawer(pane = "settings", filter = "") {
  $("drawer").hidden = false; showPane(pane);
  if (pane === "settings") { $("filter").value = filter; applyFilter(); }
}
function showPane(pane) {
  for (const b of document.querySelectorAll("[data-pane]")) b.classList.toggle("on", b.dataset.pane === pane);
  $("pane-settings").hidden = pane !== "settings"; $("pane-events").hidden = pane !== "events";
}

// ---- settings -----------------------------------------------------------------------------
const rank = { idle: 0, tracking: 1, recording: 2 };
// `live` says when a setting can change: idle only, while tracking, or even while recording.
const editable = (s) => !s.live || s.live === "recording" || (s.live === "tracking" && S.status.state !== "recording")
  || (s.live === "idle" && (S.status.state ?? "idle") === "idle");
function applyGating() { for (const s of S.settings.values()) for (const c of s.ctls || []) c.input.disabled = !editable(s); }

export async function loadSettings() {
  const d = await rpc.call("settings.describe");
  S.settings = new Map(d.settings.map((s) => [s.path, { ...s, ctls: [] }])); S.schema = d.schema;
  const adjust = new Set(S.profile.adjust || []), sections = new Map(), host = $("settings");
  for (const s of S.settings.values()) {
    const name = adjust.has(s.base) ? "Adjust" : s.path.split(".")[0];
    if (!sections.has(name)) sections.set(name, []);
    sections.get(name).push(s);
  }
  host.replaceChildren();
  for (const name of ["Adjust", ...[...sections.keys()].filter((k) => k !== "Adjust").sort()].filter((n) => sections.has(n))) {
    host.append(h("div", { class: "group", textContent: name }), ...sections.get(name).map((s) => settingRow(S.settings.get(s.path), { filterable: true })));
  }
  applyFilter(); applyGating(); bus.emit("settings.loaded");
}

// One control of a setting. The drawer has one for each setting; the Eyes tab has its own for the
// subject parameters: a setting keeps all its controls (s.ctls) and they follow its value together.
export function settingRow(s, { filterable = false, hover = null, showEye = false } = {}) {
  const num = s.type === "int" || s.type === "double", slider = num && !!s.range;
  const units = h("span", { class: "u", textContent: s.units || "" });
  let inp;
  if (s.type === "bool") inp = h("input", { type: "checkbox" });
  else if (s.type === "choice") inp = h("select", {}, s.choices.map((c) => h("option", { value: c, textContent: c })));
  else if (slider) inp = h("input", { type: "range", min: s.range[0], max: s.range[1], step: s.type === "int" ? 1 : (s.range[1] - s.range[0]) / 500 });
  else if (num) inp = h("input", { type: "number", step: s.type === "int" ? 1 : "any" });
  else inp = h("input", { type: "text" });
  const reset = h("button", { class: "reset", textContent: "↺", hidden: true, title: "Back to the profile's value", onclick: () => rpc.call("settings.reset", { path: s.path }).catch((e) => toast(e.message)) });
  const row = h("div", { class: "setting", title: s.help || "", "data-key": (s.path + " " + (s.label || "")).toLowerCase(),
    onmouseenter: () => hover?.(s), onmouseleave: () => hover?.(null) },
    h("label", { textContent: s.eye && (filterable || showEye) ? `${s.label} (${s.eye})` : (s.label || s.path) }), inp, units, reset);
  const ctl = { input: inp, row, units, reset, filterable }; s.ctls.push(ctl);
  const send = (v) => rpc.call("settings.set", { path: s.path, value: v }).catch((e) => { toast(e.message); showValue(s, s.value); });
  const read = () => s.type === "bool" ? inp.checked : num ? Number(inp.value) : inp.value;
  if (slider) {   // a dragged slider is one edit: only its start and final value are logged
    inp.onpointerdown = () => { S.editing.add(s.path); rpc.call("settings.begin_edit", { path: s.path }).catch(() => {}); };
    inp.oninput = () => { units.textContent = `${fmt(inp.value, s.type === "int" ? 0 : 2)} ${s.units || ""}`; send(Number(inp.value)); };
    inp.onchange = () => { S.editing.delete(s.path); rpc.call("settings.end_edit", { path: s.path }).catch(() => {}); };
  } else inp.onchange = () => send(read());
  inp.disabled = !editable(s);
  paint(s, ctl);
  return row;
}
function paint(s, c) {
  if (S.editing.has(s.path)) return;
  if (s.type === "bool") c.input.checked = !!s.value; else c.input.value = s.value ?? "";
  if (c.input.type === "range") c.units.textContent = `${fmt(s.value, s.type === "int" ? 0 : 2)} ${s.units || ""}`;
  const differs = s.value !== (s.profile ?? s.default);
  c.row.classList.toggle("changed", differs); c.reset.hidden = !differs;
}
function showValue(s, v) { s.value = v; for (const c of s.ctls) paint(s, c); }
function applyFilter() {
  const q = $("filter").value.trim().toLowerCase();
  for (const s of S.settings.values()) for (const c of s.ctls) if (c.filterable) c.row.style.display = !q || c.row.dataset.key.includes(q) ? "" : "none";
}

export function initDrawer() {
  $("filter").oninput = applyFilter;
  $("close-drawer").onclick = () => ($("drawer").hidden = true);
  for (const b of document.querySelectorAll("[data-pane]")) b.onclick = () => showPane(b.dataset.pane);
  bus.on("status", applyGating);
  bus.on("settings", (m) => {
    if (m.schema !== S.schema) { loadSettings(); return; }
    for (const [path, v] of Object.entries(m.values || {})) { const s = S.settings.get(path); if (s) showValue(s, v); }
  });
  bus.on("event", (e) => {
    const log = $("log"), stick = log.scrollTop + log.clientHeight >= log.scrollHeight - 4;
    log.append(h("div", { title: e.data ? JSON.stringify(e.data) : "" },
      h("span", { class: "t", textContent: fmt(e.host_time, 2) + "  " }), `${e.source}${e.type ? ":" + e.type : ""}  ${e.message}`));
    while (log.children.length > 300) log.firstChild.remove();
    if (stick) log.scrollTop = log.scrollHeight;
  });
}
