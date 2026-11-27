# D201. The lights stay the rig's

- **Date:** 2026-11-19
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)
- **Was cited as:** PLUGINS-SPEC 8.14 decision 2 (before the log)

**The lights stay the rig's** ([8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft) decision 2, revised): typed once as now, copied into each camera's part of the cameras' model (the PI: "the lights are still defined in the rig the same way they are now, they will just be copied into the sources in the pipeline").

From PLUGINS-SPEC 8.14, decision 2: the lights stay typed once, copied into each camera's part: `rig.lights` and `rig.lights_fixed_to` as they were (8.9.1: the lights are the rig's), each light already from the point between the eyes; the cameras' source put them all in each camera's part of the model, so a step reads its camera's lights from there (the PI: *"the lights are still defined in the rig the same way they are now, they will just be copied into the sources in the pipeline"*), revising the first draft of the decision (2026-11-18), *Each camera lists its lights*: those whose reflections it sees, placed as the camera is, a light two cameras see listed by both, fixed to what its camera is fixed to (*"maybe it is ok to replicate each light in each camera, that may be cleaner"*), which revised 8.9.1 (2026-11-11: the lights are the rig's, not each camera's) and `rig.lights_fixed_to`. Which lights make glints in which camera isn't said: every camera has every light. Since 2026-11-24 the rig carries them in each camera's part without a model of its own ([D269](269-the-rig-on-the-settings-snapshot.md)).
