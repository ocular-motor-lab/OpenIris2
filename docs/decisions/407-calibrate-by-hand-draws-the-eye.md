# D407. Calibrate by hand draws the eye as the overlay does; the eyes beside the gaze

- **Date:** 2026-11-21
- **Who:** the PI
- **Spec:** [UI-SPEC 12](../spec/UI-SPEC.md#12-calibrate), [PLUGINS-SPEC 8.8.1](../spec/PLUGINS-SPEC.md#881-the-eye-model-placed-by-hand)

**Calibrate by hand draws the eye as the overlay does; the eyes beside the gaze** ([12](../spec/UI-SPEC.md#12-calibrate), the PI: "in the calibrate by hand, let's just use the same display with maybe the addition of the corners for the eyelids. Looking at it I am not sure what the big circle is, is the actual globe or the eyelid sphere? It should be the globe!"; "the live view of the eyes that shows on the right should not show all the time, it should just be part of the live view that shows the targets and the eye position over it in 2d"): the placing view draws the model placed in 3D as Apply would place it (`calibration.preview`), with the component's own overlay marks, and the corners; the big circle was the globe drawn orthographically, sized by the pixel size at the pupil, about 18 % bigger than through the camera. The globe's outline is the edge to drag; the size typed is the pixel size at the pupil. In the Calibrate tab the eyes are in the Gaze card beside the field, not a column of their own.

Revises [D359](359-calibrate-shows-the-eyes-small-like.md) in where the eyes show in the Calibrate tab. Related: [D211](211-calibrate-by-hand-uses-the-live-eye-display.md) (the same display as the live overlay, unclipped, with the corners).
