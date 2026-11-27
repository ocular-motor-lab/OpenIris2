# D502. A species' laterality is kappa alone, and the line of sight points to infinity

- **Date:** 2026-11-24
- **Who:** the PI
- **Spec:** [SPECIES-SPEC 4](../spec/SPECIES-SPEC.md#4-the-profiles)
- **Was cited as:** SPECIES-SPEC 10 decision 5 (before the log)

Decision 5 of the PI's block of 2026-11-24: **laterality is just kappa** (convention **X** of the eye-populations README), and **for the rig and the eye model the line of sight points to infinity**. The PI: *"just kappa"*.

The entry's `kappa_deg` is the optic axis's whole angle from the line of sight, so a lateral eye (a mouse's, 64° from head-forward) has a large one, and the eye model has no resting azimuth. For the rig and the eye model, at rest each eye's line of sight is straight ahead and the two are parallel, with no convergence: the eye model's rest gaze and the rig's fixation targets are at infinity in the head's frame (the same as the Eye model tab's portrait, [D272](272-the-portrait-the-eye-model-tab.md)). The optic axis is kappa from it, so a species' profile has **a camera that faces the pupil** (its azimuth the pupil's direction, as a real rig puts it beside a mouse's head). There is **no `both eyes` rig** for such a species: a camera that sees both eyes can't see eyes that look in opposite directions, so the core refuses the combination, naming the population (not built: section 6, item 5).

The direction the lids and the face open in is a second angle, added later the same day: [D497](497-the-orbit-orientation-is-a-population-key.md).
