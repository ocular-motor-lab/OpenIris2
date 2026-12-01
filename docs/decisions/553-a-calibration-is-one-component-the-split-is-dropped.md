# D553. A calibration is one component: the split into a fit and an estimator is dropped

- **Date:** 2026-11-30
- **Who:** the PI (#62)
- **Spec:** [PLUGINS-SPEC 8.4](../spec/PLUGINS-SPEC.md#84-component-roles), [PLUGINS-SPEC 25.5](../spec/PLUGINS-SPEC.md#255-a-calibration-is-one-component), [PLUGINS-SPEC 25.8](../spec/PLUGINS-SPEC.md#258-not-built-and-open)
- **Revises:** [D545](545-every-id-has-three-parts-who-family-what.md) (rule 8), [D548](548-an-estimator-is-a-whole-frame-stage-the-regression-moves-to-the-webcam-plugin.md) (point 1), [D546](546-a-stable-component-promises-its-stable-outputs-and-no-new-need.md) (point 5: one component, not a pair)
- **Follows:** [D552](552-the-regression-stays-in-the-core-an-alternative-to-the-eye-model.md)
- **Build:** nothing to build for the decision itself: the split (part 4 of [#115](https://github.com/ocular-motor-lab/OpenIris2/issues/115)) was never started, and the code is as this decision says. The calibrations' names, chosen the same day (below), were a rename to build: built on 2026-11-30 (`7761b882`, merged into `main` as `400fe574`), with a profile at version 6 and a calibration record at version 9.

## As it is

A calibration is one component of the kind calibration (`Calibration`, `calibration.hpp`). It has its procedures and its fit, which make its models, and an every-frame part (`apply()`), which reads the models and gives the calibrated data. The engine runs every calibration's every-frame part after the eye steps, at a fixed place in the order ([PLUGINS-SPEC 18.4](../spec/PLUGINS-SPEC.md#184-the-order-steps-run-in)).

[D545](545-every-id-has-three-parts-who-family-what.md) (rule 8) made it two components linked by the model, a fit and an estimator, and [D548](548-an-estimator-is-a-whole-frame-stage-the-regression-moves-to-the-webcam-plugin.md) (point 1) made the estimator a whole-frame stage placed after the eyes. Neither was built: each calibration is registered once, under the ID its fit was to have (`oi.gaze.model_fit`).

## Decided

The PI, 2026-11-30: *"not sure we need the split. why is it needed?"* Told that nothing needs it, what it would tidy and what it costs: *"drop the split"*.

1. **A calibration is one component.** Its kind is calibration and its family is its function (`gaze`, `head`). It has its procedures and its fit, and it may have an every-frame part. Its settings are all under `calibration.`, those its every-frame part reads included (`follow_head`).
2. **Its every-frame part runs after the eye steps,** as built. It is not a whole-frame stage, and there is no component named an estimator.
3. **A model is still data that any step may read.** `oi.head.reference_fit` has no every-frame part of its own: `oi.head.sensor` reads its model. That is as built, and it is how a second reader of a calibration's model is written, with no split.
4. **Part 4 of #115 is not built.** What is left of #115 is its part 5, the new promise and the promotions.

## Why it was decided, and why it is dropped

It came from the PI's remark in the first round of the names talk, when the question was what makes a family: *"Calibrations are two components linked, one does the model fiting the other does the calibrated data in every frame. I wonder if that is the source of confusion."* The first draft of D545 had left a calibration as one component; that was withdrawn when the PI said that breaking things now was fine.

The confusion was settled another way: a family is a function (D545, rule 1), so one component of the family `gaze` that fits and gives gaze is rightly named, and the check passes with each calibration as one component.

Nothing a user sees depends on the split, and nothing in 0.2 does. Sized by reading the code, it was the largest step left: about 90 to 120 files, a new version of the calibration record, three questions to settle first, and a plugin's calibration becoming two registered components kept in step where it is one class.

## What the split would have tidied, and what stands instead

- **The engine's own place for calibrations,** after the eyes: it stays, as one rule.
- **The app's `<step>#fit` box** in the pipeline's drawing: it stays. It draws the two things one calibration does, and names no component.
- **The fit and the every-frame part share one object,** which is how the regression's one-target fit came to write what `apply()` reads ([#125](https://github.com/ocular-motor-lab/OpenIris2/issues/125)): fixed there, by the lock or a decode of the fit's own.
- **A calibration has no `reset()`,** so what its every-frame part keeps between frames (`sam`'s smoothing) is not cleared on a jump in a file. Checked the same day, by reading and not by running: only `sam`'s smoothing of the head's place keeps anything from one frame to the next (the eye model's globe is placed anew every frame, and the regressions keep only the decoded model). Filed as [#131](https://github.com/ocular-motor-lab/OpenIris2/issues/131) and closed as not planned: the PI counts `sam` as an experiment.
- **A step that needs both eyes' results** and is not a calibration still has no place to run ([PLUGINS-SPEC 18.12](../spec/PLUGINS-SPEC.md#1812-not-built-yet-open), item 1). D548's point 1 would have given it one; it is open as it was before.

## What it changes

- **D545:** rule 8 is taken back, and its lists name one component for each calibration. `follow_head` stays under `calibration.`.
- **D546, point 5:** it is the gaze calibration, one component, that is promoted when `oi/eye/model` is ready; it would promise the stable outputs its every-frame part gives. *The PI then promoted it for 0.2, with the regression ([D546](546-a-stable-component-promises-its-stable-outputs-and-no-new-need.md), point 5 as revised): as one component it requires only the pupil's center.*
- **D552:** the regression has one name to choose, not a pair's.
- **The sizing's three questions** (what the record's load check asks after a split, which inputs a run keeps, how a fit finds its estimator's gaze) fall away.

## The calibrations' names

Chosen by the PI the same day, asked one at a time. The IDs on `main` were those the fits were to have (`model_fit`, chosen as one half of a pair): alone that says half of what the component does, and the core's two must be told apart. Each now says its method, as every other component does (D545, rule 3):

| On `main` | Name | What it is |
|---|---|---|
| `oi.gaze.model_fit` | `oi.gaze.eye_model` | the eye model's calibration (the PI: *"Yes, eye_model"*) |
| `oi.gaze.pupil_fit` | `oi.gaze.regression` | the regression on the pupil, and a glint ([D552](552-the-regression-stays-in-the-core-an-alternative-to-the-eye-model.md)) |
| `dpi.gaze.model_fit` | `dpi.gaze.eye_model` | the eye model, with DPI's signal |
| `sam.gaze.model_fit` | `sam.gaze.iris` | gaze from the iris's shape |
| `webcam.gaze.model_fit` | `webcam.gaze.embedding` | SaccadeJS's regression on the network's embedding |
| `oi.head.reference_fit` | stays | a fit and nothing else |

By the rules, with nothing more to choose:

- **Settings** follow the IDs: `calibration.gaze.eye_model.*`, `calibration.gaze.regression.*`, `calibration.dpi.gaze.eye_model.*`, `calibration.sam.gaze.iris.*`, `calibration.webcam.gaze.embedding.*`. The promised lines of the two core grids (`calibration.gaze.model_fit.*`, `calibration.gaze.pupil_fit.*`) are edited by hand: nothing is released.
- **The regression's model** is `oi/gaze/regression_model` (today `oi/gaze/pupil_model`). The others keep theirs (`oi/eye/model`, `sam/gaze/iris_model`, `oi/gaze/embedding_model`).
- **Profiles and calibration records** hold the new IDs and their versions rise; one made before is refused and nothing is converted ([D63](063-no-backward-compatibility.md)).

*Not taken for the plugins:* two parts (`dpi.gaze`, `sam.gaze`, `webcam.gaze`), which do not say the method; keeping `model_fit`.

## Not taken

*Building it,* as D545 and D548 had it. *Keeping it decided for a later release:* the spec would describe a design nobody plans to build, and the one case it was kept for, a second reader of a calibration's model, is already written as a step (point 3).
