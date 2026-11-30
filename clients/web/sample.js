// A sample in full (remote.md, "Eye images"): every number of the engine's sample table as
// little-endian float64, zstd-compressed. `samples.layout` says what the numbers are: each output's
// instances (one per view, or one for the frame) and its fields. Per instance the numbers are
// three common ones (the status code, one more, the quality) and then the fields in order.
import { decompress } from "./vendor/fzstd.mjs";
import { rpc, S } from "./state.js";

let layout = null, loading = null, wanted = null;

const SIZE = { point: 2, number: 1, label: 1, ellipse: 5, vector3: 3, quaternion: 4, euler: 3 };
const COMMON = 3;
function count(f) {   // numbers of a field; null when this page doesn't know the type
  if (f.type === "list") { const per = f.items.map(count); return per.includes(null) ? null : 1 + f.capacity * per.reduce((a, b) => a + b, 0); }
  if (f.type === "radial") return 3 + f.capacity;   // origin, count, radii
  if (f.type === "polygon") return 1 + 2 * f.capacity;   // count, points
  if (f.type === "vector") return 1 + f.capacity;        // count, values
  return SIZE[f.type] ?? null;
}
const prepare = (l) => ({ ...l, defs: new Map(l.definitions.map((d) => [d.id, d])) });

// The layout the sample names, fetched when it changes.
export async function layoutFor(generation) {
  if (layout?.generation === generation) return layout;
  if (!loading || wanted !== generation) {
    wanted = generation;
    loading = rpc.call("samples.layout").then((r) => { layout = prepare(r.layout); }).finally(() => { loading = null; });
  }
  await loading;
  return layout?.generation === generation ? layout : null;
}
export const forgetLayout = () => { layout = null; };

function read(f, a, at) {
  switch (f.type) {
    case "point": return { x: a[at], y: a[at + 1] };
    case "ellipse": return { x: a[at], y: a[at + 1], major: a[at + 2], minor: a[at + 3], angle: a[at + 4] };
    case "radial": { const n = Math.max(0, Math.min(f.capacity, a[at + 2])); return { x: a[at], y: a[at + 1], n, radii: Array.from(a.subarray(at + 3, at + 3 + n)) }; }
    case "polygon": { const n = Math.max(0, Math.min(f.capacity, a[at])); return Array.from({ length: n }, (_, i) => ({ x: a[at + 1 + 2 * i], y: a[at + 2 + 2 * i] })); }
    case "vector": { const n = Math.max(0, Math.min(f.capacity, a[at])); return Array.from(a.subarray(at + 1, at + 1 + n)); }
    case "list": {
      const per = f.items.map(count).reduce((s, k) => s + k, 0), n = Math.max(0, Math.min(f.capacity, a[at]));
      return Array.from({ length: n }, (_, i) => { let p = at + 1 + i * per; const item = {}; for (const it of f.items) { item[it.id] = read(it, a, p); p += count(it); } return item; });
    }
    default: return a[at];
  }
}

// {output id: [one per instance: {status, quality, fields: {id: value}}]}
export function decode(sample, l) {
  const bytes = Uint8Array.from(atob(sample.fields), (c) => c.charCodeAt(0));
  const a = new Float64Array(decompress(bytes).slice().buffer), out = {};
  let at = 0;
  for (const e of l.entries) {
    const def = l.defs.get(e.id), sizes = def?.fields.map(count);
    const per = sizes && !sizes.includes(null) ? COMMON + sizes.reduce((s, k) => s + k, 0) : null;
    if (per !== null && per * e.instances === e.numbers) {   // an output this page can't read is skipped, by its count
      out[e.id] = Array.from({ length: e.instances }, (_, i) => {
        let p = at + i * per; const inst = { status: a[p], quality: a[p + 2], fields: {} }; p += COMMON;
        for (const f of def.fields) { inst.fields[f.id] = read(f, a, p); p += count(f); }
        return inst;
      });
    }
    at += e.numbers;
  }
  return out;
}

// What the steps in use declare to draw, in the order the steps run (PLUGINS-SPEC 10).
let components = null;
export async function loadMarks() {
  components ??= new Map((await rpc.call("components.describe")).components.map((c) => [c.id, c]));
  const p = S.pipeline;
  S.marks = !p ? [] : (p.order || []).flatMap((id) => (components.get(p.steps?.[id]?.component)?.overlay || []).map((m) => ({ ...m, step: id, group: m.layer ? `${id}/${m.layer}` : id })));
}
