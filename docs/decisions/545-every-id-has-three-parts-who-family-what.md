# D545. An ID has three parts (who, family, what); a family is a function, declared once; a setting's address follows its component's ID; a calibration is a fit and an estimator

- **Date:** 2026-11-29
- **Who:** the PI (#62, reviewing the components for the freeze: the three hierarchies of names, component IDs, settings paths and output IDs, were linked only by habit, so promoting components would promise names nothing held together)
- **Spec:** [PLUGINS-SPEC 25](../spec/PLUGINS-SPEC.md#25-names), [PLUGINS-SPEC 3.4](../spec/PLUGINS-SPEC.md#34-ids-and-names), [PLUGINS-SPEC 8.4](../spec/PLUGINS-SPEC.md#84-component-roles), [PLUGINS-SPEC 18.1](../spec/PLUGINS-SPEC.md#181-the-words), [PLUGINS-SPEC 18.7](../spec/PLUGINS-SPEC.md#187-settings)
- **Follows:** [D4](004-outputs-are-named-by-what-they.md), [D113](113-sensors-are-sources-of-their-own.md), [D232](232-plugins-and-their-components.md), [D508](508-face-outputs-are-not-core.md)
- **Revises:** [D51](051-a-plugins-settings-are-named-after.md) (where a setting lives), [D538](538-standard-settings-the-core-declares-what-components-share.md) (the paths of the sources' and the calibrations' standards)
- **Revised by:** [D553](553-a-calibration-is-one-component-the-split-is-dropped.md) (rule 8: a calibration is one component), [D552](552-the-regression-stays-in-the-core-an-alternative-to-the-eye-model.md) (the regression stays in the core)
- **Build:** [#115](https://github.com/ocular-motor-lab/OpenIris2/issues/115), built in part. **Built** (merged into `main` as `e0bfe28a`, 2026-11-30): the registry of families, a component's ID composed from its family and method, every component's new ID, the settings' addresses, and the check for components and settings (points 1 and 3 to 8). With it a profile is version 3 and a calibration record version 7. **Built next** (merged into `main` as `92b61cd4`, 2026-11-30, the second step): every output's ID of the list below, their definitions' files at their IDs' paths, what an output is read from its definition and never from its ID, and point 2 of the check, refused when an output is registered. With it a profile is version 4 and a calibration record version 8; a recording's version did not rise. **Built fourth** (`7761b882`, 2026-11-30, on the branch `claude/quirky-yalow-4049e0`): the calibrations' names. Each is one component (the split is dropped, [D553](553-a-calibration-is-one-component-the-split-is-dropped.md)); it was on `main` under the ID its fit was to have, and the PI chose its name on 2026-11-30 (`oi.gaze.eye_model`, `oi.gaze.regression`, `dpi.gaze.eye_model`, `sam.gaze.iris`, `webcam.gaze.embedding`). With it a profile is version 6 and a calibration record version 9; a recording's version did not rise. **Built third** (merged into `main` as `1993eb3e`, 2026-11-30, the third step): sources as components, the list below: every source and file reader registered with its family and its method, told its ID by its registry, its settings under its address, in `components.describe` and the inventory with the kind `source`; one command to choose a source and one to list its devices; the check for sources (points 1, 3 to 6 and 8). With it a profile is version 5; the calibration record's and the recording's versions did not rise. What the build settled, and the PI's answers of that day, are in *Settled when sources were built*, below; the three answers that changed what had been merged were built in the change after it (merged into `main` as `1933a6ea`, the same day). **Dropped** ([D553](553-a-calibration-is-one-component-the-split-is-dropped.md)): a calibration as a fit and an estimator. **Not built:** the event types have no definitions yet, so the app still tells an event by the start of its type's name. The names below were confirmed by the PI on 2026-11-29; the regression, which stays in the core ([D552](552-the-regression-stays-in-the-core-an-alternative-to-the-eye-model.md)), was named `oi.gaze.regression` on 2026-11-30 ([D553](553-a-calibration-is-one-component-the-split-is-dropped.md)). The calibrations' rename is merged into `main` as `400fe574`.

## What was wrong

Read from the code on 2026-11-29 (main `1898675`, every plugin on: 25 components, 56 output definitions, 518 settings counting every component's):

- A component's ID was one opaque string (`name()` returns it; the registries are keyed by it). Its dot meant nothing in code. By habit the first part was what the step gives and the second the method, with exceptions: `pupil.centroid.approx` (three parts), `omlab`, `spinnaker`, `varjo` (one), `dpi.p4` (a plugin's name first).
- The engine built a settings prefix from the ID (`pipeline.<ID>.`, `calibration.<ID>.`, `analysis.<ID>.`, `source.<type>.`), but settings shared by habit sat outside it: `pipeline.pupil.*` held three settings two steps read and eight that only `pupil.centroid` has. `pipeline.pupil.centroid.approx.step` sat inside the prefix `Declarations::mark` would use for `pupil.centroid`, so promoting one step would have promoted another's setting.
- Output IDs had a grammar (`library/family/facet`, [outputs README](../outputs/README.md)) that the plugins did not use (`dpi/p4_predicted`: no family), and seven outputs had no library at all (`image`, `color`, `views`, `frame/*`).
- What kind of thing an ID names was read from its prefix: the app tests for `oi/model/`, `event/` and `views`.
- A calibration was one component in the engine and two boxes in the app's Data pipeline, the second with an ID the app made up (`<step>#fit`, `add_calibration_nodes` in `src/app/main.cpp`).
- Sources were not components: not in `components.describe`, no mark, their names a list of their own.
- A plugin could be named like a source or a component (`webcam` is a plugin and a core source; `spinnaker`, `varjo`, `omlab` are plugin, source and component).

## The decision

The PI, 2026-11-29: *"we are still in initial design. We should do what is best for long term development. Breaking things now is ok"*. So the names are chosen for the long term, and what is promised today moves where the model says so.

**1. A family is a function of the tracker, declared once.** Measuring the pupil, finding the lights' reflections, computing gaze. The PI: *"I think you are giving two much weight to the outputs as the defining factor of a family. It is more the function it does. So it can output multiple things."* A family is a record in a registry: its name, what it does in words, and the settings its members share. The core declares its own and **a plugin can declare one** (the PI: *"It is a critical part of plugin development"*). Every component and every output belongs to exactly one family. A family is data, never a class: every concrete class still derives straight from its kind's base class.

**2. An output is data, written with slashes: `<library>/<family>/<what>`.** `oi/pupil/center`, `dpi/p4/predicted`. The library says who defines it (`oi`: the core; otherwise the plugin, or a library several plugins share). A family's one output in a library may stop at two parts (`oi/glints`, `dpi/p4`). The PI: *"Plugin(or oi for core)/family/what"*.

**3. A component is code, written with dots: `<who>.<family>.<method>`.** `oi.pupil.centroid`, `dpi.p4.blob`. The PI: *"That structure is also for component IDs and a component can declare multiple outputs."* A component registers with its family and its method, and **the engine composes the ID**, putting first the name of whoever registers it (`oi` for the core, else the plugin): a component cannot misname its plugin. It may read and give outputs of any family: the eye model's calibration (`oi.gaze.model_fit`) gives eye and gaze outputs, `sam.iris.segment` gives the pupil's center. IDs are unique across kinds, because a profile's steps are one namespace (`steps.hpp`). **A plugin's own component of a family may stop at two parts,** as an output may, when a method would only repeat the plugin (the PI: *"spinnaker and teledyne and varjo and headset is a bit redundant"*): `spinnaker.cameras`, `varjo.cameras`. A plugin has at most one such in a family, and another can stand beside it with three parts. The core names every method.

So a name says what it is: **slashes are data, dots are code and settings.** This was a habit and is now the rule.

**4. A setting's address follows its component's ID.** `<area>.<ID>.<name>`, the area being the kind's (`pipeline`, `calibration`, `analysis`, `source`): `pipeline.dpi.p4.blob.edge_margin`. A setting the whole family shares sits at the family, one value for every method: `pipeline.pupil.threshold`. A component of another family may read it (`oi.pupil_approx.blob` reads the pupil's threshold). The standards of a kind ([D538](538-standard-settings-the-core-declares-what-components-share.md): the cameras', the calibrations' grid) stay as they are: one declaration, a value in each component, under its address.

**5. Names derived from an ID leave the core's `oi` out,** as column names always did: the setting is `pipeline.pupil.centroid.angles`, the column `left_pupil_center_x`. So **a plugin may not be named like a family**, and an area's own setting may not be either.

**6. A plugin's name starts everything it declares:** its components, their settings, and its outputs when the library is its own.

**7. That an output is a model, an image, a region or an event is its kind,** said by its definition, never by its ID.

**8. A calibration is two components, linked by the model.** *Taken back on 2026-11-30 by [D553](553-a-calibration-is-one-component-the-split-is-dropped.md): a calibration is one component, and its names are open. What follows is the rule as it was.* The PI: *"calibration shows as two components in the data pipeline, so I think it makes sense, it is just a matter of ui or other constrains if we want to force them to always come together."* The **fit** (kind calibration) has the procedures and the target grid and makes the models; it is what `calibration.start` names. The **estimator** runs every frame, after the eyes, reads the models and gives the calibrated data. The words are the PI's, and they are the methods' names: *"gaze.estimator and gaze.model_fit. Same for the core and the dpi calibrations"*. So `oi.gaze.model_fit` and `oi.gaze.estimator`, `dpi.gaze.model_fit` and `dpi.gaze.estimator`: the plugin's name says which. They need no rule to come together: the estimator requires the model, so the profile's check asks for the fit as it asks for any missing input ([PLUGINS-SPEC 18.9](../spec/PLUGINS-SPEC.md#189-the-check)); an interface may add both at once. `head.reference` and `head.sensor`, and the torsion reference and `torsion.iris`, were already built this way.

**9. Sources are components with a family: what the source measures.** Every source of today is in `cameras`. A head tracker is in `head`, the family of `oi.head.sensor`: `varjo.head`, as [D113](113-sensors-are-sources-of-their-own.md) proposed. How a device splits into streams stays D113's open question; the names do not depend on it.

| | The core's | A plugin's |
|---|---|---|
| Output | `oi/pupil/center` | `dpi/p4/predicted` |
| Component | `oi.pupil.centroid` | `dpi.p4.blob` |
| Source | `oi.cameras.webcam` | `spinnaker.cameras` |
| Its own setting | `pipeline.pupil.centroid.angles` | `pipeline.dpi.p4.blob.edge_margin` |
| The family's shared setting | `pipeline.pupil.threshold` | none yet |
| Column | `left_pupil_center_x` | `left_dpi_p4_predicted_position_x` |

## The check

The engine refuses at registration, and one test holds for every build:

1. A component ID is `<who>.<family>.<method>`, each part of lowercase letters, digits and underscores; the first is the name of what registered it, the second a declared family. A plugin's may stop at `<who>.<family>`, one at most for each family.
2. An output ID is `<library>/<family>` or `<library>/<family>/<what>`, the family declared.
3. No two components share an ID, whatever their kinds; no component ID is an output ID.
4. Every setting a component declares is under its own address, or is a declared shared setting of a family. Nothing else.
5. No setting's address is the start of another's (the eye's suffix apart). It holds today for all 518.
6. No plugin is named like a family; no area's own setting is named like a family.
7. A family declared twice is the same record, or the second module is refused, naming both (as an output defined twice is).
8. A setting named like a standard of its component's kind is declared from it (`tests/test_standard_settings.cpp` has this).

What the engine does **not** check is that a component's outputs are in its family: they need not be. `components.describe` lists the families of what each component gives, for people.

## The lists

`rule`: follows from the rules above, or from a name the PI confirmed, with no choice left. `confirmed`: a name the PI chose or accepted on 2026-11-29. **`open`**: not settled.

### Families

| Family | Its function | Declared by | |
|---|---|---|---|
| `cameras` | deliver the cameras' frames (sources) | core | `rule` (the PI named it) |
| `image` | the pictures steps read (outputs only; a source gives them, and so may a step) | core | `confirmed` (the PI: *"maybe they are so fundamental, that image its its own family"*) |
| `eyes` | find the eyes in a whole frame | core | `rule` |
| `face` | find the face | core (its outputs are compiled into the core, D508) | `rule` |
| `pupil_approx` | find where the pupil is | core | `rule` (the PI: *"one finds the pupil, the other measures the pupil"*) |
| `pupil` | measure the pupil | core | `rule` |
| `glints` | find the lights' reflections on the cornea | core | `rule` |
| `iris` | find the iris | core | `rule` |
| `eyelids` | find the eyelids | core | `rule` |
| `torsion` | measure the eye's turn about the line of sight | core | `rule` |
| `eye` | where the eye is and how it is turned | core | `rule` |
| `head` | where the head is and how it is turned | core | `rule` |
| `gaze` | where the eyes look | core | `rule` |
| `target` | what the subject is asked to look at (outputs only) | core | `rule` |
| `p4` | find the reflection from the back of the lens | `dpi` | `confirmed` (the PI asked *"Why is p4 under glints?"*: it was put there by analogy; finding P4 is not finding the corneal glints) |
| `saccades`, `blinks` | detect saccades, detect blinks | `events` | `rule` |

### Components

| Now | Becomes | Kind | |
|---|---|---|---|
| `pupil.centroid` | `oi.pupil.centroid` | eye stage | `rule` |
| `pupil.centroid.approx` | `oi.pupil_approx.blob` | eye stage | `confirmed` |
| `glints.blob` | `oi.glints.blob` | eye stage | `rule` |
| `torsion.iris` | `oi.torsion.iris` | eye stage | `rule` |
| `eyelids.edges` | `oi.eyelids.edges` | eye stage | `rule` |
| `head.fixed`, `head.sensor`, `head.slip` | `oi.head.fixed`, `oi.head.sensor`, `oi.head.slip` | frame-set stage | `rule` |
| `head.reference` | `oi.head.reference_fit` | calibration (a fit; `oi.head.sensor` reads its model) | `rule` |
| `gaze.eye_model` | `oi.gaze.eye_model` (`oi.gaze.model_fit` before the rename) | calibration | `confirmed`, 2026-11-30 ([D553](553-a-calibration-is-one-component-the-split-is-dropped.md)); built (`7761b882`, merged as `400fe574`) |
| `gaze.pupil` (gaze by a regression fitted on targets) | `oi.gaze.regression` (`oi.gaze.pupil_fit` before the rename) | calibration | it stays in the core ([D552](552-the-regression-stays-in-the-core-an-alternative-to-the-eye-model.md)); `confirmed`, 2026-11-30 ([D553](553-a-calibration-is-one-component-the-split-is-dropped.md)); built (`7761b882`, merged as `400fe574`) |
| `synthetic`, `rendered`, `samples`, `video`, `recording`, `webcam` | `oi.cameras.synthetic`, `oi.cameras.rendered`, `oi.cameras.samples`, `oi.cameras.video`, `oi.cameras.recording`, `oi.cameras.webcam` | source | `rule` |
| `latency simulation` (the latency tool's source) | `oi.cameras.latency` | source | `confirmed` |
| `dpi.p4` | `dpi.p4.blob` | eye stage | `confirmed` (the PI: *"I think p4 is also blob"*) |
| `dpi.center` | `dpi.eye.center` | eye stage | `confirmed` for now: the PI expects it to go later ([D546](546-a-stable-component-promises-its-stable-outputs-and-no-new-need.md)); the family is `eye` because it gives `oi/eye/center` |
| `gaze.dpi` | `dpi.gaze.eye_model` (`dpi.gaze.model_fit` before the rename) | calibration | `confirmed`, 2026-11-30 ([D553](553-a-calibration-is-one-component-the-split-is-dropped.md)); built (`7761b882`, merged as `400fe574`) |
| `saccades.velocity`, `blinks.status` | `events.saccades.velocity`, `events.blinks.status` | analysis | `rule` |
| `omlab` (a file reader, and the source it opens) | `omlab.cameras` | source | `rule` (two parts) |
| `iris.sam` | `sam.iris.segment` | eye stage | `confirmed` |
| `head.skin` | `sam.head.skin` | eye stage | `rule` |
| `gaze.iris` | `sam.gaze.iris` (`sam.gaze.model_fit` before the rename) | calibration | `confirmed`, 2026-11-30 ([D553](553-a-calibration-is-one-component-the-split-is-dropped.md)); built (`7761b882`, merged as `400fe574`) |
| `gaze.smooth` | `smoothing.gaze.smooth` | eye stage | `rule` |
| `spinnaker` | `spinnaker.cameras` | source | `confirmed` (two parts) |
| `varjo` | `varjo.cameras` | source | `confirmed` (two parts; with D113's streams, `varjo.head` and `varjo.gaze`) |
| `face.mediapipe`, `eyes.mediapipe`, `eyes.saccadejs`, `iris.mediapipe` | `webcam.face.mediapipe`, `webcam.eyes.mediapipe`, `webcam.eyes.saccadejs`, `webcam.iris.mediapipe` | frame-set stage (the first three), eye stage | `rule` |
| `gaze.embedding` | `webcam.gaze.embedding` (`webcam.gaze.model_fit` before the rename) | calibration | `confirmed`, 2026-11-30 ([D553](553-a-calibration-is-one-component-the-split-is-dropped.md)); built (`7761b882`, merged as `400fe574`) |

The step ID `source` (the source in use, whatever its type, PLUGINS-SPEC 9.1) does not change. A second copy of a step keeps its form: `oi.glints.blob-2`.

**The core's regression, `gaze.pupil`.** The PI, 2026-11-29: *"I think this regression will go... its going to be replaced with the regressio stage on the residuals of a default model. For other plugins like saccadejs I think it may move to the plugin because it is quite especific. But we can decide on tht later."* So it gets no new name here. Decided the same day by [D548](548-an-estimator-is-a-whole-frame-stage-the-regression-moves-to-the-webcam-plugin.md): it moves to the webcam plugin, and its five promised grid settings (`calibration.gaze.pupil.*`) come off the list. **Taken back on 2026-11-30 by [D552](552-the-regression-stays-in-the-core-an-alternative-to-the-eye-model.md):** it stays in the core, an alternative to the eye model, and its grid settings stay promised; its names are open.

### Outputs

Unchanged: every `oi/<family>/<what>` measure, `oi/glints`, `oi/target`, `oi/pupil_approx/center` and `/size`, `oi/torsion/iris_pattern`, `dpi/p4`, `smoothing/gaze`, `varjo/eye`, `varjo/pupil`. **The 10 stable outputs do not change.**

| Now | Becomes | |
|---|---|---|
| `dpi/p4_predicted` | `dpi/p4/predicted` | `confirmed` |
| `dpi/p4_p1` | `dpi/p4/minus_p1` | `confirmed` |
| `sam/skin` | `sam/head/skin` | `confirmed` |
| `omlab/blend_shapes` | `omlab/face/blend_shapes` | `confirmed` |
| `omlab/look_at` | `omlab/gaze/look_at` | `confirmed` |
| `face/detection`, `face/landmarks` | `mediapipe/face/detection`, `mediapipe/face/landmarks` | `confirmed` (the library says whose definitions they are, D508; it stays compiled into the core and is no plugin's) |
| `image` | `oi/image/eye` | `confirmed` |
| `color` | `oi/image/color` | `confirmed` |
| `frame/face`, `frame/scene`, `frame/retina` | `oi/image/face`, `oi/image/scene`, `oi/image/retina` | `confirmed` |
| `views` | `oi/eyes/regions` | `confirmed` |
| `oi/model/eye` | `oi/eye/model` | `confirmed` |
| `oi/model/head` | `oi/head/model` | `confirmed` |
| `oi/model/head_reference` | `oi/head/reference` | `confirmed` |
| `oi/model/torsion_reference` | `oi/torsion/reference` | `confirmed` |
| `oi/model/gaze_pupil` | `oi/gaze/pupil_model` | `confirmed` (while the regression stays) |
| `oi/model/gaze_embedding` | `oi/gaze/embedding_model` | `rule` (as `oi/gaze/pupil_model`) |
| `sam/model/gaze_iris` | `sam/gaze/iris_model` | `rule` (the same) |

The event types (`event/saccade_start`, `event/saccade_end`, `event/blink_start`, `event/blink_end`) have no definitions yet (PLUGINS-SPEC 3.9); when they get them they are `events/saccades/start`, `events/saccades/end`, `events/blinks/start`, `events/blinks/end` (`confirmed`). Columns follow the outputs (`left_dpi_p4_p1_x` becomes `left_dpi_p4_minus_p1_x`); the stable outputs' columns do not change.

### Settings

**Promised today, and moving (72 lines of `docs/interfaces/promised.txt`, edited by hand in the build; nothing is released):**

| Now | Becomes | |
|---|---|---|
| `source.synthetic.*` (13), `source.rendered.*` (49), `source.samples.frame_rate`, `source.webcam.*` (4) | `source.cameras.synthetic.*`, `source.cameras.rendered.*`, `source.cameras.samples.frame_rate`, `source.cameras.webcam.*` | `rule` |
| `calibration.gaze.eye_model.targets`, `.amplitude`, `.aspect`, `.settle`, `.collect` | `calibration.gaze.model_fit.*` | `rule` |

**Promised, and staying** ([D552](552-the-regression-stays-in-the-core-an-alternative-to-the-eye-model.md), which takes back [D548](548-an-estimator-is-a-whole-frame-stage-the-regression-moves-to-the-webcam-plugin.md)'s point 2): the regression's five grid settings, `.targets`, `.amplitude`, `.aspect`, `.settle`, `.collect`, today under `calibration.gaze.pupil_fit.`; with its name (`oi.gaze.regression`, [D553](553-a-calibration-is-one-component-the-split-is-dropped.md)) they are `calibration.gaze.regression.*`, and the eye model's five `calibration.gaze.eye_model.*`.

**Promised and staying:** `pipeline.pupil.threshold`, `pipeline.glints.threshold` (now their families' shared settings), `recording.*`, `remote.*`, `profiles.folder`.

**Not promised, and not following from an ID:**

| Now | Becomes | |
|---|---|---|
| `pipeline.pupil.edge_tolerance`, `.angles`, `.harmonics`, `.harmonics_prior`, `.harmonics_decay`, `.use_lids`, `.lid_margin`, `.glint_level` | `pipeline.pupil.centroid.*` | `rule` (only `pupil.centroid` declares them) |
| `pipeline.pupil.threshold`, `.min_radius`, `.blur` | stay: the family `pupil`'s shared settings, which `oi.pupil_approx.blob` reads too | `rule` |
| `pipeline.dpi.blur` | `pipeline.dpi.p4.blob.blur` | `rule` (only `dpi.p4` declares it) |
| `calibration.gaze.eye_model.follow_head`, `calibration.gaze.dpi.follow_head` | stay under `calibration.`, at their calibration's ID | a calibration is one component ([D553](553-a-calibration-is-one-component-the-split-is-dropped.md)); `pipeline.gaze.estimator.follow_head` was the rule while it was to be split |
| a calibration's other settings (`use_glints`, `torsion_with_one_target`; `gaze.iris`'s `head`; `gaze.embedding`'s `lambda`, `reference_head`, `reference_speed`, `weighting`) | the calibration's, at its ID ([D553](553-a-calibration-is-one-component-the-split-is-dropped.md)) | `rule` |
| `source.rendered.blur` (the simulated optics' blur, a Gaussian's σ, a decimal number of px) | `source.cameras.rendered.optics_blur` | `confirmed`, 2026-11-30: a setting named `blur` is a whole number of px in every component, the sources too |
| `calibration.eyes` | `calibration.target_eyes` | `confirmed` (it was named like the family `eyes`) |

**Every other setting follows its component's ID** (`<area>.<old ID>.<name>` becomes `<area>.<new ID without oi.>.<name>`):

- Unchanged: `pipeline.glints.blob.*` (7), `pipeline.torsion.iris.*` (4), `pipeline.head.slip.*` (2).
- `pipeline.pupil.centroid.approx.step` becomes `pipeline.pupil_approx.blob.step`.
- dpi: `pipeline.dpi.p4.*` (7) becomes `pipeline.dpi.p4.blob.*`; `pipeline.dpi.center.window` becomes `pipeline.dpi.eye.center.window`; `calibration.gaze.dpi.*` becomes `calibration.dpi.gaze.model_fit.*`.
- webcam: `pipeline.face.mediapipe.*` (2), `pipeline.eyes.mediapipe.smoothing`, `pipeline.eyes.saccadejs.*` (3), `pipeline.iris.mediapipe.*` (2) gain `webcam.` after the area; `calibration.gaze.embedding.*` (9) becomes `calibration.webcam.gaze.model_fit.*`.
- sam: `pipeline.iris.sam.*` (5) becomes `pipeline.sam.iris.segment.*`; `pipeline.head.skin.*` (3) becomes `pipeline.sam.head.skin.*`; `calibration.gaze.iris.head` becomes `calibration.sam.gaze.model_fit.head`.
- smoothing: `pipeline.gaze.smooth.window` becomes `pipeline.smoothing.gaze.smooth.window`.
- events: `analysis.saccades.velocity.*` (3) and `analysis.blinks.status.*` (2) gain `events.` after the area.
- The plugins' sources: `source.spinnaker.*` and `source.varjo.*` become `source.spinnaker.cameras.*` and `source.varjo.cameras.*`; `omlab` declares none.

The rig (`rig.*`), the eyes' regions (`eyes.*`), the subject, the recording, the engine and the remote settings are no component's and do not change. A standard's own name (`camera.exposure`, `calibration.targets`, in `settings.describe`) does not change.

### Commands, plugins, files

| Now | Becomes | |
|---|---|---|
| `source.synthetic`, `source.samples`, `source.webcam`, `source.rendered`, `source.spinnaker`, `source.varjo` | one command, `source.set {"type": "<ID>", …}`, taking what a profile's `source` object holds | `confirmed` (none is stable) |
| `spinnaker.list`, `varjo.list` | `source.devices {"type": "<ID>"}` | `confirmed` |
| a playback's `kind`, and `derived_from`'s in a sidecar: `videos`, `recording`, or a file reader's name (`omlab`) | always the ID of the source that plays: `oi.cameras.video`, `oi.cameras.recording`, or a file reader's (`omlab.cameras`) | `confirmed`, 2026-11-30 (no words beside IDs) |
| `engine.describe`'s `plugin_sources` and `plugin_source_info` | one list, `sources`, of every source, the core's and the plugins', each with its ID under `id`; `camera_types` gives its IDs under `id` too | `confirmed`, 2026-11-30 |
| the `component` of `calibration.start`, the steps of `pipeline.*`, `calibration.set`, `analysis.set` | the same commands, the new IDs; `calibration.start` names the fit | `rule` |
| the plugins `dpi`, `events`, `omlab`, `other_eyes`, `sam`, `smoothing`, `spinnaker`, `varjo`, `webcam` | keep their names: none is a family's | `rule`; `webcam` `confirmed` (it no longer clashes with the source `oi.cameras.webcam`) |

Profiles (`source.type`, the step lists), calibration records (`component`) and recordings' sidecars (`step`, `outputs`) hold the new IDs. Nothing is converted and no old form is accepted ([D63](063-no-backward-compatibility.md)): a profile, a record or a recording made before does not load, and the versions that say so rise in the build.

## Left to the build

- **How an estimator is hosted:** decided the same day by [D548](548-an-estimator-is-a-whole-frame-stage-the-regression-moves-to-the-webcam-plugin.md): a whole-frame stage placed after the eyes by what it reads ([PLUGINS-SPEC 19.2](../spec/PLUGINS-SPEC.md#192-one-rule-a-step-is-about-one-thing-and-runs-once-for-each)), in the profile's whole-frame list. Still for the build: the calibration record's version; what [D540](540-a-calibration-needs-its-component-and-the-outputs-it-was-fitted-on-not-the-same-steps.md) checks then. Not sized. **Dropped on 2026-11-30 by [D553](553-a-calibration-is-one-component-the-split-is-dropped.md):** a calibration is one component, and nothing of this is built.
- **Sources in `components.describe`** with the kind `source`, and the file readers beside them. Built; what it settled is in the next section.
- **Where the families are declared** (a table in the core, a call in `OI_PLUGIN`) and what `components.describe` says of them.

## Settled when sources were built

The third step of the build, 2026-11-30. The first seven were choices of the build that the PI accepted as built; the last four are the PI's answers of that day to what the build had left open, each the option the PI picked among those offered. [PLUGINS-SPEC 25.6](../spec/PLUGINS-SPEC.md#256-sources) states them as the design.

1. **A source's settings are checked when the engine makes it, not when it registers.** A step is made from nothing, so its registry declares it once on settings of its own (point 4 of the check). A source is made from a profile's source object or from a file, which a registration has not: it is checked as soon as the engine has it and before anything of the setup changes, and refused then.
2. **`source.set` does not choose a source that plays a person's files** (videos, a recording). `playback.videos` and `playback.open` open those, on the engine's computer only, so a remote client names no file there.
3. **The latency test's source is registered and only its tool makes it** (`oi.cameras.latency`): it is not a camera type a profile starts from, and `source.set` does not choose it.
4. **`source.devices` refuses a source that lists none.** An empty list would say that none is connected.
5. **A source says what its source object holds** besides its type (the sample videos' `files` and `frame_rate`, the videos' `files` and `loop`, a recording's `folder` and `loop`), and `components.describe` gives it (`source_object`). What else a source has are its settings: a webcam's device and size.
6. **The app has no table of the core's sources.** Its titles, summaries and settings sections for a source are what the engine declares, the core's as a plugin's.
7. **Two summaries were shortened** to the 60 characters every component's short line has (the rendered eyes', a recording's).
8. **What plays is always named by its source's ID** (the option picked: *Always the source's ID*): a playback's `kind` is `oi.cameras.video`, `oi.cameras.recording` or a file reader's ID, with no words beside IDs.
9. **The rendered eyes' `blur` is `optics_blur`** (the option picked: *Rename it optics_blur*). The convention that a setting named `blur` is a whole number of pixels then holds for every component, with no exception for sources. The setting was not promised.
10. **An unknown key in a source object: a warning in a profile, a refusal in the command** (the option picked: *Warn in a profile, refuse in the command*). A profile that has one loads, keeps the key as given and says so, as rule 1 of [interfaces.md](../interfaces.md) says of a key a build does not know; `source.set`, where it was just written, refuses it.
11. **`engine.describe` lists sources by `id`** (the option picked, asked whether the key `name` should go on holding an ID: *Rename to `id`*), as `components.describe` does.

## Not decided here

- **The core's regression** (`gaze.pupil`) and SaccadeJS's (above): whether each stays, goes or moves into a plugin. D548: the core's moves to the webcam plugin. [D552](552-the-regression-stays-in-the-core-an-alternative-to-the-eye-model.md): it stays in the core.
- **What a stable component promises.** Today its ID, its kind and every output it reads and gives (`component_items` in `src/remote/interfaces.cpp`), so no component can be promoted while one of its outputs is changing. Decided the same day by [D546](546-a-stable-component-promises-its-stable-outputs-and-no-new-need.md).
- **Which components are promoted for 0.2,** and whether any is before this is built: D546 too.
- **Devices and streams** ([D113](113-sensors-are-sources-of-their-own.md), question 1), and whether a sensor's stream is a kind of its own. D548: with the Varjo milestone.
- **How a setting says which output it affects.**

## Not taken

- *The outputs a component gives define its family,* with a test that they belong to it (my first proposal). Withdrawn on the PI's word: a family is the function, and `sam.iris.segment` giving the pupil's center, or a gaze estimator giving the eye's angles, is right.
- *P4 as a member of `glints`* (`dpi/glints/p4`, my example when the grammar was agreed). The PI asked why; there was no reason beyond the format. *A family `purkinje`:* P1, the glint, is a Purkinje image too.
- *`oi/pupil_approx` as facets of `pupil`* (`oi/pupil/center_approx`). The PI: a different family.
- *Slashes for components too* (`oi/pupil/centroid`): one grammar, but a name would no longer say whether it is data or code, and a profile's `"inputs": {"oi/glints": "oi/glints/blob"}` reads badly.
- *The core's components without `oi.`* (`pupil.centroid`, a plugin's `dpi.p4.blob`): fewer files to change (about 210 name a core component), which is no reason; two shapes of ID.
- *The plugin not in a component's ID,* a clash refused at load: a lab could then never ship its own `glints.blob`.
- *A third word for a plugin's only source* (`spinnaker.cameras.teledyne`, `varjo.cameras.headset`, `omlab.cameras.mobile`): it repeats the plugin.
- *Settings addresses with `oi` in them* (`pipeline.oi.pupil.threshold`): no plugin-and-family rule would be needed, but columns leave `oi` out for the people who read data, so the rule is needed anyway.
- *Sources left as they are* to keep the 67 promised settings; *the calibration left as one component* with the split a later talk. Both were my choices to avoid a break, withdrawn when the PI said breaking now is fine.
- *The method's name in both halves of a calibration* (`oi.gaze.eye_model_estimator`, `oi.gaze.eye_model_fit`), *the every-frame half with the plain name* (`oi.gaze.eye_model`), or *the fit with the plain name* (and `_apply`): the PI's pair says both roles, and the plugin's name says which calibration.
- *`peak` as P4's method:* it is found as a blob, as the glints are.
- *The models left at `oi/model/*`,* `model` a family with no components: a family now lists its measures, its models and its components together, and rule 7 holds.
- *The pictures as `oi/frame/*`,* or in the sources' family: a step gives eye images too, and an output's family says what the data is, not who gives it.
- *The face outputs as `oi/face/*`* (it undoes D508) *or `webcam/face/*`* (the `sam` plugin reads them).
- *A command per kind of source.*
- *Aliases, or a conversion of old profiles and records* ([D63](063-no-backward-compatibility.md)).
