# D552. The regression stays in the core, an alternative to the eye model

- **Date:** 2026-11-30
- **Who:** the PI (#62)
- **Spec:** [PLUGINS-SPEC 8.6](../spec/PLUGINS-SPEC.md#86-one-regression-for-gaze), [PLUGINS-SPEC 25.5](../spec/PLUGINS-SPEC.md#255-a-calibration-is-one-component), [PLUGINS-SPEC 25.8](../spec/PLUGINS-SPEC.md#258-not-built-and-open)
- **Revises:** [D548](548-an-estimator-is-a-whole-frame-stage-the-regression-moves-to-the-webcam-plugin.md), point 2
- **Follows:** [D545](545-every-id-has-three-parts-who-family-what.md), [D106](106-the-default-calibration-is-per-path.md)
- **Revised by:** [D553](553-a-calibration-is-one-component-the-split-is-dropped.md) (the split is dropped; the regression is one component, named `oi.gaze.regression`)
- **Build:** nothing to build for the decision itself: the move ([#116](https://github.com/ocular-motor-lab/OpenIris2/issues/116)) was never started. Its name was chosen the same day: `oi.gaze.regression` ([D553](553-a-calibration-is-one-component-the-split-is-dropped.md)), a rename built on 2026-11-30 (`7761b882`, merged into `main` as `400fe574`).

## As it is

`oi.gaze.pupil_fit` (before the renames, `gaze.pupil`) gives gaze by a regression fitted on targets, with no eye model: from the pupil's center and, when the profile finds glints, the first glint ([PLUGINS-SPEC 8.6](../spec/PLUGINS-SPEC.md#86-one-regression-for-gaze)). The core registers it. One shipped profile uses it, the webcam plugin's `webcam_mediapipe.json`. Its base class (`GazeRegression`) is also SaccadeJS's (`webcam.gaze.model_fit`).

[D548](548-an-estimator-is-a-whole-frame-stage-the-regression-moves-to-the-webcam-plugin.md) (point 2) had it moving to the webcam plugin, and its five promised grid settings coming off the list. Nothing of that was built.

## Decided

The PI, 2026-11-30: *"as far as regression i am not sure it needs to be moved out. I think the general regression that can take pupil or pupil cr and just regress that without eye model. i would like to keep core."* And: *"it should be an alterantive to eye model. but reuse as much as posiblity for the target presentation. etc."*

1. **The regression stays in the core.** Point 2 of D548 is taken back, and #116 is not built.
2. **It is the alternative to the eye model.** The core has two gaze calibrations, and a profile uses one: the eye model (`oi.gaze.model_fit`), or the regression, which needs no model of the eye.
3. **The two share everything that is not the fit.** What they share today, each calling the same code:
   - the target grid's five settings and its targets (`declare_target_grid`, `calibration_targets`; [D538](538-standard-settings-the-core-declares-what-components-share.md));
   - the two procedures (a grid, one target) and what runs them and shows the targets;
   - the calibration record;
   - the point on the screen (`GazeOnScreen`, since [#117](https://github.com/ocular-motor-lab/OpenIris2/issues/117)).

   Not shared today: which of a target's frames are kept. The eye model keeps the steady frames with the roundest pupil; the regression drops the frames far from the target's median. Whether that becomes one rule is not decided.
4. **Its five grid settings stay promised**, as every calibration's grid is ([D538](538-standard-settings-the-core-declares-what-components-share.md)).

## Why D548 had it moving

Three reasons, from the question as it was put to the PI on 2026-11-29 with the move recommended:

- one shipped profile uses it;
- its grid's settings are promised for as long as it is in the core;
- the PI's sentence of that day, *"I think this regression will go... its going to be replaced with the regressio stage on the residuals of a default model"*, read as the regression leaving the core.

The first two are about how much the core promises, not about what the regression is for. The third does not follow: the second stage ([D547](547-the-eye-models-gaze-may-have-a-visible-ridge-second-stage.md)) corrects the eye model's gaze and needs the eye model; the regression needs none. Both are in the core.

## What it changes

- **#116** is closed as not planned.
- **[D545](545-every-id-has-three-parts-who-family-what.md)'s lists:** the regression is a core component again, and its five settings stay on the promised list.
- **The split** (part 4 of #115) splits the regression in the core, with the eye model's. That answers one of the four questions its sizing left for the PI (split it in the core, or move it first). *The split was dropped the same day ([D553](553-a-calibration-is-one-component-the-split-is-dropped.md)).*
- **[#125](https://github.com/ocular-motor-lab/OpenIris2/issues/125)** (the regression's one-target fit writes what `apply()` reads, without the lock) is the core's to fix.
- **D548, point 3:** its reason (with the regression out, nothing in the core would give the point on the screen) no longer holds. What was built stands: the eye model gives the point, by the code the regression uses.

## Open

- **Its names.** [D545](545-every-id-has-three-parts-who-family-what.md) names a calibration's two components by their role alone (`model_fit`, `estimator`), the plugin's name saying which calibration. With two gaze calibrations in the core, that does not tell them apart. The eye model's pair keeps its confirmed names (`oi.gaze.model_fit`, `oi.gaze.estimator`). The regression keeps the interim `oi.gaze.pupil_fit` until the PI names it; "pupil" is too narrow for it, since it takes a glint too. Proposed, not confirmed: `oi.gaze.regression_fit` and `oi.gaze.regression_estimator`, its model `oi/gaze/regression_model` (today `oi/gaze/pupil_model`), its settings under `calibration.gaze.regression_fit.` (the promised lines renamed by hand: nothing is released). *Since [D553](553-a-calibration-is-one-component-the-split-is-dropped.md) there is one component to name, and the PI chose `oi.gaze.regression`: its settings under `calibration.gaze.regression.`, its model `oi/gaze/regression_model`.*
- **The glint.** It reads one glint, the first, given raw beside the pupil: the fit learns the difference itself, and a rule in the fit says that the two moving together is not gaze ([PLUGINS-SPEC 8.6](../spec/PLUGINS-SPEC.md#86-one-regression-for-gaze)). Whether it should take the difference itself, or more glints, was not asked.
- **Whether it is marked stable in 0.2.** Asked on 2026-11-30, with "no, later" recommended (it had just been renamed, and how it takes the glint is open): the PI, *"Yes, in 0.2"*. It is promoted with pupil, glints and torsion ([D546](546-a-stable-component-promises-its-stable-outputs-and-no-new-need.md), part 5 of #115). Under D546 it promises its ID, kind and family, the stable outputs it gives (today each eye's angles and point on the screen, and both eyes' conjugate angles, point on the screen and vergence), and that it never comes to require more than it does: `oi/pupil/center`, which is stable. A glint, or more glints, stays possible as an optional input, which carries no promise. Its model (`oi/gaze/regression_model`) and its settings other than the five of the grid stay changing.

## Not taken

*Moving it to the webcam plugin* (D548): a general method would belong to one camera's plugin, and a profile with no webcam would need that plugin for it. *Removing it:* the eye model would be the only gaze calibration, and a rig it does not fit would have none.
