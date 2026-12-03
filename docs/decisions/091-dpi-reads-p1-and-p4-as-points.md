# D91. DPI's calibration reads P1 and P4 as two points

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5.4](../spec/PLUGINS-SPEC.md#854-the-eye-population), [PLUGINS-SPEC 8.8.2](../spec/PLUGINS-SPEC.md#882-a-signal-the-eye-model-computes-gaze-from), [PLUGINS-SPEC 8.10](../spec/PLUGINS-SPEC.md#810-what-a-calibration-reads)
- **Was cited as:** PLUGINS-SPEC 8.10 decision 13 (before the log)

Open question 13, answered: P1 and P4 as two points (the PI), not P4 − P1 as one signal. The fit finds their weights, near +1 and −1, and may weigh them a little differently where the system is slightly nonlinear; the rule of [D90](090-a-common-shift-is-a-fit-rule.md) is what keeps a common shift of both from being gaze. The one-target default still started from an average eye's P4 − P1 gain (8.8). The first draft of 8.10 had noted that P4 − P1 is the common-mode idea already, for two points, and that `gaze.dpi` reading P1 and P4 as points would fit the same model ([D85](085-no-common-mode-in-a-regression.md)).

Built 2026-11-11: `gaze.dpi` reads `dpi/p1` and `dpi/p4` (the rule at 3 mm by default); its average eye's map is the point P4 − P1 (`average_weights` {−1, +1}).

Since then `gaze.dpi` is the 3D eye model with DPI's signal (8.8.2, DPI-SPEC 9): P4 = zero + R × u(gaze) + w × P1, w held at 1 within ±0.02 on a grid (until D590); one target sets the zero (before a grid, with the subject's eye's R from its cornea and lens, 8.5.4, and w = 1) ([D273](273-dpi-reads-the-populations-lens-p1.md)).

Revised 2026-12-03 by [D590](590-p4-joins-the-eye-models-one-fit-the-second-stage-takes-what-is-left.md): P1's weight is 1, not fitted; P4 is in the eye model's one fit, P1 the glint it has.
