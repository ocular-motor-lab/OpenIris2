# Decision log

The specifications ([docs/spec](../spec/)) state the **current design**, in the present tense, with
no history. This folder keeps the history: **one small file per decision**, saying what was decided,
when, by whom, what was considered and not taken, and why. It is append-only and read only to answer
"why is it like this?" or "did we try X?". Everything else is in the specs.

All the specifications state the current design only; what each used to carry of its history is in
this log (issue #60).

## Finding a decision

- From a spec: a mark such as `D61` after a rule links to the entry that explains it.
- From the index below, which lists every entry in the order of its number. In its *Spec* column a bare
  section number is a PLUGINS-SPEC section; the other specifications are named.
- With `grep -ril "limbus" docs/decisions`. An entry's *Spec* line names the sections it shaped.

## Adding a decision

A decision edits the spec so that it reads as if it had always been so, and adds an entry here, in the
same commit. A pending question is a GitHub issue labelled `decision`; answering it closes the issue,
adds the entry and edits the spec, all in one commit.

Do not edit an old entry to change what was decided. A later decision that changes it gets an entry of
its own, which says "Revises Dn", and the old entry gets a line "Revised by Dn".

- **File:** `NNN-short-slug.md`, the next number, 3 to 6 words in the slug, saying what was decided.
- **Number:** D1, D2, ... in the order entries were added to the log. The *Date* is the day the decision
  was taken, so after the first migration the numbers are not strictly in date order.
- **Pointer in the spec:** `[D61](../decisions/061-short-slug.md)` after the rule it explains, at most one
  group per paragraph or list item. A rule that needs no provenance gets none.

An entry:

```
# D61. What was decided, as a short statement

- **Date:** 2026-11-17
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-...), ...
- **Was cited as:** PLUGINS-SPEC 8.12 decision 16 (before the log)

The decision and its reasons, the options not taken, what was tried and measured, what it changed
in the spec and the code. Quotes of the PI in italics. "Revises [D12](012-slug.md)." or
"Revised by [D90](090-slug.md)." as a sentence.
```

*Was cited as* appears only on entries made from the numbered decisions the specs used to carry
("decision 16" of section 8.12); other documents and code comments may still cite them that way.

## Index

| D | Date | Decision | Spec |
|---|---|---|---|
| [D1](001-any-plugin-can-publish-outputs-that.md) | 2026-11-08 | Any plugin can publish outputs that later plugins require |  |
| [D2](002-outputs-are-measures-numbers-kept-or.md) | 2026-11-08 | Outputs are measures (numbers, kept) or images (one frame, passed to later stages) |  |
| [D3](003-events-are-a-fourth-kind-of.md) | 2026-11-08 | Events are a fourth kind of output, only for consumers |  |
| [D4](004-outputs-are-named-by-what-they.md) | 2026-11-08 | Outputs are named by what they are, not by the plugin |  |
| [D5](005-outputs-are-small-facets-with-their.md) | 2026-11-08 | Outputs are small facets with their own IDs |  |
| [D6](006-core-outputs-defined-by-openiris-2.md) | 2026-11-08 | Core outputs, defined by OpenIris 2 with standard columns and built-in support |  |
| [D7](007-geometry-types-for-fields-point-ellipse.md) | 2026-11-08 | Geometry types for fields (point, ellipse, radial, profile, polygon) |  |
| [D8](008-orientations-are-a-quaternion-plus-an.md) | 2026-11-08 | Orientations are a quaternion plus an `euler` field |  |
| [D9](009-outputs-are-defined-once-in-their.md) | 2026-11-08 | Outputs are defined once in their own JSON files, independent of plugins (as in ROS) |  |
| [D10](010-each-plugin-declares-everything-settings-inputs.md) | 2026-11-08 | Each plugin declares everything in one `declare()` |  |
| [D11](011-each-plugin-provides-an-overlay-as.md) | 2026-11-08 | Each plugin provides an overlay as drawing commands | 10 |
| [D12](012-two-levels-of-description-for-users.md) | 2026-11-08 | Two levels of description, for users and for developers |  |
| [D13](013-follow-the-dataflow-graph-pattern-and.md) | 2026-11-08 | Follow the dataflow-graph pattern and borrow its vocabulary |  |
| [D14](014-analysis-plugins-run-in-profile-order.md) | 2026-11-08 | Analysis plugins run in profile order, checked when the profile loads | 18.4 |
| [D15](015-stage-rates-are-internal-to-the.md) | 2026-11-08 | Stage rates are internal to the stage |  |
| [D16](016-the-unit-of-eye-processing-is.md) | 2026-11-08 | The unit of eye processing is a view (one eye in one camera) |  |
| [D17](017-a-views-region-is-four-corners.md) | 2026-11-08 | A view's region is four corners in the camera image |  |
| [D18](018-a-measures-definition-states-where-it.md) | 2026-11-08 | A measure's definition states where it lives: per view, per eye or per frame set |  |
| [D19](019-stages-declare-which-pixels-they-read.md) | 2026-11-08 | Stages declare which pixels they read |  |
| [D20](020-settings-are-in-physical-units-mm.md) | 2026-11-08 | Settings are in physical units (mm, mm², deg/s), never pixels |  |
| [D21](021-calibration-collect-tagged-samples-fit-models.md) | 2026-11-08 | Calibration: collect tagged samples, fit models, apply on every frame |  |
| [D22](022-models-are-small-and-separate-eye.md) | 2026-11-08 | Models are small and separate (eye, kappa, gaze, reference, display) |  |
| [D23](023-calibration-targets-go-through-a-presenter.md) | 2026-11-08 | Calibration targets go through a presenter, local or remote (either side may lead) |  |
| [D24](024-recording-streams-and-remote-clients-are.md) | 2026-11-08 | Recording, streams and remote clients are consumers | 3.8 |
| [D25](025-outputs-are-held-at-run-time.md) | 2026-11-08 | Outputs are held at run time in a sample laid out when the profile loads |  |
| [D26](026-a-sample-is-ready-twice-published.md) | 2026-11-08 | A sample is ready twice: published, then complete |  |
| [D27](027-column-names-come-from-the-output.md) | 2026-11-09 | Column names come from the output IDs: eye, ID without `oi/`, field path |  |
| [D28](028-every-recorded-output-has-a-status.md) | 2026-11-09 | Every recorded output has a status column (`held`, `not_tracked` included) |  |
| [D29](029-remote-samples-tcp-and-udp-are.md) | 2026-11-09 | Remote samples are flat JSON objects keyed like the samples file's columns |  |
| [D30](030-a-stream-that-names-no-outputs.md) | 2026-11-09 | A stream that names no outputs gets a core set |  |
| [D31](031-shared-memory-is-self-describing-version.md) | 2026-11-09 | Shared memory is self-describing (version 2) |  |
| [D32](032-two-basic-sets-infrared-head-fixed.md) | 2026-11-09 | Two basic sets, infrared head fixed and webcam (MediaPipe) | 8.5 |
| [D33](033-a-third-basic-set-head-mounted.md) | 2026-11-09 | A third basic set, head-mounted and VR |  |
| [D34](034-head-pose-comes-from-one-box.md) | 2026-11-09 | Head pose comes from one box |  |
| [D35](035-gaze-comes-from-an-eye-model.md) | 2026-11-09 | Gaze comes from an eye model (globe and cornea spheres plus kappa, per eye) |  |
| [D36](036-calibration-works-in-gaze-angles-in.md) | 2026-11-09 | Calibration works in gaze angles in the head frame |  |
| [D37](037-the-eye-model-is-the-default.md) | 2026-11-09 | The eye model is the default calibration | 21.10 |
| [D38](038-torsion-stages-read-the-eye-model.md) | 2026-11-09 | Torsion stages read the eye model, to undo the iris image's distortion |  |
| [D39](039-the-iriss-width-in-the-image.md) | 2026-11-09 | The iris's width in the image gives the pixel size at the eye | 8.13 |
| [D40](040-a-settings-preview-is-declared-as.md) | 2026-11-09 | A setting's preview is declared as data |  |
| [D41](041-calibration-targets-are-shown-in-one.md) | 2026-11-09 | Calibration targets are shown in one of three places | 8.3 |
| [D42](042-learned-models-run-with-onnx-runtime.md) | 2026-11-09 | Learned models run with ONNX Runtime, the same on every platform | 16 |
| [D43](043-every-learned-model-file-is-recorded.md) | 2026-11-09 | Every learned model file is recorded with its SHA-256 |  |
| [D44](044-feature-vectors-a-networks-embedding-are.md) | 2026-11-09 | Feature vectors (a network's embedding) are outputs of a new field type, `vector` |  |
| [D45](045-webcam-gaze-from-saccadejs-de-leeuw.md) | 2026-11-09 | Webcam gaze from SaccadeJS (de Leeuw et al.), by a ridge map |  |
| [D46](046-a-learned-models-preprocessing-is-reproduced.md) | 2026-11-09 | A learned model's preprocessing is reproduced exactly |  |
| [D47](047-a-slow-stage-runs-inline-like.md) | 2026-11-09 | A slow stage runs inline like any other |  |
| [D48](048-plugins-are-modules-loaded-when-a.md) | 2026-11-10 | Plugins are modules loaded when a program starts | 17; 21.2 |
| [D49](049-a-module-is-refused-unless-it.md) | 2026-11-10 | A module is refused unless it was built for the same plugin API |  |
| [D50](050-installed-copies-load-plugins-at-run.md) | 2026-11-10 | Installed copies load plugins at run time | 17.5 |
| [D51](051-a-plugins-settings-are-named-after.md) | 2026-11-10 | A plugin's settings are named after where it fits and what it is | 18.7 |
| [D52](052-a-profile-that-names-something-no.md) | 2026-11-10 | A profile that names something no loaded plugin provides fails to load |  |
| [D53](053-one-calibration-plugin-for-gaze-by.md) | 2026-11-10 | One calibration plugin for gaze by regression, with N inputs named in its settings |  |
| [D54](054-the-regression-model-ridge-per-output.md) | 2026-11-10 | The regression model: ridge per output coordinate on standardized inputs | 8.10 |
| [D55](055-head-and-camera-movement-a-declared.md) | 2026-11-10 | Head and camera movement: a declared invariance by default |  |
| [D56](056-drift-checks-one-target-between-blocks.md) | 2026-11-10 | Drift checks re-zero the map and report how far gaze was off |  |
| [D57](057-a-missing-optional-input-uses-a.md) | 2026-11-10 | A missing optional input uses a fallback model fitted without it |  |
| [D58](058-the-regression-outputs-gaze-angles-per.md) | 2026-11-10 | The regression outputs gaze angles, and the screen point for a screen |  |
| [D59](059-thin-regression-plugins.md) | 2026-11-10 | Thin regression plugins | 8.6 |
| [D60](060-calibrations-are-saved-the-user-every.md) | 2026-11-10 | Calibrations are saved: every procedure run writes a file | 8.7 |
| [D61](061-steps-and-connections-no-slots.md) | 2026-11-10 | Steps and connections, no slots | 18 |
| [D62](062-output-definitions-load-with-their-module.md) | 2026-11-10 | Output definitions load with their module | 18.10 |
| [D63](063-no-backward-compatibility.md) | 2026-11-10 | No backward compatibility |  |
| [D64](064-extra-views-numbered-after-the-eye.md) | 2026-11-10 | An eye's other views are numbered after the eye, not named by camera | 19.4; 15 |
| [D65](065-subject-parameters-are-each-views-own.md) | 2026-11-10 | An eye's subject parameters are each view's own | 19.4; 19.7 |
| [D66](066-conjugate-names-both-eyes-together.md) | 2026-11-10 | "Conjugate" is the name for both eyes together | 20.2 |
| [D67](067-vergence-left-minus-right-signs.md) | 2026-11-10 | Vergence is left minus right: h > 0 converging, v > 0 left eye higher | 20.2 |
| [D68](068-both-together-mean-of-the-eyes.md) | 2026-11-10 | Both together from two eyes: the mean, until the crossing point is shown better | 20.3 |
| [D69](069-torsional-vergence-inside-the-vergence-output.md) | 2026-11-10 | Torsional vergence is the `t` of `oi/gaze/vergence`, in Fick angles | 20.2; 20.1 |
| [D70](070-gaze-outputs-of-the-same-calibration.md) | 2026-11-10 | Both together and vergence are outputs of the same calibration, not a separate step | 20.1; 20.3 |
| [D71](071-saccades-read-the-binocular-gaze.md) | 2026-11-11 | Saccades read the gaze of both eyes together, always | 7 |
| [D72](072-saccade-threshold-30-degrees-per-second.md) | 2026-11-11 | The saccade threshold is 30 degrees per second by default | 7 |
| [D73](073-every-calibration-has-a-default-model.md) | 2026-11-11 | Every gaze calibration has a default model, and one target shifts it | 8.8 |
| [D74](074-pupil-regression-average-eye-gain.md) | 2026-11-11 | The pupil regression's default is a linear map with an average eye's gain | 8.8 |
| [D75](075-dpi-default-an-average-eyes-gain.md) | 2026-11-11 | DPI's default is an average eye's gain too | 8.8; 8.8.2 |
| [D76](076-webcam-network-has-no-default-map.md) | 2026-11-11 | The webcam network has no default map | 8.8 |
| [D77](077-one-label-for-how-gaze-was-made.md) | 2026-11-11 | How each sample's gaze was made is one label, `basis`, not a label and a number | 8.8 |
| [D78](078-lights-are-the-rigs-not-cameras.md) | 2026-11-11 | The lights are the rig's, not each camera's | 8.9 |
| [D79](079-the-rig-and-the-subject.md) | 2026-11-11 | The camera calibration is the rig; the eye model is the subject | 8.9; 8.10 |
| [D80](080-typed-in-first-a-tool-later.md) | 2026-11-11 | Typed in first; a camera calibration tool later, copied from the old OpenIris's | 8.9; 8.10; 8.14 |
| [D81](081-settings-rig-draws-the-rig-in-3d.md) | 2026-11-11 | Settings · Rig draws the rig in 3D and edits it | 8.9; 8.10 |
| [D82](082-rig-saved-with-the-cameras.md) | 2026-11-11 | The rig is saved with the cameras, on their computer | 8.9; 8.10 |
| [D83](083-each-calibration-has-its-own-signals.md) | 2026-11-11 | Each calibration has its own list of the signals it can use | 8.10 |
| [D84](084-eye-model-roles-are-the-plan.md) | 2026-11-11 | The eye model's roles are the plan, not the next step | 8.10 |
| [D85](085-no-common-mode-in-a-regression.md) | 2026-11-11 | No common mode: a regression's inputs go in as they are | 8.10 |
| [D86](086-regression-terms-linear-by-default.md) | 2026-11-11 | A regression's terms: linear by default, more terms as options | 8.6; 8.10 |
| [D87](087-rig-parts-fixed-to-world-or-head.md) | 2026-11-11 | Each part of the rig is fixed to the world or to the head | 8.9; 8.10; 8.11 |
| [D88](088-a-still-head-teaches-no-shift.md) | 2026-11-11 | The shifted copies stay, because a still head teaches a fit nothing about a shift | 8.6; 8.10 |
| [D89](089-lens-full-model-with-defaults.md) | 2026-11-11 | The lens: room for the full model, with defaults | 8.9; 8.10; 8.12 |
| [D90](090-a-common-shift-is-a-fit-rule.md) | 2026-11-11 | A common shift of an eye image's points isn't gaze: a rule in the fit | 8.6; 8.10 |
| [D91](091-dpi-reads-p1-and-p4-as-points.md) | 2026-11-11 | DPI's calibration reads P1 and P4 as two points | 8.5.4; 8.8.2; 8.10 |
| [D92](092-eye-angles-relative-to-the-head.md) | 2026-11-11 | Each eye's angles are relative to the head, in every rig | 8.11 |
| [D93](093-headset-world-keeps-gravity-up.md) | 2026-11-11 | A headset's world keeps gravity's up and zeroes only the heading at rest | 8.11 |
| [D94](094-gaze-in-the-world-is-an-output.md) | 2026-11-11 | Gaze in the world is an output whenever the head's pose is measured | 8.11; 8.12 |
| [D95](095-the-one-target-also-zeroes-the-head.md) | 2026-11-11 | The eye's one target also zeroes the head | 8.1; 8.11; 8.12; 21.9 |
| [D96](096-plugins-on-and-off-per-computer.md) | 2026-11-11 | Plugins are turned on and off per computer | 21; 21.3 |
| [D97](097-a-plugin-is-a-set.md) | 2026-11-11 | A plugin is a set, turned on and off as a whole | 21.1 |
| [D98](098-off-plugin-profiles-hidden-or-marked.md) | 2026-11-11 | A profile that uses an off plugin: built-in ones hidden, the user's marked | 21.4 |
| [D99](099-few-plugins-on-at-first.md) | 2026-11-11 | Only a few shipped plugins are on at first | 21.3 |
| [D100](100-the-core-keeps-one-infrared-path.md) | 2026-11-11 | The core keeps one infrared path that tracks and calibrates | 21.2 |
| [D101](101-infrared-and-webcam-paths-at-first.md) | 2026-11-11 | On at first: one infrared path and one webcam path; off: no headsets, no DPI | 21.2; 21.3 |
| [D102](102-a-change-takes-effect-at-once.md) | 2026-11-11 | A change of switch takes effect at once, while not tracking | 21.3 |
| [D103](103-torsion-stays-in-the-core.md) | 2026-11-11 | Torsion stays in the core | 21.2 |
| [D104](104-saccades-and-blinks-an-analysis-plugin.md) | 2026-11-11 | Saccades and blinks are an analysis plugin, shipped and on at first | 21.2 |
| [D105](105-spinnaker-on-sam-and-smoothing-off.md) | 2026-11-11 | The rest of what is on at first: spinnaker and omlab on; sam and smoothing off | 21.2; 21.3 |
| [D106](106-the-default-calibration-is-per-path.md) | 2026-11-11 | The default calibration is per path | 21.2 |
| [D107](107-sam-image-mode-with-an-iris-circle.md) | 2026-11-12 | The sam plugin runs SAM 2.1 in image mode and fits the iris circle to the sclera's edge | 16.6 |
| [D108](108-parallax-each-eye-own-direction.md) | 2026-11-14 | Parallax is taken into account: targets from the point between the eyes, each eye fitted on its own direction | 8.12 |
| [D109](109-head-gaze-zero-is-parallel.md) | 2026-11-14 | Gaze relative to the head: zero is looking parallel, in every rig; gaze on the screen is its own convention | 8.12 |
| [D110](110-eyes-places-default-from-the-rig.md) | 2026-11-14 | The eyes' places: a strong default from the rig, which some calibration models may change | 8.12 |
| [D111](111-head-fixed-head-is-the-rigs.md) | 2026-11-14 | A head-fixed setup's head is the rig's: first with no step, then as `head.fixed` | 8.12; 8.5 |
| [D112](112-the-rigs-eyes-are-approximate.md) | 2026-11-14 | The rig's eyes are approximate; their exact place is calibrated | 8.12 |
| [D113](113-sensors-are-sources-of-their-own.md) | 2026-11-14 | Sensors are sources, not a plugin type of their own; devices proposed to give them | 9.2; 13 |
| [D114](114-dpi-ships-with-openiris-2.md) | 2026-11-14 | DPI ships with OpenIris 2, off at first, with its profiles in its own folder | 22.5; 22.4 |
| [D115](115-dpi-credit-only.md) | 2026-11-14 | DPI: credit only | 22.5 |
| [D116](116-plugin-interface-favors-performance.md) | 2026-11-14 | The plugin interface favors performance: no stable binary interface | 22; 22.3 |
| [D117](117-by-hand-places-globe-cornea-and-kappa.md) | 2026-11-15 | A calibration by hand: the globe's center and size dragged, the cornea slid along the axis, kappa typed | 8.8.1 |
| [D118](118-one-frame-per-eye-placed-by-hand.md) | 2026-11-15 | By hand takes one frame per eye; other frames only to look | 8.8.1 |
| [D119](119-by-hand-starts-from-the-glints.md) | 2026-11-15 | By hand, with glints, starts from them, checked and moved by hand | 8.8.1 |
| [D120](120-kappa-typed-in-by-hand-only.md) | 2026-11-15 | By hand, kappa is typed in only, 5° nasal by default | 8.8.1 |
| [D121](121-one-target-after-by-hand-moves-the-globe.md) | 2026-11-15 | One target after a placement by hand moves the globe and records how far off it was | 8.8.1; 8.8 |
| [D122](122-by-hand-is-an-alternative-to-the-grid.md) | 2026-11-15 | By hand is an alternative to the 9-target calibration, not something that works with it | 8.8.1 |
| [D123](123-a-reference-eye-position-with-its-images.md) | 2026-11-15 | A reference eye position, with its images, from the frame placed on | 8.8.1; 8.7 |
| [D124](124-screen-gaze-in-mm-and-pixels.md) | 2026-11-15 | Gaze on the screen is in the screen's units: mm from its center and pixels, no degrees | 8.12; 9.2 |
| [D125](125-separate-tolerances-not-one-per-rig.md) | 2026-11-15 | One tolerance per rig or separate numbers: separate, for now | 8.12 |
| [D126](126-eye-model-alone-places-the-eyes.md) | 2026-11-15 | Only the 3D eye model's calibration places the eyes, by every procedure | 8.12 |
| [D127](127-an-eyes-place-is-three-numbers.md) | 2026-11-15 | Every eye's place is three numbers, in every rig, and the head's roll is not forgotten | 8.12 |
| [D128](128-reprocessing-reads-a-sensor-as-live.md) | 2026-11-15 | Reprocessing reads a sensor as live does, for now | 9.2; 23 |
| [D129](129-varjo-head-pose-is-its-own-source.md) | 2026-11-15 | Varjo's head pose is a source of its own | 9.2; 9.1 |
| [D130](130-the-first-real-sensor-is-varjo.md) | 2026-11-15 | The first real sensor is the Varjo headset | 9.2 |
| [D131](131-torsion-reworked-after-its-first-run.md) | 2026-11-15 | Torsion reworked after its first run on real irises | 8.5.1 |
| [D132](132-profiles-live-in-their-plugins.md) | 2026-11-15 | A profile that uses a plugin comes with that plugin | 22.4 |
| [D133](133-latency-test-and-tools-as-plugins.md) | 2026-11-15 | The latency test, and tools as plugins: left open | 22.8 |
| [D134](134-one-pipeline-clock-streams-beside-it.md) | 2026-11-15 | One pipeline clock, streams beside it, and steps that declare their window | 23.3; 23.6 |
| [D135](135-the-step-declares-its-own-window.md) | 2026-11-15 | The step declares its own window | 23.3 |
| [D136](136-an-eyelid-step-under-a-millisecond.md) | 2026-11-15 | An eyelid step for infrared cameras, under a millisecond, and the first test of the window of the past | 24; 24.1 |
| [D137](137-the-lids-shape-as-three-points.md) | 2026-11-15 | The lids' shape is three points each: the two corners and the lid's extreme | 24.2 |
| [D138](138-lids-found-every-frame-not-matched.md) | 2026-11-15 | Nothing is matched between frames: each lid is found in every frame, by what most columns agree on | 24.3; 24.6 |
| [D139](139-memory-first-then-the-eyelid-step.md) | 2026-11-15 | The core's window of the past first, then the eyelid step on it | 23.8 |
| [D140](140-no-eyelid-lookahead-for-now.md) | 2026-11-15 | The eyelid step has no lookahead, when reprocessing either, for now | 24.4; 24.7 |
| [D141](141-mascara-an-option-of-rendered-eyes.md) | 2026-11-15 | Mascara: thick, dark lashes as an option of the rendered eyes | 24.5; 24.9 |
| [D142](142-targets-are-fick-angles-not-symmetric.md) | 2026-11-16 | Targets are Fick angles, not angles symmetric in horizontal and vertical | 8.3 |
| [D143](143-separate-torsion-and-raw-torsion-panels.md) | 2026-11-16 | Separate panels in the Monitor for torsion in 3D and raw torsion | 8.5.2 |
| [D144](144-reference-away-from-primary-is-discounted.md) | 2026-11-16 | A reference away from primary position is discounted by Listing's law | 8.5.2; 8.5.1 |
| [D145](145-saved-calibrations-match-the-steps-in-use.md) | 2026-11-16 | A saved calibration is matched to the steps in use, with a choice when they differ | 8.7 |
| [D146](146-calibrate-by-hand-as-third-procedure.md) | 2026-11-16 | Calibrate by hand is the 3D eye model's third procedure, not a plugin of its own | 8.8.1 |
| [D147](147-iris-set-in-calibrate-not-eyes.md) | 2026-11-16 | The iris is set in Calibrate, not in the Eyes tab | 8.13 |
| [D148](148-iris-width-locked-while-calibrated.md) | 2026-11-16 | The iris width was locked while calibrated, then not | 8.13 |
| [D149](149-torsion-has-no-iris-radius.md) | 2026-11-16 | Torsion has no iris radius of its own | 8.13; 8.5.1; 24.3 |
| [D150](150-no-iris-size-in-eyes-tab.md) | 2026-11-16 | No iris size in the Eyes tab | 8.13 |
| [D151](151-a-basic-iris-step-gives-the-outline.md) | 2026-11-16 | A basic iris step gives the iris's outline from the eye model (draft) | 8.13.1 |
| [D152](152-torsion-rings-around-the-outlines-center.md) | 2026-11-16 | Torsion's rings go around the iris outline's center | 8.13.1; 8.5.1; 8.5.2 |
| [D153](153-the-iriss-true-width-is-set.md) | 2026-11-16 | The iris's true width is set by hand | 8.13 |
| [D154](154-rendered-eyes-in-the-core.md) | 2026-11-16 | The rendered eyes are in the core, beside the basic synthetic eyes | 21.2 |
| [D155](155-analysis-components-stay-a-kind-apart.md) | 2026-11-16 | Analysis components stay a kind of their own, apart from steps with windows | 23.1; 23.8 |
| [D156](156-lookaheads-live-as-a-declared-delay.md) | 2026-11-16 | Lookaheads live, as a declared delay | 23.3; 23.4 |
| [D157](157-a-longer-lookahead-only-when-reprocessing.md) | 2026-11-16 | A step may declare a longer lookahead used only when reprocessing | 23.3 |
| [D158](158-streams-in-their-own-file-and-the-samples.md) | 2026-11-16 | A stream in its own file, and the value each frame set read in the samples file too | 23.3 |
| [D159](159-streams-reach-remote-clients-at-their-rate.md) | 2026-11-16 | Streams reach remote clients at their own rate, subscribed by name | 23.3 |
| [D160](160-the-lids-held-to-a-sphere-on-the-model.md) | 2026-11-16 | On an eye model each lid is held to a sphere around the eye and to the corners | 24.10 |
| [D161](161-the-lid-corners-found-and-moved-by-hand.md) | 2026-11-16 | The eye's corners: found by the step, moved by hand if wrong | 24.10 |
| [D162](162-one-lid-sphere-bigger-than-the-globe.md) | 2026-11-16 | One lid sphere, a little bigger than the globe | 24.10 |
| [D163](163-lids-on-the-globe-only-with-a-model.md) | 2026-11-16 | The lids on the globe only with an eye model that was fitted or placed | 24.10 |
| [D164](164-each-lids-elevation-in-degrees-too.md) | 2026-11-16 | Each lid's elevation in degrees, and the opening, as fields of the opening | 24.10 |
| [D165](165-sample-videos-eye-models-placed-by-claude.md) | 2026-11-16 | The sample videos' eye models, placed by Claude from their frames | 24.10 |
| [D166](166-the-corners-looked-worst-test-first.md) | 2026-11-16 | The corners looked worst in the tracking, so they were tested first | 24.10 |
| [D167](167-corners-beyond-the-image-placed-by-hand.md) | 2026-11-16 | Corners a video does not show are placed by hand, beyond the image's edge | 24.10 |
| [D168](168-a-fuller-arch-its-fullness-fitted.md) | 2026-11-16 | A fuller arch, its fullness fitted; each lid's peak over where the eye points | 24.10 |
| [D169](169-the-rig-is-known.md) | 2026-11-17 | The rig is known: what is not known is the head's pose in it | 8.12 |
| [D170](170-head-distance-yaw-pitch-assumed.md) | 2026-11-17 | The head's distance, yaw and pitch are typed in or assumed | 8.12 |
| [D171](171-head-place-and-roll-from-eyes.md) | 2026-11-17 | The head's other two translations and its roll come from the eye models; the camera's direction is the rig's | 8.12 |
| [D172](172-track-slip-first-then-follow-head.md) | 2026-11-17 | Track the slip first, then follow the head: the eye's center in the image, then the eye models moved with it | 8.12 |
| [D173](173-first-glint-nearest-bright-spot.md) | 2026-11-17 | The first glint is the nearest of the spots with at least a quarter of the brightest's light | 8.12 |
| [D174](174-build-the-head-pose-simply-first.md) | 2026-11-17 | Build the head pose, even if simple: `head.pose` first, then the head out of the calibrations | 8.12; 8.11 |
| [D175](175-the-largest-pupil-is-the-iris.md) | 2026-11-17 | The largest pupil is the iris | 8.13; 24.3 |
| [D176](176-a-profile-with-a-step-whose.md) | 2026-11-17 | A profile with a step whose plugin isn't here loads | 21.4 |
| [D177](177-torsion-draws-only-its-spoke.md) | 2026-11-17 | Torsion draws only its spoke | 10 |
| [D178](178-the-globes-in-3d-rigid-with.md) | 2026-11-17 | The globes in 3D, rigid with the head | 8.12 |
| [D179](179-the-head-is-fixed-or-measured.md) | 2026-11-17 | The head is fixed or measured, never calibrated; only the slip is predicted | 8.12 |
| [D180](180-eye-model-one-chain-of-poses.md) | 2026-11-18 | The eye model in one chain of poses: the model moved by the poses, not by a linear shift | 8.12 |
| [D181](181-no-eye-distance-setting-in-the-rig.md) | 2026-11-18 | No eye distance setting in the rig | 8.14; 8.12 |
| [D182](182-the-head-model-is-its-own-model.md) | 2026-11-18 | The head model is a model of its own | 8.14; 8.12 |
| [D183](183-eye-distance-slider-for-display-only.md) | 2026-11-18 | An eye-distance slider in Settings · Rig, for display only | 8.14 |
| [D184](184-a-model-is-an-output-and.md) | 2026-11-18 | A model is an output and an input, as a measure is | 3.3 |
| [D185](185-the-cameras-models-and-the-head.md) | 2026-11-18 | The cameras' models and the head model, in place of the rig | 8.14; 8.9 |
| [D186](186-images-between-steps.md) | 2026-11-18 | Images between steps | 3.2 |
| [D187](187-fixations-rough-gaze-through-an-average-eye.md) | 2026-11-19 | On fixations, the rough gaze is the calibration's, else the pupil through an average eye | 8.8.3 |
| [D188](188-targets-suggested-from-the-grid.md) | 2026-11-19 | On fixations, the targets typed in start from the grid's targets as suggestions | 8.8.3 |
| [D189](189-settings-rig-does-not-draw-a-head.md) | 2026-11-19 | Settings · Rig does not draw a head | 8.14 |
| [D190](190-each-cameras-full-pose.md) | 2026-11-19 | Each camera's full pose | 8.14 |
| [D191](191-eyelids-in-the-realistic-goggles-profile.md) | 2026-11-19 | Eyelids in the realistic goggles' profile; two unused definitions and a field type go |  |
| [D192](192-a-calibration-files-steps-only-those.md) | 2026-11-19 | A calibration file's steps: only those that feed what it read count | 8.7 |
| [D193](193-the-iris-steps-always-give-the.md) | 2026-11-19 | The iris steps always give the pupil's center, the iris's; `iris_as_pupil` and the pupil size they gave go |  |
| [D194](194-n-targets-on-a-files-fixations.md) | 2026-11-19 | N targets on a file's fixations | 8.8.3 |
| [D195](195-sinks-connect-as-steps-do-the.md) | 2026-11-19 | Sinks connect as steps do; the Data pipeline still draws them apart, with no lines | 3.8 |
| [D196](196-kappa-a-turn-fixed-in-the.md) | 2026-11-19 | Kappa a turn fixed in the eye; Listing's law | 8.5; 8.5.1 |
| [D197](197-torsion-is-the-cameras-the-calibration.md) | 2026-11-19 | Torsion is the camera's; the calibration gives the head's | 8.5.1 |
| [D198](198-an-image-a-step-gives-the.md) | 2026-11-19 | An image a step gives; the torsion reference one frame's | 3.2; 8.5.1 |
| [D199](199-images-and-regions-are-inputs-and.md) | 2026-11-19 | Images and regions are inputs and outputs | 3.2 |
| [D200](200-the-cameras-model-the-sources-output.md) | 2026-11-19 | The cameras' model, the source's output | 8.14 |
| [D201](201-the-lights-stay-the-rigs.md) | 2026-11-19 | The lights stay the rig's | 8.14 |
| [D202](202-the-eye-model-owns-its-shape.md) | 2026-11-20 | The eye model owns its shape; the glints measure the cornea; the pixel size follows the depth | 8.5; 8.8.1; 8.12 |
| [D203](203-the-models-camera-follows-the-head.md) | 2026-11-20 | The model's camera follows the head as one rotation | 8.12 |
| [D204](204-one-pose-type-one-camera-one.md) | 2026-11-20 | One pose type, one camera, one vector | 8.12 |
| [D205](205-the-eye-model-in-3d-through.md) | 2026-11-20 | The eye model in 3D, through the camera's lens | 8.5.3 |
| [D206](206-the-readers-through-the-eye-in.md) | 2026-11-20 | The readers through the eye in 3D | 8.5.3 |
| [D207](207-the-eyes-corners-are-typical-until.md) | 2026-11-20 | The eye's corners are typical until moved | 24.10 |
| [D208](208-a-calibrations-targets-in-the-samples.md) | 2026-11-20 | A calibration's targets in the samples' own time | 8 |
| [D209](209-which-eye-sees-each-target.md) | 2026-11-20 | Which eye sees each target: one run setting, `calibration.eyes` | 20.4 |
| [D210](210-placing-by-hand-stays-in-2d.md) | 2026-11-21 | Placing by hand stays in the image, in 2D; the 3D is what the typed or default distance gives | 8.5.3; 8.8.1 |
| [D211](211-calibrate-by-hand-uses-the-live-eye-display.md) | 2026-11-21 | Calibrate by hand uses the same display as the live eye overlay, unclipped, with the corners | 8.8.1; 8.5.3 |
| [D212](212-fixations-by-center-not-a-dispersion-window.md) | 2026-11-21 | Fixations are found by distance from the running center, not by a dispersion window | 8.8.3 |
| [D213](213-both-eyes-fitted-as-one-rigid-model.md) | 2026-11-21 | Both eyes fitted together as one rigid 3D model, from the lines of sight meeting | 8.8.4; 8.8.5 |
| [D214](214-joint-fit-holds-what-data-cannot-tell.md) | 2026-11-21 | The joint fit fits only what the data determine; the rest is held, each globe by its own iris | 8.8.4 |
| [D215](215-one-fit-several-kinds-of-evidence.md) | 2026-11-21 | One eye model, one fit, with each kind of evidence weighed by its own spread | 8.8.5; 8.8.4 |
| [D216](216-each-procedure-updates-what-it-determines.md) | 2026-11-21 | Each procedure updates what its evidence determines; the model in effect is the prior for the rest | 8.8.5 |
| [D217](217-straight-ahead-is-the-median-gaze.md) | 2026-11-21 | Without a target, straight ahead is the eyes' median gaze, along the rig's forward axis | 8.8.5 |
| [D218](218-one-target-shifts-the-globes.md) | 2026-11-21 | One target shifts the globes, for the head having moved against the cameras | 8.8.5 |
| [D219](219-pupil-size-as-a-kappa-slope.md) | 2026-11-21 | The pupil's size as a variable kappa angle: a reference kappa plus a slope with size (later) | 8.8.5 |
| [D220](220-face-position-between-the-eyes.md) | 2026-11-21 | The face's position is the point between the eyes, not the nose tip | 8.12 |
| [D221](221-the-demo-videos-torsion-reference-the.md) | 2026-11-21 | The demo videos' torsion reference, the best of frames 190 to 240 | 8.5.1 |
| [D222](222-one-kind-of-calibration-file-a.md) | 2026-11-21 | One kind of calibration file, a run's: its models and the data they were fitted on | 8.7 |
| [D223](223-the-realistic-profiles-window-shows-both.md) | 2026-11-21 | The realistic profile's window shows both lids; the skin's level from skin | 24.3 |
| [D224](224-calibrate-by-hand-starts-from-the.md) | 2026-11-21 | Calibrate by hand starts from the first glint and the nearest light | 8.8.1 |
| [D225](225-gaze-errors-are-angles-one-display.md) | 2026-11-21 | Gaze errors are angles; one display distance |  |
| [D226](226-one-glint-model-one-set-of.md) | 2026-11-21 | One glint model; one set of constants | 8.5.3; 8.8.1 |
| [D227](227-a-grids-correction-only-when-chosen.md) | 2026-11-21 | A grid's correction only when chosen | 8.5; 8.8 |
| [D228](228-torsion-only-with-an-eye-model.md) | 2026-11-21 | Torsion only with an eye model | 8.5.1; 8.5.2; 8.7 |
| [D229](229-torsion-through-the-cornea-the-eye.md) | 2026-11-21 | Torsion through the cornea; the eye model fitted by the iris, as an experiment | 8.5.1 |
| [D230](230-the-eye-model-on-the-image.md) | 2026-11-21 | The eye model on the image | 8.5.3; 10 |
| [D231](231-both-eyes-together-need-every-eye.md) | 2026-11-21 | Both eyes together need every eye calibrated | 20.3 |
| [D232](232-plugins-and-their-components.md) | 2026-11-21 | Plugins and their components | 18.1; 21.1 |
| [D233](233-torsions-rings-on-the-iriss-tissue.md) | 2026-11-21 | Torsion's rings on the iris's tissue | 8.5.1 |
| [D234](234-debug-images-and-debug-mode.md) | 2026-11-21 | Debug images and debug mode | 10; 8.5.1 |
| [D235](235-the-eye-models-overlay-is-the.md) | 2026-11-21 | The eye model's overlay is the model, not data | 8.5.3; 10 |
| [D236](236-a-grids-correction-deleted.md) | 2026-11-21 | A grid's correction deleted | 8.5 |
| [D237](237-shape-and-kappa-not-set-by-hand.md) | 2026-11-22 | The eye's shape and kappa are not set by hand; Advanced shows them to type in | 8.8.1 |
| [D238](238-iris-fit-from-the-frames-alone.md) | 2026-11-22 | The iris fit's reference comes from the frames alone, and the tests use the app's own steps | 8.8.4; 8.5.1 |
| [D239](239-iris-circle-stays-on-the-pupil.md) | 2026-11-22 | The iris circle in Calibrate by hand is round and stays on the pupil | 8.13 |
| [D240](240-an-iris-size-procedure-replaced.md) | 2026-11-22 | An Iris size procedure, built and replaced the same day | 8.13 |
| [D241](241-the-eyelids-scale-from-the-iriss.md) | 2026-11-22 | The eyelids' scale from the iris's true size, and which corners | 24.3; 24.10 |
| [D242](242-from-eye-movements-a-procedure.md) | 2026-11-22 | From eye movements, a procedure | 8.8.4 |
| [D243](243-calibration-runs.md) | 2026-11-22 | Calibration runs | 8.1.1 |
| [D244](244-the-torsion-reference-from-the-3d.md) | 2026-11-22 | The torsion reference from the 3D eye model | 8.5.1 |
| [D245](245-the-iris-as-it-looks-in.md) | 2026-11-22 | The iris as it looks, in pixels | 8.13 |
| [D246](246-the-simulated-subject-once.md) | 2026-11-22 | The simulated subject, once | 8.12 |
| [D247](247-the-cameras-stage.md) | 2026-11-22 | The Cameras stage | 8.14 |
| [D248](248-no-typical-iris-setting-the-screen.md) | 2026-11-22 | No typical iris setting; the screen the rig's; how a camera is known read-only | 8.13; 8.14 |
| [D249](249-with-the-printed-dot-grid.md) | 2026-11-22 | With the printed dot grid | 8.14; 8.9 |
| [D250](250-nothing-changes-while-a-recording-records.md) | 2026-11-23 | Nothing that defines a recording's data changes while it records | 8.7 |
| [D251](251-rig-kept-with-the-profile.md) | 2026-11-23 | The rig is kept with the profile, not with the cameras on the computer | 8.9; 8.14; 8.15 |
| [D252](252-the-fits-do-not-read-the-iris.md) | 2026-11-23 | The fits (1 target, the grid) do not read the iris | 8.13; 8.14 |
| [D253](253-iris-calibration-changes-only-the-focal-length.md) | 2026-11-23 | The iris calibration of a camera changes only its focal length | 8.14 |
| [D254](254-camera-calibration-is-for-the-whole-rig.md) | 2026-11-23 | Camera calibration is for the whole rig, not per camera | 8.14 |
| [D255](255-center-shown-again-first-target-longer.md) | 2026-11-23 | The center is shown again last, and the first target stays longer | 20.4 |
| [D256](256-two-centers-as-one-reach-ratio.md) | 2026-11-24 | The eye's two centers, as one parameter: the vertical-to-horizontal reach ratio | 8.5.3; 8.5.4 |
| [D257](257-whole-body-moves-with-the-gaze.md) | 2026-11-24 | The whole body moves with the gaze, from the start, not the pupil alone | 8.5.3 |
| [D258](258-globe-center-follows-the-horizontal-gaze.md) | 2026-11-24 | The globe's center follows the horizontal part of the gaze: no Fick or Helmholtz chain, no second parameter | 8.5.3 |
| [D259](259-head-pose-in-six-dimensions-with-widths.md) | 2026-11-24 | The head is a pose in all six dimensions, a width saying which are fitted | 8.5.3 |
| [D260](260-eyes-distance-is-a-multiple-of-r.md) | 2026-11-24 | The eyes' distance is the eyes' own, a multiple of the eyeball's radius | 8.5.3 |
| [D261](261-relative-angles-survive-wrong-absolutes.md) | 2026-11-24 | Relative angles survive wrong absolutes; who absorbs what is said where it is reported | 8.5.3 |
| [D262](262-millimeters-and-pixels-never-ratios.md) | 2026-11-24 | What a person sees is millimeters and pixels, never ratios | 8.5.3; 8.5.4 |
| [D263](263-kinematics-about-the-visual-axis.md) | 2026-11-24 | The kinematics are about the visual axis | 8.5.3 |
| [D264](264-head-tolerances-in-the-rig-settings.md) | 2026-11-24 | The head's tolerances are the rig's settings, with a Head card in the Rig tab | 8.5.3 |
| [D265](265-outlier-groups-left-out-and-reported.md) | 2026-11-24 | Outlier groups are left out of the joint fit, and reported | 8.5.3 |
| [D266](266-pupil-range-in-the-eye-population.md) | 2026-11-24 | The eye population carries the real pupil's smallest and largest diameter | 8.5.4 |
| [D267](267-eye-sizes-are-shares-of-the-radius.md) | 2026-11-24 | The sizes an eye has are shares of its radius, not millimeters | 8.5.4 |
| [D268](268-the-calibration-record.md) | 2026-11-24 | The calibration record | 8.7 |
| [D269](269-the-rig-on-the-settings-snapshot.md) | 2026-11-24 | The rig on the settings' snapshot; what each camera sees is a rig setting | 8.14 |
| [D270](270-r-is-the-globes-radius-the.md) | 2026-11-24 | R is the globe's radius; the pupil is in the limbus's plane | 8.5.4 |
| [D271](271-the-eyes-priors-as-ratios-the.md) | 2026-11-24 | The eye's priors as ratios; the head-level fit; the eye population | 8.5.3; 8.5.4; 8.14 |
| [D272](272-the-portrait-the-eye-model-tab.md) | 2026-11-24 | The portrait: the Eye model tab renders the kind of eye | 8.5.4 |
| [D273](273-dpi-reads-the-populations-lens-p1.md) | 2026-11-24 | DPI reads the population's lens: P1 and P4 from the optics | 8.5.4 |
| [D274](274-r-changes-only-when-r-is.md) | 2026-11-24 | R changes only when R is typed; the cornea's center follows | 8.5.4 |
| [D275](275-one-target-has-two-names-by-state.md) | 2026-11-25 | One target has two names, by state: Calibrate, 1 target, then Drift correction | 8.8 |
| [D276](276-a-placed-model-records-drift-too.md) | 2026-11-25 | A model a one target placed records drift too; the head's move is from the calibration | 8.8 |
| [D277](277-lights-change-while-tracking.md) | 2026-11-25 | The lights can be added and changed while tracking | 8.9 |
| [D278](278-a-correction-keeps-the-model.md) | 2026-11-25 | A calibration fits a model and takes a reference moment; a correction keeps the model and re-takes the references | 8.11 |
| [D279](279-head-depth-tolerance-one-variability.md) | 2026-11-25 | The head's depth: one variability, held by a calibration, used by a correction | 8.5.3; 8.11 |
| [D280](280-a-correction-keeps-a-displacement-sample.md) | 2026-11-25 | A correction keeps a sample of the head's displacement | 8.11; 8.12 |
| [D281](281-the-corneas-cap-is-for-tracking.md) | 2026-11-25 | The cornea's cap is for tracking, not for the fit | 8.5.3 |
| [D282](282-one-glint-search-in-millimeters.md) | 2026-11-25 | One glint search, in millimeters | 8.5.3 |
| [D283](283-the-luminance-behind-the-calibrations-targets.md) | 2026-11-25 | The luminance behind the calibration's targets is a setting, and can vary | 8.4; 8.5.3 |
| [D284](284-the-pupils-size-is-a-term.md) | 2026-11-25 | The pupil's size is a term of the eye model | 8.5.3 |
| [D285](285-p4-looks-the-way-p1-and.md) | 2026-11-25 | P4 looks the way P1 and the glint stage do; the search shows in the Eyes tab; "window" is "measuring" | 8.5.3 |
| [D286](286-calibrate-by-hand-the-globes-size.md) | 2026-11-25 | Calibrate by hand: the globe's size is its radius, the cornea's center following | 8.8.1 |
| [D287](287-the-lights-glints-found-together-the.md) | 2026-11-25 | The lights' glints found together; the pattern's center is the mean of their glints | 8.5.3 |
| [D288](288-rig-is-settings-sources-deliver-frames.md) | 2026-11-26 | The rig is settings and sources deliver frames: the smaller design | 8.15; 8.14 |
| [D289](289-simulators-take-eye-and-rig-from-settings.md) | 2026-11-26 | A simulator is an eye from the settings, a camera pose with the lights, and rendering | 8.15 |
| [D290](290-one-glint-detector-p1-is-the.md) | 2026-11-26 | One glint detector: P1 is the core's `glints.blob` | 8.5.3 |
| [D291](291-the-glint-stage-draws-where-the.md) | 2026-11-26 | The glint stage draws where the model expects each glint, as P4 does, from no output | 10 |
| [D292](292-no-measuring-radii-a-glint-and.md) | 2026-11-26 | No measuring radii: a glint and P4 are measured on their own pixels | 8.5.3 |
| [D293](293-one-box-for-the-slip-the.md) | 2026-11-26 | One box for the slip: the slip estimator | 8.12 |
| [D294](294-p4-has-its-own-level-relative.md) | 2026-11-26 | P4 has its own level, relative to the pupil's brightness | 8.5.3 |
| [D295](295-p4-a-resampled-centroid-three-tries.md) | 2026-11-26 | P4: a resampled centroid, three tries, the excluded pixels shaded in the zoom; the P3 limit stays |  |
| [D296](296-step-0-of-8-15-built.md) | 2026-11-26 | Step 0 of 8.15 built: what a camera used is on its frame, and it reports what it applied | 8.15 |
| [D297](297-latency-test-is-a-tool-not-a-profile.md) | 2026-11-26 | The latency test is a tool in the main menu, not a profile; plugins can add tools | 21.1; 22.4; 22.8; 7 |
| [D298](298-the-interface-follows-the-session-setup.md) | 2026-11-08 | The interface follows the session: Setup only while idle, then tabs while tracking | UI-SPEC 3 |
| [D299](299-tabs-switch-freely-at-any-time.md) | 2026-11-08 | Tabs switch freely at any time; recording does not switch them | UI-SPEC 3 |
| [D300](300-adjust-has-two-views-eyes-and.md) | 2026-11-08 | Adjust has two views, Eyes and Cameras | UI-SPEC 3; UI-SPEC 5.1; UI-SPEC 5.2 |
| [D301](301-the-eyes-are-shown-as-if.md) | 2026-11-08 | The eyes are shown as if looking at the subject: right eye on the left | UI-SPEC 5.1 |
| [D302](302-subject-parameters-are-independent-per-eye.md) | 2026-11-08 | Subject parameters are independent per eye, with a copy-to-the-other-eye button | UI-SPEC 5.3 |
| [D303](303-stages-declare-which-parameters-are-subject.md) | 2026-11-08 | Stages declare which parameters are subject parameters | UI-SPEC 5.3; UI-SPEC 8.2 |
| [D304](304-subject-parameters-can-be-changed-while.md) | 2026-11-08 | Subject parameters can be changed while recording: logged, with a banner | UI-SPEC 5.4 |
| [D305](305-the-full-settings-list-opens-in.md) | 2026-11-08 | The full settings list opens in a separate movable window, not a drawer | UI-SPEC 5.5 |
| [D306](306-monitor-shows-trace-panels-events-on.md) | 2026-11-08 | Monitor shows trace panels, events on them and camera thumbnails | UI-SPEC 6.1; UI-SPEC 6.2 |
| [D307](307-one-measure-per-trace-panel-panels.md) | 2026-11-08 | One measure per trace panel, panels chosen from the measures available | UI-SPEC 6.1; UI-SPEC 8.3 |
| [D308](308-no-data-quality-indicator-in-the.md) | 2026-11-08 | No data-quality indicator in the interface | UI-SPEC 6 |
| [D309](309-no-event-marking-by-hand-events.md) | 2026-11-08 | No event marking by hand; events come through the remote API | UI-SPEC 6.2; UI-SPEC 9 |
| [D310](310-no-keyboard-shortcuts-for-tabs-and.md) | 2026-11-08 | No keyboard shortcuts for tabs and views | UI-SPEC 3; UI-SPEC 9 |
| [D311](311-calibration-is-a-third-tab.md) | 2026-11-08 | Calibration is a third tab | UI-SPEC 3; UI-SPEC 12 |
| [D312](312-the-cameras-view-shows-each-sensor.md) | 2026-11-08 | The Cameras view shows each sensor with its hardware ROI, exposure and gain | UI-SPEC 5.2 |
| [D313](313-profiles-and-advanced-settings-merge-into.md) | 2026-11-08 | Profiles and Advanced settings merge into one Settings window with tabs | UI-SPEC 4; UI-SPEC 13.1 |
| [D314](314-the-settings-tabs-follow-the-data.md) | 2026-11-08 | The Settings tabs follow the data | UI-SPEC 4; UI-SPEC 13.1 |
| [D315](315-webcams-in-the-interface-head-following.md) | 2026-11-08 | Webcams in the interface: head-following eye images, face and eye squares, a Head panel | UI-SPEC 5.1; UI-SPEC 5.2; UI-SPEC 6.1; UI-SPEC 6.2 |
| [D316](316-a-plugins-help-window-lists-every.md) | 2026-11-08 | A Plugins help window lists every plugin with what it reads and produces | UI-SPEC 7 |
| [D317](317-only-the-settings-of-what-is.md) | 2026-11-08 | Only the settings of what is in use are shown | UI-SPEC 4; UI-SPEC 13.2 |
| [D318](318-the-last-profile-loaded-is-remembered.md) | 2026-11-08 | The last profile loaded is remembered and loaded again at start | UI-SPEC 4 |
| [D319](319-settings-is-reachable-from-any-screen.md) | 2026-11-08 | Settings is reachable from any screen and reopens at the tab last used | UI-SPEC 5.5; UI-SPEC 13.1 |
| [D320](320-hardware-is-opened-only-when-start.md) | 2026-11-08 | Hardware is opened only when Start is pressed | UI-SPEC 4 |
| [D321](321-a-recordings-files-are-separate-sinks.md) | 2026-11-08 | A recording's files are separate sinks, each saying what it amounts to | UI-SPEC 4; 3.8 |
| [D322](322-what-a-recording-keeps-is-chosen.md) | 2026-11-08 | What a recording keeps is chosen per output | UI-SPEC 4; 3.8 |
| [D323](323-a-live-camera-never-ends-a.md) | 2026-11-08 | A live camera never ends: a failed read is retried | UI-SPEC 4; UI-SPEC 5.1 |
| [D324](324-fixed-values-are-plugins-head-fixed.md) | 2026-11-08 | Fixed values are plugins: Head fixed and Gaze (fixed gain) | 8.12; 8.8 |
| [D325](325-while-tracking-the-data-pipeline-says.md) | 2026-11-08 | While tracking, the Data pipeline says steps and the source change when stopped | UI-SPEC 4; UI-SPEC 5.5 |
| [D326](326-sources-have-contracts-too-drawn-from.md) | 2026-11-08 | Sources have contracts too, drawn from their cameras | UI-SPEC 4; 9.1 |
| [D327](327-quitting-with-changes-not-saved-in.md) | 2026-11-08 | Quitting with changes not saved in the profile asks to save them | UI-SPEC 4; UI-SPEC 7 |
| [D328](328-eye-step-cards-have-remove-this.md) | 2026-11-08 | Eye step cards have Remove this step, and show the plugin as Plugin | UI-SPEC 4; 18.5 |
| [D329](329-the-first-settings-tab-is-profiles.md) | 2026-11-08 | The first Settings tab is Profiles; the menu has one Settings entry | UI-SPEC 7; UI-SPEC 13.1 |
| [D330](330-settings-tabs-main-data-pipeline-system.md) | 2026-11-08 | Settings tabs: Main, Data pipeline, System | UI-SPEC 4; UI-SPEC 9; UI-SPEC 13.1 |
| [D331](331-sinks-are-boxes-at-the-end.md) | 2026-11-08 | Sinks are boxes at the end of the pipeline, with a dot per output they take | UI-SPEC 4; 3.8 |
| [D332](332-settings-tabs-main-data-pipeline-recording.md) | 2026-11-08 | Settings tabs: Main, Data pipeline, Recording, System | UI-SPEC 4; UI-SPEC 13.1 |
| [D333](333-the-source-is-one-dropdown-then.md) | 2026-11-08 | The source is one dropdown, then the chosen source's own settings | UI-SPEC 4 |
| [D334](334-calibration-targets-must-fit-the-target.md) | 2026-11-08 | Calibration targets must fit the target screen | UI-SPEC 12 |
| [D335](335-a-log-window-shows-this-runs.md) | 2026-11-08 | A Log window shows this run's log; a red status item when an error was logged | UI-SPEC 7; SPEC 19.1 |
| [D336](336-calibrate-is-a-tab-of-the.md) | 2026-11-08 | Calibrate is a tab of the main window | UI-SPEC 3; UI-SPEC 12 |
| [D337](337-calibration-is-plugins-too-procedures-write.md) | 2026-11-08 | Calibration is plugins too: procedures write models, an every-frame part writes calibrated data | UI-SPEC 4; UI-SPEC 12; 8.1 |
| [D338](338-the-tracking-tab-opens-with-a.md) | 2026-11-08 | The Tracking tab opens with a data flow diagram, to read and click | UI-SPEC 4; UI-SPEC 13.4 |
| [D339](339-the-pipeline-is-shown-as-steps.md) | 2026-11-08 | The pipeline is shown as steps (cards), not slots | UI-SPEC 4 |
| [D340](340-the-top-bar-has-participant-and.md) | 2026-11-08 | The top bar has participant and session boxes, and one menu at the right end | UI-SPEC 7 |
| [D341](341-every-setting-row-has-a-reset.md) | 2026-11-08 | Every setting row has a reset button, shown when the value differs | UI-SPEC 5.3; UI-SPEC 13.3 |
| [D342](342-the-start-screen-has-only-the.md) | 2026-11-08 | The start screen has only the profile and Start | UI-SPEC 4 |
| [D343](343-floating-windows-can-be-moved-out.md) | 2026-11-08 | Floating windows can be moved out of the main window | UI-SPEC 4; UI-SPEC 5.5; UI-SPEC 7 |
| [D344](344-each-camera-says-what-it-sees.md) | 2026-11-08 | Each camera says what it sees, not each eye its camera | UI-SPEC 5.2 |
| [D345](345-the-hardware-roi-is-set-by.md) | 2026-11-08 | The hardware ROI is set by arrows and sliders, not dragged; Center eye | UI-SPEC 5.2 |
| [D346](346-occasional-procedures-go-in-a-tools.md) | 2026-11-08 | Occasional procedures go in a Tools menu, each in its own window | UI-SPEC 7 |
| [D347](347-with-a-calibration-monitor-shows-calibrated.md) | 2026-11-08 | With a calibration, Monitor shows calibrated data only | UI-SPEC 6.1 |
| [D348](348-about-openiris-2-in-the-menu.md) | 2026-11-09 | About OpenIris 2 in the menu: version, build, platform, log file, Copy | UI-SPEC 7; SPEC 5.1 |
| [D349](349-flir-cameras-spinnaker-are-a-source.md) | 2026-11-09 | FLIR cameras (Spinnaker) are a source in the dropdown | UI-SPEC 4; UI-SPEC 5.2 |
| [D350](350-the-hardware-roi-and-the-eye.md) | 2026-11-09 | The hardware ROI and the eye regions stay separate | UI-SPEC 5.2 |
| [D351](351-the-target-display-belongs-to-calibration.md) | 2026-11-09 | The target display belongs to calibration, not to the source | UI-SPEC 4; UI-SPEC 12 |
| [D352](352-the-tracker-is-an-engine-library.md) | 2026-11-09 | The tracker is an engine library; the interface is its client | ENGINE-SPEC 4; ENGINE-SPEC 7.6; UI-SPEC 1 |
| [D353](353-trace-panels-plot-the-output-they.md) | 2026-11-09 | Trace panels plot the output they name | UI-SPEC 6.1; ENGINE-SPEC 5.10 |
| [D354](354-videos-and-recordings-play-in-place.md) | 2026-11-09 | Videos and recordings play in place of the cameras | UI-SPEC 4; UI-SPEC 9; SPEC 16 |
| [D355](355-calibration-gets-a-band-of-its.md) | 2026-11-10 | Calibration gets a band of its own in the Data pipeline; boxes say what they run on | UI-SPEC 4; 19.4 |
| [D356](356-every-reprocess-asks-first-in-a-dialog.md) | 2026-11-11 | Reprocess sits on the playback bar, and every Reprocess asks first in a dialog | UI-SPEC 9 |
| [D357](357-the-samples-files-dot-is-only.md) | 2026-11-11 | The samples file's dot is only on what is a column in every sample | UI-SPEC 4 |
| [D358](358-one-box-per-calibration-in-the.md) | 2026-11-11 | Two boxes per calibration, its procedures together in one | UI-SPEC 4 |
| [D359](359-calibrate-shows-the-eyes-small-like.md) | 2026-11-11 | Calibrate shows the eyes, small, like Monitor's camera thumbnails | UI-SPEC 12; UI-SPEC 6.2 |
| [D360](360-path-fields-get-a-folder-button.md) | 2026-11-11 | Path fields get a folder button | UI-SPEC 9; ENGINE-SPEC 5.5 |
| [D361](361-reference-tracker-calibration-runs-on-files.md) | 2026-11-11 | Calibrate on the reference tracker runs through a file, with its progress on the playback bar | UI-SPEC 12 |
| [D362](362-the-roi-follows-a-head-estimate.md) | 2026-11-14 | The ROI follows a head estimate, the eye's center on the sensor, not the pupil's slow average | UI-SPEC 5.6; 8.12 |
| [D363](363-following-uses-a-two-second-median.md) | 2026-11-14 | Following averages the eye's center over 2 s, the pupil alone over 5 s | UI-SPEC 5.6 |
| [D364](364-following-dead-zone-from-the-framing.md) | 2026-11-14 | The dead zone comes from the framing: half the room left around the pupil and its glints | UI-SPEC 5.6 |
| [D365](365-following-makes-one-move-back-home.md) | 2026-11-14 | Following makes one move back home, then waits at least 1 s | UI-SPEC 5.6 |
| [D366](366-lost-eye-pauses-following-and-resumes.md) | 2026-11-14 | A lost eye pauses following after 1 s, and it resumes by itself | UI-SPEC 5.6 |
| [D367](367-drawn-regions-move-with-the-roi.md) | 2026-11-14 | While following, a drawn eye region moves with the ROI | UI-SPEC 5.2; UI-SPEC 5.6 |
| [D368](368-no-search-for-a-lost-eye.md) | 2026-11-14 | Following does not search for a lost eye | UI-SPEC 5.6 |
| [D369](369-following-pauses-past-the-roi-size.md) | 2026-11-14 | Following pauses once it has moved the ROI its own size | UI-SPEC 5.6 |
| [D370](370-k-fitted-by-eye-model-calibrations.md) | 2026-11-14 | The 1.2 is fitted by calibrations that produce an eye model; typical until then | UI-SPEC 5.6; 8.12 |
| [D371](371-rig-every-cameras-view-together.md) | 2026-11-14 | Rig: every camera's view together | UI-SPEC 4; UI-SPEC 13.2; UI-SPEC 13.3 |
| [D372](372-a-webcams-iris-eyelids-and-face.md) | 2026-11-14 | A webcam's iris, eyelids and face are declared marks too | UI-SPEC 8.2; UI-SPEC 5.2; 10 |
| [D373](373-all-settings-is-renamed-tracking.md) | 2026-11-14 | All settings is renamed Tracking | UI-SPEC 13.1 |
| [D374](374-profiles-no-longer-choose-the-adjust.md) | 2026-11-14 | Profiles no longer choose the Adjust set | UI-SPEC 8.2; UI-SPEC 8.3; UI-SPEC 5.3; UI-SPEC 13.2 |
| [D375](375-settings-for-anyone-profiles-plugins-system.md) | 2026-11-14 | Settings for anyone: Profiles, Plugins, System, All settings, Rig, Data pipeline | UI-SPEC 13; UI-SPEC 13.1; UI-SPEC 13.3; UI-SPEC 13.4 |
| [D376](376-settings-opens-at-profiles-every-time.md) | 2026-11-14 | Settings opens at Profiles every time, not at the tab last used | UI-SPEC 13.1 |
| [D377](377-a-cameras-rig-numbers-in-its-block.md) | 2026-11-14 | A camera's rig numbers are in its block of the Settings view, under Place and lens | UI-SPEC 13.2 |
| [D378](378-settings-view-opens-with-groups-open.md) | 2026-11-14 | The Settings view opens with every group open, for now | UI-SPEC 13.2 |
| [D379](379-typed-numbers-and-sliders-with-minus-plus.md) | 2026-11-14 | Typed numbers for numbers that are names; sliders stay the default, with − and + | UI-SPEC 13.3 |
| [D380](380-special-values-shown-as-words.md) | 2026-11-14 | A setting can name a special value, shown as words in place of the number | UI-SPEC 13.3 |
| [D381](381-settings-that-are-one-thing-are-groups.md) | 2026-11-14 | Settings that are one thing are declared as a group, drawn as one row and changed as one | UI-SPEC 13.3; UI-SPEC 13.5 |
| [D382](382-the-pupils-size-as-two-radii.md) | 2026-11-14 | The pupil's size is two radii: min_radius replaces min_area | UI-SPEC 13.3 |
| [D383](383-the-webcams-size-is-what-to-ask-for.md) | 2026-11-14 | The webcam's size is what to ask the camera for; the default is 1280 × 720 itself | UI-SPEC 13.3 |
| [D384](384-the-add-card-by-kind-with-a-search.md) | 2026-11-14 | The Add card shows one kind at a time, with a search and one line per component | UI-SPEC 13.4; UI-SPEC 13.5 |
| [D385](385-sources-and-sinks-are-add-card-segments.md) | 2026-11-14 | Sources and Sinks are segments of the Add card | UI-SPEC 13.4 |
| [D386](386-the-plugins-tab-goes-second.md) | 2026-11-14 | The Plugins tab goes second in the Settings tabs | UI-SPEC 13.1 |
| [D387](387-four-tabs-while-tracking-in-the.md) | 2026-11-15 | Four tabs while tracking, in the order a session goes | UI-SPEC 3; UI-SPEC 5.3 |
| [D388](388-the-start-screens-profiles-simplified.md) | 2026-11-15 | The start screen lists the most used profiles, the rest by plugin | UI-SPEC 4; 22.4 |
| [D389](389-the-start-screens-profiles-one-dropdown.md) | 2026-11-15 | The start screen's profiles: one dropdown | UI-SPEC 4 |
| [D390](390-open-recordings-folder-in-the-menu.md) | 2026-11-16 | Open recordings folder in the ☰ menu | UI-SPEC 7 |
| [D391](391-built-in-profiles-stay-read-only.md) | 2026-11-16 | Built-in profiles stay read-only, and closing Settings asks | UI-SPEC 4 |
| [D392](392-settings-profile-plugins-system.md) | 2026-11-16 | Settings: Profile · Plugins · System | UI-SPEC 13.1; UI-SPEC 4 |
| [D393](393-the-openiris-logos-look.md) | 2026-11-16 | The interface takes the OpenIris logo's look: lime accent, warm grays | UI-SPEC 9 |
| [D394](394-a-key-on-each-monitor-panel.md) | 2026-11-16 | A key on each Monitor panel | UI-SPEC 6.1 |
| [D395](395-a-profile-with-a-step-whose-ui.md) | 2026-11-17 | A profile with a step whose plugin isn't here opens | UI-SPEC 4; 21.4; 10 |
| [D396](396-the-pupil-in-the-logos-colors.md) | 2026-11-17 | The pupil in the logo's colors | UI-SPEC 8.2 |
| [D397](397-the-monitor-follows-a-file-playing.md) | 2026-11-17 | The Monitor follows a file playing | UI-SPEC 6.1; ENGINE-SPEC 5.10 |
| [D398](398-the-cameras-view-has-no-step.md) | 2026-11-17 | The Cameras view has no step marks | UI-SPEC 5.2; UI-SPEC 8.2 |
| [D399](399-playing-several-cameras-files-they-seek.md) | 2026-11-17 | Playing several cameras' files, they seek together | UI-SPEC 6.1; SPEC 16.4 |
| [D400](400-the-head-under-the-monitors-eye.md) | 2026-11-17 | The head under the Monitor's eye images | UI-SPEC 6.2; 8.12 |
| [D401](401-a-panels-y-axis-range-and.md) | 2026-11-17 | A panel's y axis: Range and Zero | UI-SPEC 6.1 |
| [D402](402-rig-drawing-kept-large-wheel-zooms.md) | 2026-11-19 | The Rig's 3D drawing is kept large, as tall as the column shows, the wheel zooming it | UI-SPEC 4 |
| [D403](403-no-step-numbers-on-boxes.md) | 2026-11-19 | Boxes and cards of the Data pipeline carry no step numbers | UI-SPEC 4 |
| [D404](404-models-have-their-own-color.md) | 2026-11-19 | Models have their own color in the Data pipeline: a gray leaning to calibration's violet | UI-SPEC 4 |
| [D405](405-a-calibrations-every-frame-step-is.md) | 2026-11-19 | A calibration's every-frame step is in the top row | UI-SPEC 4 |
| [D406](406-pupil-smoothing-is-a-subject-parameter.md) | 2026-11-21 | Pupil smoothing is a subject parameter; pupil softness is gone | UI-SPEC 5.3; UI-SPEC 8.2 |
| [D407](407-calibrate-by-hand-draws-the-eye.md) | 2026-11-21 | Calibrate by hand draws the eye as the overlay does; the eyes beside the gaze | UI-SPEC 12; 8.8.1 |
| [D408](408-the-globes-size-typed-as-its.md) | 2026-11-22 | The globe's size typed as its width in the image | UI-SPEC 12; 8.8.1 |
| [D409](409-the-cameras-card-calibrate-by-hand.md) | 2026-11-22 | The Cameras card; Calibrate by hand under Other ways | UI-SPEC 12; 8.14 |
| [D410](410-start-calibration-and-drift-correction-procedure.md) | 2026-11-22 | Start calibration and Drift correction; procedures as buttons | UI-SPEC 12 |
| [D411](411-calibrate-in-the-toolbar.md) | 2026-11-22 | Calibrate in the toolbar | UI-SPEC 7; UI-SPEC 12 |
| [D412](412-the-gaze-field-one-view.md) | 2026-11-22 | The gaze field, one view | UI-SPEC 12 |
| [D413](413-targets-counted-typed-in-opens-the.md) | 2026-11-22 | The number of targets is the total; Typed in opens the Rig | UI-SPEC 12; 8.14 |
| [D414](414-the-targets-aspect-ratio.md) | 2026-11-22 | The targets' aspect ratio | UI-SPEC 12 |
| [D415](415-overlays-chosen-saved-with-the-profile.md) | 2026-11-23 | The Overlays button: what the eye images draw is chosen, and saved with the profile | UI-SPEC 8.2 |
| [D416](416-scale-bar-on-the-eye-images.md) | 2026-11-24 | A 5 mm scale bar on the eye images, one of the Overlays choices | UI-SPEC 8.2 |
| [D417](417-the-eye-models-priors-apart.md) | 2026-11-24 | The eye model's priors apart, as widths, in a titled block | UI-SPEC 13.2; 8.5.3 |
| [D418](418-settings-eye-model.md) | 2026-11-24 | Eye model view: the kind of eye, edited in mm and degrees | UI-SPEC 13.1; 8.5.4 |
| [D419](419-eye-model-what-depends-on-what.md) | 2026-11-24 | Eye model drawing: fixed scale, named parts, visual and optical axes | UI-SPEC 13.1; 8.5.4 |
| [D420](420-the-settings-view-is-gone-the.md) | 2026-11-24 | The Settings view is gone; the Data pipeline is Profile's first view | UI-SPEC 13.1; UI-SPEC 4 |
| [D421](421-rig-and-eyes-details.md) | 2026-11-24 | Edit opens the Rig; Ctrl-wheel zooms its view; Screen in three cases | UI-SPEC 4; UI-SPEC 12; UI-SPEC 13.1 |
| [D422](422-a-camera-calibration-is-a-change.md) | 2026-11-25 | A camera calibration is a change to the profile, like any other | UI-SPEC 12; UI-SPEC 4; 8.14 |
| [D423](423-n-marks-the-nose.md) | 2026-11-25 | N marks the nose | UI-SPEC 5.1; UI-SPEC 5.2; UI-SPEC 6.2; UI-SPEC 8.2 |
| [D424](424-camera-mounting-rotation-and-what-shows.md) | 2026-11-25 | Camera mounting: rotation, and what shows with the image | UI-SPEC 4; UI-SPEC 5.2; 8.14 |
| [D425](425-steps-and-a-cameras-rotation-change.md) | 2026-11-25 | Steps and a camera's rotation change while tracking | UI-SPEC 4; SPEC 7.3 |
| [D426](426-the-head-models-lines-in-models.md) | 2026-11-25 | The head model's lines in Models in effect | UI-SPEC 12; 8.11 |
| [D427](427-the-rotation-as-buttons-with-arrows.md) | 2026-11-25 | The rotation as buttons with arrows | UI-SPEC 5.2; UI-SPEC 13.3 |
| [D428](428-the-source-is-not-changed-in.md) | 2026-11-25 | The source is not changed in the Data pipeline; one population; lights live; a simulator's world in the Rig, folded | UI-SPEC 4; UI-SPEC 13.2; 8.5.4; 8.9.1; 8.15 |
| [D429](429-live-threads-spin-before-sleeping.md) | 2026-11-08 | The live threads spin briefly before sleeping, not on small machines and not offline | SPEC 7.3 |
| [D430](430-lsl-is-a-program-of-its-own.md) | 2026-11-08 | LSL is a program of its own, not a part of the engine | SPEC 14.2; SPEC 12.5 |
| [D431](431-standard-videos-by-running-ffmpeg.md) | 2026-11-09 | Standard videos (FFV1/MKV and H.264/MP4) by running the ffmpeg program, not linking it | SPEC 15.4 |
| [D432](432-replays-use-the-recordings-own-models.md) | 2026-11-09 | A replayed recording uses its own calibration models, as they were | SPEC 16.2; 8.7 |
| [D433](433-recording-during-playback-records-everything.md) | 2026-11-09 | Recording during playback records everything, the repeats of a paused frame included | SPEC 16.4 |
| [D434](434-playback-and-reprocessing-run-locally-only.md) | 2026-11-09 | Playback and reprocessing run only on the engine's computer | SPEC 16.6; ENGINE-SPEC 7.3 |
| [D435](435-the-work-goes-in-steps-in-order.md) | 2026-11-09 | The work goes in steps, in order, each keeping the app working | ENGINE-SPEC 9; ENGINE-SPEC 3 |
| [D436](436-engine-runs-in-the-app-process.md) | 2026-11-09 | On one computer the engine runs in the app's process by default | ENGINE-SPEC 4 |
| [D437](437-state-is-mirrored-and-refreshed-on-changes.md) | 2026-11-09 | The client mirrors state and refreshes it on change notices; it does not poll | ENGINE-SPEC 5.1; ENGINE-SPEC 5.2; ENGINE-SPEC 6.2 |
| [D438](438-a-connection-says-it-is-an-interface.md) | 2026-11-09 | A connection says it is an interface, and its setting changes count as the interface's | ENGINE-SPEC 5.3; ENGINE-SPEC 5.5 |
| [D439](439-interface-choices-stay-in-profiles.md) | 2026-11-09 | The interface's own choices (ui.*) stay in profiles for now | ENGINE-SPEC 5.5; ENGINE-SPEC 13 |
| [D440](440-engine-resets-settings-interfaces-declare-ui.md) | 2026-11-09 | The engine resets settings, and interfaces can declare settings under ui. only | ENGINE-SPEC 5.5 |
| [D441](441-remote-images-stay-at-15-a-second.md) | 2026-11-09 | Images for remote interfaces stay at most 15 a second, base64 in the JSON messages | ENGINE-SPEC 5.8; ENGINE-SPEC 1 |
| [D442](442-the-live-path-keeps-the-samples-frames.md) | 2026-11-09 | The live path keeps each sample's frames, so overlays are drawn on their own frame | ENGINE-SPEC 5.8; ENGINE-SPEC 6.2 |
| [D443](443-remote-samples-for-display-come-in-full.md) | 2026-11-09 | Remote samples for display come in full, by the layout's field table | ENGINE-SPEC 5.9; ENGINE-SPEC 5.2 |
| [D444](444-the-latency-test-command-is-left-for-later.md) | 2026-11-09 | The simulated latency test as an engine command is left for later | ENGINE-SPEC 5.10; ENGINE-SPEC 5.2; ENGINE-SPEC 6.3; ENGINE-SPEC 9 |
| [D445](445-presenters-register-and-report-in-engine-time.md) | 2026-11-09 | Presenters register with their screens; one on another computer reports in engine time | ENGINE-SPEC 5.11 |
| [D446](446-the-client-is-a-library-of-its-own.md) | 2026-11-09 | The client is a library of its own that links the core; the app stops including tracker.hpp | ENGINE-SPEC 6.4; ENGINE-SPEC 13 |
| [D447](447-an-engine-object-owns-the-tracker.md) | 2026-11-09 | An oi::Engine owns the tracker and its channels; an app connected to another engine starts none | ENGINE-SPEC 7.1; ENGINE-SPEC 3 |
| [D448](448-every-time-in-the-protocol-is-the-engines.md) | 2026-11-09 | Every time in the protocol is the engine's; the client estimates the offset for display | ENGINE-SPEC 7.2; ENGINE-SPEC 5.4 |
| [D449](449-paths-belong-to-the-engines-computer.md) | 2026-11-09 | Paths are the engine's computer's; a remote interface hides what would use its own files | ENGINE-SPEC 7.3; ENGINE-SPEC 5.1; ENGINE-SPEC 5.5 |
| [D450](450-recordings-can-be-downloaded-in-pieces.md) | 2026-11-09 | Recordings can be downloaded through the remote API, in pieces, from the recordings folder only | ENGINE-SPEC 7.4; ENGINE-SPEC 1; ENGINE-SPEC 7.3 |
| [D451](451-connecting-to-an-engine-loads-no-profile.md) | 2026-11-09 | Connecting to a running engine loads no profile | ENGINE-SPEC 7.5 |
| [D452](452-no-token-on-the-remote-api.md) | 2026-11-09 | No password or token on the remote API | ENGINE-SPEC 7.6 |
| [D453](453-rendered-eyes-ray-traced-le-grands-eye.md) | 2026-11-09 | The rendered eyes: Le Grand's eye ray traced, with goggles and one LED as the defaults | RENDERED-EYE-SPEC 2; RENDERED-EYE-SPEC 3; RENDERED-EYE-SPEC 4; RENDERED-EYE-SPEC 5; RENDERED-EYE-SPEC 6; RENDERED-EYE-SPEC 11; SPEC 20 |
| [D454](454-data-folder-outside-cloud-sync-warning-only.md) | 2026-11-10 | The data folder is ~/OpenIris2, away from cloud sync; a synced recordings folder gets a warning only | SPEC 19.1 |
| [D455](455-headset-head-calibration-is-setting-a-reference.md) | 2026-11-10 | Head calibration with a headset is mostly setting a reference | VARJO-SPEC 5; 8.11; 8.12 |
| [D456](456-lens-surfaces-reflect-with-cortex-index.md) | 2026-11-10 | The lens's two surfaces reflect with the cortex's index, 1.386, and refract with 1.42 | RENDERED-EYE-SPEC 2; RENDERED-EYE-SPEC 5; RENDERED-EYE-SPEC 11 |
| [D457](457-first-pupil-pass-is-a-blob-detector.md) | 2026-11-10 | The pupil's first pass is a blob detector that erodes the thin dark things away | RENDERED-EYE-SPEC 4; RENDERED-EYE-SPEC 11 |
| [D458](458-plugins-add-kinds-of-file-that-play.md) | 2026-11-11 | A plugin can add a kind of file that plays in place of the cameras, opened by one command | SPEC 16.8; OMLAB-SPEC 2; 9.1; 21 |
| [D459](459-models-in-effect-now-apply-to-the-whole-file.md) | 2026-11-11 | Reprocessing a file uses the models in effect now, for the whole file | SPEC 16.9; SPEC 16.2 |
| [D460](460-one-target-on-a-file-any-time-no-window.md) | 2026-11-11 | One target on a file runs any time, with no target shown: the next frame is the subject looking at the center | SPEC 16.9; SPEC 16.2; UI-SPEC 12 |
| [D461](461-embedding-on-a-small-board-is-a-goal.md) | 2026-11-11 | Embedding the engine, on a small board by the setup, is a goal, not only a door kept open | SPEC 1; SPEC 22; SPEC 22.2 |
| [D462](462-a-recording-gives-back-a-sources-own-measures.md) | 2026-11-11 | A recording gives back a source's own measures from its samples file, by frame number | SPEC 16.2; SPEC 22.1; SPEC 23.1; 9.1 |
| [D463](463-source-gives-the-head-and-varjos-gaze.md) | 2026-11-11 | The source gives the head's pose and Varjo's gaze and pupil; head.varjo and eyes.varjo go | VARJO-SPEC 10; VARJO-SPEC 3; 9.1; SPEC 22.1 |
| [D464](464-source-outputs-recorded-in-the-samples-only.md) | 2026-11-11 | A source's outputs are recorded in the samples file only | VARJO-SPEC 10; 9.1; SPEC 7.1 |
| [D465](465-varjos-gaze-stays-one-value-per-frame.md) | 2026-11-11 | Varjo's gaze stays one value per camera frame | VARJO-SPEC 10; VARJO-SPEC 3; 9.1; 23 |
| [D466](466-vr-application-draws-the-headset-targets.md) | 2026-11-11 | The VR application draws a headset's calibration targets, as a presenter over the remote API | VARJO-SPEC 11; 8.3; ENGINE-SPEC 5.11; ENGINE-SPEC 13 |
| [D467](467-one-distance-for-every-headset-target.md) | 2026-11-11 | One distance for every target in a headset; targets at several depths aren't offered | VARJO-SPEC 11; 8.12 |
| [D468](468-one-eye-at-a-time-in-a-headset.md) | 2026-11-11 | A headset's procedures offer one eye at a time from the start | VARJO-SPEC 11; 20.4 |
| [D469](469-omlab-recordings-import-by-a-plugin.md) | 2026-11-11 | OMLab Mobile recordings are imported by a plugin, as files that play in place of the cameras | OMLAB-SPEC 1; OMLAB-SPEC 2; OMLAB-SPEC 3; OMLAB-SPEC 4; SPEC 16.8; 9.1 |
| [D470](470-omlab-one-eye-at-a-time-dropped.md) | 2026-11-11 | Tracking one eye at a time, by mirroring one eye into the other's place in SaccadeJS's strip, is dropped | OMLAB-SPEC 4 |
| [D471](471-arkit-teaches-the-webcam-regression.md) | 2026-11-11 | ARKit's eye angles teach the webcam regression, where a recording has no calibration | OMLAB-SPEC 5; OMLAB-SPEC 5.1; OMLAB-SPEC 5.2; OMLAB-SPEC 5.3; OMLAB-SPEC 6; SPEC 16.9; 8.8; UI-SPEC 12 |
| [D472](472-network-rating-not-in-gaze-quality.md) | 2026-11-11 | The webcam network's rating does not reach the gaze's quality yet: not now | OMLAB-SPEC 5.1 |
| [D473](473-stimulus-channel-is-not-a-capability.md) | 2026-11-15 | The capabilities list has no stimulus channel: calibration targets go through presenters | SPEC 12.2; 8.3 |
| [D474](474-offline-lead-is-half-the-pool.md) | 2026-11-16 | Offline, no camera runs ahead of the slowest by more than the pool can hold: half the pool for the waiting frames | SPEC 7.2 |
| [D475](475-five-rendered-cameras-on-a-bar.md) | 2026-11-16 | Five rendered cameras on a bar below the eyes, 15 degrees under them, with one LED | RENDERED-EYE-SPEC 6.1; RENDERED-EYE-SPEC 11; 19 |
| [D476](476-rig-cameras-lose-the-same-frames.md) | 2026-11-16 | The rendered rig's cameras lose the same frames: the rig keeps one list of frames | RENDERED-EYE-SPEC 10.1; RENDERED-EYE-SPEC 11 |
| [D477](477-rendered-eyes-simple-model-flat-shapes.md) | 2026-11-16 | The rendered eyes' simple model: the same eyes, rigs and truth as flat shapes | RENDERED-EYE-SPEC 12; 21.2 |
| [D478](478-dpi-uses-the-cores-pupil-step.md) | 2026-11-17 | DPI uses the core's pupil step; Ryan's convex-hull idea moves into it | P4-SPEC 3; P4-SPEC 7; 8.13 |
| [D479](479-p1-looks-where-the-light-puts-it.md) | 2026-11-17 | P1 is looked for where the rig's light puts it, not around the pupil | P4-SPEC 7; P4-SPEC 5; 8.5.3 |
| [D480](480-p1-size-range-whole-regions-largest.md) | 2026-11-17 | A glint has a size range, regions are seen whole, and the first is the one with the most light | P4-SPEC 7; P4-SPEC 5 |
| [D481](481-p4-must-lie-inside-the-pupil.md) | 2026-11-17 | P4's spot must lie inside the pupil, all of it | P4-SPEC 7 |
| [D482](482-p4-searched-where-it-should-be.md) | 2026-11-17 | P4 is searched where P1 and the pupil put it, not anywhere in the pupil | P4-SPEC 7; P4-SPEC 4; P4-SPEC 5; 8.5.4 |
| [D483](483-dpi-gaze-from-the-eye-model.md) | 2026-11-17 | gaze.dpi is the 3D eye model with P1 and P4 as its signal; the regression goes | P4-SPEC 9; 8.8.2; 8.6 |
| [D484](484-dpi-slip-steps-off-by-default.md) | 2026-11-17 | The DPI profiles get head.fixed; the slip's steps are there to add, off by default | P4-SPEC 9; P4-SPEC 6; 8.12 |
| [D485](485-varjos-head-from-its-frame-loop.md) | 2026-11-20 | The headset's head pose comes from Varjo's frame loop, not from the eye camera frames | VARJO-SPEC 8.1; VARJO-SPEC 3; VARJO-SPEC 9; 9.1 |
| [D486](486-first-xr4-run-of-the-varjo-plugin.md) | 2026-11-20 | First run of the varjo plugin on an XR-4: what it showed | VARJO-SPEC 8.1; VARJO-SPEC 6; VARJO-SPEC 9 |
| [D487](487-openiris-draws-the-headset-targets-itself.md) | 2026-11-20 | OpenIris draws a headset's targets itself, on a black field over the running application | VARJO-SPEC 11; VARJO-SPEC 11.1; 20.4; 8.3 |
| [D488](488-one-target-over-a-stretch-of-a-file.md) | 2026-11-21 | One target over a stretch of a file: every frame of it, the subject looking at the target | SPEC 16.9; 8.5.1 |
| [D489](489-each-frame-waits-for-varjos-gaze-sample.md) | 2026-11-22 | Each frame waits up to 10 ms for its Varjo gaze sample | VARJO-SPEC 8.1; VARJO-SPEC 3; 9.1 |
| [D490](490-varjo-glints-tracked-but-not-calibrated.md) | 2026-11-23 | The Varjo profiles track the glints but do not calibrate on them | VARJO-SPEC 6; 18.3 |
| [D491](491-settle-starts-when-headset-shows-target.md) | 2026-11-23 | A run's settle starts when the headset shows the target | VARJO-SPEC 11.1; 20.4 |
| [D492](492-species-eyes-a-plugin-of-data-and-profiles.md) | 2026-11-24 | Eyes of other species: a plugin of data and profiles that reuses the one renderer | SPECIES-SPEC 1; SPECIES-SPEC 3; SPECIES-SPEC 7; 8.5.4 |
| [D493](493-species-populations-stay-in-the-cores-folder.md) | 2026-11-24 | The species' populations stay in the core's populations folder, not the plugin's | SPECIES-SPEC 1; SPECIES-SPEC 6 |
| [D494](494-the-plugin-is-named-other-eyes.md) | 2026-11-24 | The species plugin is named other-eyes (its id other_eyes) | SPECIES-SPEC 1 |
| [D495](495-other-eyes-plugin-is-off-by-default.md) | 2026-11-24 | The other-eyes plugin is off by default | SPECIES-SPEC 1 |
| [D496](496-the-renderer-draws-the-populations-lens.md) | 2026-11-24 | The renderer draws the lens from the population's `optics`, so its P3 and P4 agree with DPI's model | SPECIES-SPEC 2; SPECIES-SPEC 5; P4-SPEC 9; 8.5.4 |
| [D497](497-the-orbit-orientation-is-a-population-key.md) | 2026-11-24 | The direction the orbit opens is a required key of an eye population, apart from kappa | SPECIES-SPEC 2; 8.5.4 |
| [D498](498-the-species-look-six-chosen-numbers.md) | 2026-11-24 | A species' look is six chosen numbers in its profile, not in the eye population | SPECIES-SPEC 3; SPECIES-SPEC 5 |
| [D499](499-scale-the-whole-scene-by-the-globes-radius.md) | 2026-11-24 | Everything not the species' own is scaled by the globe's radius: one rule for the whole scene | SPECIES-SPEC 3; SPECIES-SPEC 2 |
| [D500](500-all-six-species-get-profiles-with-stand-ins.md) | 2026-11-24 | One profile for each of all six species; the ferret's and the rat's rest on named stand-ins | SPECIES-SPEC 4; SPECIES-SPEC 9 |
| [D501](501-the-species-rig-is-the-goggles-scaled.md) | 2026-11-24 | A species' rig is the goggles' rig scaled by the same factor as the eye | SPECIES-SPEC 4 |
| [D502](502-species-laterality-is-just-kappa.md) | 2026-11-24 | A species' laterality is kappa alone, and the line of sight points to infinity | SPECIES-SPEC 4 |
| [D503](503-species-ranges-widened-for-small-eyes.md) | 2026-11-24 | The rendered source's ranges are widened so a mouse's eye and rig exist | SPECIES-SPEC 6; SPECIES-SPEC 10 |
| [D504](504-species-numbers-re-read-and-loaded.md) | 2026-11-24 | The species pages' numbers were re-read by an independent reader and the entries loaded with the real loader | SPECIES-SPEC 9; SPECIES-SPEC 2 |
| [D505](505-species-numbers-on-b-and-version-2.md) | 2026-11-24 | The species' numbers follow the core's eye model: the rest center B, version 2, R as typed | SPECIES-SPEC 9; SPECIES-SPEC 2; 8.5.4 |
| [D506](506-live-side-made-again-sync-never-stops.md) | 2026-11-25 | While tracking, the steps are changed by making the live side's data again; the sync thread never stops and holds the frame sets meanwhile | SPEC 7.3; UI-SPEC 4 |
| [D507](507-engine-drops-the-old-text-protocol.md) | 2026-11-26 | The engine drops the old OpenIris text protocol; a translator on the client side is a later, separate piece | SPEC 14.2; SPEC 21; SPEC 5; ENGINE-SPEC 4; ENGINE-SPEC 7.1 |
| [D508](508-face-outputs-are-not-core.md) | 2026-11-27 | The face's outputs are not core: `oi/face/*` becomes `face/*`, a library of its own compiled into the core | 3.6; 3.10; SPEC 10.1 |
| [D509](509-sync-cut-rig-is-the-profiles.md) | 2026-11-26 | The sync is cut: the rig is the profile's, what a camera sees has declared defaults, a file's reader gives its file's rig | 8.15; 8.9 |
| [D510](510-rendered-eyes-draw-the-rigs-cameras.md) | 2026-11-26 | The rendered eyes draw the rig's cameras and lights, handed to them at Start; every camera draws every light | 8.15 |
| [D511](511-a-light-has-a-direction-and-a-beam.md) | 2026-11-27 | A light has a direction and a beam, like a camera (the aim options are the interface's); no per-camera light lists | 8.9.1; 8.14; 8.15 |
| [D512](512-no-shapes-file-geometry-is-columns.md) | 2026-11-26 | There is no shapes file: geometry a person wants recorded is numbered columns, named in the record list; the rest is recomputed | SPEC 15.1; SPEC 15.3; 3.7; 3.8; 16.3 |
| [D513](513-avi-is-the-default-camera-video.md) | 2026-11-26 | AVI is the default camera video format; `.oivid` stays as a choice and is marked changing | SPEC 15.1; SPEC 15.4; SPEC 16.3 |
| [D514](514-the-sources-offer-no-rig.md) | 2026-11-27 | The sources offer no rig: a camera added and a New profile take one declared default | 8.15; 8.9 |
| [D515](515-the-cameras-aim-row-and-the-rigs-3d-shapes.md) | 2026-11-27 | A camera has an Aim row like a light; the Rig graphic draws oriented shapes; the pupil threshold is its own work | 13.3; 8.15 |
| [D516](516-frame-is-x-forward-y-right-z-down.md) | 2026-11-27 | The head, world and rig frame is x forward, y right, z down; the right-hand rule is the subject's | SPEC 9.2; SPEC 9.3; 8.11; 8.12 |
| [D517](517-angles-from-the-quaternion-one-module.md) | 2026-11-27 | Angles are the plain conversion of the quaternion through one module: Fick only, with a Listing torsion column | SPEC 9.3; SPEC 9.4; 8.5.3 |
| [D518](518-eye-outputs-by-prefix-gaze-in-the-world.md) | 2026-11-27 | Outputs named by what they say: eye in the head, gaze in the world, exact conjugate and vergence, record version 6 | 20; 8.7; SPEC 10.1; UI-SPEC 6.1 |
| [D519](519-the-pipeline-never-sees-a-mirror.md) | 2026-11-27 | The pipeline never sees a mirror: the flip is a correction on the frames, like rotation | 8.9; 8.14; 8.15 |
| [D520](520-the-columns-beside-the-values-record-only-what-needs-the-images.md) | 2026-11-27 | The columns beside the values: a recording carries only what needs the frame's images; the rest is said once or worked out | SPEC 10.7; 8.8; 3.1 |
| [D521](521-pixels-one-convention-in-the-frame-the-pipeline-sees.md) | 2026-11-27 | Pixel coordinates: one convention, in the frame the pipeline sees | SPEC 9.1 |
| [D522](522-clocks-two-a-wall-clock-anchor-and-each-cameras-kind.md) | 2026-11-27 | Clocks: the engine's and the camera's, a wall-clock anchor, and each camera's clock kind | SPEC 9.5; 3.9 |
| [D523](523-settings-units-seconds-mm-at-the-eye-px-for-filters.md) | 2026-11-27 | Units of settings: seconds, millimeters at the eye, pixels for filters, one spelling | 8.12; P4-SPEC 8 |
| [D524](524-every-column-says-its-unit-and-its-sign-and-a-test-checks-the-sign.md) | 2026-11-27 | Every column says its unit and its sign, and a test checks the sign | 3.7; outputs README |
| [D525](525-radians-point-px-target-roll.md) | 2026-11-27 | Four small conventions: degrees everywhere, no `point_px`, a Fick target, a camera's roll is its pose's | SPEC 9.2; 9.3; OMLAB-SPEC 4 |
| [D526](526-one-version-integer-for-the-recordings-text-files.md) | 2026-11-28 | One version integer for a recording's text files, in the sidecar | 15.3; file-formats.md; interfaces.md |
| [D527](527-the-rigs-distances-are-shown-from-the-corneas-tip.md) | 2026-11-28 | The rig's distances are shown from the cornea's tip and kept from the eyes' centers (`shown_offset`) | 8.14 |
| [D528](528-the-glints-are-one-per-light-that-reaches-the-eye-and-their-size-is-an-area.md) | 2026-11-28 | The glints are one per light that reaches the eye (the eye within its beam), numbered by the light, and their size is an area in px² | SPEC 10.3; 8.5.3; outputs README |
| [D529](529-the-eye-position-outputs-simplified-before-the-first-batch-is-promoted.md) | 2026-11-28 | The eye position outputs, simplified before the first batch is promoted: orientation and four angle outputs in the head, no gaze in the world, the screen points still in mm | 20; 8.11; SPEC 9.2; 10.1; UI-SPEC 6.1 |
| [D530](530-the-head-outputs-follow-the-eyes-quaternion-and-angles-apart.md) | 2026-11-28 | The head's outputs follow the eye's: `oi/head/orientation` is the quaternion alone, `oi/head/angles` (h, v, t: yaw, pitch, roll) its own output; position, slip and the two poses as they were | 3.6; 8.12; SPEC 9.3; 10.1; file-formats.md |
| [D531](531-the-lights-that-reach-an-eye-are-the-rigs-and-fixed-for-a-recording.md) | 2026-11-28 | The lights that reach an eye belong to the rig: worked out at profile load and on each `rig.*` change, a change rebuilds the layout, fixed for a recording, the calibrations and streams follow the same set | SPEC 10.3; 8.9.1 |
| [D532](532-arume-gets-a-vog-class-for-openiris-2-not-a-text-protocol-translator.md) | 2026-11-28 | Arume gets a VOG class for OpenIris 2; there is no text-protocol translator | SPEC 21; clients/matlab/arume |
| [D533](533-the-iris-center-is-promoted-alone-the-iris-size-is-the-models.md) | 2026-11-29 | The iris center is promoted alone (`stable`); the iris's size is the model's, so `oi/iris/size` and `oi/iris/ellipse` stay proposed with the other 15 | outputs README; interfaces.md |
| [D534](534-the-pupil-shape-is-fitted-harmonics-of-the-radius-in-a-new-output.md) | 2026-11-29 | The pupil's shape is a fit: a few harmonics of the radius about a fitted center, in a new output `oi/pupil/shape` (center, r0, harmonics 2 to K, gap), always on; `center` and `size` stay as measured; decided, not built | SPEC 10.2; 3.5 |
| [D535](535-the-recordings-text-files-promise-their-keys-and-columns.md) | 2026-11-29 | The recording's text files promise their keys and columns (sidecar keys, samples' timing columns, events', frames' columns, the log's keys), only growing; the frames reader refuses a file with a column missing | file-formats.md; interfaces.md |
| [D536](536-two-settings-renamed-before-the-freeze-buffer-seconds-and-debug-enabled.md) | 2026-11-29 | `engine.pool_seconds` is `engine.buffer_seconds` and `debug.mode` is `debug.enabled` (label "Show the Debug tab"); no aliases; the small groups' other settings stay changing | SPEC 10.4; 13.2; UI-SPEC; PLUGINS-SPEC 10 |
| [D537](537-the-webcams-settings-are-named-as-the-other-sources-are.md) | 2026-11-29 | The webcam's `source.webcam.camera` is `device` and `fps` is `frame_rate`, as the other sources name them; the `source.webcam` command's `index` and `fps` follow | UI-SPEC 13.3; remote.md |
| [D538](538-standard-settings-the-core-declares-what-components-share.md) | 2026-11-29 | Standard settings: the core declares once what components of a kind share (cameras: frame rate, device, window, size, exposure, gain, with named values; calibration: the target grid); a component says which it has and overrides default and range; `standard` in `settings.describe`; stages and analysis keep their own, checked by a test; the grid and the cameras' standards are stable, 89 settings in all; built (#114) | PLUGINS-SPEC 8.15; UI-SPEC 5.2; interfaces.md |
| [D539](539-cameras-and-lights-are-declared-and-drawn-alike.md) | 2026-11-29 | Cameras and lights are declared and drawn alike: `rig.lights` is a count and `rig.light<N>.*` are declared like `rig.camera<N>.*`; Place, Angles and Aim rows for both (#105) | PLUGINS-SPEC 8.9.1, UI-SPEC 13.3 |
| [D540](540-a-calibration-needs-its-component-and-the-outputs-it-was-fitted-on-not-the-same-steps.md) | 2026-11-29 | A calibration loads when the pipeline can use it: its component is in the calibration in use and the outputs it was fitted on are given; which steps give them and a changed definition are notes; `"keep"` is gone | 8.7; 3.5 |
| [D541](541-the-shape-priors-spread-is-a-setting-in-mm-at-the-eye.md) | 2026-11-29 | The shape prior's strength is a spread in mm at the eye, `pipeline.pupil.harmonics_spread` (0.05 mm), in place of `harmonics_prior` (a precision in px⁻²); no scale: 1.1 px | SPEC 10.2; plugins.md |
| [D542](542-a-panel-plots-the-numbers-of-an-output-not-its-drawings.md) | 2026-11-29 | A panel plots the numbers of an output, not its drawings: polygon, radial and vector fields (torsion's rings and wedges) have no line | ENGINE-SPEC 5.10 |
| [D543](543-the-monitor-draws-in-the-cameras-time-never-the-arrivals.md) | 2026-11-29 | The Monitor draws in the camera's time (`hw_timestamp`: 0 is the newest row's, the window the seconds before it), never the arrival's, which comes in bursts and is for debugging; no fallback to arrival; events by their `onset_t` and `duration_s`; built | ENGINE-SPEC 5.10; UI-SPEC 6.1 |
| [D544](544-the-frame-sets-time-is-the-mean-of-its-cameras-times.md) | 2026-11-29 | The frame set's time is the mean of its cameras' own times from the source's first set (`SampleInfo::time`, the samples' `time`, the Monitor's axis for both eyes); zero is the source's first set and kept in the sidecar; each camera keeps its raw times; the engine says when a set's frames were more than a period apart; `_samples.tsv`'s timing columns are `frame_number`, `time`, `latency`; events and the log carry the set number and the set time (`host_time` for debugging); `_frames.tsv` has a `set` column; the engine's clock against the set time is one fitted line (`status`'s `clock`); built | SPEC 9.5; file-formats.md; ENGINE-SPEC 5.10; UI-SPEC 6.1 |
| [D545](545-every-id-has-three-parts-who-family-what.md) | 2026-11-29 | An ID has three parts, who, family and what: outputs with slashes (`oi/pupil/center`), components with dots (`oi.pupil.centroid`, a plugin's `dpi.p4.blob`, its only one of a family `spinnaker.cameras`); a family is a function, declared once, by the core or a plugin; a setting's address follows its component's ID, a family's shared settings at the family; a calibration is a fit and an estimator (`oi.gaze.model_fit`, `oi.gaze.estimator`); sources have a family; every rename listed; built in part (the families, the components' and the outputs' IDs, the settings' addresses, the sources as components, and the check); the calibration's split dropped by D553 | 25; 3.4; 8.4; 18.1; 18.7 |
| [D546](546-a-stable-component-promises-its-stable-outputs-and-no-new-need.md) | 2026-11-29 | A stable component promises its ID, kind and family, each stable output it gives, and that it will never require an input it did not require; it may require only stable outputs; `oi.pupil.centroid`, `oi.glints.blob` and `oi.torsion.iris` are promoted for 0.2 after D545's renames, with `oi/image/eye` and `oi/torsion/angle`; the two gaze calibrations of the core (`oi.gaze.eye_model`, `oi.gaze.regression`, each one component since D553) added to 0.2's promotions on 2026-11-30; `dpi.center` stays for now, unnamed; built (`2ff3a3ef`, `71ecf89c`, `1ff2ef34`), a component's mark no longer reaching its settings, and the calibrations' procedures by targets (`grid`, `one_point`) promised each by its own mark | interfaces.md; 25.7; 25.8 |
| [D547](547-the-eye-models-gaze-may-have-a-visible-ridge-second-stage.md) | 2026-11-29 | The eye model's gaze may have a visible ridge second stage: optional (`second_stage`, off by default), per eye, a ridge toward no correction on what the model leaves at a grid's targets (its gaze and the pupil's size), the penalty chosen by leaving targets out and the choice scored the same way, kept for an eye only if it beats the model's own by a tenth on the targets left out; `oi/eye/angles` is the gaze with it and a new `oi/eye/model_angles` the model's own; held at the range's edge beyond it; no per-frame flags; revises D236; built | 8.5.3; 20.2; UI-SPEC 12 |
| [D548](548-an-estimator-is-a-whole-frame-stage-the-regression-moves-to-the-webcam-plugin.md) | 2026-11-29 | What D545 and D546 left open: an estimator is a whole-frame stage placed after the eyes by what it reads, no new kind; the core's regression (`gaze.pupil`) moves to the webcam plugin and its five promised grid settings come off the list; the eye model's estimator also gives the point on the screen; `oi/torsion/angle` promises its angle alone, the rings and wedges in an output of their own; the eye's image has the depth its source gives; devices and streams wait for 0.3; built in part (the point on the screen; torsion's angle alone and the eye's image, `2ff3a3ef`); the regression's move taken back by D552, the estimator by D553 | 25.5; 25.8 |
| [D549](549-an-overlay-has-layers-each-its-own-check.md) | 2026-11-29 | A step's overlay can have layers, each its own check in the Overlays list (`ui.overlays_hidden` holds `<step ID>/<layer>`): the pupil's fitted shape apart from its outline and center | UI-SPEC 8.2; PLUGINS-SPEC 10 |
| [D550](550-a-second-engine-on-one-computer-takes-a-shared-memory-name-of-its-own.md) | 2026-11-29 | A second engine on one computer takes a shared-memory name of its own: `openiris2-serve --shm NAME` (the default stays `openiris2_samples`; a setting or a name from the port were not taken) | ENGINE-SPEC 7.1; remote.md |
| [D551](551-the-remote-only-interface-is-the-web-client.md) | 2026-11-29 | A computer that only connects to an engine uses the web client; the app stays one program, no lighter native app is planned | ENGINE-SPEC 6.4; ENGINE-SPEC 13 |
| [D552](552-the-regression-stays-in-the-core-an-alternative-to-the-eye-model.md) | 2026-11-30 | The regression stays in the core, an alternative to the eye model: a profile's gaze calibration is one or the other, and all that is not the fit is shared (the grid's settings and targets, the procedures, the record, the point on the screen); its five grid settings stay promised; #116 is not built; named `oi.gaze.regression` by D553; marked stable in 0.2; revises D548 (point 2) | 8.6; 25.5; 25.8 |
| [D553](553-a-calibration-is-one-component-the-split-is-dropped.md) | 2026-11-30 | A calibration is one component, as built: its procedures and fit, and an every-frame part the engine runs after the eye steps; the split into a fit and an estimator (D545 rule 8, D548 point 1, #115 part 4) is dropped, nothing needing it; its settings stay under `calibration.`; a model is still data any step may read; the calibrations named by their method (`oi.gaze.eye_model`, `oi.gaze.regression`, `dpi.gaze.eye_model`, `sam.gaze.iris`, `webcam.gaze.embedding`), a rename built (`7761b882`) | 8.4; 25.5; 25.8 |
| [D554](554-the-license-is-agpl-3-or-later-clients-mit-docs-cc-by.md) | 2026-11-30 | The license: AGPL-3.0-or-later for the core, app, tools, plugins and SDK, with no plugin exception; MIT for the clients; CC BY 4.0 for the docs and the sample videos; the models keep their own; a CLA or assignment before outside code; `CITATION.cff` with the 2024 OpenIris paper | SPEC 19; SPEC 23.1; 22.8 |
| [D555](555-the-website-is-mkdocs-material-built-from-docs-by-a-workflow.md) | 2026-11-30 | The website is MkDocs with the Material theme at `omlab.berkeley.edu/OpenIris2`, set up like OpenIris's, built from `docs/` by `.github/workflows/docs.yml` (on a push that changes what it publishes); what is public is a list in `mkdocs.yml` (the home page, the manual, `interfaces.md`, `remote.md`, `file-formats.md`), the rest stays private; a link to a file not on it is plain text while the repository is private (`scripts/site_hooks.py`); OpenIris's logo and stylesheet; the home page states the goals; nothing public until main is pushed | SPEC 19 |
| [D556](556-the-app-saves-frames-and-the-home-page-shows-it-on-the-demo-video.md) | 2026-11-30 | The app saves its own frames (`--smoke N --frames DIR`, `--frame-rate`, `--frames-from`) for the manual's movies, option (b) of #61's media plan; a recipe with `# runs: app` runs it (`manual.py media --app`); the home page shows the app's Monitor on the demo video (`app-monitor.mp4`, 500 kB) instead of the synthetic gif and the plot; a short mp4 (up to 1 MB) is kept like a gif; the demo video is a real person's eyes, shown at the PI's request, and the manifest says whose eyes each file shows | SPEC 19 |
| [D557](557-the-user-manual-is-two-guides-recording-and-profiles.md) | 2026-11-30 | The user manual is two guides, by reader: the recording guide (the person who runs sessions: record a session, calibrate, when something goes wrong) and the profile guide (the person who makes the profile: what it holds, the rig and the eye model, the data pipeline, plugins and system); the scripts and data pages are a third group; written from the app's code of 2026-11-30, with the app's screens as stills made by a recipe; the app's screens are not promised; what was found in the app while writing is listed, not changed | SPEC 19 |
| [D558](558-the-sites-front-page-and-menu-follow-openiris-get-started-user-manual-sdk-manual.md) | 2026-11-30 | The site's front page and menu follow OpenIris's: the buttons are Get started, User manual, Write a plugin and Report a bug (the last appears when the repository is public); the menu is User manual (front page, Get started with the install instructions and placeholders for the macOS and Windows package links, Recording guide, Profile guide, Scripts and data), SDK manual (named by the PI; its front page: what a plugin is, the version policy, the license) and Reference | SPEC 19 |
| [D559](559-the-website-does-not-talk-about-promises-the-reference-is-what-is-promised.md) | 2026-11-30 | The website does not talk about promises: no *What is promised* box, no *stable* or *changing* labels on the manual's pages; what the reference lists is what is promised, and a listing is the promise; the ledger (`interfaces.md`) stays in the repository and leaves the website; the reference's introductions say what the list is; the SDK's version policy stays in plain words; revises D555 and D557 | SPEC 19 |
| [D560](560-the-set-time-is-on-the-computers-clock.md) | 2026-11-30 | The set time is on the computer's clock with the cameras' precision: each camera's clock mapped onto the engine's by a fitted line (the earliest arrivals, or the camera's clock latch where it has one), continuous as the fit updates; the set time the mean of the mapped times; the videos keep every frame and `_frames.tsv` each frame's mapped time and set; frame sets by number when the source says its cameras are triggered together, by nearest mapped time when not (a frame in no set counted); no phase-locked loop; the Spinnaker plugin latches its cameras' clocks and can run them on their own; revises D544 points 1 and 4; built | 9.5; file-formats.md |
| [D561](561-the-home-page-shows-the-two-eyes-then-the-rig-eye-model-and-pipeline-large-then-a-picture-for-each-other-goal.md) | 2026-11-30 | The home page's movie is the two eyes side by side (the Eyes tab on the demo video, cut to the two pictures), not the whole window; the goals are pictures that lead to the page that explains each: the rig, the eye model and the pipeline large (the Settings window of the five-camera rig), the other six as tiles, three with an icon where the program has nothing to show yet; the stills that need nothing tracked have a recipe of their own |
| [D562](562-the-goals-on-the-home-page-are-thumbnails-in-a-grid-of-three-the-rig-the-eye-model-and-the-pipeline-first.md) | 2026-11-30 | The goals on the home page are thumbnails in one grid of three, each tile linking to the page that explains it, the rig, the eye model and the pipeline first; the full-width blocks of D561 are gone, and the three are no larger than the rest (the PI: "i see huge images") |
| [D563](563-a-program-that-shows-the-targets-follows-the-run-openiris-leads.md) | 2026-11-30 | A program that shows the calibration targets follows the run OpenIris leads: it starts it with `shown_by` `program`, draws each target the `calibration` events say (`at` in Fick degrees, `seen_by`) and learns the end from one (`ended`); no registering, no leading, no reply (the engine times it); the run stops without fitting if its connection closes; the app and the web client draw no target window for it; revises D23, D41, D445 and D466's path (a) (the PI, #4: *OpenIris is always in control*) | PLUGINS-SPEC 8.3; ENGINE-SPEC 5.11 |
| [D564](564-each-steps-time-is-a-mean-always-on-from-clock-reads-in-the-threads-that-run-it.md) | 2026-11-30 | Each step's time is its mean over the last 10 s (the PI: *just mean*), always on from two clock reads a step (about 0.5 µs a frame set for eight eye steps, measured), per eye where a step runs per eye: the live path's parts add up to the process time (the slower eye's steps, since the eyes run at once), the steps off the live path are apart; `pipeline.timing` (changing), a Timing tab in Details (not the step cards), a summary in the recording's sidecar (not per sample) (#137) | SPEC 11.4, 17.3; ENGINE-SPEC 5.4; UI-SPEC 7 |
| [D565](565-the-core-outputs-at-0-2-the-heads-three-are-promoted-nothing-else-is.md) | 2026-11-30 | The core outputs at 0.2 (#53): the head's three (`oi/head/orientation`, `angles`, `position`) are stable, as agreed on 2026-11-29, with their signs; nothing else is promoted (the pupil's shape, ellipse and contour, the eyelids, the iris's two, the images, the regions and the approximate pupil stay changing); the pupil's size stays the area in px² (mm² needs the rig's pixel size: later, as its own field or output); the face's outputs are not core (#93) | interfaces; outputs README |
| [D566](566-two-more-human-eyes-the-berkeley-models-optics-with-the-spreads-of-their-individual-eyes.md) | 2026-11-30 | Two more human eyes, `berkeley-emmetropic` and `berkeley-myopic`: the optics of the Berkeley wide-field eye models (cornea, chamber, lens, the lens's uniform index worked out by paraxial focus on the retina) with the SD of their 28 and 20 individual eyes for every lens number, and the human's numbers for what the table lacks; the spreads are those of fitted models held to ranges (many at the end); the authors' research-only permission is settled before a merge; the `human` stays the default | 8.5.4; eye-population 8 |
| [D567](567-the-fixtures-a-file-of-each-format-from-each-release-made-by-the-engine-opened-by-a-test-never-edited.md) | 2026-12-01 | The fixtures (#63): `tests/fixtures/<tag>/` holds a file of each format a release wrote (a recording with its videos, calibration records, a profile, a settings file, an eye model database, output definition files), made by the engine with `scripts/make-fixtures.py` and opened by `tests/test_fixtures.cpp` on every run; never edited after the tag, a new folder when a version goes up; the live channels' transcripts are #138, not 0.2; the rows marked `none` get none (the PI chose the six kinds, the video in, the script kept) | interfaces; SPEC 5.1, 15.3 |
| [D568](568-the-grid-repeats-and-the-error-is-estimated-by-leaving-a-pass-or-a-target-out.md) | 2026-12-01 | The grid can be repeated (`repeats`, 1 to 10, changing, the whole grid again in the same order, the center once more at the very end) and the calibration's error is estimated by fitting again without a pass (several passes) or a target (one pass), scored on it: one mechanism in the core for every gaze calibration, the headline beside the fit's own error, informing only, never holding a fit; each target says whether it was scored by extrapolation, and a run that cannot be estimated says why (#5). |
| [D569](569-the-plugin-sdk-is-an-installed-tree-and-an-archive-any-xcode-will-do.md) | 2026-12-01 | The plugin SDK (#100) is one installed tree (`OpenIris2_sdk`) and an archive of it per platform from the app's build, the only form of the kit (the build-folder kit is gone); it carries ONNX Runtime as `OpenIris2::onnxruntime`; Apple's compiler has no version in the check, so any Xcode will do (the PI against the recommendation; not tried across versions); Windows is left to the release; the license's open items are issue 139; the manual starts with five pages, their code checked against the example by `from=` | 22 |
| [D570](570-the-live-channels-fixtures-what-a-release-sent-replayed-against-every-build-a-reply-only-grows.md) | 2026-12-01 | The live channels' fixtures (#138): `tests/fixtures/channels/<release>/` holds what the release's engine sent over JSON-RPC (every stable command's reply as its shape, the four error codes, the notifications), UDP (a datagram) and shared memory (the segment's bytes), made by `scripts/channel_fixtures.py` from a clean build of the tag and replayed against every build by a Python test (calibration run in the `full` set): every key and JSON type must still be there, a new field passes, a lost or retyped one fails naming the command and the field; `status`'s internals and what the ledger marks changing are left out; LSL is later; next to the release's folder, not in it. |
| [D573](573-camera-calibration-is-a-tool-of-the-rig-calibrate-keeps-a-notice-and-a-quick-popup.md) | 2026-12-01 | Camera calibration is a tool of the Rig, taking the place of its 3D view; Calibrate holds only a notice (one muted line when approximated by the iris) and a quick-by-the-iris popup, with Set up the cameras… opening the Rig and closing returning to Calibrate; the dot grid's Done and save question are gone | UI-SPEC 4, 12; PLUGINS-SPEC 8.14 |
| [D574](574-a-remote-window-says-so-in-a-band-and-dims-itself-when-the-engine-is-lost.md) | 2026-12-01 | A remote window says so: a teal band across the top (*Remote: …engine on host:port*) with Disconnect, which closes the window and leaves the engine running; when the engine can't be reached the band turns red, the pill reads Offline, the top bar is disabled and the body dimmed under a cover; recovery is by itself; the status bar's engine item is gone | UI-SPEC 3; ENGINE-SPEC 6.3 |
| [D575](575-the-plugin-interface-is-a-list-of-headers-the-sdk-carries-and-the-fingerprint-hashes-only-those.md) | 2026-12-01 | The plugin interface is a list of headers (`src/core/include/public_headers.txt`, 61 of 80 at first: what the shipped plugins include, closed under includes, plus the rendered eyes): the SDK installs and the fingerprint hashes only those, and `scripts/check-public-headers.py` keeps it closed; measured first: 116 recent commits touched a public header, 7 only an unused one, so the list alone saves few rebuilds; stability, splitting headers and a patch-release rule wait for 0.6 | 22 |
| [D576](576-the-plugin-interface-gets-header-folders-by-layer-in-one-library-not-separate-dlls.md) | 2026-12-01 | The plugin interface gets header folders by layer in the one library (`interface` hashed by the fingerprint, `engine` installed and not hashed, `internal` not carried; built; revises D575's list), no separate DLLs; measured first: the 22 headers a plugin with no calibration needs are coded in six folders, no one include can be cut, `pipeline.hpp` and `settings.hpp` pull in the eye model and the rig (not built) | 22 |
| [D581](581-profiles-export-to-one-json-file-and-load-from-one.md) | 2026-12-01 | A profile is exported to one JSON file (the one in use as it is now, a built-in one as a copy) and loaded from one (any version the app opens, copied into yours and loaded; a name already there asks Replace / Keep both / Cancel); Export… and Load… in Settings · Profile; the engine holds the content (`profile.export`, `profile.import`), the app the dialogs; no zip | UI-SPEC 13.1; SPEC 13.1; remote |
| [D578](578-plugin-help-is-the-plugins-tab-no-separate-window.md) | 2026-12-01 | The plugin help is the Plugins tab: the list of plugins on the left, the page of what is chosen on the right; no separate Plugins help window, `--plugin-page` replaces its flags | UI-SPEC 13.1, PLUGINS-SPEC 21.5 |
| [D579](579-a-camera-that-sees-one-eye-has-the-whole-frame-until-a-region-is-set-and-a-region-the-roi-cuts-says-so.md) | 2026-12-01 | A camera that sees one eye has the whole frame, whatever its ROI, until a region is set deliberately (*Set region* / *Full frame*; a click sets nothing); dragging fixes only the eyes of the camera dragged; a region the ROI cuts says so; the setting, defaults and files do not change | UI-SPEC 5.2 |
| [D580](580-a-profile-has-a-fourth-view-details-its-name-and-its-description-written-in-the-app.md) | 2026-12-01 | A profile has a fourth view, Details, after Data pipeline: its name (renamed there; Rename leaves the Profile row), its description in a multi-line box and, read only, who brings it and its camera type; the description is live engine state (`profile.describe`, in `profile.status`, an unsaved change) and Save no longer erases it | UI-SPEC 4, 13; ENGINE-SPEC 5.6 |
| [D582](582-the-camera-card-reads-as-a-sentence-and-one-table-center-eyes-is-one-button.md) | 2026-12-01 | The camera card reads as a sentence and one table; Center eyes is one button | UI-SPEC 5.2 |
| [D583](583-center-eyes-finds-the-pupil-without-the-tracking-threshold.md) | 2026-12-02 | Center eyes finds the pupil with a finder that reads no setting and no size (the level taken from the picture and the sizes as shares of its width, so no rig scale or iris is needed; the pupil a plateau of the biggest round dark blob over a range of levels), looks in the frame the pipeline has, then a full-sensor frame, then the last sample, and says which and why not; a Teledyne camera takes the sensor in tiles by moving its window while it streams | UI-SPEC 5.2 |
| [D584](584-a-profile-that-uses-an-off-plugin-is-listed-marked-built-in-or-the-users.md) | 2026-12-02 | A profile that uses an off plugin is listed and marked "(needs …)", built-in or the user's (D98 hid the built-in ones); *Webcam (SaccadeJS)* loses its saccades step; an off plugin's own profiles stay unlisted | PLUGINS-SPEC 21.4; UI-SPEC 4 |
| [D585](585-the-rig-sets-how-the-cameras-run-modes-frame-size-rate-exposure-gain-and-which-previews.md) | 2026-12-02 | The Rig's Cameras card sets how the cameras run: a source declares typical modes (size and rate, in the description of `source.frame_rate`), a Mode drop-down with Custom (frame rate, frame size as numbers), exposure and gain too (the Cameras tab keeps them); a switch shows the cameras' own previews or the renders | UI-SPEC 4; PLUGINS-SPEC 8.15 |
| [D586](586-settings-has-profiles-the-library-and-active-profile-the-one-in-use.md) | 2026-12-02 | Settings' tabs are Profiles (the library: search, list by origin, the selected profile's page with Use, New, Copy, Export…, Load…, Delete…), Active profile (a heading with the name, description, unsaved count, Save and Save as…, then Rig, Eye model, Data pipeline, Details; the label is fixed), Plugins, System; the picker row in Settings is gone | UI-SPEC 4, 13.1 |
| [D587](587-the-profiles-page-summarizes-the-rig-the-eye-model-and-the-pipeline.md) | 2026-12-02 | The Profiles page of the profile selected has a *What it holds* card: cameras (what each sees), lights, display, eye model, camera type and the pipeline's steps, as text, no thumbnails; read with the new command `profile.read` (the content of any profile without loading it) | UI-SPEC 4, 13.1; ENGINE-SPEC 5.6 |
| [D588](588-an-auto-threshold-button-on-top-of-the-eyes-tab-sets-both-eyes-thresholds-once.md) | 2026-12-02 | An *Auto threshold* button on top of the Eyes tab, in Center eyes' format, sets both eyes' thresholds once: the pupil's measured from the picture (a setting declares the command Auto runs for it, `ParamDesc::auto_command`; `find_pupil` on each eye's picture, the middle of the range the pupil holds over), the glints' put back to their declared default with no search; not followed while tracking | UI-SPEC 5.3 |
| [D589](589-the-monitors-panels-are-one-signal-each-titled-and-united-from-the-output-definitions.md) | 2026-12-02 | The Monitor's panels are one signal each (the eyes together, the head's pose together, never an eye's h, v and t), titled and united from the output definitions in both clients; default eye angles in degrees, else pupil px with a prompt to do a one-point calibration, chosen once at load; a panel never switches meaning; Velocity removed | UI-SPEC 6.1 |
| [D590](590-p4-joins-the-eye-models-one-fit-the-second-stage-takes-what-is-left.md) | 2026-12-03 | DPI's P4 joins the eye model's one fit (a point on the pupil's axis through the paraxial optics of the fitted cornea and the lens, with a zero; P1 is the glint the core already has), then the second stage's regression takes what is left: two stages, no gains step; P1's weight is 1, not fitted; the glint's offset is kept in the record whoever reads the glints; revises D91, D273's grid fit and D483; experiment, not merged | P4-SPEC 9; PLUGINS-SPEC 8.8.2, 8.10 |
| [D591](591-every-tab-has-actions-on-the-tabs-row-a-main-area-and-an-advanced-drawer.md) | 2026-12-02 | A tab is its actions on the tabs' row, a main area and an optional Advanced drawer (one toggle at the right end, each tab's state in the app preferences); Calibrate (Start calibration and the one target, Other ways opening to the right; eyes as Monitor, pupil displays under them, XY gaze beside; settings and models in the drawer) and Eyes (the drawer is Show all settings) are on it | UI-SPEC 3, 5.1, 12 |
| [D592](592-the-monitor-can-be-paused-to-scroll-back-and-zoom-in-time.md) | 2026-12-03 | The Monitor can be paused (a button left of the window box): panels freeze together, the window gains 20 s, drag scrolls back in time (60 s of history kept by the engine), the wheel zooms the time span, the plot asks the engine for full resolution when zoomed, Resume goes back to live at the window it had (the zoom is not kept) | UI-SPEC 6.1; ENGINE-SPEC 5.10 |
| [D593](593-the-rendered-eyes-free-movement-converges-on-the-screen-at-the-rigs-distance.md) | 2026-12-03 | The rendered eyes' free movement is toward a point on the screen at the rig's distance, each eye turning to it from its own place (they converge, about 3° nasal each at 600 mm), as they already did to a calibration's targets; infinity keeps the old parallel movement | RENDERED-EYE-SPEC, PLUGINS-SPEC 8.12 |
| [D594](594-the-quick-first-pass-takes-the-round-blob-darker-than-all-around-it.md) | 2026-12-02 | The quick first pass (`oi.pupil_approx.blob`) takes, of the blobs a pupil's size and shape (3 % to half of the picture's width; axes within a ratio of 3), the one darker than its ring all around (the ring's mean less the blob's, times the share of the ring not dark); none: the widest dark disc (D457). On a wide recording, 47 and 82 % to 100 and 99.6 % | plugins.md, pupil.hpp |
| [D595](595-the-pupils-sizes-are-the-eye-models-with-room-for-a-scale-twice-off.md) | 2026-12-02 | The pupil steps' smallest pupil is the subject's kind of eye's (`pupil_min`, D266) as the cornea shows it, halved for a pixel size at the eye up to twice off (0.57 mm in radius for the human), and the centroid's rays look twice as far as the iris (D175); `pipeline.pupil.min_radius` went, and a file that names it loads without it, with no problem (`kRetired`) | plugins.md; UI-SPEC 13.3; SPECIES-SPEC |
| [D596](596-the-pupils-rays-are-cast-once-and-its-area-measured-once.md) | 2026-12-02 | `refine_pupil` casts the rays once, from the dark pixels' centroid, and measures the weighted area once (it did each twice and cast a third time from the final centroid): as accurate against the rendered eyes' truth, the same gaze RMS on the demo videos, 55 % less time. The radial shape keeps its rays' origin (`PupilMeasure::ox`, `oy`; the contour's `origin`), not the area centroid | SPEC 10.2; plugins.md; pupil.hpp; measures.hpp |
| [D597](597-p4-is-an-option-of-the-eye-model-its-stages-are-the-cores.md) | 2026-12-03 | P4 is an option of the eye model (`use_p4`) and its stages are the core's (`oi.p4.blob`, `oi.eye.center`, `oi/p4…`): the `dpi` plugin and `dpi.gaze.eye_model` are gone, "DPI" is only the name of the profiles that use it; the DPI-SPEC is the P4-SPEC |
| [D598](598-gaze-from-p1-and-p4-runs-the-model-backwards-and-solves-the-eyes-shift.md) | 2026-12-03 | Gaze from P1 and P4 runs the fitted model backwards on the two as separate measurements, weighted as the fit weights them, and solves the eye's shift across its camera's view with the line of sight (the lights are not collimated; the shift is returned, not output yet) |
| [D599](599-the-dpi-profiles-are-the-dpi-plugins.md) | 2026-12-03 | The DPI profiles (the two synthetic rigs and the binocular one) are the `dpi` plugin's, a plugin that brings only profiles and the tests that run them; P4 stays the core's; `RenderedSetup::Dpi` stays the renderer's |
| [D600](600-p4s-threshold-is-10-and-its-smoothing-1-for-everyone.md) | 2026-12-03 | P4's threshold defaults to 10 gray levels above the pupil's average and its smoothing to 1 px, for every profile (the real P4 is faint and 1-2 px: at 20 and 2 it was missed in about 4 % of the first session's frames); the stage, the setting and the tests read `P4Params`' defaults |
| [D601](601-a-file-with-no-profile-of-its-own-plays-under-the-current-one-and-its-rig-changes-are-the-profiles.md) | 2026-12-03 | A file with no profile of its own (videos, a recording with no steps such as a conversion) owns only what opening it set; the rest of the rig is the profile in use, so a change made to it while the file plays (a camera calibrated by the iris) is the profile's, unsaved until saved, and kept when the file closes; a recording with steps of its own is as before (undecided) |
| [D602](602-the-eye-models-mode-is-the-pipelines-no-use-glints-no-use-p4.md) | 2026-12-03 | The eye model's mode is the pipeline's, no `use_glints` and no `use_p4`: the pupil alone (glints unconnected), the pupil and the glints (the vector), the pupil, the glints and P4 (all connected); a profile goes back a mode by disconnecting the input; `signal_points` takes the pipeline's layout |
| [D605](605-the-quick-first-pass-says-no-pupil-where-nothing-is-darker-than-its-ring-or-the-edge-cuts-it.md) | 2026-12-03 | The quick first pass takes a blob only if its ring is more than 1.3 times as bright (`find_pupil`'s limit) and the region's edge does not cut it off, and says no pupil when none is, instead of taking the widest dark disc: a headset's rim and a closing lid's shade are no longer pupils (the Varjo whole frame took the rim in every frame; a blink's closed frames gave a blob in 11 of 12). Costs: a threshold at the pupil's level (the Varjo profile's 30: 9 % and 21 % of the frames lost), a pupil cut by the region's edge, a pupil merged with other dark parts; two existing tests fail on it and are not changed |
| [D606](606-the-quick-first-pass-uses-the-pupils-sizes-in-mm-where-the-scale-is-known-and-the-globe-where-it-is-calibrated.md) | 2026-12-03 | The quick first pass uses the pupil's sizes in mm (the population's smallest and largest, as the cornea shows them) where the camera is known, the scale off by 2 for a typed or board camera and by three widths of the iris's spread and the rig's depth tolerance where it was measured at the eye (iris, calibrated eye model), and, with a calibrated globe, only a pupil within the globe's reach (the pupil's distance plus three times the rig's head tolerance); typed stays at 2 (a default or exact number, the subject's distance not known). On the demo videos it drops two sliver blobs of closing lids and does nothing else; the widest and the reach are inert at the rig's default tolerance. Found on the way, corrected in D605: its strict pass finds no pupil in the ferret, mouse and rat profiles |
| [D607](607-the-play-dialog-says-what-a-file-holds-before-it-plays.md) | 2026-12-04 | The Play dialog says what a file holds before it plays: one engine command, `playback.inspect`, gives a recording's profile, date, version, cameras, frames, calibration, steps and files and a thumbnail per camera (or each video's), and why it can't play; Play is off then, and *With its own steps and settings* is off for a file that has none |
| [D608](608-a-grid-on-a-file-asks-where-its-targets-were-a-targets-file-is-one-answer.md) | 2026-12-03 | On a file, *Start calibration* of a grid asks where the targets were unless the file gives `oi/target`: *Load targets file…* (`calibration.start {…, "targets_file"}`; `frame_number`, `h`, `v`; a row holds until the next), or *I don't have it* (D194's fixations); the run goes through the whole file, each visit a target from its appearance plus the settle, the k-th visit to a place pass k; rows saved in the run (`targets_file`), record still 9 |
| [D609](609-the-cores-profiles-are-the-demo-group-the-rest-are-the-experimental-plugins.md) | 2026-12-04 | The core's profile group is *Demo*: the basic synthetic eyes at 1000 Hz, the rendered eyes with one camera for both eyes, one camera per eye and one camera on one eye (monocular), and *Torsion video* (the demo video, renamed); the noisy 250 Hz, three and five cameras and the simple five cameras are the `experimental` plugin's (*OpenIris 2 experimental*, profiles only, off at first). |
| [D610](610-standard-cameras-are-a-core-source-on-the-systems-own-camera-api.md) | 2026-12-04 | Standard cameras (`oi.cameras.standard`, issue #152) are a core source on the system's own camera API (AVFoundation now), with a `capture` clock and an `infrared` setting; exposure on macOS needs UVC requests, later; the IR profiles and the OpenCV webcam's replacement are next. |
| [D611](611-the-standard-ir-profiles-are-a-profile-only-plugin-on-from-the-start.md) | 2026-12-04 | The standard IR profiles (one camera per eye, for both eyes, on one eye) on `oi.cameras.standard` are the profile-only plugin `standard_cameras` (*Standard cameras*), on from the start, with the realistic rigs, an assumed lens and no lights. |
| [D612](612-the-eyelink-plugin-reads-eye-images-saved-as-folders-of-jpegs.md) | 2026-12-04 | The `eyelink` plugin plays EyeLink 3 and EyeLink Glasses eye images saved as folders of JPEGs, as two file readers (`eyelink.cameras.eyelink3`, `eyelink.cameras.glasses`) in one plugin, on at first: one camera with the whole picture that sees both eyes, the EyeLink 3's mirrored and the Glasses' not (from one recording of each), the device's own times and numbers, a folder with no times played at a stated rate; the vendor's gaze, the scene camera and the lights are not read |
| [D613](613-the-pupils-size-is-the-dark-regions-its-levels-are-read-between-pixels-and-noise-is-not-an-edge.md) | 2026-12-04 | The pupil's and the iris's levels along the rays are read between pixels (a still eye's scatter 14 to 19 % lower, #120); a crossing of the threshold is the edge only if the levels are still across it 1.5 px farther out, so noise in a pupil near the threshold does not stop the rays (3000 gazes of a 6 mm pupil at noise 5: 16 frames up to 13.5 px off, none now, #119); and the size is said to be the dark region's, which a dark rim at the pupil's edge makes larger than the hole (0.3 to 0.5 px of radius on the rendered eyes, none with a flat iris, #121). SPEC 10.2. |
| [D614](614-standard-cameras-on-windows-are-media-foundations-at-a-rate-the-camera-keeps.md) | 2026-12-05 | The standard cameras' Windows backend is Media Foundation (issue #152): the devices in the order of their ids, the format nearest the size and rate, the rate kept (the camera's auto-exposure priority off while it is open), luminance as it comes (NV12, YUY2; MJPEG decoded), color by the basic conversion only (the advanced one makes up frames), each frame at its sample's time; errors say why (camera privacy, another program). SPEC 9.5. |
| [D615](615-the-eyelink-profiles-are-on-the-standard-cameras-with-the-pictures-own-size-and-one-assumed-scale.md) | 2026-12-05 | The `eyelink` plugin brings two profiles, *EyeLink 3* and *EyeLink Glasses*, on the core's standard cameras as the stand-in (a profile cannot name a file reader): the picture's own size and the device's rate, `mirror` as the reader sets it, no lights, the quick pupil and the centroid; one assumed scale at the eye (0.094 mm per pixel, the iris's 125 px) with the EyeLink 3 at 750 mm and the Glasses at 40 mm, a guess; a plugin that gives only readers is checked as one that gives no component. |
| [D616](616-the-live-path-is-fed-from-a-short-line-of-the-newest-sets-engine-live-lag.md) | 2026-12-05 | The live path is fed from a short line of the newest frame sets, not one slot: `engine.live_lag` (s, 20 ms by default, 0 to 0.25, 0 is the old one slot for gaze-contingent work) sets how many (1 + lag × the cameras' rate, at most a quarter of the pool); a late live thread processes the sets it missed in order, late and with their own times (the latency shows it), and skips the oldest only past the lag; the PI saw 166 skips (0.2 %) at 1 kHz with a pipeline of 0.2 ms, and on this Mac, from the waits of four 60 s runs, one slot would have skipped 1.0 to 1.7 % of the sets against 0.12 to 0.80 % at 20 ms; real time never waits, so no guarantee; offline unchanged. SPEC 7.1, 7.3. |
| [D617](617-a-video-only-profile-plays-files-and-never-starts-live-tracking.md) | 2026-12-06 | A profile may say `video_only` (its own declaration, kept by copies; the EyeLink profiles say it): `tracking.start` is refused with one reason while no file is open, `profile.list` and `profile.status` (`video_only`, `start_refused`) say it, and the app turns Start off with that reason as its hover; Play and Process work as for any profile. SPEC 13.1. |
| [D618](618-the-quick-first-pass-takes-a-round-blob-smaller-than-the-smallest-pupil-not-an-elongated-one.md) | 2026-12-06 | The quick first pass's smallest pupil depends on the blob's shape: a disc may be half as wide as the smallest pupil (D595, D606, and the picture's 3 % floor), a blob 1.4 times as long as wide or more needs all of it, in between in a line (`PupilParams::round_share`, 1 = off; only `approximate_pupil` sets 0.5). On the EyeLink 3 example, with the limit a calibrated eye model gives, the pupil is found in 90.8 % and 69.2 % of the frames instead of 0.7 % and 0 %; the sample videos are unchanged, the blink included. The two numbers are mine, from the examples at hand; the smallest pupil that follows the subject's recent pupil is not built. |
| [D619](619-the-corneas-and-the-lenss-surfaces-are-conics-with-the-human-eyes-constants-none-of-them-fitted.md) | 2026-12-09 | The cornea's front and the lens's two surfaces are conics of revolution with the human eye's constants (Q −0.26, −3.13, −1.0), constants of the model and not fitted (P4 − P1 cannot tell the cornea's from the lens's); one root solver and one normal for every surface; P1 stays closed form on the conic; the limbus, globe and cap stay the vertex sphere's; DPI 0.20° against the affine map's 0.16° | RENDERED-EYE-SPEC 2, P4-SPEC 9, 8.5 |
| [D620](620-p4-is-the-lights-reflection-traced-through-the-eyes-surfaces-and-the-head-wanders-between-targets.md) | 2026-12-05 | P1 and P4 are the rig's light traced through the eye's surfaces (`EyeSurfaces`, `eye_trace`/`eye_purkinje`: the renderer's own tracer) and seen by the camera where it is; nothing is fitted for P4 but the lens (no turn radius, zero, aberration or weight of P1), both images measured to 0.1 px; with the glint in every eye and more than one target each target has a head displacement (y, z, roll, shared by both eyes, prior = the rig's tolerance) and the eye keeps its size and kappa (`head.wander`); on real DPI sessions the model is 0.3 to 0.5° worse than a pure affine P4 − P1 map, the cause not found (D614 lists what was ruled out) |
| [D621](621-the-head-is-a-slow-walk-and-the-fit-frees-what-it-had-held.md) | 2026-12-13 | The head between targets is a random walk in the order shown (the steps are the fit's parameters, widths 0.09 mm, 0.22 mm, 0.09° or the rig's tolerance, the first target at zero); under it the reach and P4's lens are free within their priors, the eye's size is a scale (the lens is not in proportion to it: no gain); images stay at 0.1 px with no P4 − P1 row, one axis for pupil and images (0.8 px, a P4 − P1 row and a 20 %-wide size were tried on the real sessions: no better); the DPI binocular rig profile has the camera at 29.2° on its 379 mm arc and the light 20 mm above it, 58 mm in front (7° off the typed 22°; the real sessions' leave-one-out gaze 0.33 to 0.78°). Revises D620; its lens, size and weights are revised by D622. P4-SPEC 9, PLUGINS-SPEC 8.5.3. |
| [D622](622-the-lens-is-one-number-the-pupil-is-traced-through-the-cornea-and-sits-off-the-axis-by-an-angle-and-one-noise-rule-weighs-every-measure.md) | 2026-12-14 | The lens in the fit is one number (the back radius as a share of the eye's globe, the population's within 30 %; thickness and front radius the population's scaled with the globe), the pupil is traced through the cornea with the P1/P4 tracer (about 1 px at the DPI rig's 29°: not what its decentration takes up) and sits off the axis P1 and P4 follow by an angle fixed in the eye (two angles in degrees, the population's prior 2° nasal and 3.5° above, 3° wide, with P4; 0 and held without it), and one noise rule weighs the pupil, P1 and P4 (`max(0.2 px, gain × 0.25°)`; `kNoisePx` is only the gaze solve's weight): on the lab's three sessions the globe is 10.7 to 11.3 mm (was 8.4 to 9.5), gaze at the targets the same to 0.01°, the fit 2 to 6 times faster; the pupil comes out nasal in both eyes (2.2 to 4.5°, as the literature has it) and below the axis (3.1 to 4.4°, where it has it above: probably the detector's or the rig's); the infrared indices are not the P4 − P1 shortfall (0.005 mm). Revises D621. P4-SPEC 9, PLUGINS-SPEC 8.8.2. |
