// What the pages share: the connection, what the engine last said, and a small event bus.
import { Rpc } from "./rpc.js";

export const rpc = new Rpc(`ws://${location.host}/rpc`);
export const S = {
  status: {},            // the engine's status
  profiles: [],          // profile.list
  plugins: [],           // engine.describe's plugins (name, title)
  cameraTypes: [],       // engine.describe's camera types, for New
  profile: {},           // profile.status
  source: null,          // source.describe
  missing: [],           // pipeline.list's missing steps
  settings: new Map(),   // path -> description and value
  editing: new Set(),    // sliders being dragged here
  tab: "cameras",
  loading: null,         // the profile being loaded
};

const handlers = new Map();
export const bus = {
  on(name, fn) { (handlers.get(name) ?? handlers.set(name, []).get(name)).push(fn); },
  emit(name, data) { for (const fn of handlers.get(name) ?? []) fn(data); },
};

export const isIdle = () => (S.status.state ?? "idle") === "idle";
