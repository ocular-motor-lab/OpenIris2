# D227. A grid's correction only when chosen

- **Date:** 2026-11-21
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5](../spec/PLUGINS-SPEC.md#85-the-basic-sets), [PLUGINS-SPEC 8.8](../spec/PLUGINS-SPEC.md#88-one-target-and-a-model-from-the-start)

**A grid's correction only when chosen** ([8.5](../spec/PLUGINS-SPEC.md#85-the-basic-sets), [8.8](../spec/PLUGINS-SPEC.md#88-one-target-and-a-model-from-the-start)): the PI, on finding the polynomial on the eye model's residuals on by default: *"Just you hiding errors and limitations"*, *"it is not a crazy idea. But it should be explicit"*. `correction` is `none` by default (`linear`, `quadratic`); the eye model's quality is its own error at the targets (`error_deg`, `max_error_deg`, shown on its row), the correction's beside it when chosen; gaze with it reads `corrected` (two new basis values); a grid without it clears one in effect; the DPI profiles no longer choose `linear`. On the rendered eyes it made gaze worse everywhere but at the targets (0.21° → 0.31° between them, 0.23° → 0.44° beyond, quadratic); on the DPI eyes, linear, 0.21° → 0.23° just beyond.

Revised by [D547](547-the-eye-models-gaze-may-have-a-visible-ridge-second-stage.md) (through D236): the correction is back as a visible ridge second stage, off by default.
