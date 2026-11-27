# D125. One tolerance per rig or separate numbers: separate, for now

- **Date:** 2026-11-15
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)
- **Was cited as:** PLUGINS-SPEC 8.12 decision 7 (before the log)

**One tolerance per rig or separate numbers: separate, for now** (the regression's invariance range and the slip's warning, `pipeline.head.slip.range`), until they've been tried.

The first draft of [8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head) (2026-11-14) asked, as its question 2, for one tolerance per rig: how far an eye may sit from its usual place, used for the drawing's regions, a regression's invariance range and the warning; or separate numbers. The PI: not known yet, not having tried them. Separate until then, as before. So a regression's invariance range (the declared invariance of 8.10: a common shift of an eye image's points does not change gaze, over a range in mm) and the slip's warning range (first `calibration.gaze.eye_model.moved_range`, then `pipeline.head.slip.range`, 3 mm) are two numbers, each set on its own. A single tolerance per rig may come once they have been tried; that is not decided.
