// What the pages share: the connection, what the engine last said, and a small event bus.
import { Rpc } from "./rpc.js";

export const rpc = new Rpc(`ws://${location.host}/rpc`);
export const S = {
  status: {},            // the engine's status
  profiles: [],          // profile.list
  plugins: [],           // engine.describe's plugins (name, title)
  profile: {},           // profile.status
  source: null,          // source.describe
  missing: [],           // pipeline.list's missing steps
  settings: new Map(),   // path -> description and value
  editing: new Set(),    // sliders being dragged here
  tab: "cameras",
  loading: null,         // the profile being loaded
};

const handlers = new Map();
// This browser's own choices about what it shows (never in the engine or a profile): the steps whose
// overlays are hidden, and the subject parameters whose previews stay drawn.
const kept = (k) => new Set(JSON.parse(localStorage.getItem(k) || "[]"));
export const prefs = {
  hidden: kept("openiris2.overlays_hidden"), pinned: kept("openiris2.previews_pinned"),
  save() { localStorage.setItem("openiris2.overlays_hidden", JSON.stringify([...this.hidden])); localStorage.setItem("openiris2.previews_pinned", JSON.stringify([...this.pinned])); },
};

export const bus = {
  on(name, fn) { (handlers.get(name) ?? handlers.set(name, []).get(name)).push(fn); },
  emit(name, data) { for (const fn of handlers.get(name) ?? []) fn(data); },
};

// The engine's clock now: its last status, plus the time since (every time in samples, events and
// traces is on it).
export const engineNow = () => S.clock ? S.clock.now + (performance.now() - S.clock.at) / 1000 : 0;
export const isIdle = () => (S.status.state ?? "idle") === "idle";
