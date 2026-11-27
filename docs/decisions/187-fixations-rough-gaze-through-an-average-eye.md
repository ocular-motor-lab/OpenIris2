# D187. On fixations, the rough gaze is the calibration's, else the pupil through an average eye

- **Date:** 2026-11-19
- **Who:** Claude, not asked of the PI
- **Spec:** [PLUGINS-SPEC 8.8.3](../spec/PLUGINS-SPEC.md#883-n-targets-on-a-files-fixations)
- **Was cited as:** PLUGINS-SPEC 8.8.3 decision 2 (before the log)

Not asked of the PI: the calibration's own gaze (`oi/gaze/conjugate_angles`, from its model in effect) is used when it is there wherever the pupil is; otherwise each eye's pupil goes through an average eye (the degrees per pixel the rig's camera gives for a point 10.4 mm from the eye's center, [8.8](../spec/PLUGINS-SPEC.md#88-one-target-and-a-model-from-the-start)), about where it was most of the stretch (its median), the eyes averaged. The reason: it runs on a file before anything is calibrated, and the 3D eye model gives no gaze until something places it. The rough gaze has its zero unknown; it is enough to find fixations and tell the targets apart. A calibration that gives no gaze in degrees can't run on fixations. Related: [D74](074-pupil-regression-average-eye-gain.md), [D194](194-n-targets-on-a-files-fixations.md).
