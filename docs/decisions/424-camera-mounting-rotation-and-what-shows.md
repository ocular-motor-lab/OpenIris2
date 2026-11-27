# D424. Camera mounting: rotation, and what shows with the image

- **Date:** 2026-11-25
- **Who:** the PI
- **Spec:** [UI-SPEC 4](../spec/UI-SPEC.md#4-setup), [UI-SPEC 5.2](../spec/UI-SPEC.md#52-cameras-view), [PLUGINS-SPEC 8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)

**Camera mounting: rotation, and what shows with the image** (the PI: *"rotation for upside-down or 90° cameras is similar to the mirror"*; *"camera views and all further processing should rotate the image according to the first one … roll is more of a small adjustment related to calibration"*): `rig.camera<N>.rotation` (0, 90, 180, 270) turns the frames before anything sees them, so the Cameras view, the Eyes, the steps and the recordings all have them as mounted; `roll` never turns the image. The Cameras view's camera rows are no longer a hand-typed list: each setting the engine declares `with_image` (a camera's exposure and gain from its source, its mirror and rotation from the rig) shows under its image, as a setting with a `preview` shows beside the eye in Eyes; the Rig card keeps all the rig's numbers. The N goes to the top or bottom edge when the nose lies above or below the image (a camera on its side). A rotated camera's ROI can't be moved there (it is in the sensor's own axes).

Related: [D423](423-n-marks-the-nose.md) (the N goes to the top or bottom edge for a camera on its side).
