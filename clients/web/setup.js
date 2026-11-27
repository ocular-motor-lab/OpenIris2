// Setup, shown while idle: the profile (one dropdown, New, Copy, Edit), its source, and Start.
import { S, rpc, bus } from "./state.js";
import { $, h, ask, toast } from "./ui.js";
import { openDrawer } from "./drawer.js";
import { loadMarks } from "./sample.js";

const KEY = "openiris2.profile_starts";   // starts by profile name, on this browser
const starts = () => JSON.parse(localStorage.getItem(KEY) || "{}");
export function countStart() {
  const c = starts(), n = S.profile.current; if (!n) return;
  c[n] = (c[n] || 0) + 1; localStorage.setItem(KEY, JSON.stringify(c));
}

let card, picker, menu, search, list, lastState, query = "", allOpen = false, menuOpen = false;
const entry = (name) => S.profiles.find((p) => p.name === name);
const current = () => S.profile.current;

export function initSetup(el) {
  picker = h("button", { onclick: (e) => { e.stopPropagation(); menuOpen = !menuOpen; renderMenu(); if (menuOpen) search.focus(); } });
  // The search field is made once, so typing in it survives the list being drawn again.
  search = h("input", { type: "search", placeholder: "Search profiles", oninput: (e) => { query = e.target.value; renderMenu(); } });
  list = h("div");
  menu = h("div", { class: "menu", hidden: true, onclick: (e) => e.stopPropagation() }, search, list);
  card = h("div", { class: "card" });
  el.append(h("h2", {}, "Profile"), card);
  document.addEventListener("click", () => { if (menuOpen) { menuOpen = false; renderMenu(); } });
  for (const t of ["profile", "profiles", "source"]) bus.on(t, render);
  bus.on("status", (st) => { if (st.state !== lastState) { lastState = st.state; render(); } });
  render();
}

export async function loadProfiles() {
  const [list, e] = await Promise.all([rpc.call("profile.list"), rpc.call("engine.describe")]);
  S.profiles = list; S.plugins = e.plugins || []; S.cameraTypes = e.capabilities?.camera_types || [];
  bus.emit("profiles"); 
}

function render() {
  const cur = entry(current()), problems = S.missing;
  const name = S.loading ? `${S.loading} (loading…)` : current() || "Default setup (synthetic eyes)";
  picker.replaceChildren(h("span", { textContent: name }), h("span", { class: "mute", textContent: "▾" }));
  const src = S.source?.camera_type;
  const srcLine = src ? `${src.title}, ${S.source.cameras?.length ?? 0} camera${S.source.cameras?.length === 1 ? "" : "s"}` : "";
  card.replaceChildren(
    h("div", { class: "row" },
      h("div", { class: "picker" }, picker, menu),
      h("button", { textContent: "New", onclick: newProfile }),
      h("button", { textContent: "Copy", disabled: !current(), onclick: copyProfile }),
      h("button", { textContent: "Edit", onclick: () => openDrawer("settings") })),
    h("div", { class: "desc", textContent: cur?.description || "" }),
    srcLine ? h("div", { class: "src", textContent: "Source: " + srcLine }) : "",
    ...problems.map((p) => h("div", { class: "problem", textContent: `${p.component} isn't available${p.why ? ": " + p.why : ""}` })),
    h("button", { class: "primary start", id: "start", textContent: "Start", disabled: !!problems.length || !!S.loading || (S.status.state ?? "idle") !== "idle",
      title: problems.length ? "A step of this profile isn't available" : "", onclick: () => $("toggle").click() }));
  renderMenu();
}

function groups(list) {   // who brings them: yours, the core's, each plugin's
  const title = (n) => S.plugins.find((p) => p.name === n)?.title || n;
  const g = new Map();
  for (const p of list) {
    const k = !p.built_in ? "Yours" : p.plugin ? title(p.plugin) : "OpenIris 2";
    if (!g.has(k)) g.set(k, []); g.get(k).push(p);
  }
  const order = ["Yours", "OpenIris 2"];
  return [...g.entries()].sort((a, b) => (order.indexOf(a[0]) + 1 || 99) - (order.indexOf(b[0]) + 1 || 99) || a[0].localeCompare(b[0]));
}
function renderMenu() {
  menu.hidden = !menuOpen; if (!menuOpen) return;
  const row = (p, note) => h("div", { class: "item" + (p.name === current() ? " sel" : ""), onclick: () => choose(p.name) },
    h("span", { textContent: p.name, title: p.description }), h("small", { textContent: note ?? "" }));
  const q = query.trim().toLowerCase();
  const body = [];
  if (q) {
    const hits = S.profiles.filter((p) => (p.name + " " + p.description).toLowerCase().includes(q));
    if (!hits.length) body.push(h("div", { class: "mute", textContent: "No profile matches." }));
    for (const [g, ps] of groups(hits)) body.push(h("div", { class: "groupname", textContent: g }), ...ps.map((p) => row(p)));
  } else {
    const c = starts(), seen = entry(current());
    if (seen) body.push(row(seen, "loaded"));
    const used = S.profiles.filter((p) => p.name !== current() && c[p.name]).sort((a, b) => c[b.name] - c[a.name]).slice(0, 4);
    body.push(...used.map((p) => row(p, `${c[p.name]} start${c[p.name] === 1 ? "" : "s"}`)));
    const none = !seen && !used.length;
    body.push(h("div", { class: "item allbtn", onclick: () => { allOpen = !allOpen; renderMenu(); } },
      h("span", { textContent: `All profiles (${S.profiles.length})` }), h("small", { textContent: allOpen || none ? "▾" : "▸" })));
    if (allOpen || none) for (const [g, ps] of groups(S.profiles)) body.push(h("div", { class: "groupname", textContent: g }), ...ps.map((p) => row(p)));
  }
  list.replaceChildren(...body);
}

async function choose(name) {
  menuOpen = false; query = ""; S.loading = name; render();
  try {
    const r = await rpc.call("profile.load", { name });
    if (r.problems?.length) toast(r.problems.join("; "));
  } catch (e) { toast(e.message); }
  S.loading = null; await refresh(); render();
}
export async function refresh() {
  const [p, src, pl] = await Promise.all([rpc.call("profile.status"), rpc.call("source.describe").catch(() => null), rpc.call("pipeline.list").catch(() => ({ missing: [] }))]);
  S.profile = p; S.source = src; S.pipeline = pl; S.missing = pl.missing || [];
  await loadMarks().catch(() => {});
  bus.emit("profile");
}

async function newProfile() {
  const name = h("input", { type: "text", placeholder: "Name" });
  const type = h("select", {}, S.cameraTypes.map((t) => h("option", { value: t.name, textContent: t.title, title: t.summary })));
  const r = await ask("New profile", h("div", {}, h("label", { textContent: "Name" }), name, h("label", { textContent: "Camera type" }), type),
    [{ label: "Cancel", value: "no" }, { label: "Create", value: "yes", primary: true }]);
  if (r !== "yes" || !name.value.trim()) return;
  try { await rpc.call("profile.new", { name: name.value.trim(), type: type.value }); await loadProfiles(); await refresh(); openDrawer("settings", "pipeline"); }
  catch (e) { toast(e.message); }
}
async function copyProfile() {
  const name = h("input", { type: "text", value: `${current()}, mine` });
  const r = await ask("Copy profile", h("div", {}, h("label", { textContent: "Name of the copy" }), name),
    [{ label: "Cancel", value: "no" }, { label: "Copy", value: "yes", primary: true }]);
  if (r !== "yes" || !name.value.trim()) return;
  try { await rpc.call("profile.save", { name: name.value.trim(), description: entry(current())?.description || "" }); await loadProfiles(); await refresh(); }
  catch (e) { toast(e.message); }
}
