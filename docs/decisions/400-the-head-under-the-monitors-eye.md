# D400. The head under the Monitor's eye images

- **Date:** 2026-11-17
- **Who:** the PI
- **Spec:** [UI-SPEC 6.2](../spec/UI-SPEC.md#62-events-and-cameras), [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)

**The head under the Monitor's eye images** (the PI; first a slice in the Eyes tab, then "better in the monitor"): when a step gives the head's pose, the head in 3D and its pitch and roll in a bullseye, small. The angles are the pose's own (the PI's choice): a gravity output (`oi/head/gravity`, from a headset, a phone or an IMU) was the other way, not built. The Monitor, scrolling: frames more than two apart are never joined (a lone one a dot), where a spacing rule joined sparse frames.

From UI-SPEC 6.2: the PI, 2026-11-17: *"a small head pose display… Maybe that's weird but I think it will be useful"*; it was first placed beside the eyes in the Eyes tab, then *"better in the monitor… more consistent"*. What the head is relative to: the head in the world (from 2026-11-17, [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head), part 3, [D174](174-build-the-head-pose-simply-first.md)): a headset's turn from its heading at rest with its tracking's pitch and roll, which are gravity's, as the PI chose them over a gravity output; with a face camera or a chin rest, facing the screen squarely is zero. The display's tooltip says so.

Related: [D93](093-headset-world-keeps-gravity-up.md) (a headset's pitch and roll are gravity's), [D179](179-the-head-is-fixed-or-measured.md) (where the head's pose comes from).
