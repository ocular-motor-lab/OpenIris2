# D491. A run's settle starts when the headset shows the target

- **Date:** 2026-11-23
- **Who:** the PI, working on the XR-4
- **Spec:** [VARJO-SPEC 11.1](../spec/VARJO-SPEC.md#111-decisions), [PLUGINS-SPEC 20.4](../spec/PLUGINS-SPEC.md#204-which-eye-saw-the-target)

Seen 2026-11-23 on the XR-4: opening the display takes a moment, so the first target showed late, and its first look at the center was collected before the subject saw it. (The PI asked the same day that the center be shown again last and the first target stay longer: [D255](255-center-shown-again-first-target-longer.md).)

So each target counts as shown once a frame with it is submitted (`TargetDisplay::shown`, `FrameSource::target_shown`), and a run's settle starts then (commit 9bec684: *a run's settle starts once the headset shows the target; its display takes a moment to open*). Before, the settle started when the engine asked for the target.
