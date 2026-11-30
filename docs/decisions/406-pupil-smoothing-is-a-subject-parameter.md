# D406. Pupil smoothing is a subject parameter; pupil softness is gone

- **Date:** 2026-11-21
- **Who:** the PI
- **Spec:** [UI-SPEC 5.3](../spec/UI-SPEC.md#53-subject-parameters), [UI-SPEC 8.2](../spec/UI-SPEC.md#82-subject-parameters)

**Pupil smoothing is a subject parameter; pupil softness is gone** (the PI: "I dont know what the pupil softness setting does at all"; "the smoothing should become a subject setting"): softness only moved where the pupil step's rays start, so it changed the pupil in about 1 % of frames (blinks), and its band around the threshold looked like the edge it didn't set. The edge is now halfway between the pupil's level and the iris's on each ray ([plugins](../plugins.md#oipupilcentroid)), and the threshold only says what's pupil. The smoothing (`pipeline.pupil.blur`) is per eye, under each eye, its preview the threshold's tint on the image smoothed.

Revises [D302](302-subject-parameters-are-independent-per-eye.md).
