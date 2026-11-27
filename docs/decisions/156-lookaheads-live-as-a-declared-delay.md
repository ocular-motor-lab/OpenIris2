# D156. Lookaheads live, as a declared delay

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 23.3](../spec/PLUGINS-SPEC.md#233-the-direction), [PLUGINS-SPEC 23.4](../spec/PLUGINS-SPEC.md#234-what-follows)
- **Was cited as:** PLUGINS-SPEC 23.7 decision 2 (before the log)

The draft asked whether lookaheads are allowed live, as a declared delay (the proposal), or only when reprocessing. The PI decided on 2026-11-16: *"Yes, as a delay"*.

A step that reads ahead runs that far behind the newest frame set, and only what reads its outputs waits; the live path's steps of one frame do not. Live and reprocessed give the same numbers, since a lookahead is a delay, not a mode. The alternative, the future only when reprocessing, was the simpler one (nothing late live), but live and reprocessed would differ and live would get no smoothing or interpolation at all ([D134](134-one-pipeline-clock-streams-beside-it.md)). The delay goes along connections: a step of the live path cannot read a delayed output, and the load check refuses the connection (the build of 2026-11-17: the sample ready in stages, the delay along connections, the delay shown, and `gaze.smooth` the first step that reads ahead).
