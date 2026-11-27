# D252. The fits (1 target, the grid) do not read the iris

- **Date:** 2026-11-23
- **Who:** the PI, on the XR-4 recording
- **Spec:** [PLUGINS-SPEC 8.13](../spec/PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand), [PLUGINS-SPEC 8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)

The PI, 2026-11-23, working on the Varjo XR-4: *"the calibration should not use the iris at all"*. The pupil calibration, 1 target and the grid, stopped reading the iris. Until then the fits weighed the iris by its width in pixels (`iris_px`, the width expected held fixed across a fit's passes), so the scale at the eye, mm per pixel, was weighed between the rig's distance and the iris in every fit ([D245](245-the-iris-as-it-looks-in.md)). The measurements of 2026-11-22 had shown where that weighing could go wrong: on the frames where the finder failed, the demo's right eye model expected an iris 208 px wide (about 168 in the image) and the Varjo's 360 (the finder saw about 180 on the left eye), the eye models' scale and not the iris being off.

Now the camera's calibration and the rig (the head's pose) give the scale, and when they're off the eye fitted is bigger or farther than it is, its gaze the same after a grid (1 target keeps the gain the rig gives). The eye fitted keeps the width it had (the typical one, or the model in effect's for 1 target), `iris_px` unset; the fits don't look for the limbus either. The iris is for torsion and for what's placed by it: Calibrate by hand starts the globe sized by the iris when it's known, and From eye movements tries every globe with its iris kept, so torsion's rings stay on the tissue the image shows.

It came with the same session's other changes: the iris calibration of the cameras changes only the focal length ([D253](253-iris-calibration-changes-only-the-focal-length.md)) and the camera calibration is for the whole rig ([D254](254-camera-calibration-is-for-the-whole-rig.md)). Commit 9bec684 (2026-11-23), "the iris out of the pupil calibration". Revises [D245](245-the-iris-as-it-looks-in.md), which had the fits weigh the iris.
