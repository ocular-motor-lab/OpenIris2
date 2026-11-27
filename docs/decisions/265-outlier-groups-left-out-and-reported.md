# D265. Outlier groups are left out of the joint fit, and reported

- **Date:** 2026-11-24
- **Who:** Claude, in the head fit's build
- **Spec:** [PLUGINS-SPEC 8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens)

A grid's observation can be wrong where the model is not: the glint stage picked a bright spot that is not the cornea's (a target's glint 35 px from the model's, in one run in three of the head test), and a sum of squares follows it: the head came out 0.4 mm and 0.7° off. The head-in-the-rig test failed one run in three.

The design (`fit_with_clipping`, `ResidualGroup`, `ClipOptions`): the joint fit's data are groups (an observation's pupil, x and y; its glint). After the fit, the worst group is left out and the fit made again, while one is far from the model (more than 5 spreads: its two residuals' length) and far from the others of its kind (more than 3 times the median of the same eye's pupils or glints, so a model that misses every group alike is not taken for outliers); an eye with fewer than six of a kind leaves none out (one target, a few), and at most a quarter of a kind goes. What went is reported, not absorbed: the eye model's `rejected` (the input, the target, how far from the model's and the others' typical, in px) and the calibration's message (*"right: left out the glint at (7.8°, −6.9°), 33 px from the model's (the others 4.0 px)"*); the gaze error the calibration reports is still over every target, the dropped one included.

Open: the same for the one-target fit (one observation: nothing to compare with) and for pupils on the wrong blob, which the limit would also catch.

Related: [D281](281-the-corneas-cap-is-for-tracking.md) (the fit predicts the glint without the cornea's cap, and leaves what it can't explain to these rules), [D271](271-the-eyes-priors-as-ratios-the.md) (the same commit).
