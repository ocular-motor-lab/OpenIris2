# D499. Everything not the species' own is scaled by the globe's radius: one rule for the whole scene

- **Date:** 2026-11-24
- **Who:** the PI
- **Spec:** [SPECIES-SPEC 3](../spec/SPECIES-SPEC.md#3-what-changes-in-the-picture-and-what-does-not), [SPECIES-SPEC 2](../spec/SPECIES-SPEC.md#2-what-the-renderer-takes-from-a-population)
- **Was cited as:** SPECIES-SPEC 10 decision 2 (before the log)

Decision 2 of the PI's block of 2026-11-24: **scale everything by `s` = `R` / 12.33 mm** (lids, lashes, face, lights, camera), the simplest rule. The question was how the lids and the lashes should follow a species' size, since the renderer draws only the globe's geometry from the population and the rest is the human's eye. The PI: *"do what you think is best for scale lids as long as it is very simple"*.

The alternative, leaving the lashes and lids in absolute millimetres, would put human-sized lashes (3 to 7.5 mm on the human's upper lid) on a mouse's 1.7 mm globe, covering it. So **everything scales with the eye by `s`**, one rule for the whole scene, lids and lashes included: the lids' sphere and the face's plane, the lashes' lengths and thickness, the lights' discs and distances, the camera's distance. It is the same eye drawn smaller or larger, not a different one. `lashes` stays the setting it is; a species' own lash length is what a later version adds (the `lashes` block of [SPECIES-SPEC 5](../spec/SPECIES-SPEC.md#5-extension-points-for-later)). The rig is scaled by the same rule: [D501](501-the-species-rig-is-the-goggles-scaled.md).
