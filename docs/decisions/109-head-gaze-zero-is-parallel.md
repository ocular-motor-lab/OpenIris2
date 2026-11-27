# D109. Gaze relative to the head: zero is looking parallel, in every rig; gaze on the screen is its own convention

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)
- **Was cited as:** PLUGINS-SPEC 8.12 decision 2 (before the log)

**Gaze relative to the head: zero is looking parallel,** straight ahead, in every rig; gaze on the screen is a convention of its own ([D124](124-screen-gaze-in-mm-and-pixels.md)). A zero at the screen's center was weighed and set aside, for one convention for the head's gaze.

The two conventions (the first draft of [8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head), 2026-11-14): gaze relative to the head (`oi/gaze/angles`, `direction`, `eye_orientation`, the conjugate angles, vergence) has zero looking parallel, straight ahead along the head's x axis, in every rig, as [D92](092-eye-angles-relative-to-the-head.md) has it; the vergence is then the true one, about 6° at a screen at 60 cm. Gaze on the screen (`oi/gaze/screen_point`, `conjugate_screen_point`) is where the line of sight meets the screen, from each eye's place and direction (and the head's pose, when it is measured), in place of the angles taken at the viewing distance. With the head where the rig puts it, the conjugate angles are zero at the screen's center, so the head's angles already are the degrees. See [D108](108-parallax-each-eye-own-direction.md) for the parallax that made the second convention necessary.
