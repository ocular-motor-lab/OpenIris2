# D181. No eye distance setting in the rig

- **Date:** 2026-11-18
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft), [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)
- **Was cited as:** PLUGINS-SPEC 8.14 decision 4 (before the log)

Decision 4 of [8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft). The PI: *"rig should definitely not have that in there"*. `rig.eye_distance` (a person's, 63 mm, not the hardware's) goes: before a calibration the eyes are at the typical head's distance, after it at the head model's ([D182](182-the-head-model-is-its-own-model.md)). 8.12 already measured the eyes ([D171](171-head-place-and-roll-from-eyes.md): no typed-in eye distance; the distance between the eyes is the distance between the globes), so the setting was left only to place the cameras, and the cameras are now placed from the point between the eyes ([D190](190-each-cameras-full-pose.md)). The rendered eyes' subject keeps its own distance (a setting of that source: the simulated truth).

Built 2026-11-18: `rig.eye_distance` was gone (the Rig tab's card became *Lights*); the rendered eyes kept their own `ipd`, from which their rig's cameras were placed until the cameras' own poses were built (2026-11-19); changed from 63 mm, it disagreed with the typical head the core placed those cameras' eyes at. The PI's reason for the whole change is in [D185](185-the-cameras-models-and-the-head.md).
