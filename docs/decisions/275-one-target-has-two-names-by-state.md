# D275. One target has two names, by state: Calibrate, 1 target, then Drift correction

- **Date:** 2026-11-25
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.8](../spec/PLUGINS-SPEC.md#88-one-target-and-a-model-from-the-start)

One procedure (`one_point`) is the first calibration when no model is in effect and a correction once one is, so it carries two names, chosen by the state of the calibration: *Calibrate, 1 target* while the calibration has no model in effect (it places a typical eye or an average map), and *Drift correction* once one is in effect (a grid's, a placement's or an earlier one target's). Before, the spec had called the procedure *Drift correction* alone (the one target on a default model had been *Calibrate, 1 target* in the first design of 2026-11-11, [D73](073-every-calibration-has-a-default-model.md)).

The core does the naming, not each interface: the procedure's `until_model` (`ProcedureInfo`) gives the model and the name and description to show until it is in effect, and `calibration.list` chooses, so every interface shows the same. The webcam network, which has no average eye, keeps *Drift correction*, with `needs_model` ([D76](076-webcam-network-has-no-default-map.md)). Tests on the swap and on corrections in a row (commit 9c937fd, 2026-11-25). Related: [D276](276-a-placed-model-records-drift-too.md), [D56](056-drift-checks-one-target-between-blocks.md).

From UI-SPEC 10 (UI-SPEC 12, 2026-11-25): the PI's words: *"The same button should be used to either calibrate with one target when no model is available or for drift correcting when model is available"*. The same row also holds the drift recorded after a placement by one target too, and the result saying how far the head moved since the calibration (the head model keeps `at_calibration`), which is [D276](276-a-placed-model-records-drift-too.md).

Revises [D410](410-start-calibration-and-drift-correction-procedure.md) in the one target's name, which was *Drift correction* alone.
