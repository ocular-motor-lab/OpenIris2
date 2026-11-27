# D182. The head model is a model of its own

- **Date:** 2026-11-18
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft), [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)
- **Was cited as:** PLUGINS-SPEC 8.14 decision 5 (before the log)

Decision 5 of [8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft). The head model is a model of its own, fitted by the 3D eye model's calibration (one step fits both, [3.3](../spec/PLUGINS-SPEC.md#33-models)): each eye in the head's frame and the head found, which until then lived inside `oi/model/eye` (its `head`). `head.fixed`, `head.slip`, the regressions and the globe's accessor read it.

Built 2026-11-18 (a): `oi/model/head` holds per eye its `place_mm` and the head found (`head`: `left_mm`, `up_mm`, `roll_deg`, `eye_distance_mm`), moved out of `oi/model/eye`; `gaze.eye_model` (and `gaze.dpi`) fits it beside the eye model, each procedure's fit giving the eye model and then the head model from where it found each eye, and a fit that places no eye takes the head model in effect out; a typical head (`kTypicalEyeDistanceMm`, 63 mm) stands in until then. The regressions stopped reading the eye model. `head.reference`'s model, the tracker's zero, became `oi/model/head_reference`. Later the head model's fit became the head's pose and the eyes' distance: [D271](271-the-eyes-priors-as-ratios-the.md). See also [D181](181-no-eye-distance-setting-in-the-rig.md) and [D185](185-the-cameras-models-and-the-head.md).
