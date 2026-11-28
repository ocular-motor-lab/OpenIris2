# D525. Four small conventions: degrees everywhere, no `point_px`, a Fick target, a camera's roll is its pose's

- **Date:** 2026-11-27
- **Who:** the PI
- **Spec:** [SPEC 9.2](../spec/SPEC.md#92-3d-frames-calibrated-data), [SPEC 9.3](../spec/SPEC.md#93-rotations), [OMLAB-SPEC 4](../spec/OMLAB-SPEC.md), [outputs README](../outputs/README.md)

**The decision** (the PI, 2026-11-27, issue #85: "camera roll is not a thing of its own, right? it is part of the pose of the camera in world coordinates.. others sound good"):

- **Degrees.** `oi/face/detection.search_angle` and the head's `angle` in `sam/model/gaze_iris` were radians, the only two: they are degrees, clockwise as displayed; the code inside keeps radians.
- **`oi/gaze/screen_point.point_px` is dropped:** it was never filled, and its y was down where `point`'s is up.
- **`oi/target` is Fick** like the calibration's targets and gaze. OMLab Mobile places a target at d·tan(x°) across and d·tan(y°) along, each axis on its own; the Fick angles of the line to it are h = x° and v = atan(tan y° · cos x°), 0.1° from the app's v at 10° and 7.5°.
- **A camera's roll is the third Euler angle of its pose in the world frame** (Fick ZYX, x forward, y right, z down): `rig.camera<N>.yaw`, `.pitch` and `.roll` are one description, roll positive clockwise seen from behind the camera. The rendered source's own camera roll (a preset's `roll`, "the image turned clockwise", the opposite sense, always 0, no setting any more) is deleted: a camera that is turned is the rig's.
