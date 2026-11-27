# D169. The rig is known: what is not known is the head's pose in it

- **Date:** 2026-11-17
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)
- **Was cited as:** PLUGINS-SPEC 8.12 decision 10 (before the log)

**The rig is known:** the cameras' places, how they're turned and their lenses, calibrated or typed in. What's not known is the head's pose in it.

With [D170](170-head-distance-yaw-pitch-assumed.md) and [D171](171-head-place-and-roll-from-eyes.md) it answered question 6 of the draft of [8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head) ("from the eye models, the rig known"). Built 2026-11-17 (part 1b): each camera of the rig points at the pupil of an eye where eyes usually are, looking straight ahead (a camera that sees both eyes: midway between them), as the rendered eyes' cameras do, and that pupil shows at the lens's center. The rig gained each camera's sensor size (`rig.camera<N>.sensor_width`, `.sensor_height`), which says where the lens's center is in the images: given by the rendered and synthetic eyes and the simulated headset, typed in otherwise; 0 (not known) keeps the eyes where the rig says. `eye_center_from_image()` and `camera_seen_from()` (`eye_model.hpp`) are the pinhole of the rig's lens. Not built: the real sources' sensor sizes (the Varjo headset's, the webcam's, the Teledyne cameras'), typed in until then.

Because the rig is known, the eye model does not fit the camera's direction ([D171](171-head-place-and-roll-from-eyes.md)), and a wrong rig costs accuracy that the grid used to take up: a rig 9° off in azimuth, 6° in elevation and 4° in roll left gaze about 3° off after a correction (the bench's test then had its rig corrected).
