# D171. The head's other two translations and its roll come from the eye models; the camera's direction is the rig's

- **Date:** 2026-11-17
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)
- **Was cited as:** PLUGINS-SPEC 8.12 decision 12 (before the log)

**Its other two translations (sideways, up) and its roll come from the eye models,** each eye's model calibrated relative to its camera: where each eye is in the rig, so the head's place, its roll and the eyes' distance (no typed-in eye distance). The eye model takes the camera's direction from the rig, seen from where the eye is, rather than fitting it (fewer unknowns, and no trade-off with kappa).

Built 2026-11-17 (part 1b of [8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)). After a fit, where the fitted eye puts its center in the image (from the pupil's own positions at the targets, less where the eye puts the pupil from its center, so with glints too) is put on that camera's line of sight at the head's distance as the rig says ([D170](170-head-distance-yaw-pitch-assumed.md)). The fit then runs again from there, with that eye's own direction to each target ([D108](108-parallax-each-eye-own-direction.md)) and the camera seen from there, until the place moves less than 0.02 mm (a grid, up to 4 passes; one target, the same). The places are kept in `oi/model/eye` (each eye's `place_mm`), with the head they give (`head`: `left_mm`, `up_mm`, `roll_deg`, `eye_distance_mm`), and the calibration's message states it ("head 2.0 mm left and 1.5 mm down of where the rig says, roll +3.0°, eyes 60.0 mm apart"); later the head model took them ([D185](185-the-cameras-models-and-the-head.md)). There is no typed-in eye distance: the distance between the eyes is the distance between the globes.

The camera's direction used to be fitted by the grid, which took up what a wrong rig cost. Now the grid fits the eye's place in the image, the pupil's distance and kappa; the camera's direction and roll are the rig's, seen from the globe. On the bench a rig 9° off in azimuth, 6° in elevation and 4° in roll left gaze about 3° off after the correction (the bench's test then had its rig right).

Tested (`test_parallax.cpp`) on rendered eyes with the head 2 mm left and 1.5 mm low, rolled 3°, the eyes 3 mm closer than the rig says: one target finds each eye within 0.05 mm and the roll at 3.04°; a grid, within 0.15 mm and 2.88°; then each eye's gaze within 0.18° of its truth, the horizontal vergence within 0.004°, the vertical within 0.29° (each eye's own vertical error, either way). Related: [D127](127-an-eyes-place-is-three-numbers.md), [D169](169-the-rig-is-known.md).
