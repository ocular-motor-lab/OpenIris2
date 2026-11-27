# D146. Calibrate by hand is the 3D eye model's third procedure, not a plugin of its own

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.8.1](../spec/PLUGINS-SPEC.md#881-the-eye-model-placed-by-hand)
- **Was cited as:** PLUGINS-SPEC 8.8.1 decision 7 (before the log)

The draft's question 7, where it lives: a third procedure of the 3D eye model, *Calibrate by hand*, in Calibrate; a plugin of its own that makes `oi/model/eye`; or in the Eyes tab beside the iris's size, as `iris.manual` (settings drawn on the eye), which isn't a calibration and isn't saved as one?

2026-11-15, the first answer: a plugin of its own, `eye_model.manual` (*3D eye model, by hand*), a calibration plugin with one procedure, *Calibrate by hand*, that makes `oi/model/eye`; it gave no gaze itself, `gaze.eye_model` applied the model, so it had to be in the profile too, and without it the card said so and *Run* was greyed with the reason; in the Data pipeline it was a calibration box with only its fitting part, its line going to the eye model.

2026-11-16, the PI: *"The calibrate by hand should just be an option of the npoint calibration. maybe"*; asked how it shows, *"Third procedure"*. So `gaze.eye_model` (and `gaze.dpi` with it) lists *Calibrate, 1 target*, *Calibrate, N targets* and *Calibrate by hand* (`by_hand`, marked `"by_hand": true` in `calibration.list`, no targets): it makes the eye model by hand and applies it, so nothing else goes in a profile. The plugin of its own, `eye_model.manual`, went; its placing and fitting are the 3D eye model's, on the inputs it already had, with the eyelid step's corners too. The sample videos' eye models were made again (by `gaze.eye_model`). Commit f547a43, 2026-11-16. Revises the first form of this decision. Related: [D122](122-by-hand-is-an-alternative-to-the-grid.md), [D207](207-the-eyes-corners-are-typical-until.md).
