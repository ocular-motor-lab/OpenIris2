# D516. The head, world and rig frame is x forward, y right, z down

- **Date:** 2026-11-27
- **Who:** the PI
- **Spec:** [SPEC 9.2](../spec/SPEC.md#92-3d-frames-calibrated-data), [SPEC 9.3](../spec/SPEC.md#93-rotations), [PLUGINS-SPEC 8.11](../spec/PLUGINS-SPEC.md#811-frames-and-references), [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)

**The question** ([#85](https://github.com/ocular-motor-lab/OpenIris2/issues/85), asked while planning the milestone *0.2: Interfaces frozen*): the head, world and rig frame was x forward, y left, z up. Its right-hand rotations ran left and up, while the subject's own angles (horizontal to the right, vertical up, torsion clockwise) are the other way about two of the axes, so every Euler column carried a hand-written negation, in about twenty copies of an `atan2`/`asin`. A frame is part of every position, direction and quaternion in a file, so changing it after the freeze breaks every recording and calibration ([#80](https://github.com/ocular-motor-lab/OpenIris2/issues/80)).

**The decision** (the PI, 2026-11-27, issue [#94](https://github.com/ocular-motor-lab/OpenIris2/issues/94)):

- The head, world and rig frame is **x forward, y right, z down**, right-handed. The right-hand rule is the subject's rule: a rotation about z, positive, turns the eye or head to the right (horizontal); about y, positive, up (vertical); about x, positive, clockwise as the subject sees it (torsion). The Euler columns of a head, an eye or a camera are the plain conversion of its quaternion; none negates an axis.
- All at once: positions, directions, quaternions, `rig.camera<N>.x/y/z` (the names stay, z is down), `rig.lights`, `source.rendered.head_y/z` and the head tracker's and Varjo's conversions, in one change. No setting chooses a frame, no old form is read or converted ([D63](063-no-backward-compatibility.md)).
- The screen's x is to the right and y up, as before (a screen is not the head's frame).
- The calibration record's version goes from 5 to 6, and the profile's from 1 to 2 (its rig, the cameras' places and the lights, is in the frame); a version-5 record or a version-1 profile has its numbers in the earlier frame, is refused with a message saying so and what to do, and is not read ([D518](518-eye-outputs-by-prefix-gaze-in-the-world.md)).

**What it changed.** A vector is `(x, -y, -z)` of what it was, a head or eye quaternion `(w, x, -y, -z)`, the camera-to-head rotation is multiplied by a half turn about x, the head's and a camera's Euler `z` and `y` change sign, an eye's angles do not change at all. The words (left, up, right, down) are converted to axes in one place (`direction_of_angles`, `angles_of_direction`); the rendered eyes' pictures are byte-identical before and after.

**Not taken.** Keeping y left, z up and negating in the Euler conversion: the negation is the thing that was copied twenty times. A choice of frame in a setting: two frames in every file for ever.
