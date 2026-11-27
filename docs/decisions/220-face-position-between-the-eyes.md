# D220. The face's position is the point between the eyes, not the nose tip

- **Date:** 2026-11-21
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)

**The position of the head from a camera's view of the face** (`head.sensor`, part 3 of [8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)): the face's pose turned and moved by the camera's place in the rig (`rig_camera_pose`: x from the head toward the camera, z the image's up). Until 2026-11-21 the position was the nose tip's, as the face step measures it, not the point between the eyes, and the spec listed as not built the face's offset from the nose tip to the point between the eyes (planned in the part 4 draft of 2026-11-17: a face's pose is the nose tip's, so it needs the offset). Since 2026-11-21 the face step's generic face has its origin midway between its outer eye corners, which is the point between the eyes, so the position is that point (the world's origin is midway between where the rig says the eyes usually are); the nose tip had been 43 mm off.
