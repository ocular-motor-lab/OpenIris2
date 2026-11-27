# D135. The step declares its own window

- **Date:** 2026-11-15
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 23.3](../spec/PLUGINS-SPEC.md#233-the-direction)
- **Was cited as:** PLUGINS-SPEC 23.7 decision 4 (before the log)

The draft asked who sets a window: the step's declaration, or a setting (a filter's length) fixed at Start. The PI decided on 2026-11-15: *"The step declares it"*.

The step's declaration sets it, not a setting of the window's own; a step may take the length from one of its own settings, read at Start (a filter's length): `Declarations::reads_past(ms, note)` and `reads_ahead(ms, note)`, or `reads_past_setting(path, note)` and `reads_ahead_setting(path, note)`. That was all the window of the past (the second step of 23.8) needed, and so the infrared eyelids, which waited for it ([D139](139-memory-first-then-the-eyelid-step.md)), could come first.
