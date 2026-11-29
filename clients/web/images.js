// The engine's eye and camera images (raw format), shared by the views that show them.
import { rpc, bus } from "./state.js";

let current = "";
export function setImages(opts) {
  const key = JSON.stringify(opts);
  if (key === current) return;
  current = key;
  rpc.call("remote.subscribe", { images: opts }).catch(() => {});
}
export const forgetImages = () => { current = ""; };

// Gray pixels into a canvas, then what was measured on them. A coordinate names a pixel's
// center: pixel (i, j) is camera pixel (x + i*step, y + j*step).
export function drawImage(cv, e, sample, eye) {
  const n = e.columns * e.rows, bin = atob(e.data), img = new ImageData(e.columns, e.rows);
  for (let i = 0; i < n; i++) { const v = bin.charCodeAt(i); img.data[i * 4] = img.data[i * 4 + 1] = img.data[i * 4 + 2] = v; img.data[i * 4 + 3] = 255; }
  cv.width = e.columns; cv.height = e.rows;
  const g = cv.getContext("2d"); g.putImageData(img, 0, 0);
  const sx = eye && sample?.[`${eye}_pupil_center_x`], sy = eye && sample?.[`${eye}_pupil_center_y`];
  if (sx != null && sy != null) {
    const px = (sx - e.x) / e.step + 0.5, py = (sy - e.y) / e.step + 0.5;
    g.strokeStyle = "#ff3b30"; g.lineWidth = 1; g.beginPath();
    g.moveTo(px - 6, py); g.lineTo(px + 6, py); g.moveTo(px, py - 6); g.lineTo(px, py + 6); g.stroke();
  }
}
