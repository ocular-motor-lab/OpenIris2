# D106. The default calibration is per path

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 21.2](../spec/PLUGINS-SPEC.md#212-what-stays-in-the-core)
- **Was cited as:** PLUGINS-SPEC 21.10 decision 11 (before the log)

Decision 11 of the decisions of section 21, added later the same day (commit ba865d9, "decided but the head"; the head question was answered by [D179](179-the-head-is-fixed-or-measured.md)): the default calibration is per path: the 3D eye model for infrared cameras (it gives the eye's 3D orientation, which torsion needs, and holds beyond the targets), the regression on the pupil for webcams (the eye model can't read a webcam's eye yet), as the built-in profiles have it. Both start from an average eye with one target (8.8), so the default only picks the method. It refines the 2026-11-09 decision that the eye model is the default calibration, with the webcam profile keeping a pupil regression for now ([D37](037-the-eye-model-is-the-default.md)).
