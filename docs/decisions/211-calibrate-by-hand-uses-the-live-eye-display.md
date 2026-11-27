# D211. Calibrate by hand uses the same display as the live eye overlay, unclipped, with the corners

- **Date:** 2026-11-21
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.8.1](../spec/PLUGINS-SPEC.md#881-the-eye-model-placed-by-hand), [PLUGINS-SPEC 8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens)

Until then *Calibrate by hand* drew the eye model orthographically (`eye_drawing`, `eye_model.hpp`), its globe sized by the pixel size at the pupil: about 18 % bigger than the globe's outline through the camera, which made it look like the lids' sphere. The PI, when the eye model got its overlay on the eye ([D230](230-the-eye-model-on-the-image.md), [D235](235-the-eye-models-overlay-is-the.md)): *"in the calibrate by hand, let's just use the same display with maybe the addition of the corners for the eyelids"*, and about clipping *"in calibrate keep everything! we need to see the corners"*.

So Calibrate by hand draws what the live overlay draws, from `calibration.preview`'s placed eye and turn: the eye placed in 3D as Apply would place it and turned by the frame's pupil, drawn as the component's eye mark draws it (its globe's outline and grid, its cornea's cap, the iris on its own plane through the cornea), with the handles (the globe's center as a cross, which the live overlay has none of, the cornea's o, the corners), and nothing clipped to the image there. The orthographic drawing (`eye_drawing`) went. Commit 53580f3, 2026-11-21. Related: [D207](207-the-eyes-corners-are-typical-until.md) (the corners are typical until moved).
