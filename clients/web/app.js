// The app's shape: Setup while idle; while tracking, Cameras, Eyes, Calibrate and Monitor.
import { S, rpc, bus, isIdle } from "./state.js";
import { $, h, fmt, toast } from "./ui.js";
import { forgetImages, setImages } from "./images.js";
import { initDrawer, loadSettings, openDrawer } from "./drawer.js";
import { initSetup, loadProfiles, refresh, countStart } from "./setup.js";
import { initCameras, showCameras } from "./cameras.js";
import { initEyes, showEyes } from "./eyes.js";
import { initCalibrate, showCalibrate, runFirst, stopRun, calibrating } from "./calibrate.js";
import { initMonitor, loadPanels, showMonitor } from "./monitor.js";
import { initRecord } from "./record.js";

const TABS = [["cameras", "Cameras", showCameras], ["eyes", "Eyes", showEyes], ["calibrate", "Calibrate", showCalibrate], ["monitor", "Monitor", showMonitor]];
const views = {};
let wasIdle = true;

// ---- connection ---------------------------------------------------------------------------
for (const n of ["status", "event", "settings", "images", "changed"]) rpc.on(n, (m) => bus.emit(n, m));
// One retry at a time: a failed connection reports an error and a close, and both ask for one.
let retry = null;
const retryLater = () => { retry ??= setTimeout(() => { retry = null; connect(); }, 2000); };
rpc.onclose = (why) => {
  setState("bad", why || "Disconnected"); $("toggle").disabled = true; forgetImages(); retryLater();
};
async function connect() {
  try { await rpc.connect(); } catch { setState("bad", "No bridge; retrying…"); return retryLater(); }
  const hello = await rpc.call("remote.hello", { client: "openiris2-web", role: "interface" });
  S.hello = hello;
  await rpc.call("remote.subscribe", { events: true, settings: true, changes: true, status: 4 });
  await Promise.all([loadProfiles(), refresh(), loadPanels()]);
  await loadSettings();
  update();
}

// ---- top bar ------------------------------------------------------------------------------
function setState(kind, text) { $("dot").className = "dot " + kind; $("state").textContent = text; }
bus.on("status", (s) => { S.status = s; if (s.now != null) S.clock = { now: s.now, at: performance.now() }; update(); });
function update() {
  const s = S.status, st = s.state;
  if (!st) return;
  const idle = st === "idle";
  setState(s.error ? "bad" : st === "recording" ? "bad" : st === "tracking" ? "good" : "", s.error ? "Error" : st[0].toUpperCase() + st.slice(1));
  $("toggle").disabled = !!S.loading || (idle && S.missing.length > 0);
  $("toggle").textContent = idle ? "Start" : "Stop";
  $("toggle").title = idle && S.missing.length ? "A step of this profile isn't available" : "";
  $("setup").hidden = !idle; $("tracking").hidden = idle; $("tabs").hidden = idle; $("calibrate").hidden = idle;
  if (wasIdle !== idle) { wasIdle = idle; if (idle) setImages(false); else openTab("cameras"); }
  const lat = s.latency_ms || {};
  $("bar").replaceChildren(
    h("span", {}, "Rate ", h("b", { class: "mono", textContent: `${fmt(s.live_rate_hz, 0)} Hz` })),
    h("span", {}, "Latency ", h("b", { class: "mono", textContent: `${fmt(lat.median, 2)} ms` }), ` (p99 ${fmt(lat.p99, 2)})`),
    h("span", {}, "Frames ", h("b", { class: "mono", textContent: s.live_processed ?? "–" })),
    h("span", {}, "Clients ", h("b", { textContent: s.clients ?? "–" })),
    ...(s.recording ? recordingBar(s) : []),
    h("span", { class: "grow" }),
    h("span", { textContent: S.hello ? `${S.hello.host} · ${S.hello.openiris?.version ?? ""}` : "" }));
  if (s.error) toast(s.error);
}
bus.on("profile", update);
$("toggle").onclick = async () => {
  try {
    if (isIdle()) { countStart(); await rpc.call("tracking.start", {}); } else await rpc.call("tracking.stop", {});
  } catch (e) { toast(e.message); }
};
// Calibrate / Stop calibrating: the first procedure that shows targets, and its tab.
const calLabel = () => { $("calibrate").textContent = calibrating() ? "Stop calibrating" : "Calibrate"; };
$("calibrate").onclick = () => { if (calibrating()) stopRun(); else { openTab("calibrate"); runFirst(); } };
bus.on("calstatus", calLabel);
$("menu").onclick = () => ($("drawer").hidden ? openDrawer("settings") : ($("drawer").hidden = true));
addEventListener("keydown", (e) => {   // Enter, and Space too when no file plays, start and stop tracking
  if (/input|select|textarea|button/i.test(e.target.tagName) && e.key === " ") return;
  if (/input|select|textarea/i.test(e.target.tagName)) return;
  if (e.key === "r" && !e.metaKey && !e.ctrlKey && !$("rec").hidden && !document.querySelector("dialog[open]")) { $("rec").querySelector("button.rec").click(); return; }
  if ((e.key === "Enter" || e.key === " ") && !$("toggle").disabled && !document.querySelector("dialog[open]")) { e.preventDefault(); $("toggle").click(); }
});

// While recording: where, how much, and the disk (a recording falls behind when its queue fills).
function recordingBar(s) {
  const r = s.recorder || {}, left = s.disk?.seconds_left, folder = (s.recording_folder || "").split("/").filter(Boolean).pop();
  const behind = r.queue_capacity > 0 && r.queue_depth > 0.8 * r.queue_capacity, lost = (r.dropped || 0) + (r.data_dropped || 0);
  return [h("span", {}, h("b", { style: { color: "var(--bad)" }, textContent: "● " }), folder || "recording", " ", h("b", { class: "mono", textContent: r.written ?? "" })),
    typeof left === "number" ? h("span", { style: { color: left < 15 * 60 ? "var(--warn)" : "" } }, "Disk: ", h("b", { textContent: `${Math.floor(left / 60)} min left` })) : "",
    behind ? h("span", { style: { color: "var(--bad)" }, textContent: "Recording falling behind" }) : "",
    lost > 0 ? h("span", { style: { color: "var(--bad)" } }, "Not recorded: ", h("b", { textContent: lost })) : "",
    r.video_failed ? h("span", { style: { color: "var(--bad)" }, textContent: "Videos not saved" }) : ""];
}

// ---- tabs ---------------------------------------------------------------------------------
function openTab(id) {
  S.tab = id; showPill();
  for (const [t] of TABS) { views[t].hidden = t !== id; }
  for (const b of $("tabs").children) b.classList.toggle("on", b.dataset.tab === id);
  TABS.find((t) => t[0] === id)[2]();
}
for (const [id, label] of TABS) {
  $("tabs").append(h("button", { textContent: label, "data-tab": id, onclick: () => openTab(id) }));
  views[id] = h("div", { hidden: true }); $("tracking").append(views[id]);
}
// While recording, Cameras and Eyes remind that changes are logged (UI-SPEC 5.4).
const recpill = h("div", { class: "recpill", hidden: true, textContent: "Recording: changes are logged" });
$("tracking").prepend(recpill);
const showPill = () => (recpill.hidden = !(S.status.recording && (S.tab === "cameras" || S.tab === "eyes")));
bus.on("status", showPill);
initSetup($("setup")); initDrawer(); initRecord();
initCameras(views.cameras); initEyes(views.eyes); initCalibrate(views.calibrate); initMonitor(views.monitor);

// ---- what changed in the engine -------------------------------------------------------------
bus.on("changed", async (m) => {
  const t = m.topics || [];
  if (t.some((x) => ["profile", "steps", "source", "plugins.on"].includes(x))) { await Promise.all([refresh(), loadPanels()]); loadSettings(); }
  if (t.some((x) => ["profile", "plugins.on"].includes(x))) loadProfiles();
  if (t.includes("steps") || t.includes("source")) if (!isIdle() && S.tab === "cameras") showCameras();
});

connect();
