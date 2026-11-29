// Cameras: every camera's whole frame, for checking the rig.
import { S, bus } from "./state.js";
import { h } from "./ui.js";
import { drawImage, setImages } from "./images.js";

let host, canvases = {};
export function initCameras(el) {
  host = h("div", { class: "cams" }); el.append(h("h2", {}, "Cameras"), host);
  bus.on("images", (m) => {
    if (S.tab !== "cameras") return;
    for (const f of m.frames || []) {
      let cv = canvases[f.camera];
      if (!cv) {
        const cam = S.source?.cameras?.[f.camera];
        cv = canvases[f.camera] = h("canvas");
        host.append(h("figure", { "data-camera": f.camera }, cv, h("figcaption", {},
          `Camera ${f.camera}${cam ? " · " + cam.name + (cam.sees ? " · " + cam.sees : "") : ""}`)));
        [...host.children].sort((a, b) => a.dataset.camera - b.dataset.camera).forEach((n) => host.append(n));
      }
      drawImage(cv, f);
    }
  });
}
export function showCameras() {
  canvases = {}; host.replaceChildren();
  const n = S.source?.cameras?.length ?? 0;
  setImages({ rate: 5, format: "raw", eyes: [], cameras: Array.from({ length: n }, (_, i) => ({ camera: i, step: 1 })) });
}
