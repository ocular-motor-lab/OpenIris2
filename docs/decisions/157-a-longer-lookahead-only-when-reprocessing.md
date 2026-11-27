# D157. A step may declare a longer lookahead used only when reprocessing

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 23.3](../spec/PLUGINS-SPEC.md#233-the-direction)
- **Was cited as:** PLUGINS-SPEC 23.7 decision 3 (before the log)

The PI's note had said *"past and future depending on the circumstances"*. The draft asked whether a window depends on them: a step causal live and with a lookahead when reprocessing (better numbers offline, different from live, said in the sidecar), or one window always. The PI decided on 2026-11-16: *"Yes, if declared"*.

A step declares its live window, and may also declare a longer one used only when reprocessing (filling a blink's gap whole, which live would have to wait the longest blink for). The recording and its sidecar say which window each output was made with (`window`: `live` or `reprocessing`), so offline numbers that differ from live are never hidden; a step that declares one window gives the same numbers either way. In the code: `reads_ahead_when_reprocessing(ms)` and `reads_ahead_when_reprocessing_setting(path)`. See also [D156](156-lookaheads-live-as-a-declared-delay.md).
