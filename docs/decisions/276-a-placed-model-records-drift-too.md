# D276. A model a one target placed records drift too; the head's move is from the calibration

- **Date:** 2026-11-25
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.8](../spec/PLUGINS-SPEC.md#88-one-target-and-a-model-from-the-start)

The drift is recorded whenever a model is in effect, not only after a grid or by hand: the 3D eye model after a one target too, a regression's average map too. Until then the spec had it as *Drift is what one target finds after a fit* (2026-11-11, [D73](073-every-calibration-has-a-default-model.md)), and for the 3D eye model "after a grid" meant a model fitted for more than the eye's place; a one target on no model in effect is still the calibration itself, with nothing to compare with. Now the next one target after a placement says how far gaze at the center was off.

For the 3D eye model the head model keeps `at_calibration`, the head a calibration found (a grid, by hand, from movements, or the first one target); a correction keeps it, and its message says how far the head moved since the calibration (left, up, roll), always from that head and never from the correction before (the rules are in [8.11](../spec/PLUGINS-SPEC.md#811-frames-and-references)). Commit 9c937fd, 2026-11-25, with tests on the swap and on corrections in a row. Related: [D275](275-one-target-has-two-names-by-state.md), [D56](056-drift-checks-one-target-between-blocks.md).
