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
function applyGating() { for (const s of S.settings.values()) if (s.input) s.input.disabled = !editable(s); }

export async function loadSettings() {
  const d = await rpc.call("settings.describe");
  S.settings = new Map(d.settings.map((s) => [s.path, s])); S.schema = d.schema;
  const adjust = new Set(S.profile.adjust || []), sections = new Map(), host = $("settings");
  for (const s of d.settings) {
    const name = adjust.has(s.base) ? "Adjust" : s.path.split(".")[0];
    if (!sections.has(name)) sections.set(name, []);
    sections.get(name).push(s);
  }
  host.replaceChildren();
  for (const name of ["Adjust", ...[...sections.keys()].filter((k) => k !== "Adjust").sort()].filter((n) => sections.has(n))) {
    host.append(h("div", { class: "group", textContent: name }), ...sections.get(name).map(settingRow));
  }
  applyFilter(); applyGating();
}

function settingRow(s) {
  const num = s.type === "int" || s.type === "double", slider = num && !!s.range;
  const units = h("span", { class: "u", textContent: s.units || "" });
  let inp;
  if (s.type === "bool") inp = h("input", { type: "checkbox" });
  else if (s.type === "choice") inp = h("select", {}, s.choices.map((c) => h("option", { value: c, textContent: c })));
  else if (slider) inp = h("input", { type: "range", min: s.range[0], max: s.range[1], step: s.type === "int" ? 1 : (s.range[1] - s.range[0]) / 500 });
  else if (num) inp = h("input", { type: "number", step: s.type === "int" ? 1 : "any" });
  else inp = h("input", { type: "text" });
  const row = h("div", { class: "setting", title: s["help"] || "", "data-key": (s.path + " " + (s.label || "")).toLowerCase() },
    h("label", { textContent: s.eye ? `${s.label} (${s.eye})` : (s.label || s.path) }), inp, units);
  Object.assign(s, { input: inp, row, units_el: units });
  const send = (v) => rpc.call("settings.set", { path: s.path, value: v }).catch((e) => { toast(e.message); showValue(s, s.value); });
  const read = () => s.type === "bool" ? inp.checked : num ? Number(inp.value) : inp.value;
  if (slider) {   // a dragged slider is one edit: only its start and final value are logged
    inp.onpointerdown = () => { S.editing.add(s.path); rpc.call("settings.begin_edit", { path: s.path }).catch(() => {}); };
    inp.oninput = () => { units.textContent = `${fmt(inp.value, s.type === "int" ? 0 : 2)} ${s.units || ""}`; send(Number(inp.value)); };
    inp.onchange = () => { S.editing.delete(s.path); rpc.call("settings.end_edit", { path: s.path }).catch(() => {}); };
  } else inp.onchange = () => send(read());
  showValue(s, s.value);
  return row;
}
function showValue(s, v) {
  s.value = v; if (!s.input || S.editing.has(s.path)) return;
  if (s.type === "bool") s.input.checked = !!v; else s.input.value = v ?? "";
  if (s.input.type === "range") s.units_el.textContent = `${fmt(v, s.type === "int" ? 0 : 2)} ${s.units || ""}`;
  s.row.classList.toggle("changed", s.profile != null ? v !== s.profile : v !== s.default);
}
function applyFilter() {
  const q = $("filter").value.trim().toLowerCase();
  for (const s of S.settings.values()) if (s.row) s.row.style.display = !q || s.row.dataset.key.includes(q) ? "" : "none";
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
      h("span", { class: "t", textContent: fmt(e.time, 2) + "  " }), `${e.source}${e.type ? ":" + e.type : ""}  ${e.message}`));
    while (log.children.length > 300) log.firstChild.remove();
    if (stick) log.scrollTop = log.scrollHeight;
  });
}
