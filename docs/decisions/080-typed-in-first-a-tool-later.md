# D80. Typed in first; a camera calibration tool later, copied from the old OpenIris's

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.9](../spec/PLUGINS-SPEC.md#89-the-camera-calibration), [PLUGINS-SPEC 8.10](../spec/PLUGINS-SPEC.md#810-what-a-calibration-reads), [PLUGINS-SPEC 8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)
- **Was cited as:** PLUGINS-SPEC 8.10 decision 2 (before the log)

Question 2 asked which procedures first: typed in; a printed pattern; from the device; the mirror checked by a grid. The decision: the rig's numbers are typed in (or given by the source) to start with, with the numbers a profile for a known rig carries (the lab's rigs, the rendered eyes' rigs, a Varjo headset); that is the default and enough for the eye model to start. A camera calibration tool comes later, copied from the old OpenIris's (the one it got on 2026-11-04, *Tools > Camera calibration*: `CameraCalibrator.cs`, `CameraCalibrationTarget.cs`, `CameraCalibrationForm.cs`, `tools/make-calibration-target.py`, its manual page `camera-calibration.md`) with the PI's permission: it is the PI's code (UC Berkeley, 2026), so the license question of 8.5.1 doesn't stop it. Not built then.

What the old tool does, as the spec described it: eye cameras see 3 to 4 cm with a few mm of depth of focus, so the usual tilted checkerboard is mostly out of focus; instead a printed page of flat dot grids, one per eye at the eyes' place, facing forward, moves in known steps along the head's forward axis (a micrometer stage or spacers), and how the dots grow and move gives each camera's pixels per mm at the eye, focal length, distance, direction seen from the eye, roll, and radial distortion (k1). Both eyes at once; the printer's scale measured on the page's rulers. Without the steps it still gives the pixels per mm and the roll, the distance assumed.

The old OpenIris (2026-11-02, "Camera extrinsics and lights as system settings, kept in the calibration") had per camera the intrinsics (focal length for the whole sensor, the principal point at its center, square pixels) and the extrinsics (OpenCV's rotation and translation from the head frame, x forward, y left, z up, mm, origin at the center of the eye the camera looks at, or between the eyes for a camera that sees both, to the camera's), the lights in mm from the point between the eyes, with the distance between the eyes: all settings of the eye-tracking system (the rig), copied into each calibration when it is made. Unknown extrinsics: the camera faces the eye at 50 mm. OpenIris 2 starts from the same model.

The other two ways, from the device (a headset's own calibration of its cameras, when its SDK gives it: VARJO-SPEC question 6) and the mirror checked by a grid (whether the pupil moves left or right when the eye turns to the subject's right tells it), were not asked for and are still not built.

The tool was built 2026-11-22 as the Cameras stage's third procedure, with the printed dot grid: [D249](249-with-the-printed-dot-grid.md), [D247](247-the-cameras-stage.md).
