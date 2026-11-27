# D410. Start calibration and Drift correction; procedures as buttons

- **Date:** 2026-11-22
- **Who:** the PI
- **Spec:** [UI-SPEC 12](../spec/UI-SPEC.md#12-calibrate)

**Start calibration and Drift correction; procedures as buttons** ([12](../spec/UI-SPEC.md#12-calibrate); the PI: *"The calibrate 9 targets should just be Start calibration"*, *"The calibrate 1 target should be Drift correction or something like that"*, *"All other options should be folded"*, *"don't need the procedure headers"*, the targets' card *"within the calibrate n targets card maybe folded as options"*): every calibration's grid is *Start calibration* and its one target *Drift correction*; each procedure is its button; those with no targets under *Other ways*; *Targets are shown on* folded as *Options* in the procedure that shows several. The Cameras card's line says how the cameras are known plainly ("calibration approximated by the iris's size").

From UI-SPEC 12: on where the targets' own settings (the screen, its distance and width) go, the PI said in full: *"The targets part of the options should be within the calibrate n targets card maybe folded as options"* and *"it does not make sense to be a seprate thing"*. So they are under **Options**, closed, in the procedure that shows several targets, not a card of their own. The procedures have no header line and there is no *Procedures* heading ("don't need the procedure headers"); the calibration a procedure belongs to is beside it when there are several.

Revises [D336](336-calibrate-is-a-tab-of-the.md) in how a procedure starts: each procedure is its own button, named, with no header and no *Run*. Revised by [D275](275-one-target-has-two-names-by-state.md) in the one target's name, which is *Calibrate, 1 target* until a model is in effect.
