# D126. Only the 3D eye model's calibration places the eyes, by every procedure

- **Date:** 2026-11-15
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)
- **Was cited as:** PLUGINS-SPEC 8.12 decision 8 (before the log)

**Only the 3D eye model's calibration places the eyes,** by every procedure (part 4); the regressions read the places and don't change them.

It answered the first draft's question 3 of [8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head), "Which calibrations may move the eyes' places", proposed as the 3D eye model's grid only, at first (with a world-fixed camera a one target could too, from the eye's center in the image). Decided 2026-11-15 as *only the 3D eye model's grid moves the eyes' places, at first*. The decision widened as the eye model's other procedures came to place the eyes: one target (part 1b, 2026-11-17) and placing by hand (part 4, 2026-11-17: every procedure sets each globe in the image, lifts it to 3D on its camera's line of sight at the head's distance, and keeps it as `place_mm` with the head the two give), which is the wording of the decision now. The regressions read the places, to aim their targets and to put gaze on the screen, and never change them. See [D110](110-eyes-places-default-from-the-rig.md), [D171](171-head-place-and-roll-from-eyes.md), [D178](178-the-globes-in-3d-rigid-with.md).
