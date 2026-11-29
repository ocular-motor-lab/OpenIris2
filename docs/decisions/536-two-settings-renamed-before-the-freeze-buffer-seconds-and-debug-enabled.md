# D536. Two settings renamed before the freeze: `engine.buffer_seconds` and `debug.enabled`

- **Date:** 2026-11-29
- **Who:** the PI (#62, reviewing the small setting groups for the freeze)
- **Spec:** [SPEC 10.4](../spec/SPEC.md), [SPEC 13.2](../spec/SPEC.md#132-layers), [UI-SPEC](../spec/UI-SPEC.md), [PLUGINS-SPEC 10](../spec/PLUGINS-SPEC.md#10-what-every-component-can-declare)
- **Follows:** [D234](234-debug-images-and-debug-mode.md)

**The decision.** `engine.pool_seconds` is now `engine.buffer_seconds`: it is how much of the cameras' frames the engine keeps in memory, in seconds, so the name says buffer. `debug.mode` is now `debug.enabled`, and its label is "Show the Debug tab": a checkbox called "mode" reads wrongly. Both stay `changing`; the names are fixed before anything is promised. There is no alias for the old names ([D63](063-no-backward-compatibility.md)).

**Not promoted from the small groups** (the PI: "the list looks pretty good"): `engine.live_spin` and `engine.buffer_seconds` (tuning), `debug.enabled` (this computer's app setting), `eyes.<eye>.*` (inputs: the window where each eye is looked for; they wait for the rig, #72, #73), `subject.*` (the eye population design is partly built), and the two `.oivid`-only recording settings. `recording.raw_video` was promoted.
