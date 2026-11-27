# D86. A regression's terms: linear by default, more terms as options

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.6](../spec/PLUGINS-SPEC.md#86-one-regression-for-gaze), [PLUGINS-SPEC 8.10](../spec/PLUGINS-SPEC.md#810-what-a-calibration-reads)
- **Was cited as:** PLUGINS-SPEC 8.10 decision 8 (before the log)

A regression puts all its inputs side by side in one vector of numbers and regresses gaze on it. Linear by default; quadratic, cubic and interaction terms are options, off by default. This replaced choosing between linear and second order by left-out targets (8.6); λ is still chosen by left-out targets. Cubic terms need more than 9 targets (with two inputs, 10 coefficients per coordinate).

Built 2026-11-11: `RegressionTerms` in the library; the settings `calibration.<plugin>.quadratic`, `.cubic`, `.interactions` (not in `gaze.embedding`); squares, cubes and pairwise products of the standardized inputs; with more than 12 inputs, linear only.

Related: [D54](054-the-regression-model-ridge-per-output.md) (ridge per output coordinate on standardized inputs, λ by left-out targets), whose "terms" note points here; [D53](053-one-calibration-plugin-for-gaze-by.md).
