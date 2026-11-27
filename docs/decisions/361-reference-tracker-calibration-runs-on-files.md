# D361. Calibrate on the reference tracker runs through a file, with its progress on the playback bar

- **Date:** 2026-11-11
- **Who:** Claude, with the PI
- **Spec:** [UI-SPEC 12](../spec/UI-SPEC.md#12-calibrate)

*Calibrate on the reference tracker* is a procedure with no targets, for a file that gives another
tracker's gaze (ARKit's, in the PI's recording; [OMLAB-SPEC 5.1](../spec/OMLAB-SPEC.md#51-arkit-as-the-teacher)):
the regression is fitted to that gaze as its target. It is the third procedure of `gaze.embedding`
(after *Start calibration* and *Drift correction*), offered when the file gives `oi/gaze/reference`.
UI-SPEC 12 recorded it on 2026-11-11 as "Built": the tracker plays the file from its first frame to its
last as fast as possible, records nothing, collects every frame (every n-th past 12,000), fits on the
last, then the file plays again; it runs whether or not tracking is on. `calibration.list` says
*reference* and *ready*; the status and the app say *teaching*: the procedure's progress is "Through the
file", the playback bar says "Calibrating on the reference tracker: 208 of 613 frames" (the PI's
recording has 613 frames), and a notice gives the result when it ends, with "Reprocess to apply it to
every frame". On the command line, `openiris2-process --reference` teaches, then reprocesses.

The fit: each frame's target is the reference's gaze. Left out: frames with the head turned more than
`reference_head` (20°) from facing the camera (the PI: leave out the frames where the subject looks
away from the screen), and frames where the reference moves faster than `reference_speed` (30°/s).
The left-out error is taken frame by frame, each fifth of the file left out in turn
(`RegressionOptions::loo_by_row`). The model says it was taught; the gaze's `basis` gains *taught* and
*taught, outside*.

Checked on the PI's recording (commit 79af663): 2.64° from ARKit on left-out stretches, 325 of the 613
frames used, every frame's gaze taught, noisier than ARKit from frame to frame; and in the app.
