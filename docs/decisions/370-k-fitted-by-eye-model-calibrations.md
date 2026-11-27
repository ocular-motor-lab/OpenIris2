# D370. The 1.2 is fitted by calibrations that produce an eye model; typical until then

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [UI-SPEC 5.6](../spec/UI-SPEC.md#56-the-roi-following-the-eye-draft), [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)
- **Was cited as:** UI-SPEC 5.6 decision 8 (before the log)

Question 8 of the draft of [5.6](../spec/UI-SPEC.md#56-the-roi-following-the-eye-draft), added when the ROI began to follow the eye's center ([D362](362-the-roi-follows-a-head-estimate.md)): the 1.2 in `center = glints + k × (glints − pupil)`: the typical eye's value for everyone (the draft), or fitted at each calibration that uses glints (the value that keeps the center still across the targets) and kept with the calibration? Following doesn't need it exact; the measure, as a record of head slip, would be better fitted.

The PI: fitted during calibration, for now only by the calibrations that produce an eye model; the typical 1.2 until one has run, and with other calibrations. The value is the subject's cornea, so it is kept in the eye model's shape (with no target, by a placement by hand). A test: a calibration that produces an eye model fits k close to the rendered eye's own geometry.

What came after: built on 2026-11-17 in a better form: the slip's k and its map from the sensor's pixels came from the rig's geometry (`slip_geometry`: the eye's shape through its camera's pinhole, with the nearest light's reflection) instead of the typical 1.2, which had left the goggles' center wobbling 5 px as the eye turned; the 3D eye model's grid fitted each eye's k (`center_k`), 0.916 and 0.920 on the rendered goggles against the rig's 0.919 ([D172](172-track-slip-first-then-follow-head.md)). That fit then went with the eye model's own shape: k, fitted on the glints, measures the cornea's center, so `center_k` went ([D202](202-the-eye-model-owns-its-shape.md)).

Revised by [D172](172-track-slip-first-then-follow-head.md), [D202](202-the-eye-model-owns-its-shape.md).
