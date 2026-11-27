# D263. The kinematics are about the visual axis

- **Date:** 2026-11-24
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens)

When the planned changes of the eye model were built (the PI: *"then in this thread, implement all the changes planned"*), the law of [D258](258-globe-center-follows-the-horizontal-gaze.md), written for the pupil's axis `g`, was made about the visual axis. The PI: *"the kinematics should be done with regard to the visual axis"*.

As built: the center follows the horizontal part of the line of sight at zero torsion, found from the pupil's axis through kappa (`line_of_sight`, the move kept for the last gaze), so at the primary position the globe is at rest even with kappa, and the pupil and the cornea's apex, on the pupil's axis, are points of the body. The ellipsoid of the pupil, exact with no kappa, is then the first guess of the inverse (`eye_pupil_axis`), which goes on with the camera's ray against the pupil's sphere about the center at that gaze until it settles (a few rounds); the forward and the inverse agree to 1e-9° over 200 random gazes, ρ = 0.8, with kappa, in both mirror modes. Listing's primary position is in the same kinematics: `primary_pitch_deg` (locked at 0) pitches the frame Listing's law holds in.

Revises [D258](258-globe-center-follows-the-horizontal-gaze.md) in what `g` is. Related: [D257](257-whole-body-moves-with-the-gaze.md), [D196](196-kappa-a-turn-fixed-in-the.md).
