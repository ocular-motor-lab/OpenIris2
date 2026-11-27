# D266. The eye population carries the real pupil's smallest and largest diameter

- **Date:** 2026-11-24
- **Who:** the PI, to the species session
- **Spec:** [PLUGINS-SPEC 8.5.4](../spec/PLUGINS-SPEC.md#854-the-eye-population)

While the eye population was being made, the PI asked, to the species session: *"max and min pupil size should be a parameter here too"*. `pupil_min` and `pupil_max` are the real pupil's smallest and largest diameter over `R` (shown in mm; the first entry had 0.169 and 0.678 of an 11.8 mm `R`, the entry now 0.1748 and 0.6992 of the globe's radius, widths 0 where none is known). They are for where the rendered pupil is bounded and where the pupil step looks for it. Their use there was not built when the entry was made; the entry carries them. Related: [D271](271-the-eyes-priors-as-ratios-the.md) (the eye population, its fractions of a scale), [D267](267-eye-sizes-are-shares-of-the-radius.md).
