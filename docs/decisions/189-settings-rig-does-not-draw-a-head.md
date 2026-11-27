# D189. Settings · Rig does not draw a head

- **Date:** 2026-11-19
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)
- **Was cited as:** PLUGINS-SPEC 8.14 decision 7 (before the log)

Decision 7 of [8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft), proposed 2026-11-18 and dropped 2026-11-19. It had Settings · Rig draw the head, a sphere as the Monitor's head view draws it, with the eyes in it from the head model (the typical head until a calibration finds this subject's). Dropped because the rig's frame drawn at the point between the eyes does that job: the PI, *"no need for head, coordinate system does that role well now"*. Settings · Rig draws the rig's frame at the point between the eyes (+x forward, +y left, +z up, as arrows), each camera at its pose, and says what the angles' signs mean ([D190](190-each-cameras-full-pose.md)).
