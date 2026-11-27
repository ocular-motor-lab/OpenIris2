// Eyes (UI-SPEC 5.1): one panel per eye, as if looking at the subject (the right eye on the left),
// the eye's image with what the steps found drawn on it, and under it the eye's subject parameters:
// the settings of the steps in use that declare a preview, which is drawn on the image while the
// setting is hovered or changed.
import { S, rpc, bus } from "./state.js";
import { h, toast } from "./ui.js";
import { setImages } from "./images.js";
import { EyeImage } from "./eyeimage.js";
import { settingRow } from "./drawer.js";

const EYES = ["right", "left"];   // as if looking at the subject
let host; const panels = {}; let hovered = null;

export function initEyes(el) {
  host = h("div", { class: "eyes" }); el.append(h("h2", {}, "Eyes"), host);
  for (const eye of EYES) {
    const view = new EyeImage(eye, `${eye} eye`), params = h("div", { class: "params" });
    const other = eye === "left" ? "right" : "left";
    const copy = h("button", { class: "copy", textContent: `Copy to the ${other} eye`, title: `Give the ${other} eye this eye's subject parameters`, onclick: () => copyTo(eye, other) });
    panels[eye] = { view, params, copy };
    host.append(h("div", { class: "eyecol" }, view.root, params, copy));
  }
  bus.on("images", (m) => {
    if (S.tab !== "eyes") return;
    for (const e of m.eyes || []) panels[e.eye]?.view.update(e, m, previewFor(e.eye));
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
const repaint = () => EYES.forEach((eye) => panels[eye].view.paint(previewFor(eye)));
const hover = (s) => { hovered = s; repaint(); };

// The parameters each eye has: the profile's adjust bases, read per eye.
const paramsOf = (eye) => (S.profile.adjust || []).map((base) => S.settings.get(`${base}.${eye}`)).filter(Boolean);
function rows() {
  for (const eye of EYES) panels[eye].params.replaceChildren(...paramsOf(eye).map((s) => settingRow(s, { hover })));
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
