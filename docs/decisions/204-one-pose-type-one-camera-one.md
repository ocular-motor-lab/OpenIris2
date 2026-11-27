# D204. One pose type, one camera, one vector

- **Date:** 2026-11-20
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)

**One pose type, one camera, one vector** ([8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head) part 5): `geometry.hpp`'s `Pose`, `Camera` (pose and `Intrinsics`) and `Vec3` arithmetic in place of `HeadPose`, `CameraSlip`, `RigCameraPose`, the axes triples and the private vector types; the mirror is the lens's. Same numbers.

From PLUGINS-SPEC 8.12 part 5: the PI's words that this change answered, from the part's lead (the first, 2026-11-18, began part 5, [D180](180-eye-model-one-chain-of-poses.md)): *"It should just be a pose and position of a camera, head, or eye, all related by matrices"*, and, of what had grown since, *"wouldn't it be better to just use intrinsic and extrinsic matrices?"* and *"do we have a consistent representation of poses?"* (2026-11-20). The spec gave the date 2026-11-20 for `geometry.hpp`; the private vector and axes types (`V3` in the eye model and the eyelid step, the eye model's duplicate axes struct) went with the change, and the rendered eyes kept their own vector math, since the truth the tests measure against does not compute with what it tests. Still *Next* when it was written: the eye model's camera seen from the eye (`EyeCamera`'s azimuth, elevation and roll) as a pose, then the eye projected through the lens ([D205](205-the-eye-model-in-3d-through.md)).
