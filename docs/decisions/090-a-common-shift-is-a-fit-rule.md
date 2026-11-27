# D90. A common shift of an eye image's points isn't gaze: a rule in the fit

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.6](../spec/PLUGINS-SPEC.md#86-one-regression-for-gaze), [PLUGINS-SPEC 8.10](../spec/PLUGINS-SPEC.md#810-what-a-calibration-reads)
- **Was cited as:** PLUGINS-SPEC 8.10 decision 12 (before the log)

The PI, on open question 14 (answered "as a rule in the fit"). What the shifted copies of [D88](088-a-still-head-teaches-no-shift.md) say, *"a common shift of an eye image's points isn't gaze"*, is written as a penalty on how much the fitted gaze changes when all of an eye image's points move together, over the same range (a few mm, per rig). It is the same math as the copies (the change is a quadratic form in the coefficients, so the made-up rows fold into one penalty matrix), with no made-up frames, and stated plainly in the model and the calibration file. It replaces the copies of [D88](088-a-still-head-teaches-no-shift.md).

Built 2026-11-11: `RegressionOptions::invariant_shifts`: for every frame and each of the 8 shifts of ±r px in x, y and both, the frame's weight times (φ(x + s) − φ(x))·β squared, in the frame's target's share of the fit so that a target left out takes its part along; the model's `invariance` says `rule` (the spec's later text also names each eye's `invariance_px`, r being the range over the rig's pixel size at the eye). On the library's test, a 15 px slip moved gaze 0.006° with the rule, 1.9° without (the spec's later figure, from its rewrite on 2026-11-18: within 0.3° with it, over 1° off without).

An option of each regression that reads points in an eye image (the PI: *"the embedding does not need to follow that rule"*): then `gaze.pupil` with a glint and `gaze.dpi`, on by default, its range in mm (0 turns it off, as `gaze.pupil`'s `invariance` setting did). `gaze.embedding` doesn't have it: its numbers aren't points in an image, and its network sees the eyes already cut out along the face. With one point (the pupil alone) it has nothing to act on. `gaze.pupil`'s `invariance` is 3 mm by default; `gaze.dpi` is now the 3D eye model with DPI's signal ([D91](091-dpi-reads-p1-and-p4-as-points.md)), and the spec no longer lists it among the regressions with this option.

Related: [D55](055-head-and-camera-movement-a-declared.md); the head's movement against the camera is the slip estimator's (8.12).
