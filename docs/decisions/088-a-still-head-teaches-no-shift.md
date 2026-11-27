# D88. The shifted copies stay, because a still head teaches a fit nothing about a shift

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.6](../spec/PLUGINS-SPEC.md#86-one-regression-for-gaze), [PLUGINS-SPEC 8.10](../spec/PLUGINS-SPEC.md#810-what-a-calibration-reads)
- **Was cited as:** PLUGINS-SPEC 8.10 decision 10 (before the log)

The decision was that the shifted copies of 8.6 (as built) stay. With the head still through a grid, the calibration never shows the eye moving across the image, so any mix of P1 and P4 (or of the pupil and a glint) fits the targets equally well; the copies, shifted by up to a few mm (set per rig) with the same target, are what teach the fit that the two go near 1 and −1, while still letting them differ a little. Open question 11 ("keep the shifted copies?") was answered yes. This is the origin of 8.6's declared invariance, [D55](055-head-and-camera-movement-a-declared.md).

The PI, on hearing how it works: *"quite a hack. Not sure completely how I feel about that"*. The same day the copies were replaced by the same thing as a rule in the fit: [D90](090-a-common-shift-is-a-fit-rule.md). What survives in the spec is the reason (the still head teaches nothing about a shift, so the fit has to be told), which is the opening of the rule's text.
