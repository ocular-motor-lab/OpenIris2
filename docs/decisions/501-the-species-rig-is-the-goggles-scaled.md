# D501. A species' rig is the goggles' rig scaled by the same factor as the eye

- **Date:** 2026-11-24
- **Who:** the PI
- **Spec:** [SPECIES-SPEC 4](../spec/SPECIES-SPEC.md#4-the-profiles)
- **Was cited as:** SPECIES-SPEC 10 decision 3 (before the log)

Decision 3 of the PI's block of 2026-11-24: **the rig is scaled by the same factor as the eye: yes.** The PI's rule was *very simple*: one scale for the whole scene ([D499](499-scale-the-whole-scene-by-the-globes-radius.md)).

A species' profile uses the goggles' rig scaled by `s` = `R` / 12.33 mm: the `custom` setup, the camera's distance 70 `s` mm and the LED's distance and disc scaled by `s`, with the goggles' lens and pixels. The image is then the **same image** of a smaller or larger eye, so every threshold in pixels of the core's human profile is right for the species and the pupil is the same number of pixels. A real rodent rig is closer and magnified; this is a deliberate simplification, a general rule that is not fitted to the images, said so in each profile's README.
