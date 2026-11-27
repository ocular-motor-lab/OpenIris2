// Eyes: one panel per eye, as if looking at the subject (the right eye on the left).
import { S, bus } from "./state.js";
import { h } from "./ui.js";
import { drawImage, setImages } from "./images.js";

let host; const canvases = {};
export function initEyes(el) {
  host = h("div", { class: "eyes" }); el.append(h("h2", {}, "Eyes"), host);
  bus.on("images", (m) => {
    if (S.tab !== "eyes") return;
    for (const e of m.eyes || []) {
      if (!canvases[e.eye]) {
        canvases[e.eye] = h("canvas");
        host.append(h("figure", { "data-eye": e.eye }, canvases[e.eye], h("figcaption", {}, `${e.eye} eye`)));
        [...host.children].sort((a, b) => (a.dataset.eye < b.dataset.eye ? 1 : -1)).forEach((n) => host.append(n));
      }
      drawImage(canvases[e.eye], e, m.sample, e.eye);
    }
  });
}
export const showEyes = () => setImages({ rate: 5, format: "raw", eyes: ["left", "right"] });
