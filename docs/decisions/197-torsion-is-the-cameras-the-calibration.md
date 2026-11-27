# D197. Torsion is the camera's; the calibration gives the head's

- **Date:** 2026-11-19
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5.1](../spec/PLUGINS-SPEC.md#851-torsion-from-the-iris-pattern)

**Torsion is the camera's; the calibration gives the head's** ([8.5.1](../spec/PLUGINS-SPEC.md#851-torsion-from-the-iris-pattern)): the torsion step uses the eye model to undo the distortion and reads the Fick angles in the camera's frame; `gaze.eye_model` turns the eye's orientation into the head's in 3D, exactly (the PI: "for distortion purposes, not for 3d pose determination", "Yes, make it exact"). No eye-model-in-the-image step: the steps that place the eye keep their inputs (the PI: "it just trades between more steps or more inputs moving around"). Built.

From 8.5.1: the search range `max_torsion` went from ±15° to ±25° (the PI, 2026-11-19: *"It is possible to have more torsion"*): the torsion is the camera's, so the range covers the head's roll before a camera on the world too. The head's torsion is exact for any gaze and any turn (the PI: *"Yes, make it exact"*), where subtracting the camera's roll is off by up to a degree or more for a large roll and the eye far from the axis it turned about.
