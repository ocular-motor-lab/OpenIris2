# D262. What a person sees is millimeters and pixels, never ratios

- **Date:** 2026-11-24
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens), [PLUGINS-SPEC 8.5.4](../spec/PLUGINS-SPEC.md#854-the-eye-population)

The eye model's priors are fractions of the eyeball's radius ([D271](271-the-eyes-priors-as-ratios-the.md)), which a person does not think in. The PI: *"the ratios should be displayed as mm sliders not as ratios. And displayed as pixels in the overlays"*.

So the population file holds the fractions; the model keeps millimeters, as `oi/model/eye` does (`pupil_distance_mm`, `cornea_offset_mm`, `cornea_radius_mm`), and so do the sliders that type them in (Calibrate by hand's advanced numbers) and the fit's report (each parameter's value, prior, width and spread, a fraction's width times `R`). The overlays are drawn through the camera, so in pixels: the globe's outline, the iris's width.

Related: [D210](210-placing-by-hand-stays-in-2d.md), [D270](270-r-is-the-globes-radius-the.md).
