# D140. The eyelid step has no lookahead, when reprocessing either, for now

- **Date:** 2026-11-15
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 24.4](../spec/PLUGINS-SPEC.md#244-what-it-reads-over-time), [PLUGINS-SPEC 24.7](../spec/PLUGINS-SPEC.md#247-not-built)
- **Was cited as:** PLUGINS-SPEC 24.8 decision 5 (before the log)

The draft asked whether the step reads the past only, live and reprocessed alike, for now; or also corrects each blink with the anchor taken after it when reprocessing, as the first lookahead (different from live, said in the sidecar: a window that depends on the circumstances, [D157](157-a-longer-lookahead-only-when-reprocessing.md)). The case for the second was to spread back the drift that tracking by matching gathered during a blink; the step has no tracking by matching since [D138](138-lids-found-every-frame-not-matched.md).

Decided: not yet. The step has no lookahead, live or reprocessing; filling the pupil's gap during a blink stays a step with a lookahead of its own (24.7). The first step that reads ahead is `gaze.smooth` (23.8).
