# D76. The webcam network has no default map

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.8](../spec/PLUGINS-SPEC.md#88-one-target-and-a-model-from-the-start)
- **Was cited as:** PLUGINS-SPEC 8.8 decision 3 (before the log)

The draft's question 3: the webcam network's one target works only after a grid (the button says so), or a default from SaccadeJS's own data, if it has one?

Decided: no default. SaccadeJS ships its network, not a population map from its numbers to gaze, so the network's numbers mean nothing until a grid is fitted. Its regression gives gaze only after a grid; until then its one target is greyed and says why: `needs_model`, `needs` and `ready` in `calibration.list`, and `calibration.start` refuses it. Only this one target has a need. A population default is research for later. Since 2026-11-25 the webcam network, which has no average eye, keeps the name *Drift correction* ([D275](275-one-target-has-two-names-by-state.md)). Related: [D74](074-pupil-regression-average-eye-gain.md), [D75](075-dpi-default-an-average-eyes-gain.md), [D73](073-every-calibration-has-a-default-model.md).
