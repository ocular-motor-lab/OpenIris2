# D256. The eye's two centers, as one parameter: the vertical-to-horizontal reach ratio

- **Date:** 2026-11-24
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens), [PLUGINS-SPEC 8.5.4](../spec/PLUGINS-SPEC.md#854-the-eye-population)

The 3D eye model of [8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens) was one sphere: the pupil is `center + pupil_distance × axis`, so the same excursion in the image for the same angle up as aside (to the camera's perspective). The PI: *"to look at targets 20 deg apart vertically the pupil apparent motion will be typically less than moving horizontally … how can we have different centers?"*, then *"I think we need that parameter, it is among the easiest to fit probably and one that will account for a lot of error"*.

An eye turns about two axes, and they needn't meet: Fick's gimbal turns it about a vertical axis fixed in the head (through `A`), then about a horizontal axis it carries (through `B`), `B` in front of `A` by `d` along the line of sight at the primary position. With `s` the pupil's distance from `B`, the whole eye (the globe and the cornea with the pupil) moves `d · sin ψ` sideways as it turns aside (0.34 mm at 20° for 1 mm) and does not move for a turn up or down; the pupil's reach is `s + d` aside and `s` up and down. For `d` = 1 mm and `s` = 10.4 mm, 20° up is 3.56 mm of the pupil's motion and 20° aside 3.90 mm, 0.91 of it (the human's measured centers give about 0.82, 2 mm apart).

**The parameter is the ratio, not the distance `d`.** The PI: *"the new parameter should be a ratio as well, how much smaller the ratio of vertical is with respect to horizontal"*. So `ρ = s / (s + d)`: with no unit it needs no `R` (the scale of [D271](271-the-eyes-priors-as-ratios-the.md)), its prior is its own (the population's 0.82, width 0.10, absolute), and `d = s (1/ρ − 1)` follows (in mm, shown read-only). `ρ` = 1 is the model before this: one center, a sphere.

A horizontal and a vertical gain had existed before, typed in px/deg (the *Gaze (fixed gain)* calibration, gone 2026-11-11) and as the regression's two maps; the 3D eye model had none.

What the data tell: `ρ` from the targets' extents, up against aside, independent of the depth and the scale, so it is fitted with the depth held; with only a row of targets aside it can't be told and stays the population's. The ratio is a catch-all (it holds what makes a vertical turn show less than a horizontal one: two centers a mm or so apart, the camera's elevation if the rig has it wrong, a pixel that isn't square, the upper lid pulling the pupil's centroid) and is reported as the ratio read from the data, not as anatomy; the rendered eyes (one center) give 1. The reports of separate horizontal and vertical centers were not checked against a source.

The kinematics that go with it: [D257](257-whole-body-moves-with-the-gaze.md), [D258](258-globe-center-follows-the-horizontal-gaze.md). Built 2026-11-24 (the same commit as the eye population, [D271](271-the-eyes-priors-as-ratios-the.md)).
