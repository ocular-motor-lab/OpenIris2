# D95. The eye's one target also zeroes the head

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.1](../spec/PLUGINS-SPEC.md#81-collect-fit-apply), [PLUGINS-SPEC 8.11](../spec/PLUGINS-SPEC.md#811-frames-and-references), [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head), [PLUGINS-SPEC 21.9](../spec/PLUGINS-SPEC.md#219-open-questions)
- **Was cited as:** PLUGINS-SPEC 8.11 decision 4 (before the log)

Open question 4 of 8.11 and 21.9 question 8 (how head movements are calibrated), answered: the eye's one target sets the head's zero too. The subject looks at the center with the head at rest, and that one run places the eyes (8.8) and, when the rig measures the head, takes the head's zero: in a headset the heading ([D93](093-headset-world-keeps-gravity-up.md)); on a desktop the screen is the world, so there's no head zero to take. A blended calibration (8.1): one collection, two fit steps. No separate *Set head reference*. With the head pose box replacing `head.reference` and `oi/head/relative` (decided 2026-11-09, [D34](034-head-pose-comes-from-one-box.md)), they went; the zero is applied by quaternions (rest⁻¹ × now), exact for a pitched or rolled rest. Which output holds the device's own pose and which the zeroed one, with the source giving the head (VARJO-SPEC 10), was left to be settled when built.

As built: `head.reference` has no procedure of its own and joins any `one_point` (`Calibration::joins`), keeping the tracker's median heading and position, `oi/model/head_reference`, for `head.sensor`. The device's own pose is `oi/head/tracker_pose`, the zeroed one `oi/head/orientation` and `oi/head/position`. The head's other zero, the head fixed, is the head model's `head`, with the head decisions of 8.12 ([D179](179-the-head-is-fixed-or-measured.md)).
