# D248. No typical iris setting; the screen the rig's; how a camera is known read-only

- **Date:** 2026-11-22
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.13](../spec/PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand), [PLUGINS-SPEC 8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)

**No typical iris setting; the screen the rig's; how a camera is known read-only** ([8.13](../spec/PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand), [8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft) (d); the PI: *"nobody will know their iris size ever"*, *"the options in the calibration about the monitor. Should really come from the rig"*): `subject.iris_mm` went, the 11.7 mm a constant (`kTypicalIrisMm`; `iris_width()` takes no settings); `rig.screen.*` in place of `calibration.display.*`, kept with the rig; a camera's measured number typed brings `typed` (`Settings::set_brings`); a run's result names its models and the status says when they're replaced; a result with targets carries each target's frames as its fit puts them.

From PLUGINS-SPEC 8.13: the PI, 2026-11-22, on a setting for the typical iris width: *"no, I don't think we need it anywhere"*, *"nobody will know their iris size ever"*. The width expected is a constant of the typical eye, 11.7 mm (`kTypicalIrisMm`). A subject's true width is only ever measured, the eye model's `iris_mm`, when the cameras' scale comes from elsewhere (typed in, a board); the PI: *"the only other option is to adjust it when we have known distance from the rig. Then it will get a size in mm"*. `subject.iris_mm` (per eye, typed, never locked since 2026-11-22, a row in *Models in effect*) went.

From PLUGINS-SPEC 8.14 (d): the screen is the rig's too: the PI, *"the options in the calibration about the monitor. Should really come from the rig, no?"*. `rig.screen.monitor`, `.distance` and `.width`, kept with the lights (the profile's rig, what the cameras share), in place of `calibration.display.*`; Start calibration's *Options* shows it as the rig has it and opens Settings · Rig to change it.
