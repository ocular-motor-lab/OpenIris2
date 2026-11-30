# D236. A grid's correction deleted

- **Date:** 2026-11-21
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5](../spec/PLUGINS-SPEC.md#85-the-basic-sets)

**A grid's correction deleted** ([8.5](../spec/PLUGINS-SPEC.md#85-the-basic-sets), revising the row above): the PI, after the measurement that it improved only the targets it was fitted on. No `correction` setting, no `oi/model/gaze_correction`, no `corrected` basis; a grid's error is the model's own.

From PLUGINS-SPEC 8.5 (the grid procedure): the measurement behind the deletion, on the rendered eyes, a ±10° grid: the polynomial correction had taken the error at the targets from 0.13° to 0.11° linear and 0.08° quadratic, and made it worse everywhere else: between the targets 0.21° → 0.25° linear and 0.31° quadratic, beyond them out to 20° 0.23° → 0.31° linear and 0.44° quadratic. A grid's error at the targets is the model's own, and what the model leaves stays its error: no polynomial on it. An empirical stage with a physical reason (the pupil's size, say) would be a step of its own, chosen and labelled.

Revised by [D547](547-the-eye-models-gaze-may-have-a-visible-ridge-second-stage.md): a correction comes back as an optional, visible second stage of the eye model's grid fit (both gazes in the data, its error on targets left out in the record, held at the targets' range), not a hidden polynomial.
