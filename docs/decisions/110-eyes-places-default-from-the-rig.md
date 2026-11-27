# D110. The eyes' places: a strong default from the rig, which some calibration models may change

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)
- **Was cited as:** PLUGINS-SPEC 8.12 decision 3 (before the log)

**The eyes' places: a strong default from the rig;** some calibration models may change them ([D126](126-eye-model-alone-places-the-eyes.md)).

The first draft of [8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head) (2026-11-14) kept the rig's own idea (each camera's place from its eye, `rig.eye_distance`) and said so, and put where this subject's eyes are in a model of the subject's, as the eye model is: `oi/model/eye_place`, per eye, the center of rotation's offset in mm from where the rig says it usually is, in the head's axes (x forward, y left, z up). It started at zero: the rig is a strong default. A calibration that measures the place may change it: the 3D eye model's grid, sideways and up and down from where it places the eye in the image (through the camera's place and pixel size), and in depth when it fits the eye's scale. The regressions read it and do not change it. Kept as every model is, in the calibration's file and the recording; loading a profile starts from the rig again. A source that measures the eyes would give what it knows as the default: a headset's IPD (Varjo reports the one it is set to) gives the sideways places, not the height or the depth (still *not built*).

What it became: the separate model `oi/model/eye_place` was never built. The places were kept as `place_mm` in the eye model on 2026-11-17 (part 1b, [D171](171-head-place-and-roll-from-eyes.md)), and since 2026-11-18 in the head model `oi/model/head` ([D185](185-the-cameras-models-and-the-head.md)). The typical head's 63 mm (`kTypicalEyeDistanceMm`, `usual_eye_places()`) is the head model's default and has no setting ([D181](181-no-eye-distance-setting-in-the-rig.md)).
