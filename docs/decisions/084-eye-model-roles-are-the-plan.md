# D84. The eye model's roles are the plan, not the next step

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.10](../spec/PLUGINS-SPEC.md#810-what-a-calibration-reads)
- **Was cited as:** PLUGINS-SPEC 8.10 decision 6 (before the log)

The PI: *"too complicated for now"*. The eye model knows which signals it can use and what each one is for; on a frame some are there and some aren't, and its fit, written for the eye model alone, knows what to do without any of them. Nothing to configure. The table of roles (pupil center, pupil ellipse, glints with the lights, iris size or ellipse, eye corners, torsion) says what each signal would add; which to build, and when, is decided later.

Question 6 had asked which roles to build first: glints with the lights (slippage), the pupil's ellipse, the eye corners (webcam). It was set aside by this decision. The table in the spec has since gained a "Read now" column saying what the eye model does read (the glints with the lights to place the globe by hand, for `use_glints` and for the slip; the iris size for the pixel size; torsion; the pupil center), and the pupil ellipse and the eye corners are not read.

A signal missing on a frame: the model does with what's there, and the sample's `basis` says so (`fallback`, 8.8).
