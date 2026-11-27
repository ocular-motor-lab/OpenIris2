// Calibrate: for now the engine's calibration state; the procedures come next.
import { S, rpc, bus } from "./state.js";
import { h } from "./ui.js";
import { setImages } from "./images.js";

let box;
export function initCalibrate(el) {
  box = h("div", { class: "card mute", textContent: "–" }); el.append(h("h2", {}, "Calibrate"), box);
  bus.on("changed", (m) => { if ((m.topics || []).includes("calibration") && S.tab === "calibrate") showCalibrate(); });
}
export async function showCalibrate() {
  setImages(false);
  try {
    const c = await rpc.call("calibration.status");
    box.textContent = c && Object.keys(c).length ? JSON.stringify(c) : "No calibration running.";
  } catch (e) { box.textContent = e.message; }
}
