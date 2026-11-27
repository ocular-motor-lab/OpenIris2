# D209. Which eye sees each target: one run setting, `calibration.eyes`

- **Date:** 2026-11-20
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 20.4](../spec/PLUGINS-SPEC.md#204-which-eye-saw-the-target)

Decided with the PI on 2026-11-20, built with the Varjo on an XR-4 (commit dffbc26, 2026-11-22; VARJO-SPEC 8.1 and 11.1): one setting for the whole run, `calibration.eyes`, under *Start calibration*'s *Options* in the Calibrate tab ([UI-SPEC 12](../spec/UI-SPEC.md#12-calibrate)), for a setup that can show a target to one eye (an occluder, a headset, a haploscope). The values: `binocular` (default; each target to both eyes), `monocular` (shown as *Monocular, both eyes*: each place twice in a row, to the left eye then the right, (t1, L), (t1, R), (t2, L), ..., 2N targets), `left` and `right` (each target to that eye only).

The first draft of 20.4 (2026-11-10) only said that a target says which eyes see it (both, left or right) and that a calibration of both eyes with an occluder would be two procedures, one per eye, each fitting its eye and keeping the other's model. The built design makes the monocular run one procedure.

The order of the monocular run: the same place to the left eye, then the right, so that what slips or drifts over the run falls on both eyes alike, and each switch uncovers an eye as an alternate cover test does. A random order, or all of one eye then the other, were considered and not taken.

What follows from the setting: each target says which eyes see it (`TargetEyes`: both, left, right); the library's targets run expands the procedure's targets when it starts, shows each to its eyes (`RunControl::show_target(..., eyes)`, which tells the source: a headset draws it for those eyes only) and tags each frame collected (`TaggedSample::seen_by`). A per-eye fit uses only the targets its eye saw; a joint fit (the regressions' both-eyes group, `gaze.embedding`) uses only targets both saw, so none in a monocular run, which therefore doesn't fit. After every fit, live or a refit, the core puts back the other eye's part of each model the fit gives as it was in the model in effect (`keep_unseen_eye`); the eye model holds the head where the head model in effect has it, because one eye's place doesn't find it and the other eye's model is in its frame. The covered eye is still measured and recorded: where it points while the other fixates is the deviation behind the cover (a phoria), worth a measure of its own later.

The run says its mode everywhere: the events, `calibration.status`, the result, `calibration.list` and the run file ([file-formats.md](../file-formats.md#calibration-files-calibrationsjson)); a refit reads them. On a file, one frame is taken: monocular with both eyes is refused. Simulated subjects look at every target with both eyes.

From UI-SPEC 10 (UI-SPEC 12, 2026-11-23, the merge of the Varjo work, commit 35644ac): the Varjo work's `calibration.eyes` was drawn beside each *Run* of the procedures there; after the merge, where procedures are buttons and there is no *Run*, it is under *Start calibration*'s *Options*, with the targets it shows. The progress bar says the eye that sees the target.

From VARJO-SPEC 11.1 (decision 3 of the block of 2026-11-20, "Binocular or monocular"): in a headset the eye not shown a target sees the same black field without it.
