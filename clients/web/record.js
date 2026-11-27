// Record and Stop recording, the participant and session boxes, the elapsed time and the disk check
// (UI-SPEC 7). The folder is `participant_session_date-time`, made by the engine on its own computer.
import { S, rpc, bus, isIdle, engineNow } from "./state.js";
import { h, fmt, toast, ask, $ } from "./ui.js";

let part, sess, btn, timer, chip, check = null;
const value = (path) => S.settings.get(path)?.value ?? "";
const set = (path, v) => rpc.call("settings.set", { path, value: v }).catch((e) => toast(e.message));

export function initRecord() {
  const box = (placeholder, path, tip) => h("input", { type: "text", placeholder, title: tip, size: 11, onchange: (e) => set(path, e.target.value) });
  part = box("Participant", "recording.participant", "Who is recorded (an ID such as P012): starts the recording's folder name, and is saved with it");
  sess = box("Session", "recording.session_name", "Name of the next session; a date and time is added");
  chip = h("span", { class: "chip" }); timer = h("span", { class: "mono" });
  btn = h("button", { class: "rec", textContent: "Record", onclick: toggle, title: "Record: R" });
  $("rec").append(part, sess, chip, timer, btn);
  bus.on("status", update); bus.on("settings.loaded", sync); bus.on("settings", sync);
  setInterval(tick, 500); checkLoop();
}

function sync() {   // the boxes follow the engine's settings, except while typed in
  for (const [box, path] of [[part, "recording.participant"], [sess, "recording.session_name"]]) if (document.activeElement !== box) box.value = value(path);
}
const recording = () => !!S.status.recording;
function update() {
  $("rec").hidden = isIdle(); const on = recording();
  btn.textContent = on ? "Stop recording" : "Record"; btn.classList.toggle("on", on); chip.hidden = on; tick();
}
function tick() {   // the elapsed time, on the engine's clock
  const t = S.status.recording_started;
  timer.textContent = recording() && t != null ? (({ m, s }) => `${m}:${String(s).padStart(2, "0")}`)({ m: Math.floor((engineNow() - t) / 60), s: Math.floor((engineNow() - t) % 60) }) : "";
}

async function toggle() {
  if (recording()) { try { await rpc.call("recording.stop", {}); } catch (e) { toast(e.message); } return; }
  try { check = await rpc.call("recording.check"); } catch { check = null; }
  if (check?.level === "bad") {   // it won't fit or keep up: ask first
    const body = h("div", {}, h("ul", {}, (check.problems || []).map((p) => h("li", { textContent: p.text }))),
      h("p", { class: "mute", textContent: `Recordings go to ${check.folder}. A recording stops by itself before the disk is full.` }));
    if (await ask("This recording may not go well", body, [{ label: "Cancel", value: "no" }, { label: "Record anyway", value: "yes", primary: true }]) !== "yes") return;
  }
  try { await rpc.call("recording.start", { name: sess.value }); } catch (e) { toast(e.message); }
}

// The disk check, before recording: only what is wrong, in a few words; the details on hover.
async function checkLoop() {
  if (!isIdle() && !recording() && !document.hidden) { try { check = await rpc.call("recording.check"); } catch { check = null; } renderChip(); }
  setTimeout(checkLoop, 3000);
}
function renderChip() {
  chip.replaceChildren(); chip.title = "";
  if (!check || check.level === "ok" || !check.problems?.length) return;
  const left = check.seconds_left, first = check.problems[0].text || "";
  const label = typeof left === "number" && left < 15 * 60 ? `${Math.floor(left / 60)} min of disk left`
    : first.includes("writes") ? "Slow disk" : check.usb_drive ? "USB drive" : check.synced_by ? "Synced folder" : "Disk";
  chip.append(h("span", { class: "dot " + (check.level === "bad" ? "bad" : "warn") }), label);
  chip.title = check.problems.map((p) => `• ${p.text}`).join("\n") + `\n\nRecordings go to ${check.folder}.`;
}
