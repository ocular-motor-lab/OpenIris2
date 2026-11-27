# D165. The sample videos' eye models, placed by Claude from their frames

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 24.10](../spec/PLUGINS-SPEC.md#2410-the-eyelids-on-the-eye-model-each-lid-on-the-globe-through-the-corners)
- **Was cited as:** PLUGINS-SPEC 24.10 decision 5 (before the log)

To test the step on an eye model the sample videos needed one. The draft asked whether the PI places them with *Calibrate by hand*, or Claude places them from their frames for the PI to check. The PI: *"you place them"*. Claude placed them from their frames, for the PI to check: the globe from the glints, as *Calibrate by hand* starts, and the corners by eye, in `sample-videos/JorgeEyeModels.json` (made again by the hidden test `[.sample-eye-models]`). The figures of 24.10 for the sample videos were measured with the globes from the glints. Since 2026-11-21 the test makes the models with the globes fitted by the iris (8.8.4, [D242](242-from-eye-movements-a-procedure.md)).
