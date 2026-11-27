# D160. On an eye model each lid is held to a sphere around the eye and to the corners

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 24.10](../spec/PLUGINS-SPEC.md#2410-the-eyelids-on-the-eye-model-each-lid-on-the-globe-through-the-corners)

The PI, on the free arches of the first step: *"the eyelid tracking is not very good … I think it should be better locked to the eye model"*. Earlier, on 2026-11-15, when the step was drafted: *"maybe instead of fitting a parabola we should fit whatever a projection of a circle on a sphere makes"*. The draft of 24.7 had put it among the things not in the first draft: with an eye model each lid is a circle on a sphere around the eye, whose image is an ellipse; with the globe's center and size on the image each lid is one or two numbers, the corners are where the two circles meet, and the lids near the corners follow the eye instead of a parabola's extrapolation. Without a model a free ellipse has five numbers, too many for the stretch across the iris where it is measured, over which a parabola differs from it by well under a pixel: the parabola until a model is there. A calibration that places the globe, the cornea and kappa by hand ([8.8.1](../spec/PLUGINS-SPEC.md#881-the-eye-model-placed-by-hand)), drafted separately, would give a model without targets; it was built, and 24.10 was drafted with six questions on 2026-11-16.

What was loose (24.9): each frame's lid was a free parabola, three numbers, fitted on 16 columns across the iris; the corners were where the two parabolas cross, held as a 2 s median, mostly outside the picture, so extrapolated, and the outline between the iris and the corners bent with them; nothing tied a lid to the eye, so a lash line or the iris's edge with a similar arch could win. On an eye model each lid is held to a sphere and to the corners, one number a frame, so a lash line or the iris's edge can win only if it fits them.

The draft's lid was the circle where a plane through both corners cuts the sphere, the plane turning about the line between the corners like a hinge, each lid one number a frame (the elevation of its middle, in degrees as seen from the eye's center). Built on 2026-11-16, after the two decisions that building it showed, it became a fuller arch ([D168](168-a-fuller-arch-its-fullness-fitted.md)).

The six questions were answered the same day, the two that building showed, and a later one: [D161](161-the-lid-corners-found-and-moved-by-hand.md), [D162](162-one-lid-sphere-bigger-than-the-globe.md), [D163](163-lids-on-the-globe-only-with-a-model.md), [D164](164-each-lids-elevation-in-degrees-too.md), [D165](165-sample-videos-eye-models-placed-by-claude.md), [D166](166-the-corners-looked-worst-test-first.md), [D167](167-corners-beyond-the-image-placed-by-hand.md), [D168](168-a-fuller-arch-its-fullness-fitted.md), [D207](207-the-eyes-corners-are-typical-until.md).

Measured on the rendered eyes (the model placed where the truth puts the globe, an iris 260 px across, medians; their lids are not exactly this shape), through the camera's lens ([8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens)), on 2026-11-20:

| | Free arches | On the model, the typical corners | Corners placed at the truth |
|---|---|---|---|
| Inner corner, from the truth | 112 px, wandering | 6 px, fixed | 0 |
| Outer corner | 83 px, wandering | 6 px, fixed | 0 |
| Upper lid at the pupil's column | 1.6 px | 2.1 px | 2.4 px |
| Lower lid | 4.6 px | 3.8 px | 3.5 px |
| Each lid's elevation (upper, lower) | | +1.2°, −1.0° | +1.1°, −0.7° |

The typical corners are the rendered eyes' own directions, so on them they are off only by the sphere (13.5 mm, the rendered lids' 13.8): the table says the lids are right through the corners, not how far a real eye's corners are from the typical ones.
