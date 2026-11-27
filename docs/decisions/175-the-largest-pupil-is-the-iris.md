# D175. The largest pupil is the iris

- **Date:** 2026-11-17
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.13](../spec/PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand), [PLUGINS-SPEC 24.3](../spec/PLUGINS-SPEC.md#243-how-per-frame-and-view)

The PI, 2026-11-17, following the width set in Calibrate ([D147](147-iris-set-in-calibrate-not-eyes.md)): *"lets not make the max pupil size editable. It should just be iris size"*. `pipeline.pupil.max_radius` and its range with the smallest (*Pupil size*, `pipeline.pupil.size`) went, with the *size-min* and *size-max* previews and the five-camera profiles' values, with no old names kept. `pupil.centroid`'s rays look as far as `iris_radius_px`: the width a calibration uses over the pixel size at the pupil, the eye model's when a calibration found the eye in that camera (the eye's first view), else the rig's where eyes usually are; the whole eye region when neither is known. It is worked out again when the settings, the eye model or the camera change, not per frame. The step's rays start inside what's seen of the pupil and stop at its edge, so how far they may look doesn't move it: on the rendered eyes the pupil came out the same to 0.001 of a radius with the iris as with a radius set a bit above each pupil (UI-SPEC 13.3).

Since 2026-11-22 the radius is half the eye model's `iris_px` when a calibration found the eye in that camera and knows how the iris looks ([D245](245-the-iris-as-it-looks-in.md)), and the eyelid step scales by the same radius ([D241](241-the-eyelids-scale-from-the-iriss.md)).

From UI-SPEC 10 (the row of 2026-11-17): in the interface the *Pupil size* range became *Smallest pupil radius* alone, and in the same change the *Add a tracking step* button was renamed *Add a step*.

Revises [D302](302-subject-parameters-are-independent-per-eye.md).

Revises [D382](382-the-pupils-size-as-two-radii.md) (the pupil's size range of two radii became the smallest radius alone).
