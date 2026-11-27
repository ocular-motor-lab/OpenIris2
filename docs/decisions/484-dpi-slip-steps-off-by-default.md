# D484. The DPI profiles get head.fixed; the slip's steps are there to add, off by default

- **Date:** 2026-11-17
- **Who:** the PI
- **Spec:** [DPI-SPEC 9](../spec/DPI-SPEC.md#9-gaze-from-the-eye-model-draft), [DPI-SPEC 6](../spec/DPI-SPEC.md#6-its-profiles), [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)

When `gaze.dpi` became the eye model with a signal ([D483](483-dpi-gaze-from-the-eye-model.md)) the draft gave the DPI profiles `head.fixed` (the DPI camera is on the world), the dpi eye-center step (`dpi.center`) and `head.slip`. The PI: *"keep slip disabled by default. I want to add the machinery for it … Most tests should go without it"*. So the profiles have `head.fixed` before the eyes, and the slip's steps (`dpi.center`, `head.slip` and the slip estimator) are there to add, off by default.

With them added (commit b98745e), the head drifting 1.5 mm left and 1 mm down after one target: the slip within 0.01 mm, P1's predicted place within 0.02 mm, P4's within 0.07 mm, gaze within 0.5° (one target, an average eye); without the slip step P1's and P4's places were 0.80 and 0.31 mm off. The slip is one box since 2026-11-26 ([D293](293-one-box-for-the-slip-the.md)); the head is fixed or measured, never calibrated ([D179](179-the-head-is-fixed-or-measured.md)).
