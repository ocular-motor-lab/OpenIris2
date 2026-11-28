# D510. Angles are the plain conversion of the quaternion, through one module: Fick only, with a Listing torsion column

- **Date:** 2026-11-27
- **Who:** the PI
- **Spec:** [SPEC 9.3](../spec/SPEC.md#93-rotations), [SPEC 9.4](../spec/SPEC.md#94-converters), [PLUGINS-SPEC 8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens)

**The decision** (the PI, 2026-11-27, issues [#85](https://github.com/ocular-motor-lab/OpenIris2/issues/85) and [#94](https://github.com/ocular-motor-lab/OpenIris2/issues/94)):

- Orientations are quaternions inside; Euler angles exist only at an edge (a column, a setting a person types, a message), and only through `euler.hpp`: `euler_zyx_from_quaternion`, `fick_quaternion`, `direction_of_angles`, `angles_of_direction`. The ~20 hand-written copies are gone.
- **Fick (ZYX) only.** There is no `euler_sequence`, no Helmholtz option: one definition, in the subject's signs (positive to the right, up, clockwise), the plain conversion with no negation (with the frame of [D509](509-frame-is-x-forward-y-right-z-down.md)).
- An eye's orientation carries a third angle, the **torsion**, as its Fick third angle, and a column `listing_torsion`: the deviation about the line of sight from Listing's law's orientation there. What a tilt of Listing's plane, or a measured torsion, adds is in it; the Fick torsion alone contains the false torsion of oblique gaze.

**Not taken.** Two Euler conventions chosen by a setting: every file and every client would have to say which it used.
