// Eyes (UI-SPEC 5.1): one panel per eye, as if looking at the subject (the right eye on the left),
// the eye's image with what the steps found drawn on it, and under it the eye's subject parameters:
// the settings of the steps in use that declare a preview, which is drawn on the image while the
// setting is hovered or changed.
import { S, rpc, bus, prefs } from "./state.js";
import { h, toast } from "./ui.js";
import { setImages } from "./images.js";
import { EyeImage } from "./eyeimage.js";
import { settingRow } from "./drawer.js";

const EYES = ["right", "left"];   // as if looking at the subject
let host, popup, allBox, allOn = false; const panels = {}; let hovered = null;

export function initEyes(el) {
  host = h("div", { class: "eyes" });
  popup = h("div", { class: "addmenu popup", hidden: true, onclick: (e) => e.stopPropagation() });
  const overlays = h("button", { textContent: "Overlays", title: "What is drawn on the eye images", onclick: (e) => { e.stopPropagation(); popup.hidden = !popup.hidden; if (!popup.hidden) buildPopup(); } });
  allBox = h("div", { class: "allsettings", hidden: true });
  const all = h("label", { class: "switch" }, h("input", { type: "checkbox", onchange: (e) => { allOn = e.target.checked; allSettings(); } }), " Show all settings");
  el.append(h("h2", {}, "Eyes"), h("div", { class: "toolbar" }, h("span", { class: "addwrap" }, overlays, popup)), host, h("div", { class: "toolbar" }, all), allBox);
  document.addEventListener("click", () => (popup.hidden = true));
  for (const eye of EYES) {
    const view = new EyeImage(eye, `${eye} eye`), params = h("div", { class: "params" });
    const other = eye === "left" ? "right" : "left";
    const copy = h("button", { class: "copy", textContent: `Copy to the ${other} eye`, title: `Give the ${other} eye this eye's subject parameters`, onclick: () => copyTo(eye, other) });
    panels[eye] = { view, params, copy };
    host.append(h("div", { class: "eyecol" }, view.root, params, copy));
  }
  bus.on("images", (m) => {
    if (S.tab !== "eyes") return;
    for (const e of m.eyes || []) panels[e.eye]?.view.update(e, m, previewsFor(e.eye));
  });
  bus.on("settings.loaded", rows); bus.on("profile", rows);
  bus.on("settings", () => { if (S.tab === "eyes") repaint(); });
  document.addEventListener("pointerup", () => { if (S.tab === "eyes") setTimeout(repaint, 0); });
}

// The setting in use for an eye: hovered, or being dragged; null when none declares a preview for it.
function previewFor(eye) {
  const path = [...S.editing].find((p) => S.settings.get(p)?.eye === eye) || (hovered?.eye === eye ? hovered.path : null);
  const s = path && S.settings.get(path);
  return s?.preview ? s : null;
}
// The previews drawn: the one in use, and those kept drawn (this browser's choice).
function previewsFor(eye) {
  const own = previewFor(eye), kept = paramsOf(eye).filter((s) => prefs.pinned.has(s.base) && s !== own);
  return [...kept, ...(own ? [own] : [])];
}
const repaint = () => EYES.forEach((eye) => panels[eye].view.paint(previewsFor(eye)));
const hover = (s) => { hovered = s; repaint(); };

// The parameters each eye has: the profile's adjust bases, read per eye.
const paramsOf = (eye) => (S.profile.adjust || []).map((base) => S.settings.get(`${base}.${eye}`)).filter(Boolean);
function rows() {
  for (const eye of EYES) panels[eye].params.replaceChildren(...paramsOf(eye).map((s) => settingRow(s, { hover })));
  allSettings();
}
// Every other setting of the tracking steps in use, step by step, to try any of them while watching the eyes.
function allSettings() {
  allBox.hidden = !allOn; if (!allOn) return;
  const adjust = new Set(S.profile.adjust || []), groups = new Map();
  for (const s of S.settings.values()) {
    if (!s.path.startsWith("pipeline.") || adjust.has(s.base)) continue;
    const g = s.path.split(".")[1]; if (!groups.has(g)) groups.set(g, []); groups.get(g).push(s);
  }
  allBox.replaceChildren(...[...groups].flatMap(([g, list]) => [h("div", { class: "group", textContent: g }), h("div", { class: "cols2" }, list.map((s) => settingRow(s, { hover, showEye: true })))]));
}
function buildPopup() {
  // A check for each step's own marks and for each layer its other marks name (the pupil's fitted shape).
  const steps = [...new Map((S.marks || []).map((m) => [m.group, m.layer ? `${m.step}: ${m.layer}` : m.step]))];
  const check = (set, key, text, tip) => h("label", { class: "item", title: tip }, h("input", { type: "checkbox", checked: !set.has(key), onchange: (e) => { e.target.checked ? set.delete(key) : set.add(key); prefs.save(); repaint(); } }), h("span", { textContent: text }));
  const keep = (S.profile.adjust || []).map((b) => S.settings.get(`${b}.left`)).filter((s) => s?.preview);
  popup.replaceChildren(
    h("div", { class: "groupname", textContent: "Overlays" }),
    ...(steps.length ? steps.map(([key, text]) => check(prefs.hidden, key, text, "Draw what this step found")) : [h("div", { class: "mute", textContent: "None declared." })]),
    h("div", { class: "groupname", textContent: "Keep drawn" }),
    ...keep.map((s) => h("label", { class: "item", title: "Keep this preview drawn, not only while it is in use" }, h("input", { type: "checkbox", checked: prefs.pinned.has(s.base), onchange: (e) => { e.target.checked ? prefs.pinned.add(s.base) : prefs.pinned.delete(s.base); prefs.save(); repaint(); } }), h("span", { textContent: s.label }))));
}
async function copyTo(from, to) {
  const values = Object.fromEntries(paramsOf(from).map((s) => [`${s.base}.${to}`, s.value]));
  try { await rpc.call("settings.set", { values }); } catch (e) { toast(e.message); }
}

export function showEyes() {
  setImages({ rate: 5, format: "raw", eyes: ["left", "right"], sample: "full" });
  const sees = (eye) => (S.source?.cameras || []).some((c) => (c.sees || "").includes(eye));
  for (const eye of EYES) panels[eye].view.root.querySelector("figcaption").textContent = sees(eye) || !S.source ? `${eye} eye` : `${eye} eye: no camera sees it`;
  rows();
}
