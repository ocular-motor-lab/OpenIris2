# D92. Each eye's angles are relative to the head, in every rig

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.11](../spec/PLUGINS-SPEC.md#811-frames-and-references)
- **Was cited as:** PLUGINS-SPEC 8.11 decision 1 (before the log)

Open question 1 of 8.11, answered: the head, in every rig. Each eye's angles (`oi/gaze/angles`, `direction`, `eye_orientation`) are relative to the head, as SPEC 9.2 has it. A world-fixed camera's view of the eye has the head's pose undone (with a chin rest, the rig's constant); a head-fixed camera's is already in the head. Gaze on the screen and gaze in the world are their own outputs. In the first draft this was one row of a "What each output is relative to (proposed)" table: the head for the angles, the world for gaze in the world ([D94](094-gaze-in-the-world-is-an-output.md)), the screen for `oi/gaze/screen_point`, the world for the head's orientation and position, and the head's rest posture for `oi/head/relative` (to be the head pose box's optional zero; that output went, see [D95](095-the-one-target-also-zeroes-the-head.md)).

Built in the 3D eye model (8.12 part 5). *Not built:* a regression's gaze in the head's frame (its targets are the rig's).

Related: [D36](036-calibration-works-in-gaze-angles-in.md).
