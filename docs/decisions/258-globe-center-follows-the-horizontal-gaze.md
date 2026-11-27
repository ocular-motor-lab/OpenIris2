# D258. The globe's center follows the horizontal part of the gaze: no Fick or Helmholtz chain, no second parameter

- **Date:** 2026-11-24
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens)

How the globe's center moves with the gaze ([D257](257-whole-body-moves-with-the-gaze.md)) was settled as one coordinate-free law instead of a chain of rotations. The PI: *"I think fick and helmholtz are good for descriptive purposes but it is not good to use them for kinematics like this"*; and *"we just need to figure out the inverse kinematics of how to rotate and translate the globe to make the visual axis point at the calibration targets"*.

The law: the orientation is Listing's (`eye_orientation`: Listing's turn from the primary position, and the torsion about the line of sight); the translation is a function of the gaze `g` (a unit vector in the head's axes, `e_x` the primary position) and nothing else, no angles in a chain, no order, no history: `center_at(g) = rest_center + d · P_h (g − e_x)`, `d = s (1/ρ − 1)`, `P_h` the projection on the horizontal plane. So the pupil is `rest_center + (s I + d P_h) g − d P_h e_x`, an ellipsoid about `rest_center − d e_x` with semi-axes (`s / ρ`, `s / ρ`, `s`); `ρ` = 1 is a sphere, today's model then. Sideways for a turn aside, `d · g_y`; the vertical part of a turn moves the globe's center by nothing but the depth of `d (g_x − 1)`. An oblique turn needs no rule: the law is linear in `g`.

**Against the chains it replaces** (a computed check, `d` = 1 mm, `s` = 10.4 mm): the globe's center agrees with the Fick chain's within 0.06 mm at 20° aside and 20° up and 0.13 mm at 30° and 30° (identical on a turn aside, 0.06 mm of depth on a turn up) and so does the pupil, by the same amounts (it is the center plus `s · g` in both), so what the chain would say about oblique turns is within what the data can tell.

**Not taken:** a rule that makes the pivot's depth a function of the turn's axis in Listing's plane agrees on a turn aside and up, but is off by 0.25 mm at 20° and 20°, and its translation has a cusp at the primary position (the axis is undefined there). The Helmholtz chain, equally a description, puts the globe's translation vertically where the Fick puts it sideways; the pupil can't tell them apart, and neither is used.

**No second parameter** for the difference between the two chains. The PI: *"I don't think we need to fit that second parameter. The differences must be tiny"*.

**The inverse kinematics of a target** (a calibration needs the gaze that points the visual axis at a target): the direction from the eye to the target is the line of sight; Listing's turn and kappa give the pupil's axis; `center_at` gives where the eye is, hence the direction to the target from there, which moves the line of sight by about `d · g_y` over the target's distance (0.03° for 0.34 mm at 600 mm): one more pass of the same two steps.

Revised in the build by [D263](263-kinematics-about-the-visual-axis.md) (the `g` of the law is the visual axis, not the pupil's axis). Related: [D256](256-two-centers-as-one-reach-ratio.md).
