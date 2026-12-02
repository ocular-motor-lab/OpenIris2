# D548. What D545 and D546 left open: an estimator is a whole-frame stage after the eyes; the regression moves to the webcam plugin; the eye model gives the point on the screen; torsion promises its angle alone; the eye's image has the source's depth

- **Date:** 2026-11-29
- **Who:** the PI (#62, asked one question at a time)
- **Spec:** [PLUGINS-SPEC 25.5](../spec/PLUGINS-SPEC.md#255-a-calibration-is-one-component), [PLUGINS-SPEC 25.8](../spec/PLUGINS-SPEC.md#258-not-built-and-open)
- **Follows:** [D545](545-every-id-has-three-parts-who-family-what.md), [D546](546-a-stable-component-promises-its-stable-outputs-and-no-new-need.md)
- **Revised by:** [D552](552-the-regression-stays-in-the-core-an-alternative-to-the-eye-model.md) (point 2: the regression stays in the core), [D553](553-a-calibration-is-one-component-the-split-is-dropped.md) (point 1: a calibration is one component, with no estimator), [D571](571-sensors-as-sources-wait-until-after-the-first-public-release.md) (point 6: devices and streams are not decided with 0.3, they wait until after the first public release)
- **Build:** built in part. Point 1: taken back by D553. Points 4 and 5: [#115](https://github.com/ocular-motor-lab/OpenIris2/issues/115) (its part 5), **built** 2026-11-30 (`2ff3a3ef`, on the branch `claude/nifty-visvesvaraya-e8516c`): `oi/torsion/angle` has its angle alone and is stable, the four drawing fields are `oi/torsion/rings` (draft), which `oi.torsion.iris` gives on the frames where it measures the torsion; `oi/image/eye` is stable, defined by its source's depth. No version rose. The sign of `oi/torsion/angle` was then changed by the PI and frozen: positive clockwise as the subject sees, not as displayed (`c7bf9ca1`; [D546](546-a-stable-component-promises-its-stable-outputs-and-no-new-need.md), *Settled when part 5 was built*, point 9). Point 2: taken back by D552, and [#116](https://github.com/ocular-motor-lab/OpenIris2/issues/116) is not built. Point 3: [#117](https://github.com/ocular-motor-lab/OpenIris2/issues/117), **built** 2026-11-30 (`d3f75511`, merged into `main` as `65d96705`): the every-frame part of the eye model's calibration (`apply()`) gives both points; see *Settled when point 3 was built*, below.

## 1. An estimator is a whole-frame stage, placed after the eyes

*Taken back on 2026-11-30 by [D553](553-a-calibration-is-one-component-the-split-is-dropped.md): a calibration is one component, its every-frame part run after the eye steps as built, and there is no estimator. What follows is the decision as it was.*

**As it is.** The engine calls `apply()` on each calibration in one place, after the eye stages (`Tracker`, `c->apply(b, models, *settings)`). Whole-frame stages (`FrameSetStage`) run before the eyes, in the profile's order, and cannot read an eye stage's output ([PLUGINS-SPEC 18.4](../spec/PLUGINS-SPEC.md#184-the-order-steps-run-in)).

**Decided.** No new kind. A whole-frame stage runs before the eyes when eye steps read it, and after them when it reads eye outputs: the engine works that out from the connections, as [PLUGINS-SPEC 19.2](../spec/PLUGINS-SPEC.md#192-one-rule-a-step-is-about-one-thing-and-runs-once-for-each) drafted ("after the eyes, a frame-set step reading eye outputs"). An estimator (`oi.gaze.estimator`) is such a stage, in the profile's whole-frame list, its settings under `pipeline.`. The same change gives any step that needs both eyes a place to run ([18.12](../spec/PLUGINS-SPEC.md#1812-not-built-yet-open), item 1).

**Not taken.** *A kind of its own* (`estimator`, with its class, registry and list): one more kind, and a both-eyes step that is not a calibration would still have no place. *One object under two IDs:* still one component.

## 2. The core's regression moves to the webcam plugin

*Taken back on 2026-11-30 by [D552](552-the-regression-stays-in-the-core-an-alternative-to-the-eye-model.md): the regression stays in the core, an alternative to the eye model, and its grid settings stay promised. What follows is the decision as it was.*

**As it is.** `gaze.pupil` (gaze by a regression fitted on targets) is used by one shipped profile, the webcam plugin's `webcam_mediapipe.json`; 21 profiles use the eye model. Its code (`GazeRegression`) is shared with SaccadeJS's calibration in the webcam plugin. Its five target-grid settings are promised for as long as it is in the core, because a calibration's grid is stable by declaration ([D538](538-standard-settings-the-core-declares-what-components-share.md)).

**Decided.** It leaves the core and becomes the webcam plugin's, beside SaccadeJS, where its only users are. The core promises nothing about it: its five lines come off `docs/interfaces/promised.txt` by hand (nothing is released). In the core the eye model, with its second stage ([D547](547-the-eye-models-gaze-may-have-a-visible-ridge-second-stage.md)), is the gaze calibration. The PI had said: *"I think this regression will go... its going to be replaced with the regressio stage on the residuals of a default model. For other plugins like saccadejs I think it may move to the plugin because it is quite especific."* The names of the plugin's two gaze pairs (the regression on the pupil's center, SaccadeJS's on the embedding) are chosen when it is moved.

**Not taken.** *Removing it:* the webcam MediaPipe profile uses it. *Keeping it in the core for 0.2:* its grid would stay promised, and removing it later would break that.

## 3. The eye model's gaze gives the point on the screen

**As it is.** Where an eye looks is given as angles (`oi/eye/angles`) and as a point on the screen (`oi/gaze/screen_point` per eye, `oi/gaze/conjugate_screen_point` for both, mm from the screen's center), both stable. In the core only the regression gives the per-eye point; the eye model's calibration gives neither, and its projection on the screen is listed as not built ([PLUGINS-SPEC 8](../spec/PLUGINS-SPEC.md#8-calibration)). With the regression out of the core (point 2), nothing in the core would say where on the screen the subject looks.

**Decided.** `oi.gaze.estimator` gives both, from each eye's line of sight and where the rig says the screen is (`rig.screen.*`). New work, apart from the renames: in 0.2 and before the regression moves out (point 2), so that no release of the core is without a point on the screen.

**Not taken.** *Leaving them to plugins* (an output's promise does not say that a build gives it). *Taking the two outputs off the promised list.*

## 4. Torsion's output promises its angle alone

**As it is.** `oi/torsion/angle` (`proposed`) has five fields: `angle` (deg, positive clockwise as displayed), and four for the overlay: `inner` and `outer` (the rings between which the iris is read, polygons), `wedges` and `wedge_size` (the 12 wedges the fit uses, and a dot's size for each). Marking it stable would freeze all five.

**Decided.** `oi/torsion/angle` keeps one field, `angle`, and is what `oi.torsion.iris` promises ([D546](546-a-stable-component-promises-its-stable-outputs-and-no-new-need.md)). The rings and the wedges move to an output of their own that stays changing: they are how this one method draws itself ([D542](542-a-panel-plots-the-numbers-of-an-output-not-its-drawings.md)). It is `oi/torsion/rings` (the PI's choice among `rings`, `wedges` and `iris_read`).

**Not taken.** *All five as they are:* another torsion method would have to give rings and 12 wedges, or leave them empty. *Torsion not promoted in 0.2.*

## 5. The eye's image has the depth its source gives

**As it is.** `image` (to be `oi/image/eye`) is defined as one eye's image in 8-bit luminance, and a frame can hold only 8 bits (`PixelFormat::Gray8`, and 8-bit YUV for color).

**Decided.** The PI: *"we had never discussed this. I would say it is up to the source."* The eye's image is promised as one eye's luminance image, its depth what the source gives; it is 8 bits from every source today, and that is said, not promised.

**What this leaves.** The two stable thresholds (`pipeline.pupil.threshold`, `pipeline.glints.threshold`) are gray levels of an 8-bit image. [SPEC 8.1](../spec/SPEC.md#81-pixels-and-color) keeps a full-resolution 8-bit luminance plane in every pixel format, a later deeper one included, which keeps their meaning; that is settled when a deeper source comes. The PI also asked whether the pupil fit and torsion should work on double images (*"I forgot about asking about that long time ago. Not sure if it improves performance."*): a separate session measures it on the rendered eyes, and nothing is decided on it here.

## 6. Devices and streams wait for the Varjo milestone

[D113](113-sensors-are-sources-of-their-own.md)'s question 1 (a device opened once and split into sources; a profile with a sensor and no cameras) is decided with 0.3, *Varjo ready*. Nothing in 0.2 depends on it, and the names stand either way (`varjo.cameras`, `varjo.head`, `varjo.gaze`).

## Settled when point 3 was built

2026-11-30 ([#117](https://github.com/ocular-motor-lab/OpenIris2/issues/117)). [PLUGINS-SPEC 8.5](../spec/PLUGINS-SPEC.md#85-the-basic-sets), *The point on the screen*, states them as the design. The first three are what the two definitions and the regression's code already said, done the same; the fourth is what the issue asked for; the fifth is a choice of the build that the PI accepted as built (asked the same day: the roll the calibration found, or an upright head; the PI: *"ok"*).

1. **One code for every calibration that gives a point** (`GazeOnScreen`, `calibration.hpp`): the regression's placing of the eyes against the screen and its line meeting the screen, moved there and called by both. The regression's points are the same to the last digit (120 cases compared before and after).
2. **A rig always describes a screen.** `rig.screen.distance` has a value in every profile (613.5 mm from the eyes' centers until one is typed), and the regression gives its point with every rig: so does the eye model. There is no rig without a screen to decide about.
3. **A line of sight that does not meet the screen has no point** (not measured), as the definition says and the regression does: when it does not reach the screen's plane, or a head step does not measure the head on that frame. The screen's plane has no edge: `rig.screen.width` is not read, by the regression either, so a gaze beyond the monitor's edge is a point beyond it.
4. **The point follows the gaze the calibration gives** (`oi/eye/angles`), so a second stage that is kept ([D547](547-the-eye-models-gaze-may-have-a-visible-ridge-second-stage.md)) is in it; the model's own gaze (`oi/eye/model_angles`) has no point of its own.
5. **With no head step in the profile, the eye model's line of sight is turned by the head its calibration found** (the head model's roll), not taken as level. Most of the eye model's profiles have no head step; its fit turns the targets into the axes of the head it finds, so its angles are in those axes. The regression, whose angles are directions in the rig, keeps a level head there. On rendered eyes with the head rolled 3°, a level head would put the point up to 5.5 mm off at 600 mm; the head found, 2.0 mm (the gaze's own 0.19°).

## What pupil, glints and torsion now need before they are marked stable

The families, the check and the renames (#115, parts 1 and 2); the eye's image redefined (point 5) and promoted; for torsion, its output split (point 4) and `oi/torsion/angle` promoted; then the new promise in the engine (D546).
