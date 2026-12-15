# OpenIris 2: plugin contracts

**Status:** describes the plugins as built, checked against the code on 2026-11-18. What is
designed and not built says so (*Not built*), or is a draft section ("(draft)" in its heading).
Items marked **[open]** still need a decision; [SPEC 23](SPEC.md#23-open-questions) indexes the
open questions.

This document details what a plugin promises and what it can count on. It extends sections
[10 to 12 of the main specification](SPEC.md#10-measures) (measures, pipelines, plugins) and
replaces them where they differ; the differences are listed in [13](#13-changes-to-the-main-specification).
The interface parts (settings in the Eyes tab, Monitor panels, the Debug tab) connect to the
[user interface specification](UI-SPEC.md).

## Contents

1. [Goals](#1-goals)
2. [One rule: inputs and outputs](#2-one-rule-inputs-and-outputs)
3. [Outputs: measures, images, models, events](#3-outputs-measures-images-models-events)
4. [Views and scopes](#4-views-and-scopes)
5. [Requirements and checks](#5-requirements-and-checks)
6. [Stages](#6-stages)
7. [Analysis plugins](#7-analysis-components)
8. [Calibration](#8-calibration)
9. [Frame sources](#9-frame-sources)
10. [What every plugin can declare](#10-what-every-component-can-declare)
11. [Defining and documenting](#11-defining-and-documenting)
12. [Prior art](#12-prior-art)
13. [Changes to the main specification](#13-changes-to-the-main-specification)
14. [Decisions](#14-decisions)
15. [Open questions](#15-open-questions)
16. [Learned models](#16-learned-models)
17. [Loading plugins](#17-loading-plugins)
18. [Steps and connections](#18-steps-and-connections)
19. [Eyes, views and where steps run (draft)](#19-eyes-views-and-where-steps-run-draft)
20. [Gaze: each eye, both together, and vergence](#20-gaze-each-eye-both-together-and-vergence)
21. [Turning plugins on and off](#21-turning-plugins-on-and-off)
22. [Plugins built outside OpenIris 2](#22-plugins-built-outside-openiris-2)
23. [Time: streams, and steps that read over time (draft)](#23-time-streams-and-steps-that-read-over-time-draft)
24. [Infrared eyelids: the first step that reads over time](#24-infrared-eyelids-the-first-step-that-reads-over-time)
25. [Names](#25-names)

---

## 1. Goals

- **Simple cases stay simple.** One camera per eye and a pupil tracker must look and feel like
  that, to users and to plugin authors. Complex setups (a webcam that finds the face first,
  several cameras per eye) add pieces; they don't make the simple pieces harder.
- **Extending OpenIris 2 shouldn't mean editing the core.** A new stage (iris, torsion, an ML
  pupil detector, face detection) brings its own outputs, settings and overlay.
- **Components depend on what, not on who.** Torsion needs the pupil's center, from whichever step
  provides it.
- **No work done twice, and nothing paid for that isn't used.** Images computed once are shared;
  debug images and overlays cost nothing unless someone looks at them.
- **Mistakes show up when a profile loads,** with a clear message, never in the middle of a
  recording.

## 2. One rule: inputs and outputs

**Every component declares its inputs and its outputs.** That is the whole contract between components;
the types below differ only in what they typically take and give.

| Type | Typical inputs | Typical outputs |
|---|---|---|
| **Frame source** | cameras, files | images ([3.2](#32-images)), **views** ([4](#4-views-and-scopes)), capabilities; measures for smart cameras ([9.1](#91-a-sources-own-outputs)) |
| **Stage** | a view, all views of an eye, or the frame set ([4](#4-views-and-scopes)) | measures, views |
| **Analysis** | samples (both eyes) | events, measures ([7](#7-analysis-components)) |
| **Calibration** | measures, over a procedure | **models** (a calibration, the eye model), and from them calibrated measures (gaze) |
| **Auxiliary sensor** | its own device | timestamped streams (head orientation, triggers): drafted as sources ([9.2](#92-sensors-are-sources-draft)), not built |

The command `source.describe` lists a source's outputs, which follow from what each camera sees
(`rig.camera<N>.sees`); the definitions are in [docs/outputs/](../outputs/README.md). **Fixed values
are components too:** what a setup doesn't measure is given by a step that declares the same outputs
as one that measures it (`oi.head.fixed`, a head-fixed setup's head, in place of `oi.head.sensor`,
[8.12](#812-the-eyes-places-parallax-and-the-head)). Every plugin registers its components with one
`OI_PLUGIN`, built as a module that every program loads when it starts or compiled into the core
with `OPENIRIS_BUILTIN_PLUGINS` ([17](#17-loading-plugins), [SPEC 12.4](SPEC.md#124-building-and-loading)).

**No loops.** Within a frame, outputs flow **forward only**: whatever needs an output comes after
what produces it. Feedback (a 3D eye model that helps find the pupil, a torsion reference, a
calibration) goes through **models**, fitted from past frames and applied from the next frame on
([3.3](#33-models)), or through outputs of the frames before, which a step declares it reads from
the past ([23.3](#233-the-direction)). The pupil of frame 1000 can use an eye model fitted from
frames before it; it never waits for itself.

## 3. Outputs: measures, images, models, events

Everything a component produces is an **output**, declared once with a name. There are four kinds:
measures, images and models, which other components can read, and events, which only consumers
(recording, remote clients) receive ([3.9](#39-events)).

### 3.1 Measures

- **Numbers that are kept:** recorded, sent to remote clients, plotted, read by other components. A
  measure is a **named list of fields**, each with a name, a type, units and a sign for each column
  (`oi/p4`: `position`, a point in px, + right and + down, and its `size`, in px², no sign: a size has no direction; a glint's format);
  each becomes columns of the recording
  ([SPEC 15.3](SPEC.md#153-data-files)). Each has a **status** (`good`, `no_pupil`, `blink`…
  [SPEC 10.7](SPEC.md#107-status-and-quality)) and, when the component can tell, a
  **quality** (0–1).
- **Every measure is available on every frame.** One that a stage doesn't give on a frame is
  `not_measured`. A stage slower than the frames ([6.3](#63-rates-are-internal)) would have to say
  what its other frames carry: no stage is, so nothing is decided (a value repeated from an earlier
  frame is not a status: `held` was dropped, [D520](../decisions/520-the-columns-beside-the-values-record-only-what-needs-the-images.md)).

### 3.2 Images

- **The cameras' images,** the source's step's outputs: `oi/image/eye` from a camera on an eye,
  `oi/image/face` (`oi/image/scene`, `oi/image/retina`) from one that sees more, and `oi/image/color` beside them
  from a camera that gives it, kept only while a step reads it ([SPEC 8.1](SPEC.md#81-pixels-and-color)).
  The eye's image is one eye's luminance image, its depth what its source gives: 8 bits from every
  source today, which its definition says and does not promise
  ([D548](../decisions/548-an-estimator-is-a-whole-frame-stage-the-regression-moves-to-the-webcam-plugin.md), point 5).
  A face step gives the eye regions (`oi/eyes/regions`) and the eye images cut along them (`oi/image/eye`). A step
  requires or can use them as any input (`require<out::ImageEye>()`, `can_use<out::ImageColor>()`),
  connected to what provides them (18.3), and gets them from its context: an eye step its view's
  `EyeImage`, a region of the frame (no copy, [4.1](#41-views)), a frame-set step the frame set.
  They live **for one frame**, never in the sample. A step that needs color, on cameras that give
  only gray, has an input nothing provides; one that reads ahead can't read an image
  ([23.3](#233-the-direction)).
- **An image a step gives** is an input and an output like any other (the rule for models,
  [3.3](#33-models)): a step provides one (its definition's kind `image`, with its pixel type and
  size), and later steps of the same frame require or can use it, connected to it (18.3). The
  cameras' source provides the cameras' (`oi/image/eye`, `oi/image/face`…, `oi/image/color`: the color kept only when
  a step is connected to it). **No copies:** a camera's image stays a view of its frame
  (`EyeImage`); a step's has room kept with the view's steps (or the frame set's, for a frame-set
  step), sized when tracking starts, never allocated per frame. One frame long, never in the sample
  or the recording; a step that reads ahead can't read one. The first is `oi.torsion.iris`'s iris
  pattern ([8.5.1](#851-torsion-from-the-iris-pattern)). [D186](../decisions/186-images-between-steps.md)
- An image a step gives is a `StepImage` (width × height numbers, NaN where nothing was seen,
  `flags`, a status): `v.write(ImageOut)` hands the step this frame's buffer, which each view keeps
  from frame to frame (`StepImages`), and `v.get(ImageIn)` an earlier step's. A view whose last
  image is still held takes another from its pool (`StepImagePool`), so nothing is copied and
  nothing allocated once the pool holds what is held at once. `oi.torsion.iris` samples its pattern
  straight into `oi/torsion/iris_pattern`. No procedure reads a step's image: the torsion reference
  keeps the camera's crop ([8.5.1](#851-torsion-from-the-iris-pattern)), and a run holds the
  cameras' images of the frames it asks for ([8.1.1](#811-calibration-runs)).
  [D198](../decisions/198-an-image-a-step-gives-the.md)
- The definitions' kinds `image` and `region` are types like the others (`out::ImageEye`,
  `out::ImageColor`, `out::ImageFace`, `out::EyesRegions`; `OutputKind`, no fields, never in the sample):
  `provide` gives an `ImageOut`, `require` and `can_use` an `ImageIn`. The core declares the
  cameras' images as the source's step's outputs (`camera_images()`: as each camera sees,
  `rig.camera<N>.sees`), so every source is a step; `source.describe` gives them as the cameras see
  now, before tracking starts declares them again. `webcam.eyes.mediapipe` provides `oi/eyes/regions` and `oi/image/eye`,
  `webcam.eyes.saccadejs` `oi/eyes/regions`; `webcam.face.mediapipe` and `webcam.eyes.saccadejs` require `oi/image/face`,
  `webcam.iris.mediapipe` `oi/eyes/regions`, the eye steps `oi/image/eye`, `sam.iris.segment` can use `oi/image/color`. The checks read the
  inputs: the source keeps color when a step reads it, and a step that reads ahead can't read an
  image or a region. The Data pipeline's lines from the cameras' box follow the connections too (an
  eye image a face step cuts isn't the camera's). Eye steps read their view's image from the
  context (`ViewContext::image`). [D199](../decisions/199-images-and-regions-are-inputs-and.md)
- *Not built:* further images a step gives later steps (a mask, edges), computed once and shared;
  showing them live in a Debug tab ([15](#15-open-questions), question 7). Debug-only images,
  computed only while someone watches, come at **no cost when nobody looks**
  ([10](#10-what-every-component-can-declare)). [D234](../decisions/234-debug-images-and-debug-mode.md)

### 3.3 Models

- **Slow state, fitted from many frames, now and then,** by a calibration's procedure
  ([8.1](#81-collect-fit-apply)): a calibration, a 3D eye model, the torsion reference, a head
  tracker's pose at rest.
- **A model is an output and an input, as a measure is.** The step that fits it provides it; the
  steps that read it require it or can use it, with the same calls (`provide`, `require`,
  `can_use`) and a generated type (`out::EyeModel`); the definition's `kind` says where it lives. A
  reader is connected to the step that fits it as any input is ([18.3](#183-connections)), even one
  that runs later: a model is fitted on frames before. This is how feedback works without loops.
  [D184](../decisions/184-a-model-is-an-output-and.md)
- **One step in a profile fits each model:** two would replace each other's, so the load refuses
  it; and what a step fits isn't also an input of its own. Steps reach models only through their
  handles (`Models`), and write only those they fit.
- **Kept by the core, not in the sample:** the last of each, by ID. A new model applies from the
  next frame on, as a settings change does ([SPEC 13.4](SPEC.md#134-applying-and-logging-changes)),
  and is logged. A step reads the one in effect when it runs, even if nothing in the profile fits
  it now. The iris width a calibration uses is the eye model's in effect, else the typical width
  set ([8.13](#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)). Analysis components get no models.
- **The rig is not a model:** the cameras' lenses and poses, the lights and the screen are
  settings (`rig.*`), and the settings' snapshot holds them decoded (`SettingsSnapshot::rig()`, 8.9,
  [8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)); there is no model of
  them to keep in step, to clear or to save (the calibration record's runs keep the settings).
  `calibration.list` says whether every camera is known and where the rig came from, under `rig`.
  [D269](../decisions/269-the-rig-on-the-settings-snapshot.md)
- **Saved with the session,** so it can be re-processed or re-calibrated offline: its calibration
  record, `<name>_calibration.json` (the models in effect at the start and the runs behind them,
  [8.7](#87-the-calibration-record)); none changes while it records. Profiles hold no models:
  loading one starts uncalibrated.
- *Not built:* model versions, and samples saying which they used; a frame reading the models in
  effect when it started; fitting in the background while tracking.

### 3.4 IDs and names

- **Every output has a unique ID and a display name.** The **ID** is what code, profiles,
  recordings and the remote API use; it never changes. The **display name** is what people see; it
  can be reworded freely. The same holds for fields, settings and components.
- **IDs are namespaced by library,** as in ROS (`geometry_msgs/msg/Pose`): `oi/pupil/center` ships
  with OpenIris 2, `smoothing/gaze` with the smoothing plugin. The prefix names **where the definition lives, not
  who produces it**; only the core defines `oi/` outputs. **IDs describe the output, not the
  component:** two stages that provide `oi/pupil/center` are interchangeable, and each input is
  connected to one of them ([18](#18-steps-and-connections)).
- **An ID means one fixed list of fields:** changed fields, new ID. A **hash** of the fields
  catches a definition changed without one: the same ID with another hash refuses the module that
  brings it ([18.10](#1810-output-definitions-load-with-their-module)). A recording keeps each
  recorded output's definition, the step that made each column and each plugin module's version.
- **The form of every ID** (an output's, a component's, a setting's address) is one model:
  [25](#25-names). An output's is `<library>/<family>/<what>`, and what it is (a measure, a model,
  an image, a region) is its definition's kind, never its ID. The IDs in this document are the
  ones in the code.

### 3.5 Small outputs: facets

**Outputs are small and specific.** The pupil is several **facets**, each with its own ID:
`oi/pupil/center`, `oi/pupil/size`, `oi/pupil/contour`, `oi/pupil/ellipse`, `oi/pupil/shape`.

- **Consumers require exactly what they use; producers provide what they compute**
  (`oi.pupil.centroid` all five, an ML segmenter perhaps only a contour or the shape), never fields filled with NaN.
  Each facet has its own status and quality, and may come from a different step on the same frame.
- **Small outputs rarely change,** so a new ID for a changed definition costs little: a center is a
  point, forever. Something new is a new facet (`oi/pupil/center_3d`).
- **Derived facets come from explicit steps.** A facet nobody produces (an ellipse, when only a
  contour exists) needs a step that makes it, with its own settings: turning one facet into another
  involves choices, so nothing is derived behind the user's back. *Not built:* the load check
  suggesting such a step.

### 3.6 Core outputs

Some outputs are **core**: defined by OpenIris 2 in the `oi/` library, one file per facet in
[docs/outputs/oi/](../outputs/README.md). Calibration and analysis can rely on them; other outputs
(the face's `mediapipe/face/detection` and `mediapipe/face/landmarks`, MediaPipe's:
[D508](../decisions/508-face-outputs-are-not-core.md)) are read only by components that require them. Otherwise they're like any output: recorded
when a step makes them and the record list names them
([3.8](#38-consumers-recording-streams-remote-clients)), drawn through the marks steps declare.
Whether core outputs should always be columns, `NaN` when nothing produces them, is **[open]**
([SPEC 23.1](SPEC.md#231-in-this-specification), question 8). *Not built:* a converter from the old
OpenIris's data to them.

| Family | Facets (field types: [3.7](#37-geometry-types)) |
|---|---|
| `oi/pupil` | `center` (point), `size` (area), `contour` (radial), `ellipse`, `shape` (center, radius, harmonics, gap); `oi/pupil_approx`: a first pass's `center`, `size` |
| `oi/glints` | one output: a list of glints, each with a position and a size (the area, px²); an item for each light that reaches the eye, and slot k is light k when the lights are known |
| `oi/eyelids` | `opening` (each lid at the pupil's column), `outline` (polygon), `landmarks` (corners, lid extremes), `profile` (no step gives it yet) |
| `oi/iris` | `center`, `size` (diameter), `ellipse`, `contour` (radial; no step gives it yet) |
| `oi/torsion` | `angle` (raw, the camera's, clockwise as the subject sees) |
| `oi/eye` | per eye `angles` (the Fick angles h, v, t and the Listing torsion, in the head), `orientation` (a quaternion, in the head), `reference` (another tracker's angles); `center` (the eye's center of rotation in the image) |
| `oi/head` | `orientation` (a quaternion, in the world), `angles` (the Fick yaw, pitch and roll, `h`, `v`, `t`), `position`, `slip`, `tracker_pose`, `camera_pose` (the last three change; a tracker's and a camera's keep an `euler`) |
| `oi/gaze` | per eye `screen_point`; both eyes `conjugate_angles` (in the head), `conjugate_screen_point`, `vergence` ([20](#20-gaze-each-eye-both-together-and-vergence)); no gaze in the world |
| others | `oi/eyes/embedding`, `oi/target`; the pictures (`oi/image/eye`, `oi/image/color`, `oi/image/face`…) and the eyes' regions (`oi/eyes/regions`); the models, each in its family (`oi/eye/model`, `oi/head/model`, `oi/head/reference`, `oi/torsion/reference`, `oi/gaze/regression_model`, `oi/gaze/embedding_model`) |

### 3.7 Geometry types

Fields can have a **geometry type**. Each has a fixed recorded form, so the recorder stores any
output made of them without code from the step, and the overlay marks a step declares
([10](#10-what-every-component-can-declare)) draw them.

| Type | Examples | Recorded as | Drawn by the mark |
|---|---|---|---|
| `point` | pupil center, a glint | `_x`, `_y` columns | `cross` or `spot` |
| `ellipse` | iris, a pupil ellipse | center, full axes, angle (5 columns) | `ellipse` |
| `radial` (N angles) | pupil or iris contour | the origin, a count and N radii around it, NaN where unseen: numbered columns | `contour` |
| `polygon` (up to N points) | eyelid outline, face landmarks | a count and x, y of each point: numbered columns | `outline` or `line` |

Plain types complete the list: `number`, `label`, `vector3`, `quaternion`, `euler` (three angles, Fick
`ZYX`), `list` (up to a maximum number of items, such as glints)
and `vector` (up to N numbers and a count: a network's embedding,
[16.3](#163-feature-outputs)). The full table is in [outputs/README.md](../outputs/README.md).

**Every column says its unit and its sign** ([outputs/README.md](../outputs/README.md#units-and-signs)): a field's `units` is one
string, or an object by part when its columns differ (an ellipse's center and axes are px, its angle deg), and its `signs` has an
entry for each column, "+ right", "+ clockwise", or "none" for a size or a count. A definition without them is refused when its
type is generated, a plugin's too, and a test checks the signs of the core's against the code that writes them.
[D524](../decisions/524-every-column-says-its-unit-and-its-sign-and-a-test-checks-the-sign.md)

**Geometry is recorded as numbered columns of its declared length** (the setting that sizes it, such
as the pupil contour's `angles`, else its capacity), with a count of those in use and `NaN` beyond
it, **only when the record list names its output by its ID** ([3.8](#38-consumers-recording-streams-remote-clients)):
a radial, a polygon or a vector is tens to hundreds of columns, so a wildcard does not carry it. What
the list does not name is not recorded: a recording's videos, settings and calibration make it again
by reprocessing. The types stay for live use (the overlay marks, the remote's full sample).
[D512](../decisions/512-no-shapes-file-geometry-is-columns.md)

### 3.8 Consumers: recording, streams, remote clients

Anything that takes outputs without producing outputs for other components is a **consumer**: the
recording, remote clients' sample streams, shared memory and the Lab Streaming Layer (LSL) bridge,
the Monitor. **Consumers choose what they take from the same catalog of outputs, by the same
IDs**, the way a component declares its inputs.

**The recording** takes the profile's `record` list of output IDs, with wildcards
(`"record": {"outputs": ["oi/pupil/*", "oi/glints"]}`; `["*"]` when it says nothing); the command
`recording.outputs` sets it for the next recording.

- **Only what's produced:** outputs on the list **and made by a step of the
  profile** have columns, named from their IDs (`left_pupil_center_x`,
  [file-formats.md](../file-formats.md#samples-_samplestsv)), with a status column and, when the
  definition says what quality means, a quality column; the others are absent, not NaN. The sidecar
  lists each column's output, field and step. *Not built:* a message for a listed output that
  nothing produces. [D24](../decisions/024-recording-streams-and-remote-clients-are.md)
- **Where each kind goes:** measure fields to the samples file (geometry too, as numbered columns,
  when the list names its output by its ID, [3.7](#37-geometry-types)); events to the log (and so
  the session's copy of it); the models in effect at the start to the sidecar, each change to the
  log as an event.
- **Always kept,** whatever the list: frame timing, events and commands, settings changes, the
  models and every calibration run. The camera videos can be turned off (`recording.raw_video`);
  the session then can't be re-tracked offline.
- **Recording chooses what is kept, not what is computed:** an output nobody takes is computed and
  dropped.

**Remote clients** choose with `outputs` in `remote.subscribe` (TCP) and `remote.udp`, by default
`oi/pupil/center`, `oi/pupil/size`, `oi/eye/angles` and `oi/head/angles`; a sample is one flat
JSON object keyed like the samples file's columns. Shared memory gives that default set (*not
built:* choosing its outputs), and the LSL bridge reads it, a channel per field. **Each consumer
gets each sample as soon as every output it chose is there** ([3.10](#310-at-run-time-the-sample)).

**Draft:** a consumer's inputs are connected as a step's are ([18.3](#183-connections)), so one
rule covers what a step and a sink read; the Data pipeline draws the sinks apart: a box each listing
what it takes, with no lines. *Not built:* the consumers' inputs connected this way.
[D195](../decisions/195-sinks-connect-as-steps-do-the.md)

### 3.9 Events

**Events record that something happened:** a saccade started, a blink ended, a calibration target
appeared. Unlike measures, they're **sparse**, and they have **two times** ([SPEC 9.5](SPEC.md#95-clocks)):
when it happened (`time`, in the set time, the samples' `time`: a saccade's onset, dated back to where in the data it began)
and when the engine decided it (`host_time`, its own clock, once the detector was sure: for debugging and other programs' clocks).
Its frame number is the number of the frame set that decided it (the samples' `frame_number`). A component declares its events by name (`emits("event/saccade_start")`); their
fields are free JSON (`data`), kept all the way. *Not built:* event definitions in
[docs/outputs](../outputs/README.md), and spans as a start and an end sharing an ID.

**Events are not inputs.** They go only to consumers: the recording's events file, `_events.tsv`
(`time`, `type`, `data`), for the types the record list has; remote clients (pushed live, for
saccade-contingent stimuli), LSL markers (stamped when it happened, converted from the set time) and the Monitor's traces. They are
not in the log: that is for what the program says (commands, settings and state changes, the
calibration procedures', marks from remote clients), as entries with a category. Anything another
component needs on every sample (for example "in a saccade") is a measure.

**Every start gets an end.** A span cut short (the pupil lost during a saccade, a blink longer than
its maximum, tracking stopped or the samples jumped) still ends, with `ended` saying why (`lost`,
`too_long`, `interrupted`); an analysis component's `close_spans()` ends what's going on.

### 3.10 At run time: the sample

While tracking, outputs are held in the **sample**: one frame's record of every output, laid out
when the profile loads from the definitions and the steps' declarations (`output_store.hpp`).

**One declaration.** Each component's `declare()` lists everything: its descriptions and settings
([10](#10-what-every-component-can-declare)), the outputs it provides, the inputs it requires or can
use (measures and models alike), what it uses from outside the sample, its events, procedures and
overlay marks. That list **is** its contract: the load check, the help and `components.describe` read
it. Sources, stages, calibration and analysis declare the same way.

**Generated types.** The build turns each definition file ([11.1](#111-output-definitions)) into a
C++ struct in `oi::out` (`src/core/gen/outputs_gen.cpp`), as ROS does with its message files; a
plugin's own library (`smoothing/…`) is its `outputs/` folder; a library that several plugins read
(`mediapipe/…`: the face's) is in `docs/outputs`, compiled into the core, in `oi::out::mediapipe`. A type is named
from its ID after the library (`oi/eye/model`: `out::EyeModel`; `mediapipe/face/detection`:
`out::mediapipe::FaceDetection`). A model's type has no members: the core
keeps the model as JSON. The JSON files stay the one source.

```cpp
eye_model_ = d.can_use<out::EyeModel>(…);           // declare(): inputs, a model and a measure,
approx_ = d.can_use<out::PupilApproxCenter>(…);
center_ = d.provide<out::PupilCenter>(…);           // and an output (oi.pupil.centroid)
const auto a = v.get(approx_);                      // process(): through the handles
v.set(center_, {.center = {x, y}}, status, quality);
```

**The layout,** made when the profile loads and passes the check ([5](#5-requirements-and-checks)),
gives each output instance of each step that provides it a **slot** in one block of memory per
frame. How many instances follows from the definition's `scope`: per **view** (raw
measures in a camera's image), per **eye** (gaze) or per **frame** set (head); a component writes the
instances it's responsible for, whatever its own scope ([4.2](#42-scopes)). A slot holds a status,
its producer and a quality, then the fields; lists and
geometry takes the room its definition gives (a `capacity`, the size in use set by a setting such as
a radial's `angles`; the glints' list has room for an item per light of the rig, `"capacity": "lights"`, at most `kMaxLights` = 32, the rig's limit, and its size in use is the
lights that reach the eye, or `max_count` with none known). Each frame starts empty: every slot `not_measured`, its fields NaN.

**Handles.** Each declared input and output is a typed **handle**, a position in the block: per
frame there are no names to look up, no locks and no allocation. **A component can write only the
outputs it provides** (no handle, no write). A "can use" input reads as empty when nothing
provides it. Blocks come from a preallocated pool, like frames ([SPEC 7.2](SPEC.md#72-frame-pool));
once published, a sample is read-only and **shared by reference** (`SampleRef`) by shared memory,
the recorder, the interface and remote clients.

**Ready in stages.** A sample is **published** on the live thread once the stages and calibration
have filled it; the live path's latency is measured to that moment. The steps that read ahead
([23.3](#233-the-direction)) add their outputs later, each setting its bit in the sample
(`ahead_done`): until then they read as not there, never half written, and a sample their full
queue can't take is dropped and counted (`ahead_dropped`). **Each consumer gets each sample at the
earliest moment when every output it chose is there:** the recording, the Monitor, the analysis
and a listener that names outputs (`Tracker::on_sample`) wait for those they take; the others get
it when it's published. Nobody waits for what it didn't ask for, and nobody joins two streams.
*Not built:* the sample **complete** with the analysis components' outputs ([7](#7-analysis-components));
a sample their full queue can't take is dropped from analysis and counted, not completed with
those outputs (which stay `not_measured`).

**Consumers read through the layout's field table:** every output instance's fields, with name,
type, units and position. One writer makes the samples file's columns and remote
clients' JSON (`SampleTable`); shared memory's header carries the field names, so a reader in
Python or MATLAB finds fields by name. **A new output reaches every consumer without code in any of
them.** Models and events stay outside the block ([3.3](#33-models), [3.9](#39-events)).

## 4. Views and scopes

### 4.1 Views

What the eye pipeline processes is a **view: one eye as seen by one camera.**

| Setup | Views |
|---|---|
| One camera per eye (the usual) | 2: left eye in camera 0, right eye in camera 1 |
| One camera seeing both eyes (webcam, wide camera) | 2, both from camera 0 |
| Two cameras per eye (3D) | 4: each eye in each camera |

- A view's region (ROI) is **four corners in the camera image**: the top-left, top-right,
  bottom-right and bottom-left of the view's image, on the outer pixel edges, so an n x n image maps
  exactly onto them. Any quadrilateral is allowed (rotated, skewed, in perspective). When a step
  gives the views, they're recorded (`left_view_x0` … `left_view_y3`).
- When the corners are an upright rectangle, the view's image is **that rectangle of the camera
  frame** (no copy). Otherwise a stage that needs pixels **resamples** it at the resolution it wants
  (64 x 64 for MediaPipe's iris network) and may flip it (that network sees right eyes mirrored);
  measures are mapped back through the same transform.
- **Who defines the views:** the source (which camera sees which eye), the settings (what each
  camera sees, `rig.camera<N>.sees`; each eye's region, `eyes.left.x` …), or a **frame-set step** that
  finds the eyes on every frame. The last one wins. The webcam: `webcam.face.mediapipe` finds the face,
  `webcam.eyes.mediapipe` gives each eye's region, level with its corners, and `webcam.iris.mediapipe` (per view)
  finds the iris and eyelids in it; each can be replaced on its own.
- Raw measures exist **per view**, in that camera's image coordinates. An eye's first view keeps
  the plain column names; its others are numbered after the eye (`left_2_pupil_center_x`), the
  sidecar giving each view's camera ([19.4](#194-cameras-and-views)).

### 4.2 Scopes

**One kind of stage, which says how much it wants to see:** its scope is its input.

| Scope | Called | Examples |
|---|---|---|
| **One view** (`Stage`, the default) | once per view | pupil, glints, iris, torsion: every simple stage |
| **All views of an eye** (not built) | once per eye, with all its views | the pupil found jointly in several cameras from their known 3D geometry |
| **Frame set** (`FrameSetStage`) | once per frame set, before the views | the face, finding the eyes in a wide image, the head |

Frame-set steps run first (they may define the views), then the eye steps (pupil approx → glints
→ pupil…), then calibration (models → gaze) and analysis (both eyes). Within each list a step runs
after the steps it reads, otherwise in the profile's order ([18.4](#184-the-order-steps-run-in)).

- **One-view stages are written once and work everywhere:** in a four-camera rig a pupil stage
  runs four times; its author never thinks about cameras.
- **Joint processing would be opt-in, per step,** writing the per-view outputs plus combined ones
  (a 3D pupil center), so what comes after reads the same `oi/pupil/…` either way
  ([19.7](#197-not-in-this-draft-open)).
- **A frame-set step** may give a view of each eye, or one of both eyes together (a strip, on
  which no eye step runs).
- **Both eyes together** (vergence, binocular filters) is analysis or calibration, not a stage.
  [19](#19-eyes-views-and-where-steps-run-draft) drafts steps about a camera or an eye.

## 5. Requirements and checks

- Each component declares the inputs it **requires** and those it **can use** when something provides
  them, measures and models alike ([3.3](#33-models)): `oi.pupil.centroid` bounds the largest pupil by
  the iris's size from the eye model when there is one; torsion without its reference says it
  isn't measured. What makes a model different is how the core keeps it, not how a step reads it.
- Images and regions are inputs and outputs like the rest ([3.2](#32-images)); a step that needs
  color, on cameras that give only gray, has an input nothing provides. *Not built:*
  requiring a source **capability** ([SPEC 12.2](SPEC.md#122-capabilities)).
- Requirements name outputs and models, **never another component**.
- When a profile loads or the pipeline changes, OpenIris 2 checks that every input is connected to
  a step that produces it and runs **earlier** (a model, or an output read from earlier frames,
  from any step), that no step reads what it provides itself, that one step fits each model, and
  that no connections make a loop ([18.9](#189-the-check)), each problem with a clear message:
  *"oi.torsion.iris needs oi/pupil/center: no step in the profile provides it"*. The profile loads
  with its problems listed (an event each); tracking doesn't start until they're fixed. The
  interface says what a component it can't add yet needs.

## 6. Stages

### 6.1 What a stage is

- A stage has a **scope** ([4.2](#42-scopes)); each stage in use is a **step** of the profile
  ([SPEC 11.1](SPEC.md#111-steps)). One instance per view (or one for the frame set), so it may
  keep state across frames: on the live path, frames arrive in order. Per frame it gets its input
  (the view's image or the frame set), the settings snapshot, the models in effect, the samples
  before (or after, for a step that reads ahead) as far as it declared, and the outputs of earlier
  steps; it writes its own outputs.
- **`reset()`** forgets any state, when tracking starts and when the samples jump: a seek, a step
  anywhere but the next frame, a position or frame number going back (a file looping, a camera
  numbering again), not frames the live path skipped. The sample says so
  (`SampleInfo::discontinuity`), and the analysis components end their spans and reset.

### 6.2 A stage declares

| Item | Example: `oi.pupil.centroid` | Example: `webcam.face.mediapipe` |
|---|---|---|
| Scope | one view | frame set |
| Uses | `oi/image/eye` (luminance, any camera) | `oi/image/face` |
| Requires / can use | can use `oi/pupil_approx/center` and `size` (else its own first pass), `oi/eye/model` | — |
| Provides | `oi/pupil/center`, `size`, `ellipse`, `contour` | `mediapipe/face/detection`, `mediapipe/face/landmarks`, `oi/head/camera_pose` |
| Settings | threshold, smoothing (blur), smallest radius (per eye)… | the minimum score, the field of view |
| Overlay marks | the pupil contour, the center | the face's outline and score, where the mesh searched |

A step that works better in color can use `oi/image/color` (`sam.iris.segment`: `can_use<out::ImageColor>()`); one that
can't work without requires it. *Not built:* traces declared by a step.

### 6.3 Rates are internal

The core doesn't schedule stages at different rates. A stage that is too slow for every frame (a
torsion or ML stage, face detection on a large frame) decides by itself when to work ([3.1](#31-measures)); offline it can work on every
frame. *Not built:* every stage runs on every frame; a slow step makes the live path skip frame
sets, counted ([16.1](#161-running-networks)).

## 7. Analysis components

- Work on **samples** (both eyes, all measures), never on images, through handles. Run on their
  own thread, after the sample is published, so a slow one never delays a frame.
- Produce **events** (saccade start and end, blinks…) and **measures** (velocity, filtered
  position…), which join **the same sample** a moment later, then **complete**
  ([3.10](#310-at-run-time-the-sample)). Later components read measures, not events.
- Declare whether they're **causal** (`causal()`: only past samples, so they can run live) or need
  future samples (offline only, [SPEC 12.5](SPEC.md#125-analysis-components)).
- One can require another's outputs (a saccade detector a velocity); they run as every list does
  ([18.4](#184-the-order-steps-run-in)). `reset()` as for stages, and `close_spans()`; re-runnable
  offline on any recording with different settings.
- *Not built:* analysis measures, so the complete sample: a component gets the sample read-only and
  gives events only. One that isn't causal is refused, live and when reprocessing alike.

**Saccades read the eyes in the head:** `events.saccades.velocity` (the `events` plugin) requires **both eyes
together, in the head** (`oi/gaze/conjugate_angles`, [20](#20-gaze-each-eye-both-together-and-vergence)),
always: the head's own turn is not a saccade. Its threshold is in deg/s, its amplitudes and peak speeds in degrees, its events for both
eyes (`"eye": "both"`). Every gaze calibration gives that gaze, from one target on
([8.8](#88-one-target-and-a-model-from-the-start)); until then there are no saccades. So the
SaccadeJS profile names `events.saccades.velocity` alone (it has no pupil for blinks). **The threshold is 30°/s by default,** the
common value for real eyes; the synthetic eyes' smooth movement reaches about 70°/s, so their tests
set 100°/s. [D71](../decisions/071-saccades-read-the-binocular-gaze.md), [D72](../decisions/072-saccade-threshold-30-degrees-per-second.md)

## 8. Calibration

Calibration follows the rule of every other component: it declares inputs and outputs, and the
interface is optional. Its inputs are measures; its outputs are **models** ([3.3](#33-models)). A
step that reads a model requires it or can use it as any input, and reads the last one fitted, so a
model never makes a loop.

A calibration (`Calibration`, `calibration.hpp`) has procedures, a fit, and an
`apply()` that runs on every sample, on the live thread, after the eye pipelines. A procedure runs
alongside Tracking or Recording (a calibration is usually recorded), not as a state of its own: a
**calibration run** ([8.1.1](#811-calibration-runs)), a temporary pipeline beside the live one, fed
the frames on the analysis thread. Its targets move (settle, then collect) in the samples' own time
(`sample_time`: the set time; the host's without one), so the subject's seconds count however
fast the frames are processed; the source's simulated subject is shown it (`FrameSource::subject()`,
[8.12](#812-the-eyes-places-parallax-and-the-head): the synthetic and rendered eyes and the simulated
headset look at it, from their newest frame's time on), and an event is emitted per target, so a stimulus
program can follow. Calibrated gaze goes to `oi/eye/angles` and both eyes' outputs
([20](#20-gaze-each-eye-both-together-and-vergence)). The commands:
`calibration.list/set/start/stop/status/placing/place/fixations/files/load/check/refit`,
`models.list/reset`.

The calibrations: in the core `oi.gaze.eye_model` (the 3D eye model, which also sets torsion's
reference), `oi.gaze.regression` and `oi.head.reference_fit`; `webcam.gaze.embedding` (`webcam`) and `sam.gaze.iris`
(`sam`, [16.6](#166-a-segmentation-network-for-videos)). *Not built:* validation ([UI-SPEC 11](UI-SPEC.md#11-open-questions)), fit steps shared
between components (8.1), the viewing model (8.5). Details are still open
([15](#15-open-questions)).

### 8.1 Collect, fit, apply

A calibration is a procedure that runs now and then, not on every frame:

1. **Collect.** For a period, samples are **tagged** with what is known about them: "looking at
   the target at (+10°, 0°)", "straight ahead", or, placed by hand, what was placed
   ([8.8.1](#881-the-eye-model-placed-by-hand)); on a file whose targets aren't known, each
   fixation's target typed in afterwards, or read from a targets file or the file's own `oi/target`
   ([8.8.3](#883-n-targets-on-a-file)). They're saved with the calibration,
   recording or not, so it can be fitted again offline ([8.7](#87-the-calibration-record)).
2. **Fit.** Off the live thread, **fit steps** turn tagged samples into models: a **reference**
   (zero), averaging a stretch where the truth is zero (the head at rest, the torsion reference
   image), or a **model fit**, a regression over targets or geometry (the 3D eye model). A fit runs
   while `apply()` does, so it never writes what `apply()` keeps between frames (the models it
   decoded, its buffers) and never holds the live loop: it decodes the model in effect for itself.
3. **Apply.** At the end of the pipeline, every frame, cheap: raw measures plus the models in
   effect give calibrated measures (`oi/gaze/*`).

**Blended** calibrations are several fit steps run on one collection. A calibration may
join another's procedure (`Calibration::joins`): when the run ends well, the core runs its fit
on the same frames and adds its models to the run's. `oi.head.reference_fit` joins any `one_point`, so a
gaze calibration's one target also sets a head tracker's rest ([8.11](#811-frames-and-references);
[D95](../decisions/095-the-one-target-also-zeroes-the-head.md)). *Not built:* fit steps building on each other's models (eye model → kappa → gaze) in
dependency order, and fit steps shared between components; a grid's center target doesn't set a
separate zero.

#### 8.1.1 Calibration runs

A procedure that starts makes a **run** (`CalibrationRun`, `calibration_run.hpp`):
`Calibration::run(info, options, core)` returns it, by default the library's run for what the
procedure declares (`library_run`); the 3D eye model makes its own for *Calibrate by hand* and *From
eye movements*. The core has one path for every run. [D243](../decisions/243-calibration-runs.md)

- **Fed like a step, off the live path:** the analysis thread hands each sample to the run, in order
  (`frame(RunFrame)`: the sample, and the cameras' images when the run asked for them). The images
  are held on the live thread, in a ring of four frames, as often as the run asks (`cameras_every`:
  every 0.1 s at a grid's center target, for the torsion reference; 25 a second for *From eye
  movements*), and copied on the analysis thread; a full ring skips a frame, never slowing tracking.
- **It asks the core** (`RunControl`): show a target (to the source's simulated subject, the event, the
  status), play a file or a stretch of it as fast as possible (the playback installed, sought,
  restored when it ends), the latest frame with its images (`latest`), settings, models, the rig.
- **It answers** its status (in `calibration.status`), its commands (`calibration.placing`,
  `preview`, `place`, `fixations`, `refining`, `finish` are the run's), and, when it has collected
  (`collected()`), the tagged samples, the window, the fixations and the frames' images. Then the
  core fits: `Calibration::fit` on the tagged samples, the joins, the file, the models, the
  event; one way to fit, also when fitting again from a file. A command that ends the collecting
  (`calibration.place`) answers once fitted, whichever thread took what it collected. A run may outlast tracking
  (`outlasts_tracking`: a file that ended, *From eye movements* finishing on what it has).
- **The library's runs** (`calibration_runs.cpp`): at targets (settle, collect, each sample
  tagged); on a file, the next frame (1 target), one target over a stretch
  ([SPEC 16.9](SPEC.md#169-reprocessing-what-plays-from-the-playback-bar)), a grid on the targets a
  file gives (a targets file, or its own `oi/target`) or else on the subject's fixations
  ([8.8.3](#883-n-targets-on-a-file)), and teaching over the whole file (every n-th
  frame, 12,000 at most).
- **A procedure's switch** (`ProcedureInfo::option`): a bool setting shown with the procedure, and
  a model without which it's on whatever the setting says; the eye model's 1 target has one
  ([8.5.1](#851-torsion-from-the-iris-pattern)).

### 8.2 Models are small and separate

Each model is a named output with fields, like a measure, but slow ([3.3](#33-models)): its ID, its
`source` (`fitted`, `loaded`, `by hand`, `reference`), who made it (`by`), when, its values, its
quality, and the file it was fitted in or loaded from (`file`, [8.7](#87-the-calibration-record)); no
version. Splitting by meaning lets each part be replaced on its own; parameters start from
population defaults and are replaced only when a fit estimates them.

| Model | Contents | From |
|---|---|---|
| `oi/eye/model` | per eye: the eye's place in the image, its shape (the pupil's distance from the center of rotation, the cornea's center and radius), the camera seen from the eye, kappa, the pupil's decentration (with P4), the iris width it was made with | `oi.gaze.eye_model` |
| `oi/head/model` | the head model: per eye its center of rotation in the rig as found, and the head those give (8.14) | `oi.gaze.eye_model` |
| `oi/head/reference` | a head tracker's heading and position at rest | `oi.head.reference_fit` |
| `oi/torsion/reference` | per eye: the iris at zero torsion, one frame's crop and its pattern read through the eye model | `oi.gaze.eye_model`, with the eye model (8.5.1) |
| `oi/gaze/regression_model`, `oi/gaze/embedding_model` | a regression's maps (8.6) | `oi.gaze.regression`, `webcam.gaze.embedding` |
| `sam/gaze/iris_model` | per eye: the iris straight ahead, the pixel size | `sam.gaze.iris` |

*Not built:* the viewing model, what the subject looks at (nothing known, a screen, a head-fixed
display or a scene camera) and its geometry (a model in the family it serves, its ID chosen when
it is built, [25.2](#252-the-form-of-an-id)); the screen is the settings `rig.screen.*`
(`monitor`, `distance`, `width`).

### 8.3 Targets and who shows them

Most calibrations are **behavioral, with N targets**. The **protocol** (which targets, in what
order, how long, when a target is accepted) is the engine's, and the engine leads: it shows one
target after another, each for a settling time and then a collecting time, and says what it shows
in `calibration.status` and in the events. Who draws the targets is separate, and `shown_by` in
the status says it:

- **An interface** (`interface`, the default): a full-screen window of the app on `rig.screen.monitor`, of the
  computer the app runs on (also when it is connected to an engine elsewhere), or the web client's
  ([ENGINE-SPEC 5.11](ENGINE-SPEC.md#511-calibration-targets-three-places)).
- **The source's display** (`source`): a headset draws them itself, for the eyes that see each
  ([20.4](#204-which-eye-saw-the-target)).
- **A program** (`program`: Psychtoolbox, PsychoPy, a VR application): it starts the run with
  `calibration.start {"shown_by": "program"}` and draws each target where the events say. The engine
  shows none itself: no window of an interface, no display of the source's. [D563](../decisions/563-a-program-that-shows-the-targets-follows-the-run-openiris-leads.md)

**What a program follows.** Events of source `calibration` whose `data.event` is:

- `target`, when the engine shows one: `target` (from 0, as the status counts), `targets` (how many the run shows: the grid
  `repeats` times, the center again last once, and monocular shows each place twice), `pass` and `passes` (which pass of the grid
  this is in, from 0, of how many, [8.8.6](#886-the-grid-repeated-and-the-error-estimated-on-frames-it-was-not-fitted-on)), `at` (`[h, v]`, Fick degrees from the
  point between the eyes, below), `seen_by` (`both`, `left` or `right`: draw it for those eyes only; the
  other is still measured). The event's `time` is when the engine showed it, in the set time, and what the settle counts from.
- `end`, once for every run, whoever shows its targets: `ended` (`done`, `failed`, `stopped` or
  `disconnected`), `ok`, `message`, `component`, `procedure`, `models` (the IDs it fitted) and `estimate` (the error on frames
  it was not fitted on, 8.8.6).

The run belongs to the connection that started it: when that closes before every target is
collected, the run stops, fits nothing and leaves the models as they were (`ended`
`disconnected`); once every target is collected the fit goes on. Any client can stop it with
`calibration.stop`. The program draws and learns when the run is over: it doesn't lead, say when a
target appeared (the engine counts from its own announcement; a display adds at most a frame) or register its screen
(the rig's `rig.screen.*` describes it, and a program with another screen sets them).

*Not built:* *None* (every procedure shows a target), and a target accepted on a stable fixation.

**Where a target is drawn:** a target is the Fick angles of the line of sight to it, as gaze is
([SPEC 9.3](SPEC.md#93-rotations)). On a flat screen square to straight ahead at distance d, it's
where that line meets the screen: x = d·tan H, y = d·tan V / cos H (`fick_to_screen`). So a target
toward a corner sits a little higher or lower than one straight above or below (5.7 mm at (15°, 15°)
and 600 mm). The regressions' screen point and the gaze shown on the calibration screen use the
same. The Python and MATLAB clients make it for a program that draws them (`fick_to_screen`, `OpenIris.fickToScreen`). [D142](../decisions/142-targets-are-fick-angles-not-symmetric.md)

### 8.4 Component roles

| Role | Inputs | Outputs |
|---|---|---|
| **Protocol** | the presenter, accepted-fixation measures | tagged samples |
| **Fit step** | tagged samples, models | models |
| **Apply stage** | measures, models | calibrated measures |

All of it runs through commands, so the Calibrate tab, a remote stimulus program and offline
re-fitting are equal clients. One calibration has all three roles (8.1), as one component
([25.5](#255-a-calibration-is-one-component)).

### 8.5 The basic sets

Three sets of components cover most labs. They differ in how they find the eye and the head and in
what the subject looks at, and share the eye model. [D32](../decisions/032-two-basic-sets-infrared-head-fixed.md),
[D33](../decisions/033-a-third-basic-set-head-mounted.md)

| Step | Infrared, head fixed | Webcam (MediaPipe) | Head-mounted and VR |
|---|---|---|---|
| Frame set | — | `webcam.face.mediapipe`, `webcam.eyes.mediapipe` | — (*not built:* a scene camera) |
| Head | `oi.head.fixed` | `oi.head.sensor`, from the face | none needed; `oi.head.sensor` from the headset, with `oi.head.reference_fit` |
| Eye | `oi.pupil_approx.blob`, `oi.glints.blob` (optional), `oi.pupil.centroid` (with its ellipse) | `webcam.iris.mediapipe` (the iris as the pupil) | as infrared, glints recommended (they follow slippage) |
| Scale at the eye | the subject's iris width ([8.13](#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)) over its width in the image when a step gives it, else the rig's | from the iris (*not built*) | as infrared |
| Torsion | `oi.torsion.iris` (its reference from the eye model's procedures) | — (the image is too small) | `oi.torsion.iris` |
| Gaze | the 3D eye model | the same (its profile uses `oi.gaze.regression` for now) | the same, following slippage |
| Where gaze lands | the rig's screen: each eye's point on it and both eyes', from the eye model's gaze (below) | the same | the rig's screen, in the world; a display's or scene camera's projection, or none (*not built*) |

**The head** comes from the setup's one head step, before the eyes
([8.12](#812-the-eyes-places-parallax-and-the-head) part 4): `oi.head.fixed` (a chin
rest or bite bar: where the rig puts the head, as the eye model's calibration found it) or
`oi.head.sensor` (a tracker's pose through its rest, `oi/head/reference`; or the face's through the rig's
camera). Nothing about the head is fitted. [D179](../decisions/179-the-head-is-fixed-or-measured.md)

**The eye model** (`oi.gaze.eye_model`, `eye_model.hpp`): per eye, its shape (`EyeShape`): the pupil
turns on a sphere around the center of rotation (the entrance pupil's distance, the eye's size),
the cornea is a second sphere along the axis (its center's offset and its radius). The model holds
its own defaults, Le Grand's 10.4, 5.7 and 7.8 mm, in one place: every step reads the shape from
the model, the default's before a calibration, and what a calibration doesn't measure follows the
eye's size in proportion (`scaled_to`; the cornea's apex, offset plus radius, is where the lids'
sphere starts). The first glint (P1) shows the cornea's center, so a grid with
glints fits the cornea's offset in the eye in 3D, the glints at its targets by the law of
reflection (8.5.3, `eye_glint`). The cornea's radius follows the size: two lights' glints would
measure it (*not built*). Kappa, between the pupil's axis and the line of sight (5° nasal by
default), is a turn fixed in the eye: the eye is turned as Listing's law says for its line of sight,
then by its own torsion about it, and kappa takes its line of sight to its pupil's axis in every
position (`eye_orientation()`, `kappa_turn()`; back from the pupil's axis, `line_of_sight()`, exactly
in a few iterations). [D202](../decisions/202-the-eye-model-owns-its-shape.md), [D196](../decisions/196-kappa-a-turn-fixed-in-the.md) With P1 and P4 in the fit the
model's axis is the cornea's and lens's, which they follow, and the pupil sits off it by its decentration (a turn fixed in the eye, [P4-SPEC 9](P4-SPEC.md)): the angle fitted is then the line of
sight against that axis (alpha, in the literature's words), and kappa, against the pupil's axis, is that and the decentration together; the parameter is still called kappa. The eye is
in 3D, fixed in the head, seen through the rig's camera exactly ([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens)):
its pupil through the camera's pinhole, the camera moving around it as the head and the slip move
it. With the glints in the pipeline it reads the pupil-to-glint vector, the glint the nearest light's reflection
on the cornea, which follows the camera moving on the head. Every frame it gives the eye's orientation in the head frame
(`oi/eye/orientation`, a quaternion, and `oi/eye/angles`, its Fick angles and Listing torsion): one orientation, built from the
pupil's axis and the measured torsion in the camera's frame and turned into the head's (8.5.1),
gaze and the Fick torsion read from it; without torsion, Listing's law's in the head's frame. With
`follow_head` (on by default) each model moves with its globe as the head step and the slip say.
Its procedures:

- **One target** (`one_point`, the default): the default eye gives roughly right gaze from the
  start; one look at the center places each eye's center (its depth with its prior, moved by the
  iris's width when that clearly disagrees), keeping what a grid fitted (so it re-zeroes after the
  camera moved). Enough for many tasks, and the only calibration some setups can do.
- **A grid** (`grid`, 3 × 3 by default, at least 5 targets seen): the eye's center, its size, kappa
  and, with glints, the cornea, each with its prior (8.5.3; the camera's pose stays the rig's). Its
  error at the targets is the model's own, and what the model leaves stays its error: nothing hides it. After the
  fit, optionally (`second_stage`, off by default), a visible second stage: a ridge regression on what the model
  leaves, whose gaze is the eye's where it beats the model on targets left out, with the model's own given beside it and the record saying how it did
  (8.5.3). [D547](../decisions/547-the-eye-models-gaze-may-have-a-visible-ridge-second-stage.md), [D236](../decisions/236-a-grids-correction-deleted.md),
  [D227](../decisions/227-a-grids-correction-only-when-chosen.md)
- **By hand**, with no target ([8.8.1](#881-the-eye-model-placed-by-hand)).

**Targets are angles,** in the head frame, from the point between the eyes; each eye's fit uses its
own direction to them at `rig.screen.distance` (parallax, 8.12). *Not built:* targets
placed from the viewing model (a screen and the head's pose, so a webcam's subject may move; a
display's or scene camera's geometry; or angles directly: a laser grid).

**The point on the screen.** The eye model knows each eye's line of sight and the rig says where the
screen is, so the eye model's every-frame part also gives where the line meets the screen: each eye's
point (`oi/gaze/screen_point`) and both eyes' (`oi/gaze/conjugate_screen_point`, the mean of the two,
[20.3](#203-who-gives-what)), in mm from the screen's center, x right, y up. It is worked out in one
place for every calibration that gives a point (`GazeOnScreen`, `calibration.hpp`; the regressions
call the same, 8.6), in the calibration's every-frame part (`apply()`,
[25.5](#255-a-calibration-is-one-component)).
[D548](../decisions/548-an-estimator-is-a-whole-frame-stage-the-regression-moves-to-the-webcam-plugin.md)

- **The line** is the gaze the calibration gives, `oi/eye/angles`: a second stage that is kept
  (8.5.3) is in it, so the point and the angles are one gaze, never two. The model's own gaze
  (`oi/eye/model_angles`) has no point of its own.
- **From the eye's place** (8.12): where the head model has the eye (`oi/head/model`), else where a
  typical head's is; moved with the head this frame when the eye's camera is on the world, and by
  the slip, as for every reader of the eyes against the screen (8.12 part 4).
- **Turned by the head:** the screen is in the world, so the angles (in the head) are turned by the
  head's orientation, inside; no output is gaze in the world (8.11). A head step's orientation when
  the profile has one. With none, the head as the calibration found it (the head model's roll): the
  eye model's fit turns its targets into that head's axes, so its angles are in them. (A
  regression's angles are directions in the rig, as its targets were: with no head step its head is
  level.) On rendered eyes with the head rolled 3°, taking the head as level would put the point up
  to 5.5 mm off at 600 mm; with the head found, 2.0 mm, the gaze's own 0.19°
  (`tests/test_parallax.cpp`).
- **The screen** is flat, square to straight ahead, at `rig.screen.distance` (613.5 mm from the eyes'
  centers until one is typed: every rig has one). Its plane has no edge here: `rig.screen.width` and
  `.monitor` are for showing targets and are not read, so a gaze beyond the monitor's edge is still a
  point, beyond it.
- **Not measured** where the eye's angles are not, with their reason (no pupil, no model); where a
  head step is in the profile and doesn't measure the head this frame; and where the line doesn't
  reach the screen's plane (it points away from it). Both eyes' point has none on a frame that lost
  an eye (20.3).
- *Not built:* a display's or a scene camera's projection; a screen that is not square to straight
  ahead or not in the world (a headset's display), 8.12's *not covered*. Gaze in angles never
  depends on the screen.

**Torsion** needs the eye model: the iris pattern turns with the eye, but its image is also
distorted by the eye's rotation and the camera's projection, which the model undoes
([8.5.1](#851-torsion-from-the-iris-pattern)).

**Head-mounted and VR** uses the infrared set's eye stages. The cameras move with the head, so the
eye in the head frame is the result; the head in the world (walking, VR) comes from the headset
through `oi.head.sensor` (Varjo's source gives it, [9.1](#91-a-sources-own-outputs),
[VARJO-SPEC](VARJO-SPEC.md)), and the headset slipping is followed from the glints (`oi.head.slip`, the slip
estimator, 8.12). Headsets that give only their own gaze come in through a source that outputs
measures ([9](#9-frame-sources)). *Not built:* the head from an IMU ([15](#15-open-questions)); the
globe refitted slowly from the pupil's ellipses; a VR display (the viewing model, from the
application) or a scene camera (whose projection needs how far the subject looks); targets the
application leads, with gaze sent back fast for rendering, or markers seen by a scene camera.

#### 8.5.1 Torsion from the iris pattern

`oi.torsion.iris` (per view) measures torsion from the iris pattern against a reference. The method
grew from OpenIris's (Otero-Millan et al., 2015: the iris unwrapped around the pupil, corrected with
the eye model, cross-correlated with a reference), written fresh from this description rather than
ported: the old code is AGPL, Johns Hopkins' and UC Berkeley's
([SPEC 21](SPEC.md#21-compatibility-and-code)). On the ray-traced eyes, a median error of 0.02°
(95 % within 0.04°) with the eyes moving ±15°; 0.05° (0.21°) up to 30° off the camera's axis; 0.05°
(0.29°) with the lids over the iris; with the goggles slipped 2 mm and rolled 2°, 0.07° (0.16°);
rolled 8°, the camera's 0.05° (0.14°).
On the demo videos (a head roll, cameras still), through their eye models fitted by the iris
(8.8.4) on the iris's tissue, the two eyes agree within 0.27° (robust SD), both measured in 95 % of
the frames with the reference 1 target takes over the steadiest look (the video's frame 220 for both
eyes). [D221](../decisions/221-the-demo-videos-torsion-reference-the.md), [D233](../decisions/233-torsions-rings-on-the-iriss-tissue.md)

**Only with an eye model:** torsion is the eye's rotation about its line of sight, which only an eye
model says where it is. Without one, `oi/torsion/angle` isn't measured; the reference is set with
the eye model, by its procedures (below). [D228](../decisions/228-torsion-only-with-an-eye-model.md)

- **The pattern, every frame:** the iris on rings around the pupil (`rings`, 8) every degree
  (`step`), each ring the mean of circles across its band (up to 8), so every pixel of the band
  counts (`IrisPattern`). **On the iris's tissue:** from 15 % to 70 % of the way from the
  pupil's edge to the iris's root, Daugman's rubber sheet (1993), so a ring stays on the same tissue
  whatever the pupil's size. The pupil's edge is `oi/pupil/ellipse`'s longest half-axis, which the
  oblique view doesn't shorten; without it, no torsion. Both ends on the real
  iris's plane: the pupil's half-axis through the model's magnification, and toward the limbus (half
  the model's iris width, 8.13) through the same magnification: a fixed place on the tissue near
  the iris's root, which no image shows, the band chosen against it. On the ray-traced eyes,
  whose pupils change size, a median of 0.020°, and 0.020 to 0.026° with the pupil more than 1 mm
  off the reference's. The band keeps off both edges: the pupil's edge moves with every error in its
  size, and the limbus, the lids and lashes cover the outer iris. The sheet is linear: the iris
  stretches more near the pupil than near its root, which neither the demo (its pupil barely
  changes) nor the ray-traced eyes (drawn with the linear sheet) can test.
  [D233](../decisions/233-torsions-rings-on-the-iriss-tissue.md), [D245](../decisions/245-the-iris-as-it-looks-in.md)

  Through the eye model (fitted on the pupil, where the globe is now), the samples lie on the real
  iris's plane in the eye's own frame, the eye turned as Listing's law says for its pupil's axis
  (kappa fixed in it), seen through its cornea (`eye_optics.cpp`): one refracting surface, the
  cornea's front surface (a conic of vertex radius `rc`, `Q` −0.26, [D619](decisions/619-the-corneas-and-the-lenss-surfaces-are-conics-with-the-human-eyes-constants-none-of-them-fitted.md)) with the keratometric index 1.3375, the pupil's axis where the camera's ray bent
  by it meets the real pupil, and the real pupil's plane where the cornea shows it at the entrance
  pupil looking straight on (9.84 mm from the center for Le Grand's 10.4, magnified 1.13: no new
  number), where each ring shows worked out on a grid of radii and angles and interpolated between.
  So the eye's rotation, the oblique view and the cornea's bending are undone (the iris's distortion
  a simple cornea predicts, once and twice around, 1.7° at 30° on goggles, isn't left to the
  wedges): the torsion is the eye's own, its deviation from Listing's law about the line of sight
  (the turn found about the pupil's axis, carried to the line of sight exactly), written
  clockwise as the subject sees, as `oi/torsion/angle` is defined, the iris as wide as the model was made with
  (8.13). [D229](../decisions/229-torsion-through-the-cornea-the-eye.md)

  **It is the camera's:** the model is there to undo the distortion, not for the eye's pose. The
  model is placed where the eye is now (the head, the slip), so the image is sampled where the iris
  is, but the Fick angles are read in the camera's frame: the head's as it stood against the camera
  at the calibration (the eye's axes turned back by `GlobeInView::camera_turn`, how the camera has
  turned in the head's frame since). The eye's torsion in the head is `oi/eye/angles`'s
  `t`, the third angle of `oi/eye/orientation`: `oi.gaze.eye_model`'s every-frame step builds the eye's orientation in the camera's
  frame (its line of sight turned back there, and the torsion), turns it by the same rotation into
  the head's, and reads the Fick angles there (`torsion_in_head()`): exact for any gaze and any
  turn. On the rendered goggles slipped 2 mm and rolled 2°: a median error of 0.17° (95 % within
  0.24°); rolled 8°, the eyes up to 40° off center: the camera's 0.07° (0.48°), the head's 0.33°
  (0.71°), most of it what `oi.head.slip` makes of the roll (about 7.65° of 8°).
  [D197](../decisions/197-torsion-is-the-cameras-the-calibration.md)
- **Masked:** outside the image, glints (their radius plus 2 px), lashes (dark), each ring's
  outliers (the lids: beyond 3.5 robust deviations). **Filtered:** each ring minus its moving average
  over 30°, divided by its spread (median absolute value) and clipped at 1.5: without the clip a few
  strong edges (a lid, a lash, a reflection) outvote the faint texture.
  [D131](../decisions/131-torsion-reworked-after-its-first-run.md)
- **Torsion:** first the whole iris, the shift within `max_torsion` (±25°: the camera's torsion, so
  it covers the head's roll before a camera on the world too) that best matches the
  reference by normalized cross-correlation; quality, its peak (0 to 1); `failed` below
  `min_quality` (0.3), under 30 % of the samples valid, or the peak at an end of the range;
  `not_measured` without a reference. Then 12 wedges of 30°, each one's peak within 6° of the whole
  iris's: a window, not a limit on torsion. A wedge is a twelfth of the pattern, so its own
  correlation has spurious peaks far off; near the whole iris's peak is where its share of the
  distortion (a degree or two) can put it. A wedge's shift is the torsion plus a distortion smooth
  around the iris (once around from the pupil off the iris's center, twice from the oblique view
  and the cornea) plus its own errors. A robust fit of s(θ) = τ + a₁ cos θ + b₁ sin θ + a₂ cos 2θ +
  b₂ sin 2θ gives τ: each wedge weighed by its peak's height times sharpness, the harmonics held
  near zero (a ridge, 0.1) where the wedges can't tell them from τ, wedges beyond 1.5° weighed down
  (Huber); repeated once with each peak sought near the fit. Too few wedges: the whole iris's shift.
  [D131](../decisions/131-torsion-reworked-after-its-first-run.md), [D197](../decisions/197-torsion-is-the-cameras-the-calibration.md)

  **The distortion terms are reported** (`IrisPattern::distortion()`, deg): with the cornea
  modeled, they are what the eye model doesn't account for, not a correction instead of it. On the
  ray-traced eyes about 0.05°, and fitting them or not changes nothing; on the demo videos, through
  their eye models fitted on these rings (8.8.4) and against their reference's frames, a median
  size of 0.61° once around and 0.40° twice around in the left eye, 0.38° and 0.32° in the right,
  and dropping them makes the eyes agree worse. Once around is this frame's rings' center against
  the reference's, relative to the iris (a pupil off the iris's center alike in every frame doesn't
  show: the reference has it too). The left demo eye's is steady, and it is the reference frame's
  own: against references from frames 190 to 200 it is about −0.5° (horizontal), shrinking through
  the steady look (about −0.2° from 230 to 240), and from anywhere else in the recording it falls to
  the frames' own noise, a median size of about 0.3 to 0.4°. About 0.02 mm on the iris, a fraction
  of a pixel: a reference from one frame carries its pupil center's error into every frame's
  once-around term, fitted out of the torsion but not out of the whole iris's correlation.
  [D233](../decisions/233-torsions-rings-on-the-iriss-tissue.md)

  It draws nothing on the eye: the eye model's grids turn with the torsion; the ring and the wedges'
  weights are in an output of their own, `oi/torsion/rings` ([10](#10-what-every-component-can-declare),
  [25.8](#258-not-built-and-open)).
  [D235](../decisions/235-the-eye-models-overlay-is-the.md)

  Its **debug images** (10, in debug mode): the iris now in gray (each ring's gray levels as read,
  before filtering: `IrisPattern::read`'s `gray`, drawn from its darkest to its brightest), the iris
  now as compared (the filtered pattern) and the reference's pattern, rings × angles in the iris's
  true proportions at the band's middle, so torsion is a sideways shift between the last two and
  what the eye model misses is features that don't line up the same way all around.
  [D234](../decisions/234-debug-images-and-debug-mode.md)
- **The reference** (`oi/torsion/reference`, per eye, torsion's own model with its own
  memory): one frame's iris, its raw crop (a square 1.3 iris radii across: `image`, its `roi`
  and `pixels`) with the pupil and the glints' masks, and its pattern read on it through the eye
  model fitted with it, so the step needn't read it again. **The 3D eye model's procedures set
  it**, with the eye model, each from its own frame: *Calibrate by hand*, the frame held; *From eye
  movements*, its reference moment; a grid, the frame at the center target where both pupils are
  steadiest and roundest (`steadiest_at_center`); *Drift correction* the same, but only when none is
  in effect or its switch says so (*Also set the torsion reference*,
  `calibration.gaze.eye_model.torsion_with_one_target`, off; shown on and locked while none is in
  effect; off, the reference in effect stays, and a 1 target is the drift check). Its `by` and
  `fitted_at` are the eye model's. [D244](../decisions/244-the-torsion-reference-from-the-3d.md)

  The torsion step measures against the stored pattern
  while the eye model it was read through is in effect (the same `fitted_at` and `by`, rings and
  step); otherwise it reads the crop again through the eye model in effect, once, kept in its own
  memory. **A limit:** torsion is zero at the reference's moment, while a grid's kappa is fitted at
  the targets' mean torsion; where the two differ, gaze turns kappa by the difference. With the
  rendered eye's torsion swinging ±2° through the grid, gaze after the head moved is 0.50° off
  (median, each frame's worse eye) against 0.42° with no torsion measured; with its torsion held
  while calibrated, 0.33° (the pupil-to-glint vector 0.08°, against 0.29°): tests/test_slip.cpp.
  Fitting kappa at the reference's torsion would remove it (open). Its model holds the crop and
  the pattern, in the model. The *Torsion video* profile loads the videos' eye models, then 1 target
  (`JorgeEyeModels.json`, then `JorgeOneTarget.json`, made by the tests tagged `[.sample-eye-models]`
  and `[.demo-calibration]`): frames 190 to 240, the steadiest look, the subject looking at the
  center throughout (one target over a stretch of a file, [SPEC 16.9](SPEC.md#169-reprocessing-what-plays-from-the-playback-bar)),
  the switch on, so torsion is measured from the first frame.
  [D221](../decisions/221-the-demo-videos-torsion-reference-the.md)
- **Cost:** up to 8 × 360 × 8 samples and 51 shifts a frame and view (±25° at 1°); about 0.15 ms on
  the demo videos measured with 31 (±15°): the correlation's share grows by about two thirds. Through
  the cornea, a read of the rendered eyes' iris (larger in the image) takes 0.77 ms.

**Compression costs torsion:** each eye's frame-to-frame noise is 0.15° on uncompressed
recordings, 0.19° at CRF 12, 0.27° at CRF 18 (OpenIris 2's MP4 default,
[SPEC 15.4](SPEC.md#154-video)), 0.42° with B-frames; `.oivid` and FFV1 are lossless. Against
OpenIris 1's method on the same recordings it jitters half as much while fixating, and its eyes
agree twice as well.

**Open questions:** the iris's stretch with the pupil beyond the linear sheet, on recordings whose
pupil changes size; a reference from more than one frame, so that no one frame's pupil center is in
every frame's once-around term; the wedges' jitter on a soft iris; torsion from a pupil–glint
model; the lids from the eyelids step ([24](#24-infrared-eyelids-the-first-step-that-reads-over-time)).

#### 8.5.2 Raw torsion and torsion in 3D

- **Raw torsion** (`oi.torsion.iris`, `oi/torsion/angle`): the iris read on the eye through the eye
  model, the eye's own twist beyond Listing's law about its line of sight, in the camera's frame,
  positive clockwise as the subject sees. Not measured without an eye model. [D228](../decisions/228-torsion-only-with-an-eye-model.md)
- **Torsion in 3D** (`oi.gaze.eye_model`, `oi/eye/orientation` and its angles `oi/eye/angles`): the eye's orientation in the
  head, Listing's law for its line of sight and the raw torsion, its third angle (`t`) the torsion, and the part Listing's law
  doesn't explain `listing_torsion`; both are NaN without the torsion step, the quaternion keeping Listing's law's orientation.

In the Monitor, *Torsion* is a panel kind like *Eye horizontal*: the torsion about the line of
sight in degrees, each eye, the third Fick angle of the eye orientation (`oi/eye/angles`). The raw angle is a panel of its own (*Any
measure*, `oi/torsion/angle`), named *Raw torsion*. [D143](../decisions/143-separate-torsion-and-raw-torsion-panels.md)

A reference away from primary position is discounted by Listing's law: read on the eye with
Listing's law's turn undone, a reference's torsion is what Listing's law gives at its gaze by
construction. *Not tested yet:* a reference taken looking 15° aside and up against the rendered
eyes' truth. [D144](../decisions/144-reference-away-from-primary-is-discounted.md)

**The cornea's distortion, from the eye model:** the iris is read through the model's cornea
(8.5.1), where it shows worked out each frame on a grid, so the wedges' distortion once and twice
around is what the model's cornea doesn't account for, held near zero. *Not built:* gaze's pupil
through the cornea (the model's pupil is the entrance pupil, straight through the pinhole: 0.24° off
the true axis at 20°, 0.63° at 30° on goggles, for a simple cornea).
[D229](../decisions/229-torsion-through-the-cornea-the-eye.md)

#### 8.5.3 The eye model in 3D, through the camera's lens

The eye model is the eye fixed in the head and the camera moving around it, with the camera's
intrinsic and extrinsic matrices. [D205](../decisions/205-the-eye-model-in-3d-through.md)

**The model, per eye** (`oi/eye/model`): the eye fixed in the head, the camera moving around it.
- **The eye:** its center of rotation (mm, the rig's frame, the head as the calibration found it);
  its shape (8.5: the pupil's distance, the cornea's center and radius); kappa (a turn fixed in the
  eye); turned as Listing's law says about the head's forward axis (primary position). [D196](../decisions/196-kappa-a-turn-fixed-in-the.md)
- **The camera, as the model has it:** the rig's camera (its pose and its lens, `Camera`,
  `geometry.hpp`) in the head's frame as the calibration found it, with what the calibration
  corrected: a by-hand zero's turn of its axis; the lens's center when the rig doesn't give the
  sensor's size.
- **Through it, exactly:** a line of sight gives the eye's orientation, its pupil's axis (kappa), the
  pupil (the entrance pupil, on its sphere) and where the camera's pinhole shows it; back, the
  camera's ray through the pupil seen meets the pupil's sphere, which gives the pupil's axis and the
  line of sight. The pupil seen through the cornea away from the axis isn't modelled: it stays in the
  model's error (about 0.1° to 0.2° on the rendered eyes within ±10°, 0.23° to 20°).
- **The pupil's size:** the pupil's
  center shifts in the iris's plane as the pupil opens and closes (the pupil-size artefact, Hooge et al. 2021), **`PupilSizeTerm`** (`Eye3D::pupil_size`, `pupil_size` in the
  eye's record): by `(shift + slope · g) (d − reference)` mm in the eye's own frame (right and up as the subject sees; it turns with the eye), `d` the pupil's apparent diameter
  (mm, its pixels times the rig's size of one at the eye, moved with the head as `GlobeInView` says), `g` the pupil's axis off the direction to the camera (degrees along the
  camera's right and down: the paper's artefact falls with that angle, monotonically over −12° to 12° in all four participants). Six numbers per eye, linear in the pupil's
  size (the paper fits lines, over about 3 to 4.5 mm in its figures), zero at `reference_mm`, the median size of the calibration, so the eye's
  offsets are where they were at that size. Through the camera `eye_project(…, diameter_mm, …)` adds the shift to the pupil's point; back, `eye_pupil_axis(…, diameter_mm, …)` and
  `eye_pupil_without_shift` take it off the pupil seen (it depends on the gaze, so it is solved with the gaze). Gaze from the pupil, and the pupil of the pupil-to-glint vector, take it;
  P1 and P4 do not have it, nor does anything that reads the pupil only to look somewhere (the glint search, the eyelids, the overlay). **Fitted only when the run
  moved the pupil's size**: a calibration whose pupil's 5th to 95th percentile covered at least `kMinPupilRangeMm` (1 mm: the background varying, 8.4) gives each target as three
  observations, the medians of its frames with the smaller, middle and larger pupils (each a third of the target's weight, so a target counts once), and the six
  parameters join the joint fit with a ridge toward none (widths 0.1 mm per mm for the shift, the paper's biggest slope at the camera's axis of 0.67°/mm over about 10 mm of the
  pupil's distance; 0.005 mm per mm per degree for the slope); the record's `priors` say each one's value, spread and the data's share, and `fitted` lists `pupil_size` when the
  data gave more than half of the shift. A run at one size leaves the term out of the model, and the pupil's size is not used. A drift correction keeps it. The model's error at
  the targets is the targets' (each counts once). **Not yet:** the rendered eyes do not decenter the pupil, so only the model's own forward test and a grid on its synthetic
  eyes check it; real recordings with a varying background have not been fitted. [D284](../decisions/284-the-pupils-size-is-a-term.md)
- **The second stage** (`second_stage`: `off` by default, `linear` or `quadratic`; the eye model's, with P4 or without): after a grid has
  fitted the model, an optional ridge regression, per eye, on what the model leaves at the targets. The model stays what it is, fixed physics fitted as well as it
  can be, and its own gaze is given; this is a separate, labelled step, never a correction nobody sees. [D547](../decisions/547-the-eye-models-gaze-may-have-a-visible-ridge-second-stage.md)
  - **What is regressed.** The residual, the eye's own direction to each target (Fick angles in the head's axes) less the model's own h and v there, on **the model's own h
    and v of that eye alone**: linear (h, v) or quadratic (h, v, h·v, h², v²: the crossed term is the quadratic's), each over 20°. No other input: not the pupil's size (the model has its own
    term for it, above, so the stage never sees it), not the head's position, not the other eye. **Every term is shrunk toward no correction:** a ridge with no
    free constant, since an offset is the zero's and drift correction's job. The penalty λ (`second_stage_lambda`; 0: chosen) is chosen by leaving each target out (the observations a run that
    moved the pupil's size gave a target leave together), among values from none to so strong that the correction vanishes, so residuals with no signal in them
    choose a correction near nothing. Only with more targets than terms (a quadratic's five): otherwise it is not fitted, and the record says why. The ridge is the shared one of 8.6 (`regression.hpp`).
  - **Kept for an eye only if it beats the model on the targets left out.** The penalty alone does not keep a ridge from fitting noise on nine targets, so the stage's error on the targets left out (below)
    must be at least a tenth below the model's own (`kKeepMargin`); otherwise that eye's gaze is the model's own, `applied` is false, and the record says why and keeps the numbers of what was fitted.
  - **Scored on targets left out.** For each target: fitted on the others, λ chosen among them, then its residual predicted: the stage's error on a target it did not see,
    kept beside the model's own and the stage's error on the targets it was fitted on. The model was fitted on every target, so this is the stage's error given that model,
    not the model refitted without the target.
  - **Applied on every frame**, live, in a recording's replay and from a calibration record alike: the map at the model's own h and v is added to the line of sight, the eye's deviation from Listing's law kept at the new line. `oi/eye/orientation` and `oi/eye/angles` are then the gaze
    with the stage, and `oi/eye/model_angles` (h, v) is the model's own, always given (the same as the eye's without a stage, or for an eye it was not fitted or not kept for), so both are
    in the data. The torsion is not corrected. The head's position is not an input.
  - **Beyond the range.** The map's inputs are held at what the targets covered (the model's own h and v at them): beyond, the correction is its value at the
    edge, so it never extrapolates and never steps; it is continuous across the edge, its slope only changing there. A frame more than 1° beyond the targets' range is outside
    by the readers' rule (8.8), stage or no stage.
  - **Said.** Each eye's values in the record hold `second_stage`: the order, the penalty (and whether it was typed), the terms and their coefficients, the range, per target
    the residual before, after (fitted) and on the target left out, the correction there, the largest correction anywhere in the range and whether it is large
    (`second_stage_large`, 1° by default: *the model is wrong here*, said only of a stage that is kept); `applied: false` with `why` and, when it was fitted and not kept, its numbers. The fit's message, the log and *Models in effect* say it. One target keeps it with
    the range; a placement by hand or from movements makes a new eye model and drops it.
  - **What it can and cannot do.** It removes a smooth, systematic error the model leaves across the range the grid covered. It does not find what the model is missing (the residuals
    suggest it), it says nothing beyond that range, it does not follow the head, and nine targets tell a quadratic's six numbers only so well: the error on targets left out is the number
    to read, not the error on the targets it was fitted on. Measured (`tests/test_eye_model.cpp`): on synthetic eyes whose pupil a smooth displacement the model has no term for moves, the model's
    0.58° at the targets is 0.03° on targets left out, and the stage is kept; on the rendered eyes, where what the model leaves (0.1°, noise and refraction) is not a smooth map of the gaze that nine targets
    can tell, the penalty alone fitted noise in about half the runs (0.19° to 0.34° between the targets), and with the keep rule 2 of 56 eye-fits were kept (error on targets left out 0.77 and 0.71 of the model's), one of them making
    the gaze between the targets worse (0.095° to 0.212°). A tenth better on nine targets is passed by chance in a few percent of fits on noise; the error on targets left out is the number to read.
- **Every frame:** the camera where the head step and the slip put it in the head's frame (what
  `GlobeOf` works out), the eye where it was: no adjustments in the image.
- **On the image:** its overlay is the model itself, an **eye** mark ([10](#10-what-every-component-can-declare)),
  never data. Nothing of it is in the sample: the interface works it out where it draws
  the frame, from what's already there (`EyeModelOnImage`), the eye model in effect, placed as the
  head and the slip put it when the step follows them (`follow_head`: `GlobeOf` with the head and
  the slip read by name, `head_now`, as the step's own `place_eyes`), turned as
  `oi/eye/orientation` says (the gaze given, the measured torsion included), on the view its gaze is from (`eye_in_image`). It reads as the model's parts in 3D, in fine lines
  with no shadow, clipped to the image in the eye views:
  - the globe's sphere: its outline (where the camera's rays graze the sclera's sphere) and a
    grid fixed in the eye, meridians and parallels every 15° about the pupil's axis from the
    limbus back, where they face the camera, so it bends as the eye turns and turns with its
    torsion (`sphere_grid`);
  - the cornea: the same grid on its cap, its sphere's part outside the globe's, from its apex to
    the limbus, twice as sparse so each of its meridians goes on from every other one of the
    globe's, in dots; the limbus, where the two spheres meet, is the
    iris's edge (below);
  - the iris: its edge as it shows, the limbus, white to white:
    where the cornea meets the sclera, on the cornea's outer surface, so seen straight, the circle's
    exact ellipse through the camera (`limbus_in_image`), what a photo shows as the iris's edge, what
    the calibrations find and Calibrate by hand's circle matches (8.13). On the rendered eyes it is their limbus within 0.003 % in width and
    0.001 px at every gaze within ±20°. The arcs seen in a line, the rest in faint dots: the part the
    globe turns away from the camera (none until the eye is about 59° from it, the limbus 31° off the
    pupil's axis). [D245](../decisions/245-the-iris-as-it-looks-in.md)

  - the pupil's axis, a line from the pupil (the model's entrance pupil) to the cornea's apex, both
    on it in 3D: a point when the eye faces the
    camera, longer the more it turns away (the apex 3.1 mm in front of the pupil in the default
    eye).

  No center is drawn. Through a pinhole a
  circle in 3D shows exactly as an ellipse (`circle_in_image`), and a sphere's outline is such a
  circle (`sphere_in_image`). The iris costs about 20 µs per eye each time it's drawn (its
  refraction), only where an interface shows the eye. Where the drawn iris sits off the iris, the
  model is off: its place, its size, or the subject's iris width. Only on that view: another camera
  of the same eye shows none. [D235](../decisions/235-the-eye-models-overlay-is-the.md), [D230](../decisions/230-the-eye-model-on-the-image.md)
- **Glints** (when the pipeline connects them; an eye's glints are those of the rig's lights that reach it, below): the first glint is the nearest light's reflection on the cornea by
  the law of reflection (the rig's lights; none: a light at the camera), and gaze is the eye's
  orientation whose pupil and glint show the vector seen, solved each frame. The cornea is its
  sphere out to the limbus: a reflection whose normal is farther from the axis than the iris's edge
  (`cornea_cap_rad`: the cornea's normal where it is as wide as the iris, from the eye's shape and its iris's width, 44.5° for the default eye) is none.
  That limit is for tracking (gaze from the vector, the glint and P1 predictions); the fit predicts
  the reflection on the cornea without it, and leaves a glint it can't explain to the
  outlier rules below. [D281](../decisions/281-the-corneas-cap-is-for-tracking.md)

![The eye model: its parts and their numbers from above, and drawn over a rendered eye through the camera](../images/eye-model.svg)

*The eye model, drawn by `openiris2-render --eye-model-figure docs/images/eye-model.svg`
from the code's own numbers (`EyeShape`, `eye_outline`, `cornea_cap_rad`, `typical_corners`, the
typical kappa; run it again when they change). **A:** the default right eye from above: the center
of rotation, the pupil's sphere and the entrance pupil on it, the cornea's sphere and its cap out to
the limbus, the iris's width and the globe through it, kappa between the pupil's axis and the line
of sight, the lids' sphere and the typical corners. **B:** a ray-traced rendered eye (Le Grand's
full eye, the cornea refracting) with the default eye model at its center drawn over it through the
same camera (`Camera::project`, `eye_project`, `eye_glint`), and how far apart they are. Gaze
doesn't trace the cornea's refraction yet: it puts the pupil at the entrance pupil, straight through
the pinhole, so the pupil seen through the cornea off its axis is the gap between its pupil and the
rendered one. Torsion reads the iris through the model's cornea (8.5.1). The corners differ by the lids' spheres: the
rendered lids' is 13.8 mm, the model's the apex's.*

**The fit: each parameter with a prior** (maximum a posteriori): a mean and a width; width 0 holds
it, no width leaves it to the data alone.

The data: the pupil at each target (0.25° each, in px at the eye's gain), and the iris's width in
the image when a step gives it, against the subject's iris width (8.13; its spread, 0.4 mm). **The
size and the depth trade off** wherever the camera is far: the image shows their ratio; the
perspective (the eye's depth against the camera's distance) and the iris's width tell them apart,
the more the nearer the camera. Each parameter's report: its value, its prior, its spread after the
fit, and how much of it the data gave (1 − the spread after over the spread before); `fitted` lists
those the data gave more than half of.

The fit and the gaze go through the lens, on the pupil and on the pupil-to-glint vector (gaze from
the vector solved each frame, Newton's method from the pupil's own axis). The glints count on the
vector, and in a grid for the cornea; when the rig doesn't give its lights, a light at the camera is
taken and the glints' offset from it fitted (`glint_offset_px`), so only how they move counts. When
the rig doesn't give the camera (its sensor's size, as for videos of unknown setups), its lens is
the model's own: its focal length fitted with the depth where the rig's distances put it, its
center in a grid. Placed by hand, the eye is on the camera's ray through the center placed, where
the globe's size and the rig's distance agree; the zero turns the camera's direction as seen from
the eye, its roll kept.

**The eye as a scale and fractions of it.** Each prior is a mean and a width (a normal near
its mean, Student's t's tail, 4 degrees of freedom), and the eye's parts are in units of its radius `R`, so a bigger eye has
a bigger cornea and the covariance is in `R`, not in independent widths in mm:

| Parameter (per eye) | Prior mean | Width |
|---|---|---|
| The eyeball's radius `R`, the scale (mm) | the population's: 11.8 mm for an adult human, half the axial length of 23.6 mm (not the 13.5 mm from the center of rotation to the apex) | a fraction of its mean |
| The pupil's distance from the center `B` | a fraction of `R` (0.80 for the human: 9.45 mm, the vertical reach) | a fraction of `R` |
| The cornea's center from `B` | a fraction of `R` (0.40: 4.7 mm) | a fraction of `R`; it moves only when the glints show it |
| The cornea's radius | a fraction of `R` (0.65: 7.8 mm) | held until the glints measure it |
| Kappa, horizontal and vertical | 5° nasal, 0 (the population's) | degrees |
| The pupil's decentration, nasal and above (P4 in the fit; [P4-SPEC 9](P4-SPEC.md)) | the prior's mean, the population's (2°, 3.5°); held at 0 without P4 | degrees, 3 |
| The vertical-to-horizontal reach ratio `ρ` (below): how much smaller a turn up shows than the same turn aside | the population's (0.82, [docs/eye-population.md](../eye-population.md)) | 0.10, absolute: a ratio, so no fraction of `R` |

The image gives combinations (the pupil's distance from the center sets the gain: its pixels per
degree), and the fractions' widths split each between `R` and the fraction, so what the data can't
tell apart is decided by what the population says is likely, in one place. The iris isn't fitted. [D271](../decisions/271-the-eyes-priors-as-ratios-the.md)

**The eye's two centers.** With one center the eye is a sphere: the pupil is `center + pupil_distance × axis`,
so the same excursion in the image for the same angle up as aside (to the camera's perspective).
An eye turns about two axes, and they needn't meet: Fick's gimbal turns it about a vertical axis
fixed in the head (through `A`), then about a horizontal axis it carries (through `B`), `B` in front of `A`
by `d` along the line of sight at the primary position. With `B` the eye's center (the globe's)
and `s` the pupil's distance from it:
- the pupil's position is `B(ψ) + s · axis`, with `B(ψ) = A + d · (cos ψ, sin ψ, 0)`, ψ the azimuth of the
  pupil's axis: **the whole eye, the globe and the cornea with the pupil, moves `d · sin ψ` sideways**
  as it turns aside (0.34 mm at 20° for 1 mm), and does not move for a turn up or down;
- the pupil's reach is `s + d` aside (its circle about `A`) and `s` up and down (its circle about
  `B`), so the **vertical-to-horizontal ratio** `s / (s + d)`: for `d` = 1 mm and `s` = 10.4 mm, 20° up
  is 3.56 mm of the pupil's motion and 20° aside 3.90 mm, 0.91 of it (the human's measured centers give about 0.82, 2 mm apart);
- `ρ` = 1 is one center, a sphere. **The parameter is the ratio** `ρ = s / (s + d)`: with no
  unit it needs no `R`, its prior is its own, and `d = s (1/ρ − 1)` follows (mm, shown read-only). [D256](../decisions/256-two-centers-as-one-reach-ratio.md)

**The whole body moves with the gaze.** The globe's center is a function of where the
eye looks, here sideways for a turn aside and not at all for a turn up or down. [D257](../decisions/257-whole-body-moves-with-the-gaze.md)

- **The kinematics in one place.** `Eye3D::center` is `rest_center` (where the eye is in the head
  at the primary position: placement, the head model, the lids, the depth prior), and the eye's parts
  take their place from the gaze: `eye_center_at(eye, axis)` (the globe's center) and
  `eye_on_axis(eye, axis, mm)` (`eye_center_at(eye, axis) + mm × axis`: the pupil, the cornea's center
  and apex, the limbus; free functions, as `eye_project` is). Each reader's point is **attached to
  the eye** (it turns with the gaze: the pupil, the cornea, the limbus and the iris's plane, the
  globe's outline and grids, the glints) or **to the head** (it doesn't: the lids, the eye's place, the
  head model, the slip's reference). `ρ` = 1 makes the two the same.
- **The inverse** (`eye_pupil_axis`: the gaze from a pupil seen): the pupil's ellipsoid in closed form
  as the first guess (the camera's ray against it, kappa 0), then Newton on the line of sight: the forward,
  line to pixel, is explicit (`eye_center_for_line`, the pupil's axis, the shift: no inner iteration), so four or five steps
  settle it, about 2 µs. There is no closed form once the center slides and the pupil is decentered (the pupil is on no quadric: at worst a quartic in
  the half-angles); on a globe that stays put (ρ = 1) the pupil is on a sphere about the center and the inverse is closed (the ray against the sphere, then the
  eye's turn from two angles), which is not built: the human eye (ρ = 0.82) has no such globe. The forward and the inverse agree to 1e-9° over 200 random gazes
  (ρ = 0.8, with kappa, in both mirror modes). A head-fixed sphere (the lids') takes `rest_center`.
- **One law for the truth and the model:** the rendered eye (`rendered_eye.cpp`,
  `RenderedEyeParams::reach_ratio`, the source setting `reach_ratio`) and the synthetic sources move
  their eye by the same function: the globe's center follows the horizontal part of its visual axis,
  the camera, the lights and the lids staying in the head. So a subject drawn with
  `ρ` < 1 is the test of the fit's `ρ`, and the glints it renders are the test of the cornea's move.
  Against the rendered eye the eye model with the same ratio puts the pupil within 3 px and its axis
  back within 0.9°.
- **The slip.** The eye's center seen in the image (inside `oi.head.slip`; `oi.eye.center`) is the rest center plus
  what the gaze moves it: a turn aside reads as slip, up to `d · sin ψ` (0.34 mm at 20°, about
  15 px at the default camera); with the law in the model, the slip step takes it out.

**The law: the globe's center follows the horizontal part of the gaze.** The orientation is Listing's
(`eye_orientation`: Listing's turn from the primary position, and the torsion about the line of sight);
the translation is a function of the gaze `g` (a unit vector in the head's axes, `e_x` the
primary position) and nothing else, no angles in a chain, no order, no history:

`center_at(g) = rest_center + d · P_h (g − e_x)`, `d = s (1/ρ − 1)`, `P_h` the projection on the horizontal plane (x, y).

The gaze `g` is **the visual axis**: the line of sight at zero torsion, found from the pupil's axis
through kappa (`line_of_sight`, the move kept for the last gaze), so at the primary position the
globe is at rest even with kappa, and the pupil and the cornea's apex, on the pupil's axis, are points
of the body. [D263](../decisions/263-kinematics-about-the-visual-axis.md)

So, with no kappa, the pupil is `rest_center + (s I + d P_h) g − d P_h e_x`: **an ellipsoid** about `rest_center − d e_x` with
semi-axes (`s / ρ`, `s / ρ`, `s`), the pupil's reach `s / ρ` aside and `s` up and down, and the vertical to
horizontal ratio `ρ`. `ρ` = 1 is a sphere. Sideways for a turn aside, `d · g_y`; the
vertical part of a turn moves the globe's center by nothing but the depth of `d (g_x − 1)`. An oblique
turn needs no rule: the law is linear in `g`.

Neither the Fick chain nor the Helmholtz chain is the kinematics (descriptions, not laws here): the
Fick puts the globe's translation sideways where the Helmholtz puts it vertically, and the pupil
can't tell them apart, so there is **no second parameter** for the difference.
[D258](../decisions/258-globe-center-follows-the-horizontal-gaze.md)

**Inverse kinematics of a target.** The forward law gives the pose (orientation and position) for a gaze;
what a calibration needs is the gaze that points the visual axis at a target: the direction from the eye to
the target is the line of sight; Listing's turn and kappa give the pupil's axis `g` (`pupil_axis_of`);
`center_at(g)` gives where the eye is, hence the direction to the target from there, which moves the line of
sight by about `d · g_y` over the target's distance (0.03° for 0.34 mm at 600 mm): one more pass of the same
two steps. The camera's side is the same law the other way: the pupil seen, the ellipsoid's point, `g`.

The data tell `ρ` from the targets' extents, up against aside: independent of the depth and the scale, so it
is fitted with the depth held. With only a row of targets aside it can't be told, and stays the
population's (or the model in effect's).


*Who absorbs what:* the ratio is a catch-all. It holds what makes a vertical turn show less than a
horizontal one, whatever it is: two centers a mm or so apart (as the reports of separate horizontal
and vertical centers have it; **no source checked**), the camera's elevation if the rig has it wrong
(the foreshortening), a pixel that isn't square, the upper lid pulling the pupil's centroid. It is
reported as the ratio read from the data, not as anatomy; the rendered eyes (one center) give 1.

**Where the eyes are: the head with every dimension, and the eyes' distance.** The two eyes'
centers are six numbers; the images show four of them, each eye's left and up. Depth trades with
the size (the image fixes their ratio), the head turned about the line
through both eyes (its pitch) moves neither, and its yaw is only the eyes' depths differing.

The head is a pose, **all six dimensions**: its position (x forward, y right, z down, mm) and its
orientation (yaw, pitch, roll, deg, as a camera's, SPEC 9.3) about the point between the eyes, as a
**deviation from where the head step puts it** (the rig's head when there is none). Each dimension
is a parameter with a prior mean 0 and a **width, which says whether it is fitted: width 0 holds it**
(what `fit_with_priors` does), so no dimension is special-cased. The defaults are the ones the images can
tell: position widths **[0, a, b]** (depth held, left and up free) and orientation widths **[0, 0, c]**
(only the roll free). A setup that can tell the depth (and the yaw) apart, with several cameras or
lights, gives them a width above 0. A dimension given a width the data can't use stays at
the prior mean and the report says so (`from_data` 0: the fit says it is as unknown as before). [D259](../decisions/259-head-pose-in-six-dimensions-with-widths.md)

The eyes' distance is the eyes' own, not the head's: the distance between the centers of the
eyeballs, prior a multiple of `R` from the population (5.34 for the human: 63 mm, ANSUR II's 63.3 ± 3.6). Each
eye's center is the head's pose applied to (0, ±eyes' distance / 2, 0). Both eyes are fitted together. [D260](../decisions/260-eyes-distance-is-a-multiple-of-r.md)

**A width is how far the head may be from where the rig puts it, ±** (the prior's standard deviation
about 0; the fit moves a dimension that far for the data's sake before the prior pushes back, and
beyond that the t's tail gives way to clear data). **The widths are the setup's, not the subject's** (a chin rest holds the head to a couple of mm, a
headset to ten, a desk tracker less): six settings in the rig, one row like a camera's pose
(UI-SPEC 13.3), `rig.head_tolerance.x`, `.y`, `.z` (mm) and `.yaw`, `.pitch`, `.roll` (deg)
**[open: names]**. Defaults: left and up 10 mm, roll 5° **[open]**, the others 0. [D264](../decisions/264-head-tolerances-in-the-rig-settings.md)

*What the held dimensions leave in the answer, said where it's reported (no corrections kept out of
sight):*
- **A head turned against the rig is in kappa** while its yaw and pitch widths are 0. They don't
  move the eyes in the image, but they turn each target's direction in the head: the fit takes them
  into horizontal and vertical kappa, which then hold them as well.
- **The rig's depth error is in `R`** while the depth's width is 0. To first order `R` follows the
  distance (the image fixes the gain), so a 4 % error in the rig's depth is a 4 % error in the
  radius; gaze angles hold. The fit reports `R` against the population's and says it assumes the
  rig's depth.
- **`R` is each eye's own, not shared,** while the depth and the yaw are held: a head yawed 10° puts
  the eyes about ±5.5 mm in depth apart, which one shared `R` could not fit; the two radii differing
  says so. With the depth and the yaw fitted (more cameras or lights) `R` can be shared.
- **One eye seen** (20.4): the eyes' distance with `left`, and `roll` with `up`, can't be told apart
  from one eye's two numbers; the priors decide, and the unseen eye keeps the head model in effect's.

**Relative angles survive wrong absolutes.** How far an
eye turned between two targets comes from the data, the pupil's pixels at the targets (the gain),
and never from an assumption that can be off; a wrong absolute shows in the millimeters and in
kappa, said so where reported, not in the angles. In the pinhole model the image of an eye is
unchanged when the eye, its offset and its distance are scaled together, so **with the depth held, a
rig depth off by a factor k (or a lens's focal length off by 1/k) is absorbed exactly by scaling `R`,
the eye's offsets and the eyes' distance by k**: a check on that model (five targets within ±10°,
the camera 30, 50 and 70 mm away, the depth −10 % to +20 % off) fits the size 9.4 to 12.5 mm for
10.4 and gets every relative angle within ±25° right to 0.000°. What can spoil it is a prior pulling
`R` back toward the population's: it has to stay loose against the gain (about 1 % from a grid), and the
report says how far it moved the fit. [D261](../decisions/261-relative-angles-survive-wrong-absolutes.md)

| An assumption off | Who absorbs it | Relative angles |
|---|---|---|
| The rig's depth, a lens's focal length | `R`, the eye's offsets and the eyes' distance, scaled together | held: exact in the pinhole model, to the priors' pull |
| The head's yaw and pitch (held) | kappa, a constant | held: a constant cancels in differences |
| The eyes' distance, the head's left, up and roll | fitted | held |
| A population that isn't the subject's (another species') | `R` and the fractions as far as the gain sees them; the rest stays the population's | held while the priors are loose against the gain **[to measure]** |
| A camera's elevation (pitch), a non-square pixel | the reach ratio `ρ`, in part **[to measure]** | held: the vertical and horizontal gains are each the data's |
| A camera's yaw or roll in the rig; lens distortion | **[to measure]** | **[to measure]** |

**Tested**, a row each, on the rendered and synthetic eyes with the assumption wrong by a stated
amount: the relative angles between targets agree with the truth to within 0.05° **[open: the
bound]**, the millimeters move as the table says, and the report names who absorbed it.

**What the fit reads.** The means and widths of the eye are the population's (8.5.4), those of
the head's the rig's (`rig.head_tolerance.*`), so a setup can trust what it knows. **[open]** whether a profile may change a population's width.

**Placing by hand** (8.8.1) is in each eye's image: the globe's center, two
numbers in pixels for each eye, four in all, as many as the fit finds of where the eyes are
(the eyes' distance, the head's left, up and roll). Each center's ray meets the head's depth (the
rig's: 0 for the fit's default width) and gives the eye's place; the head's left, up and roll and the
eyes' distance are then **worked out from the two places, exactly** (what `add_head_model` does),
never set by hand. The eye's size is drawn in the image too (the globe's edge, or the
iris's circle) and sets `R` through the pixel size at that depth and the population's iris fraction
(iris radius over `R`, 0.49): one number per eye, as in the fit. With one eye placed the other keeps the
head model in effect's (the population's without one), and the roll is held. With a depth width
above 0 the iris's width may move the eye along its ray, as far as that width allows.
**[open]** whether that is the right reading of a hand-drawn iris, as
the iris isn't fitted. [D210](../decisions/210-placing-by-hand-stays-in-2d.md)

**What a person sees: millimeters and pixels, never ratios.** The population file holds the
fractions; the model keeps millimeters, as `oi/eye/model` does (`pupil_distance_mm`, `cornea_offset_mm`,
`cornea_radius_mm`), and so do the sliders that type them in (Calibrate by hand's advanced numbers) and
the fit's report (each parameter's value, prior, width and spread, a fraction's width times `R`). The
overlays are drawn through the camera, so in pixels: the globe's outline, the iris's width. [D262](../decisions/262-millimeters-and-pixels-never-ratios.md)

**Tested** on the bench's eyes and the rendered eyes, each subject drawn from the population's
distributions with a seed (8.5.4): the fit's reported spreads cover its errors; a rig depth off by
x % moves `R` by x % and gaze by nothing, and a head yawed or pitched moves kappa by as much, with their widths 0; given a width and a second camera, the depth is found.

**In the code:**
- **Listing's primary position** is in the same kinematics: `Eye3D` has `reach_ratio` ρ beside `rest_center`, and `primary_pitch_deg` (locked at 0) pitches the frame Listing's law holds in
  (`eye_orientation`, `listing_torsion`, `line_of_sight` take it, and the law's reference follows). The readers that have an eye pass
  its own; the measured-torsion path in the camera's frame (`orientation_from_axis`), the 2D `EyeGeometry` and the readers' default eye
  (`GlobeOf`) are pitch 0 only. **Not yet:** L2, with vergence.
- **The fit** has the eye as a scale and fractions: the globe's radius `R`, the cornea's center and radius and the pupil's offset behind the limbus's
  plane over `R` (the iris held at its fraction; the limbus's plane and the pupil's distance follow, `EyeShape::from_cornea`), the reach ratio, kappa; the priors are the subject's population's (below) and the head's tolerance. The depth is held by default (`rig.head_tolerance.x`
  0); left and up take the tolerance's widths and, marginally, the eyes' distance's and the roll's (`Priors`, `make_priors`).
  `fit_with_priors` returns the posterior covariance, so a part in mm (a fraction times `R`) has its spread (`spread_of`): the
  report (`priors`) gives each part in mm, with the prior's width and the data's share.
- **`rig.head_tolerance.{x, y, z, yaw, pitch, roll}`** are the rig's settings (mm and deg; defaults 0, 10, 10, 0, 0, 5), saved with the
  rig (`rigs.json`: `head_tolerance`); a run records them, so a fit again gives the same model.
  The Rig tab has a **Head** card for them: six rows, forward
  (depth), left, up, yaw, pitch and roll, under *Screen*; they are in the Eyes tab's Advanced drawer too. Not looked at on screen yet.
  [D264](../decisions/264-head-tolerances-in-the-rig-settings.md)
- **Outliers are left out, and said** (`fit_with_clipping`, `ResidualGroup`, `ClipOptions`). A grid's observation can be wrong where the
  model is not: the glint stage may pick a bright spot that is not the cornea's, and a sum of squares follows it. The joint fit's data are groups (an observation's pupil, x and
  y; its glint). After the fit, the worst group is left out and the fit made again, while one is **far from the model** (more than 5 spreads: its two
  residuals' length) **and far from the others of its kind** (more than 3 times the median of the same eye's pupils or glints, so a model that misses
  every group alike is not taken for outliers); an eye with fewer than six of a kind leaves none out (one target, a few), and at most a quarter of a
  kind goes. What went is **reported**: the eye model's `rejected` (the input, the target, how far from the model's and the others' typical, in px) and
  the calibration's message (*"right: left out the glint at (7.8°, −6.9°), 33 px from the model's (the others 4.0 px)"*); the gaze error the
  calibration reports is still over every target, the dropped one included. **[open]** the same for the one-target fit (one observation: nothing
  to compare with) and for pupils on the wrong blob, which the limit would also catch. [D265](../decisions/265-outlier-groups-left-out-and-reported.md)
- **Populations.** `EyePopulation`, `EyePopulations` (`eye_population.hpp`): the adult `human` (docs/eye-population.md, default), the
  schematic `le-grand` (one center, ρ held at 1: the rendered and synthetic eyes' truth, the tests'), and `berkeley-emmetropic` and `berkeley-myopic`
  (the human with the optics of the Berkeley eye models and the spreads of their individual eyes, `populations/berkeley-eye-models.json`,
  docs/eye-population.md section 8); `subject.population` selects one;
  a profile says which its eyes are (the rendered and synthetic eyes' profiles say `le-grand`), and no source says it. Fits and placements start from the population's eye (shape, ρ, kappa, iris width).
- **The head fit, both eyes together** (`fit_eyes`, `fit_jobs`): the head's six dimensions
  (x, y, z, yaw, pitch, roll) each a deviation from where the rig puts it, with the rig's tolerance for a width (0 holds it), and the eyes' distance,
  are parameters of one fit over both eyes' pupils (and glints), the eyes' own (the radius, the pupil's distance, the cornea over
  it, the reach ratio, kappa, the glints' offset) beside them. **The eyes' distance is `ι · R̄`, a multiple `ι` of the eyes' mean radius**: the
  eyes' lateral positions scale with `R`, so a wrong distance to the camera, absorbed by `R`, takes the eyes' distance with it and nothing
  fights it; the rig's typed distances stay the one other scale (the depth, held). Each eye's center is the head's pose applied to its place's
  depth and height and ±`ι R̄ / 2`. With one eye seen, the eyes' distance and the roll are held (one eye's place has nothing to say of them). The
  fit reports the head (`head.priors` in the head model: each dimension it moved and the eyes' distance in mm, with the prior's width, the
  spread after and the data's share) and each eye its own parts in mm. Checked on the rendered eyes with the head 2 mm left and 1.5 mm low,
  rolled 3° and the eyes 3 mm closer: the eyes' places within 0.15 mm and the roll within 0.04°.
- **The head's wander between targets** (`fit_eyes`; [D620](../decisions/620-p4-is-the-lights-reflection-traced-through-the-eyes-surfaces-and-the-head-wanders-between-targets.md), [D621](../decisions/621-the-head-is-a-slow-walk-and-the-fit-frees-what-it-had-held.md)): with the glint in every eye and more than one target, the head is a slow walk. Each target's
  displacement (y and z in mm, roll in deg), shared by the eyes, is the previous target's, in the order the targets were shown, plus a step, from zero at the first; the steps are the fit's parameters, each with the width 0.09 mm, 0.22 mm and
  0.09° or the rig's tolerance (`rig.head_tolerance.y`, `.z`, `.roll`) where that is smaller. It is told from the eye's turn by what the head does not touch (where the pupil is against the glint, and P4 against it), so it is a result and not an error
  taken into the eye; the head model's `wander` says how many targets and each dimension's rms about the mean beside its tolerance, and the eyes' `residual_px` is measured with it. With the wander the eye's size (a scale), kappa, reach
  P4's lens (one number) and the pupil's decentration (P4-SPEC 9) are the data's within their priors; the shape's fractions are the population's. Without the glint (the pupil alone) or with one target there is none.
- **Not built.** The readers' default eye before a calibration (`GlobeOf`), `usual_eye_places` (63 mm) and the cameras' default eye still use the
  constants (Le Grand's, equal to the `le-grand` entry). The rendered eye's geometry is Le Grand's constants, not drawn from a population (only ρ is
  a parameter): a population drawing it (the species' plugin) is. A fit's starting eyes' distance is the population's, not the head model in
  effect's. The Settings tab that selects and edits the eye model (below) is not.

**Readers** take the eye through the camera: torsion samples the iris on its plane, the eyelids
place the lids on their sphere, the glint search predicts P1, the slip's geometry. Each takes the eye from
`GlobeOf::eye_now` (8.12 part 4), the eye in 3D in the view's camera this frame: the eye model's,
kept with the globe's setup, its camera moved as the head and the slip have moved it (in another
camera of the same eye, that camera where it is now); before a calibration the default eye's, for
where to look only: a typical eye where the rig says eyes usually are, its kappa nasal. Torsion
samples the iris through the lens, in the camera's frame (the camera put back where it was at the
calibration, the eye moved the other way); the eyelids place the lids on their sphere through the
lens (`eye_sphere_point`: where the camera's ray meets a sphere about the eye's center), and corners
placed by hand are turned into directions the same way, so they're drawn back exactly where placed
(1e-11 px); the predicted P1 is the nearest light's reflection on the cornea (`eye_glint`) of the
eye whose pupil shows at the rough center, within 0.3 mm of the rendered truth on the true eye and
half the misplacement on the rig's. [D206](../decisions/206-the-readers-through-the-eye-in.md)

**What stays in the image:** placing by hand is a drawing on the image (the
globe's center and size, the corners) and its start from the first glint; the eye in 3D is put on
the camera's ray through the center placed, at the depth the typed or default distance gives,
moved only when the drawn size clearly disagrees (8.8.1). P4 in the eye model (8.8.2) gets the eye
seen orthographically about where it is, which is what its model needs, and P4's search rule
works in the image (P1, the pupil and the globe's center). With one camera the eye's depth and size
trade off; more cameras of one eye could tell them apart, later. [D210](../decisions/210-placing-by-hand-stays-in-2d.md)

**Against the rendered eyes** (`Eye3D`, `eye_project`, `eye_pupil_axis`, `eye_model.hpp`;
`fit_with_priors`, `prior_fit.hpp`): through the pinhole and back the eye is exact (1e-9°). With the
goggles, 70 mm away, the pupil refracted by the cornea, Le Grand's numbers put the pupil within
2.9 px and its axis within 0.97°; fitted to a 5 × 5 grid of where the pupil shows (the center with
its priors, the size, kappa), gaze is within 0.16° over ±20° × ±15°, with no correction. On the
bench's eyes in 3D, placing by hand and then one target is exact to 1e-3°; a grid with glints gives
the cornea's share of the eye's size to 0.5 %, and the size and the depth as the priors split them
50 mm from the camera. The globe moved with the head and the slip is exact to 1e-12 px.

#### 8.5.4 The eye population

*(The core's entries are `human` and `le-grand`; a species' plugin is not built, `SPECIES-SPEC.md`.)*

**An eye population** is a named distribution over eyes in the terms of 8.5.3: one scale, the
parts as fractions of it, kappa, and the eyes' distance; **`R` is the globe's radius and is typed; the cornea's center follows it, the cornea's radius and the iris's width** (below). It is not called an eye model: `oi/eye/model` is what a calibration fits. One owner for what is scattered: the
default eye's numbers (`EyeShape`: 10.4, 5.7, 7.8 mm), `kTypicalIrisMm`, `typical_kappa_h_deg`,
`kTypicalEyeDistanceMm`, the typical lids, and the sources' own. It is read by:
- **the fit** (8.5.3): its means and widths are the priors;
- **before a calibration:** the default eye and the typical head, where to look and the targets'
  directions (8.14);
- **the synthetic and rendered sources:** each subject they draw is the population's mean, or a
  draw from its widths with a seed, so the truth is in the terms the fit's prior is, and a test can ask
  whether the fit's reported spread matches its errors;
- **placing by hand** (8.8.1): the iris fraction.

**A profile selects one by name:** `subject.population` (default `human`) **[open: name]**. Select
only for now; editing one, or adding one, later **[open]**. The entries are a **database that ships with the
program**, `populations/eye-models.json` (and any `*.json` there, in the installed copy and in each plugin's `populations/` folder, the first entry
of a name winning: `population_folders()`, `EyePopulations`), the one owner of the numbers; Settings · Active profile · **Eye model** chooses from it.
**What a profile keeps:**
the name (`subject.population`); and, when a person changed a number there, the whole edited copy (`subject.population_edited`, JSON, `based_on` naming its
source; `subject.population` is then `edited`), so the profile opens the same wherever it goes and whatever the database says later. A run records both, so a
fit again gives the same model. **What a person sees** there is millimeters, degrees and the reach ratio, never the fractions: the radius is the one size, and
changing it moves every part with it (the parts are kept as fractions of it); changing a part changes only its own fraction. A source that draws eyes lists the same
ones. [D271](../decisions/271-the-eyes-priors-as-ratios-the.md)

**An entry**, the adult human's, from the literature (the numbers, the studies, how far each can be trusted and what
is not known: [docs/eye-population.md](../eye-population.md)):

```json
{
  "name": "human",
  "description": "An adult human eye (docs/eye-population.md).",
  "radius":         {"mean_mm": 11.442, "sd_rel": 0.04},
  "reach_ratio":    {"mean": 0.82, "sd": 0.10},
  "cornea_offset":  {"sd": 0.103},
  "cornea_radius":  {"mean": 0.6806, "sd": 0.0206},
  "iris_radius":    {"mean": 0.5156, "sd": 0.0196},
  "pupil_offset":   {"mean": 0.0318, "sd": 0.0350},
  "kappa_deg":      {"h": 5.0, "v": 0.0, "sd": 2.0},
  "pupil_decentration_deg": {"h": 2.0, "v": 3.5, "sd": 3.0},
  "eye_distance":   {"mean": 5.507, "sd": 0.320},
  "pupil_min":      {"mean": 0.1748, "sd": 0.0},
  "pupil_max":      {"mean": 0.6992, "sd": 0.0},
  "optics": {"lens_depth": {"mean": 0.3146, "sd": 0.0}, "lens_thickness": {"mean": 0.3146, "sd": 0.0},
             "lens_front_radius": {"mean": 0.8914, "sd": 0.0}, "lens_back_radius": {"mean": 0.5244, "sd": 0.0},
             "lens_index": {"mean": 1.42}, "cortex_index": {"mean": 1.386}}
}
```

**`optics`** (`EyePopulation::Optics`, for the P4 image, [SPECIES-SPEC](SPECIES-SPEC.md) 5): the lens, as
fractions of `R` like every part: how far its front is behind the apex (`lens_depth`), its `lens_thickness`, the radii of its
two surfaces, and the indices of the lens (`lens_index`) and its cortex (`cortex_index`, P4's brightness). It is **required**: an entry
without it is refused, and so is one whose radii don't clear half the largest pupil's diameter (the rays through the pupil must meet both
surfaces); one whose surfaces don't close into a lens is not (a stand-in of a species' may not). From the rest center `B`, with `D` the
apex's distance (`cornea_offset + cornea_radius`), the cornea's center of curvature is at `D − cornea_radius` and the posterior surface's at
`D − (lens_depth + lens_thickness − lens_back_radius)`, the two P4 needs. The human and Le Grand entries carry Gullstrand's and Le Grand's lens
(3.6 mm deep, 3.6 thick, radii 10.2 and 6.0, indices 1.42 and 1.386); the `le-grand` entry's lens is 4.0 mm thick, as the renderer draws it (its back
vertex 5.9 mm from B). **The eye model with P4 reads it**, and the renderer reads `lens_depth` for its iris
plane; the renderer draws the entry's lens ([D496](../decisions/496-the-renderer-draws-the-populations-lens.md): its depth, thickness, radii and indices; not a decentered or tilted one). [D273](../decisions/273-dpi-reads-the-populations-lens-p1.md)

**P1 and P4 from the cornea and the lens** (`EyePopulation::purkinje()`, `Purkinje`): the first-order picture, which `oi.eye.center` and the optics tool (`openiris2-p4-optics`) use; the eye model's fit and its gaze trace the eye's surfaces instead ([8.8.2](#882-p4-in-the-eye-model), [D620](../decisions/620-p4-is-the-lights-reflection-traced-through-the-eyes-surfaces-and-the-head-wanders-between-targets.md)). The two numbers it needs (P4 − P1 turns on a sphere as the eye turns, and moves
*k* times P1's offset from the cornea's center, the other way, as the light moves) follow from the eye's optics. A distant light's P1 is a convex mirror's
image, the anterior cornea's: half its radius behind the apex, and as the light's direction turns from the pupil's axis by α it moves across the axis by
(r₁/2) α. Its P4 is the lens's posterior surface as a concave mirror, seen back out through the lens and the cornea (a paraxial trace, 2 × 2 matrices through
the cornea, the chamber, the lens, the mirror and out again; the posterior cornea is Le Grand's, scaled with the anterior's radius, the indices 1.3771, 1.3374
and the lens's `lens_index`): a real image about 4.3 mm behind the apex in Le Grand's eye, inverted, so it moves the other way by g₄ α (g₄ = −3.0 mm). Then
**the eye turning by θ with the light fixed** moves P1 by c₁ θ and P4 by (z₄ − g₄) θ, so P4 − P1 moves (z₄ − g₄ − c₁) θ: that is *the sphere* (6.43 mm in Le
Grand's eye), z₄ P4's distance from B; and **the light moving with the eye fixed** moves P4 − P1 by (g₄ − r₁/2) α, which is −k times P1's
offset from the cornea's center (r₁/2) α, with k = 1 − g₄ / (r₁/2) (1.76 in Le Grand's eye). So they are not tuning constants: they are the geometry
of the cornea and the lens, and a different lens gives different numbers. They agree with what the rendered eyes give to 1–2 % (6.5 and 1.73: the renderer is a
ray tracer, and the camera's own direction and the images' different depths are not in the paraxial picture). Scaled with the eye: the sphere with its
size (an eye model fitted larger or smaller than the population's typical, `Purkinje::turn_radius_for`), k not at all. For the other eyes of the database the lens
numbers give a sphere that falls from 5.8 mm (rhesus) and 2.6 (marmoset) to 2.1 (cat), 1.0 (rat), 0.2 (mouse) and −0.9 (ferret): where it is near zero, P4 − P1
hardly turns with the eye, and P4 cannot tell the eye's turn (nor the eye's center from P1 and P4); that is the lens's geometry, not a fault to correct,
though it rests on those entries' lens numbers, which are stand-ins until they are measured; the renderer draws those lenses (D496), so a ray tracer checks the
relation, on rendered eyes only (the same spheres the paraxial picture uses). [D273](../decisions/273-dpi-reads-the-populations-lens-p1.md)

`pupil_min` and `pupil_max` are the real pupil's smallest and largest diameter over `R` (shown in mm): where the rendered pupil is bounded and the pupil step looks for it. Their
use there is **not built**; the entry carries them. **The sizes an eye has are shares of its radius, not millimeters:** the pupil's
distance from the center within 0.4 to 1.4 of the globe's radius (`EyeShape::kMinPupilShare`, `pupil_in_range`; the fit keeps the pupil within them, a
hand's shape and the by-hand slider are checked against the population's), and the cornea's center keeps a twentieth of the pupil's
distance from the pupil and from its sphere's edge: a mouse's eye, a few mm across, is an eye. [D266](../decisions/266-pupil-range-in-the-eye-population.md), [D267](../decisions/267-eye-sizes-are-shares-of-the-radius.md)

**The globe, the limbus and the pupil.** `R` is the radius of the **sclera's sphere about `B`**, the eye's rest center, without the cornea.
The cornea's sphere (center `C1` from `B`, radius `rc`) meets it in the **limbus**, a ring as wide as the iris (`W`, white to white); **the plane of that ring holds the iris,
and the pupil as the camera sees it (the cornea's image of the iris, the entrance pupil) is `δ` behind that plane.** The numbers of an entry are therefore
`R` (the scale, in mm), `rc`, `W / 2` and `δ` (the *pupil's offset*), the last three each a fraction of it; **what follows:** the cornea's center
`C1 = sqrt(R² − (W/2)²) − sqrt(rc² − (W/2)²)` (the ring of the iris's width is on the globe, and the cornea's sphere goes through it), the limbus's plane
`x_l = C1 + sqrt(rc² − (W/2)²)` from `B`, the pupil's distance `s = x_l − δ` and the apex `C1 + rc`. Le Grand: `x_l` 10.86, `s` 10.40 (so `δ` 0.46), `R` 12.33 mm; the human: 9.80, 9.44
(`δ` 0.36), 11.44 mm (the ORNL model's sclera radius is 11.5, `docs/references.md`). `rc` is the cornea's radius at its vertex; the cornea's asphericity is the human eye's, a constant (`Q` −0.26, the lens's −3.13 and −1.0, [D619](decisions/619-the-corneas-and-the-lenss-surfaces-are-conics-with-the-human-eyes-constants-none-of-them-fitted.md)), so the numbers above are the vertex sphere's. **`R` changes only when it is typed:** an
edit of `R` in the Eye model tab scales the whole eye, `C1` too; an edit of another part leaves `R` where it is (the cornea's radius moves `C1` and the apex and leaves the
limbus's plane and the pupil's distance; the iris's width moves `C1`, the limbus's plane and the pupil's distance, the ring moving on the globe). The pupil is one plane with the iris, not a number of
its own: it follows the limbus's plane. What the model holds of a calibrated eye is three numbers
(`pupil_distance_mm`, `cornea_offset_mm`, `cornea_radius_mm`), made from these (`EyeShape::from_cornea`). The real iris is a flat disk about a millimeter behind the limbus's plane
(`docs/references.md`, ORNL); the pupil the camera sees is its image through the cornea, in front of it, about 0.4 mm behind the plane, hence `δ`. [D270](../decisions/270-r-is-the-globes-radius-the.md), [D274](../decisions/274-r-changes-only-when-r-is.md)

Fractions' `mean` and `sd` are in units of the scale, **measured from the eye's rest center `B`**, the center the vertical
turns are about; the scale's width is a fraction of its mean, the reach ratio's absolute (it has no unit). The globe is the sclera's, not the
axial length's sphere, and not the 13.5 mm from the center of rotation to the apex. The vertical center of rotation is 12.5 mm behind the apex, so
the apex is `1.09 R` from `B`, the pupil `0.83 R` (the entrance pupil is 3.05 mm behind the apex), and the horizontal axis `s (1/ρ − 1)` further back,
about 2.1 mm: the numbers of a single center (10.4, 5.7, 7.8 mm from 13.5) are their average. The *iris radius*
has a width, but the iris isn't fitted. The widths are mostly the studies' own spreads, measurement error included, so
generous: a calibration's data outweigh them wherever they can see a parameter. **Not independent:** the cornea's center shares `B`'s depth, and the pupil follows
the cornea's sphere and the iris; the entry keeps each number's own width (a full covariance is possible,
below). The *reach ratio* is the least certain number: four studies of the centers of rotation (1.4 to 2.8 mm
apart) give 0.76 to 0.88 **[open]**; the rendered eyes have one center, ρ = 1, and a synthetic subject that draws
the population's ratio is what tests the fit of it. A rendered source needs more than the fit does (the cornea's and
the lens's refractive indices): the lens is in the entry's `optics`; **[open]** the cornea's, aqueous's and vitreous's indices and the posterior cornea, and how much of Le Grand's eye the renderer draws from it.

### 8.6 One regression for gaze

Every gaze calibration that isn't a physical model is a regression: measured signals in (the
pupil, the pupil and a glint, a network's embedding), gaze out. They share **one implementation**:
the regression library (`regression.hpp`) and a base class, `GazeRegression`
(`gaze_regression.hpp`), which does the targets, the fit, the shift rule, the fallbacks, one target
and `apply()`. Each kind of input is a **thin component**, a subclass whose inputs are fixed and typed
in its `declare()`, as in every other component: **required** (`require<…>()`: no gaze without it) or
**optional** (`can_use<…>()`, [5](#5-requirements-and-checks)), given raw (with the pupil and a
glint the model learns p − P1 itself). A new combination of inputs is a new subclass of a few dozen
lines (`GazePupil`, `calibration_regression.cpp`). [D59](../decisions/059-thin-regression-plugins.md)

The core's regression is **the alternative to the eye model**: a profile's gaze calibration is one
or the other, and all that is not the fit is the same code for both, the target grid's settings
and targets, the procedures and what shows their targets
([8.3](#83-targets-and-who-shows-them)), the
record ([8.7](#87-the-calibration-record)) and the point on the screen
([8.5](#85-the-basic-sets)). Which of a target's frames are kept is each one's own.
[D552](../decisions/552-the-regression-stays-in-the-core-an-alternative-to-the-eye-model.md)

| Component | Inputs | Model | Targets |
|---|---|---|---|
| `oi.gaze.regression` (core) | `oi/pupil/center`; can use: the first glint of `oi/glints` | linear unless more terms are asked, λ chosen; with a glint, the shift rule over 3 mm | 9 at ±10° |
| `webcam.gaze.embedding` (`webcam`) | `oi/eyes/embedding` (both eyes) | SaccadeJS's: linear, λ 3, no intercept, raw numbers, frames weighted by the network's rating | 13 at ±10° |
| pupil and glints, free head (*not built*) | pupil, P1 (and more glints); can use: head pose | with the fixate-and-move block | |

`oi.gaze.eye_model` reads P4 too when P1 and P4 are both in the pipeline ([8.8.2](#882-p4-in-the-eye-model)).

**The fit:** ridge regression, one per output coordinate, on standardized inputs (so λ means the
same whatever their units), with an unpenalized intercept. Linear by default; `quadratic`, `cubic`
and `interactions` terms are options ([8.10](#810-what-a-calibration-reads)). λ
is the one that best predicts **targets left out** (leave-one-target-out) unless `lambda` fixes it,
and that error is how it chooses λ; the calibration's reported quality is the estimate ([8.8.6](#886-the-grid-repeated-and-the-error-estimated-on-frames-it-was-not-fitted-on)), which chooses λ again inside each fit that leaves a pass or a target out. Frames are weighted by their inputs' quality
(`weighting`); frames far from their target's median (a saccade, a blink) are dropped.
[D54](../decisions/054-the-regression-model-ridge-per-output.md), [D86](../decisions/086-regression-terms-linear-by-default.md)

**Head and camera movement.** Raw inputs learn that a shift of the eye in the image isn't gaze only
if the calibration shows such shifts, and still targets don't. So, by default, **declared
invariance**: a common shift of all the points of an eye image (camera or goggle slip, a head
drifting in a chin rest) doesn't change gaze, a penalty in the fit (8.10) over
`invariance` (3 mm at the rig's pixel size; two points or more), its range recorded. And **one
target after a grid** ([8.8](#88-one-target-and-a-model-from-the-start)) re-zeroes the map (an
offset, taking up small head turns and drift) and reports the drift, with no movement from the
subject. *Not built:* warning when the eye moved past the invariance's range; a **fixate-and-move**
block (a target looked at while the head turns or the goggles are nudged: more rows for free heads
and headsets), with its frames' left-out error reported; **head pose** as an optional input, only
when the calibration varied it, warning when the head moves away
([16.4](#164-calibration-by-regression-on-features)); a profile option adding a check's frames to a
full refit. [D55](../decisions/055-head-and-camera-movement-a-declared.md), [D56](../decisions/056-drift-checks-one-target-between-blocks.md), [D90](../decisions/090-a-common-shift-is-a-fit-rule.md)

**Missing inputs.** A required input missing on a frame: no gaze (`not_measured`). An optional one
missing (a lost glint): a **fallback model without it**, fitted with the rest; the sample's quality
(below 1, 8.8) says so. An optional input the profile doesn't produce is left out.
[D57](../decisions/057-a-missing-optional-input-uses-a.md)

**Outputs:** gaze **angles**, per eye (`oi/eye/angles`, with both eyes', 20), or for both eyes
(`oi/gaze/conjugate_angles`) for `webcam.gaze.embedding`; and the **screen point** in mm
(`oi/gaze/screen_point`, `oi/gaze/conjugate_screen_point`), where the angles' line of sight (in the world: the head's orientation composed, inside) from the
eye's place meets the screen at `rig.screen.distance` (8.3, 8.12), by the code the eye model's point is worked out with (`GazeOnScreen`, 8.5). [D58](../decisions/058-the-regression-outputs-gaze-angles-per.md)

**The model** (`oi/gaze/regression_model`, `oi/gaze/embedding_model`) records each input by name and
output ID with its definition's hash (and a network's SHA-256), the terms and λ, the errors, the
shift rule, the fallback models and the drift. A model whose inputs' definitions or network changed
isn't applied, and the log says so. A regression a reference tracker can teach (`webcam.gaze.embedding`)
also offers *Calibrate on the reference tracker* ([OMLAB-SPEC 5.1](OMLAB-SPEC.md#51-arkit-as-the-teacher)).
A run's result gives each eye's left-out error with the terms and λ.

### 8.7 The calibration record

The calibration in effect is one record (`calibration_file.hpp`): the models in effect, the runs
behind them, and the steps they work with (the pipeline and the calibration). Saving, loading and a
recording's copy are one format in one place, and a record is matched to the pipeline in use, with a
choice when it isn't. [D268](../decisions/268-the-calibration-record.md), [D222](../decisions/222-one-kind-of-calibration-file-a.md), [D145](../decisions/145-saved-calibrations-match-the-steps-in-use.md)

- **The store holds models and runs.** A procedure's run is kept with the models it fitted
  (`ModelStore::runs`): the targets and each one's pass (`target_pass`, the grid shown several times, 8.8.6), the settings (the component's, the display's, the rig's, the
  subject's), the models in effect when it started, each input's definition, and **every collected
  frame** (number, time, target, views, each input's numbers, status and quality), as compact rows
  of only what its calibration declares it reads. A model points to its run (`run`, the run's id: the
  participant, the time, the component and the procedure). A run is kept while a model in effect
  points to it, or a run kept does (`from`, the other run's id); a model reset or replaced lets its run go, and a run
  that fitted nothing isn't kept (its message says why). Nothing is written to a file by a run. [D268](../decisions/268-the-calibration-record.md)
- **Save and load** (`calibration.save {file}`, `calibration.load {file}`; *Save the calibration…* and
  *Load a calibration…*, each with the system's dialog or a path): the record, in
  [one format](../file-formats.md#the-calibration-record): the models, the runs with their frames, the
  steps, the build and the model files' fingerprints. A profile does not save one on its own. Loading
  puts the models back in effect, as `loaded`, and their runs with them, noted in the log; the same
  run twice is no other, a different run with an id in effect is refused.
- **A recording keeps it as one file** in its folder, `<name>_calibration.json`, written as it
  starts, named in the sidecar with its SHA-256 (`calibration_record`); the sidecar holds none of
  its content (the model files stay in it). Opening the session reads it and refuses one whose hash
  isn't the recorded one; a recording without a record doesn't open. Any recording's record loads as any other. No run starts during it
  (next item), so it is complete for every frame.
- **Nothing that defines a recording's data changes while it records.** No procedure starts, no
  calibration loads, no model resets, no camera is calibrated and no `rig.*` setting changes while
  recording (`calibration.start`, `calibration.load`, `models.reset`, `cameras.by_iris` and
  `cameras.by_target` are refused; the settings' `live` level,
  [SPEC 13.4](SPEC.md#134-applying-and-logging-changes); and a recording doesn't start while a
  procedure runs). Its models are the ones in effect when it started, for every frame, so its
  calibration record says what its data was made with and nothing is replayed. Drift correction is
  open: it may become a per-frame output like the slip, not a change to a model. Recording a
  calibration (the targets shown, the fit after it stops) is a session of its own, open. [D250](../decisions/250-nothing-changes-while-a-recording-records.md)
- **The pipeline must be able to use it** (D540): a record loads when the calibration in use has the component that made each of its
  models (a model's `by` starts with it; every run's too) and the steps in use give what it was fitted on, each input a run kept
  an output some step in use makes. Which step gives it is not asked: an output's
  definition is the contract (3.5), and how well another step measures it is the model's own error and drift checks'. `calibration.check
  {file}` answers `problems` (what is missing: loading is refused, saying it) and, as a note, `differences`: how the steps that fed what
  the calibration read (a step that makes one of its models' components' inputs, or one a run lists as read, or feeds a step that does)
  differ from those in use, and an input whose definition (its hash) has changed since the run; loading says them in its answer (`note`) and the log. `"pipeline": "use"` changes to its steps first (not while
  tracking), after which the record's own steps are what is asked; the app and the web client offer *Use its steps* when it can't be used.
  The record's format is version 8; one of another version doesn't load.
  [D145](../decisions/145-saved-calibrations-match-the-steps-in-use.md) (revised by [D540](../decisions/540-a-calibration-needs-its-component-and-the-outputs-it-was-fitted-on-not-the-same-steps.md)), [D192](../decisions/192-a-calibration-files-steps-only-those.md)
- **A profile can name some** (`"calibration_files"`, records in order, SPEC 13.1: the eye
  models, then a 1 target that sets gaze's zero and the torsion reference), loaded after its steps, beside the profile's file (a
  built-in profile: beside its source's videos). Missing, or one the steps in use can't use: the profile
  loads, says so, and keeps its steps.
- **Fitting again** (`calibration.refit {run, settings}`, or `{file, run, settings}` for a run in a
  record) fits a run's frames with a new instance of the component, its settings and those given
  (terms, λ, invariance…), and answers the fit; the same settings give the same model. The models in
  effect don't change.
- **Updating offsets:** one target on a calibration in effect re-zeroes it from new frames; its run
  names the one it moved (`from`), which is kept with it.

*Not kept:* the cameras' images on the collected frames (the frames table holds numbers), except the
frame placed by hand that is the zero ([8.8.1](#881-the-eye-model-placed-by-hand)), kept in its run
as a PNG per camera. The torsion reference's model holds its one frame's crop, not the frames it
chose from, so fitting its run again makes the eye model without a torsion reference (the one in
effect is then read again through the new eye model, [8.5.1](#851-torsion-from-the-iris-pattern)).

### 8.8 One target, and a model from the start

Every gaze calibration has a default model it can use from the start, and one target shifts it; one
target and the drift check are the same thing. [D73](../decisions/073-every-calibration-has-a-default-model.md)

- **Gaze from one target,** before any grid, from a default model the target places: the 3D eye
  model's typical values (8.5); for `oi.gaze.regression` an average eye's linear map; for
  the eye model with P4 Le Grand's eye (8.8.2); for the webcam network none (SaccadeJS ships its network, not a
  population map from its numbers to gaze; a population default is research for later).
  `sam.gaze.iris` ([16.6](#166-a-segmentation-network-for-videos)) has no grid (*Straight ahead,
  now*, *Straight ahead, the middle of the file*): its gaze is always an average eye's. [D74](../decisions/074-pupil-regression-average-eye-gain.md), [D75](../decisions/075-dpi-default-an-average-eyes-gain.md), [D76](../decisions/076-webcam-network-has-no-default-map.md)
- **The same two procedures in every gaze calibration on targets:** one target (`one_point`) shifts the
  model in effect, default or fitted, so the look at the center is straight ahead (the 3D eye model:
  where each eye is in the image, keeping what a grid fitted; a regression: an offset in gaze angles,
  per eye); *Start calibration* (`grid`) fits it. **One target has two names, by state:**
  *Calibrate, 1 target* while the calibration has no model in effect, when it places a typical eye or
  an average map, and *Drift correction* once one is in effect, a grid's, a placement's or an earlier one
  target's. The procedure's `until_model` (`ProcedureInfo`) gives the model and the name and description
  until it is in effect; `calibration.list` chooses, so every interface shows the same. The webcam
  network, which has no average eye, keeps *Drift correction*, with `needs_model`. A regression a
  reference tracker can teach adds `reference` ([OMLAB-SPEC 5.1](OMLAB-SPEC.md#51-arkit-as-the-teacher)),
  the 3D eye model `by_hand` (8.8.1) and `movements` (8.8.4, refined as the frames come). On a file,
  *Start calibration* asks where the targets were: the file's own, a targets file, or the subject's fixations with the targets typed in (8.8.3). [D275](../decisions/275-one-target-has-two-names-by-state.md)
- **A procedure that needs a model in effect says so** (`needs_model`, `needs`, `ready` in
  `calibration.list`); `calibration.start` refuses it, and Calibrate greys its *Run* with the
  reason. Only the webcam network's one target has one.
- **Drift is what one target finds with a model in effect:** each run appends `{time, group, error_deg, …}` to
  the model's `drift`, `quality.drift_deg` has the last per eye, and *Models in effect* shows it. That
  includes a model a one target placed: the next one
  target says how far gaze at the center was off. One target with no model in effect is the calibration
  itself: nothing to compare with. For the 3D eye model the head model keeps `at_calibration`, the head
  a calibration found (a grid, by hand, from movements, or the first one target), and a correction keeps
  it: its message says how far the head moved since the calibration (left, up, roll), always from that
  head and never from the correction before (8.11, which has the rules). [D276](../decisions/276-a-placed-model-records-drift-too.md), [D56](../decisions/056-drift-checks-one-target-between-blocks.md)
- **An average eye's map** (`average_eye_map()`, `eye_model.hpp`): the slope at straight ahead of
  the eye model's projection of a point on a sphere (the pupil's 10.4 mm), at the pixel size at the
  eye, from the rig's camera ([8.9](#89-the-camera-calibration); its direction gives the signs), inverted to degrees per pixel; in the model, an ordinary linear fit
  centered on the input at the target, with `default: true`. P4's sphere is the subject's
  eye's P4 − P1 sphere from its cornea and lens (`EyePopulation::purkinje()`, 8.5.4; 6.43 mm in
  Le Grand's eye): on the rendered eyes P4 − P1 moves 0.114 mm per degree, linear within 1 %
  over ±6°.
- **Against the truth,** one target and no grid: the pupil regression within 0.3° on synthetic
  eyes, the eye model with P4 within 0.5° on rendered eyes; after a grid, the 3D eye model's one target finds under
  0.3° of drift when nothing moved.

**How a gaze was made: once, with its model.** Not a column of the samples (a recording says it where it is fixed,
once, [SPEC 10.7](SPEC.md#107-status-and-quality)). The model's values in the calibration record carry `basis`
(a regression's, and each eye's of the 3D eye model): `fitted` (a grid's model), `taught` (fitted to another
tracker's gaze, OMLAB-SPEC 5.1), `average` (an average eye placed by one target), `by_hand` (8.8.1), `by_the_iris`
(8.8.4); the last three have been checked against no target. Two things that changed per sample are not labels:
**outside** (extrapolating) is worked out from the angles: h or v more than 1° beyond the model's `range_deg`
(`{"h": [min, max], "v": [min, max]}`, each eye's on its own targets, lopsided with parallax, 8.12, kept when one
target moves it), for a fitted or taught model; an average, by-hand or by-the-iris model has no range. The 3D eye model's second stage (8.5.3) works to the same range and holds its value at the edge beyond it. And
**fallback** (a reduced model standing in for an optional input that is missing) is the **quality** of
both eyes together (`oi/gaze/conjugate_angles`, the lowest of the eyes'): 1 with every input, below 1 with a
fallback (its left-out error relative to the full model's). Each eye's own quality stays in the sample for the
steps and is not a column. [D520](../decisions/520-the-columns-beside-the-values-record-only-what-needs-the-images.md) (revises [D77](../decisions/077-one-label-for-how-gaze-was-made.md))


**The portrait** (`render_eye_portrait`, `eye_portrait.hpp`; the Eye model tab shows it under the drawing): both eyes of the population from the front, drawn by the
renderer ([RENDERED-EYE-SPEC](RENDERED-EYE-SPEC.md)) from its globe (`EyeSurfaces::from_population`), kappa (the horizontal one), reach, eyes' distance,
orbit and the middle of its pupil's range. One camera on the midline 6 eye distances in front, one light 0.6 eye distances below it (5.7° off its axis, so
the pupil is dark and P1 shows under it), both lines of sight straight ahead, parallel: *at infinity*. The framing is the eyes' distance plus 3.2 globe
radii wide, so a mouse's eyes and a human's fill the picture alike. It is drawn again, on a thread, whenever a number changes. What it does not show: the
vertical kappa (the renderer has one, the horizontal), a slit pupil (the pupil is round), and the lens (P4 is too dim to see). A lateral-eyed animal's
(mouse, rat: kappa 64°, orbit 59°) is seen from the side of its cornea, which is what the numbers say. [D272](../decisions/272-the-portrait-the-eye-model-tab.md)

#### 8.8.1 The eye model placed by hand

A calibration by hand is for videos with no calibration (a clinic's; gaze in degrees from the image
alone, and torsion with the model's correction, [8.5.1](#851-torsion-from-the-iris-pattern)) and eyes that
can't look at targets (infants, low vision, nystagmus, a deviating eye, animals). The globe's size
sets the gain about as well as the iris's width does; the zero is only as good as the globe's
center, never seen (1 px is about 0.25° at 0.045 mm per pixel). So by hand suits amplitudes,
velocities and torsion; where the eye points needs a zero: a reference frame, or one target after.
[D117](../decisions/117-by-hand-places-globe-cornea-and-kappa.md)

**The 3D eye model's third procedure:** *Calibrate by hand* (`by_hand`, marked
`"by_hand": true` in `calibration.list`, no targets), in `oi.gaze.eye_model` with P4 or without, an
alternative to the grid. It holds one frame (live, the one at *Run*; on a
file, the frame shown, [UI-SPEC 12](UI-SPEC.md#12-calibrate)), and the eye model is drawn on each
eye's image as the live overlay draws it
([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens)): placed in 3D as Apply would place it
and turned by the frame's pupil (`calibration.preview`), drawn as the component's eye mark draws
it: its globe's outline and grid, its cornea's cap, the iris on its own plane through the cornea;
and the handles: the globe's center, a cross (the live overlay has none), the cornea's o, the
corners. Nothing is clipped to the image there.
[D118](../decisions/118-one-frame-per-eye-placed-by-hand.md), [D122](../decisions/122-by-hand-is-an-alternative-to-the-grid.md), [D146](../decisions/146-calibrate-by-hand-as-third-procedure.md), [D211](../decisions/211-calibrate-by-hand-uses-the-live-eye-display.md)
The person moves it until it matches:

- **The globe:** its center (`center`: where the pupil is when its axis points at the camera), a
  cross to drag, and its outline, the edge to drag: its size is the globe's **radius**, typed too
  (*Globe's width in the image*): the cornea's radius stays and its center follows
  (`EyeShape::with_globe_radius`), the iris's width in the image and the eye's distance as they are.
  Drawn from it and the frame's
  pupil: the **iris** (the sharpest thing to match, though near the camera's axis it's barely oval,
  so the center is placed roughly there), and the **cornea**, its cap. The eye's shape (the pupil's
  distance, the cornea's center) and kappa aren't set by hand: the eye model in effect's, else the
  typical eye's; *Advanced* shows them to type in, not the normal use.
  [D117](../decisions/117-by-hand-places-globe-cornea-and-kappa.md), [D237](../decisions/237-shape-and-kappa-not-set-by-hand.md), [D286](../decisions/286-calibrate-by-hand-the-globes-size.md)
- **Kappa** (5° nasal, under *Advanced*); **the eye's corners**, for the lids
  ([24.10](#2410-the-eyelids-on-the-eye-model-each-lid-on-the-globe-through-the-corners): the model
  in effect's, else the typical ones, moving with the globe until dragged); the
  camera's direction, the rig's seen from the globe. Every number can be typed with − and +
  ([UI-SPEC 13.3](UI-SPEC.md#133-setting-controls)); the arrow keys nudge the globe; the image zooms. [D120](../decisions/120-kappa-typed-in-by-hand-only.md)
- **It starts from** the placement in effect if it was by hand; else from the first glint
  (`globe_from_glint`: the eye in 3D placed as placing puts it, on the camera's ray at the depth the
  default or typed distance gives, moved across the image from right behind the pupil until its
  pupil's axis through the pupil found shows the nearest light's reflection, as everywhere in the
  eye model, where the first glint is; within 0.13 mm of the truth over ±20° × ±15° on the rendered
  goggles, the light at the camera or 40° aside; none when the light is so far off the eye's axis that its reflection would
  be off the cornea); else typical values placed as if the subject looked straight ahead. The eye's shape is the model in effect's
  (a grid's measured cornea included), else the default's; nothing else from a grid's model.
  [D119](../decisions/119-by-hand-starts-from-the-glints.md), [D224](../decisions/224-calibrate-by-hand-starts-from-the.md), [D226](../decisions/226-one-glint-model-one-set-of.md)
- **The reference:** *The subject looks at the zero position on this frame* sets the
  camera's azimuth and elevation seen from the eye so the frame reads straight ahead, the globe
  staying where placed: gaze is right at zero whatever the center. The calibration then keeps each
  camera's image as an 8-bit gray PNG in its run (`images`, base64), so the zero can be
  looked at without the video, which a clinic may not keep. [D123](../decisions/123-a-reference-eye-position-with-its-images.md)
- *Follow the video* draws the model on the frames as they come, changing nothing.

**Through commands** ([8.4](#84-component-roles)): `calibration.start` holds the frame (phase
`placing`); `calibration.placing` gives each camera's image (gray, base64) and per eye the pupil,
glints, iris size, the rig's camera and where to start; `calibration.preview {placed}` how a
placement shows before it's applied (per eye `"eye"`, the eye as Apply would place it, the eye
model's values for one eye, and `"orientation"`, its turn by the pupil, w, x, y, z, absent without
one, which the interface draws as the eye mark does; or `"why"` it isn't placed; an eye's
`"pupil": [x, y]` in place of the frame's when following the video: `Calibration::placing` given
the placement in `TaggedSample::placed`); `calibration.place {placed}` fits it (one that doesn't fit is refused and
the frame kept); `calibration.stop` cancels. `placed`, the frame's
tag (`TaggedSample::placed`), is `{"left": {"center": [x, y], "mm_per_px", "shape": {"pupil_distance_mm",
"cornea_offset_mm", "cornea_radius_mm"}, "kappa_deg": [h, v], "corners"}, "right": {…}, "zero": bool}`;
a shape no eye has (`EyeShape::plausible`) is refused; none given, the default eye's.

**The model** is `oi/eye/model` with the grid's fields, so whatever reads it works as it is.
`source` `by hand`, `fitted` empty, `placed` per eye (`center`, `scale`, `shape`,
`kappa`, `zero`, `corners`); a grid's correction is taken out of effect (`FitResult::cleared`); its
model's `basis` is `by_hand`. Its file holds `placed`, and fitting again rebuilds the model from it.
One target afterwards moves the globe, keeps the rest, and records the drift: how good
the placement was. A grid afterwards starts from typical values. [D121](../decisions/121-one-target-after-by-hand-moves-the-globe.md)

**Against the truth** (rendered goggles, 0.045 mm per pixel): placed where the truth puts the globe,
gaze within 0.74° over ±20° (orthographic against a pinhole camera); with the zero, within 0.22°
over ±15°; the globe 5 px off, 0.66°; its size 10 % off, 1.70°.

*Not built:* the pupil-to-glint vector placed by hand; drawing with the camera's perspective; kept
images opened to place again; a second camera on the same eye; the eye center's ratio k
([UI-SPEC 5.6](UI-SPEC.md#56-the-roi-following-the-eye-draft)) from a placement; a person's
placement measured against the truth; the globe found from ellipses over many frames (8.10,
[D84](../decisions/084-eye-model-roles-are-the-plan.md)); several frames placed together; kappa from a look into the camera; `sam.gaze.iris`
([16.6](#166-a-segmentation-network-for-videos)) reading a placement.

#### 8.8.2 P4 in the eye model

The eye model computes gaze from the pupil, or the pupil-to-glint vector. With P1 and P4 both in the pipeline it reads P4 too (`oi/p4`, the fourth Purkinje image: [P4-SPEC](P4-SPEC.md)):
P1 is the glint the eye model already has (the cornea reflecting the light), P4 the reflection at the lens's back surface seen back out through the lens and the cornea: both the rig's light traced through the eye's surfaces and seen by the camera where it is (`eye_purkinje`, `eye_trace`, the ray tracer the renderer draws with), with the lens as one number (its back radius as a share of the eye's globe, the population's within 30 %, [D622](../decisions/622-the-lens-is-one-number-the-pupil-is-traced-through-the-cornea-and-sits-off-the-axis-by-an-angle-and-one-noise-rule-weighs-every-measure.md)), the pupil's decentration (an angle off the axis P1 and P4 follow, in the eye; the pupil is seen through the cornea with the same tracer, `eye_pupil_refraction`), and nothing else of P4 to fit (no turn radius, no zero). P4's part of the model
is `oi::eye_p4` (`eye_p4.cpp`): the parameters it adds to the grid's joint fit (each with a prior), where P4 shows with the fit's eye when the pupil's axis is where the fit has it, with its spread, its part of the model after the fit
(`settle`: what it came to and what it leaves at the targets, kept under each eye's `p4`), its fit with one target and by hand, gaze from it, and where it puts the eye's center (`center_seen_px`). So P4 is in the fit with
the pupil and the glint, the globe and kappa still the pupil's, and is not a part fitted on top. The eye model does the rest: placing by hand, one
target, the grid, the globe, the head and the slip, and its second stage, the regression of the residuals (8.5.3), which is the only stage after the fit. It is the same component, `oi.gaze.eye_model`, with its settings and one more, and gives
`oi/eye/model` (P4's values under each eye's `p4`; each eye's `glint_offset_px` is kept whoever reads the glints). Gaze is the model run backwards on P1 and P4 as two measurements, each weighted `kNoisePx` (0.1 px), solved with the eye's shift across its camera's view (the lights
are not collimated, so a shift moves them by different amounts), as it was seen (before a grid, the population's lens, 8.5.4). P4 is the only such signal: there is no hook for others (one implementation, [D597](../decisions/597-p4-is-an-option-of-the-eye-model-its-stages-are-the-cores.md)).

#### 8.8.3 N targets on a file

For recordings and videos of a calibration paradigm: a clinic's nine positions of gaze, a grid
another program showed, another system's sessions. The targets the subject looked at are known
(a targets file the stimulus wrote, or the file's own `oi/target`) or they are not (the person
types in each fixation's position); the fit is the grid's in every case.
[D608](../decisions/608-a-grid-on-a-file-asks-where-its-targets-were-a-targets-file-is-one-answer.md),
[D194](../decisions/194-n-targets-on-a-files-fixations.md)

**On a file, *Start calibration* of every gaze calibration with a grid asks where the targets were**,
unless the file says; live, nothing changes. *Calibration, one target*, the by-hand placement and
the reference tracker's teaching ask nothing.

- **The file gives them** (`calibration.list`'s `file_gives_targets`: a step gives `oi/target`, as
  OMLab Mobile's demos do): nothing is asked, and the run is the one below.
- **Otherwise the person chooses:** *Load targets file…* (the run below, on the file chosen) or
  *I don't have it* (the subject's fixations, as follows).
- **A command is told, not asked:** `calibration.start {component, procedure, "targets_file": path}`.
  With neither it behaves as the fixations' run. A path beats the file's `oi/target`; it is refused
  for a procedure of one target, for `calibration.target_eyes` monocular (a file's targets are seen
  by both eyes or one), and from a caller on another computer (the path is read on the engine's:
  playback and reprocessing are local only).

**On the targets the file gives:** the whole file run through as fast as possible, nothing recorded
(as the reference tracker's run, OMLAB-SPEC 5.1), each frame's target read from the targets file or
the frame's own `oi/target`. A target shown from one frame to the next that has another (or none)
is a **visit**; each visit that kept a frame is a target of the run, in order of appearance, and
its frames are those from its first plus the settle time (`settle`, counted in the file's time,
whatever pace the frames are processed at) to its last. **The k-th visit to a place is the next
pass at it** (`target_pass`), so the estimate on left-out targets leaves a pass out when there are
passes (8.8.6). A visit with no frame past the settle is not a target, and the event says so; a file
that leaves too few targets is refused by the fit, and the models stay as they were. The run ends
with the last row when it shows no target, else with the file, and the app plays the file again
paused where it was. Every n-th frame of a file over 12,000 is kept. A target that moves is not a
grid: each position would be a target; the file is for steps. While it runs, `calibration.status` says
where the targets are (`places`: [h, v] of each, all of a targets file's from the start, those seen so
far for the file's own `oi/target`) and which is in force on the frame processed (`place`, -1 for
none), for an interface to draw: `target` counts the visits so far and is not an index of the
procedure's own targets.

**The targets file** (`targets_file.hpp`, [file-formats.md](../file-formats.md)): tab-separated,
the header `frame_number`, `h`, `v`; a row holds until the next; empty `h` and `v`: no target from
that frame; none before the first row. `frame_number` is the frame set's number as a recording's
samples have it (`FrameSource::frame_set_at`: a recording's `_frames.tsv` `set`, found as an event's
frame is; a plain video's frame index from 0); a row on a set the recorder dropped takes the next
recorded. `h`, `v` are Fick degrees, h to the subject's right and v up. Refused, naming the line: a
frame that is not a whole number, `h` without `v`, a value that is no number or is beyond 90°, rows
not in increasing order, no row that gives a target, a row after the file's last frame.

**The run** (8.7) is a grid's, and `targets_file` says the rows (`{"name", "rows": [[frame_number,
h, v], …]}`; `{"output": "oi/target"}` when the file's own gave them), so fitting again works from
the record alone. The models' `by` ends with "on a targets file" or "on the file's own targets".

**On the subject's fixations** (*I don't have it*, [D194](../decisions/194-n-targets-on-a-files-fixations.md)),
a grid runs on a stretch of the file whose targets the file doesn't say: the data recorded during
the paradigm is clustered into fixations, and the person enters their positions in degrees; then it
fits as usual.

1. **A stretch of the file** (`calibration.start {component, procedure, "window": [first, last]}`, the
   file's frames; by default from the frame shown, a minute's worth): run through as fast as
   possible, nothing recorded, as the reference tracker's run is (OMLAB-SPEC 5.1); a minute of the
   file at most, and 12,000 frames (every stride-th of more). Tracking or not; refused while
   recording. With its last frame in, the run through ends (the source stops: tracking says
   finished; the app stops it, plays the file again paused where the stretch starts, and opens
   Calibrate), and what was found waits for its targets, tracking or not (phase `typing`), until
   they're typed in, the procedure is stopped, or the file closes.
2. **The rough gaze:** the calibration's own (`oi/gaze/conjugate_angles`, from its
   model in effect) when it's there wherever the pupil is; else each eye's pupil through an average
   eye (8.8: the degrees per pixel the rig's camera gives for a point 10.4 mm from the eye's
   center), about where it was most of the stretch (its median), the eyes averaged. Rough, its zero
   unknown: enough to find fixations and tell the targets apart. A calibration that gives no gaze
   in degrees can't run on fixations. [D187](../decisions/187-fixations-rough-gaze-through-an-average-eye.md)
3. **Fixations** (`fixations.hpp`): from a frame, each next frame within 1° (`spread`) of the center
   so far joins; a frame beyond it is passed over, and the gaze staying beyond for 20 ms (two frames
   at least) ends the fixation, as do a frame without gaze and a gap of more than 0.1 s; 0.15 s at
   least. The 1° widens to 3.5 times the gaze's noise (from the median step between frames): 0.5°
   of noise makes it 1.75°. [D212](../decisions/212-fixations-by-center-not-a-dispersion-window.md)
4. **Clusters:** fixations whose centers are within 2° (`radius`) are on one target (the closest
   two merged while closer, centers weighted by how long each lasted), numbered in the order first
   looked at. One held less than 0.3 s altogether is offered discarded: a glance.
5. **Suggestions:** the kept clusters matched to the grid's targets (the procedure's,
   its amplitude as set now), moved and scaled (0.5 to 2 times) together onto them, one cluster per
   target, none further than half the closest two targets' distance; the matching that places the
   most fixation time wins, then the closest, the scale nearest 1, the smallest shift. How far the
   clusters spread against the targets (`scale`) says when the grid isn't what was shown. [D188](../decisions/188-targets-suggested-from-the-grid.md)
6. **The targets** (`calibration.place {"placed": {"targets": [[h, v] or null, …], "version": n}}`,
   one per cluster, null: discarded): each kept cluster's fixations' frames tagged with its target,
   and the component's grid fit, as live. Targets that don't fit are refused and what was found kept,
   to correct; so is an answer to an older finding (`version`).

**Through commands** (8.4): `calibration.fixations` gives what was found: the stretch (`window`;
`collected`, what was run through; `asked`), its frames and those with gaze, `gaze_from`
(`calibration` or `pupil`), the spread used, each cluster (where the rough gaze was, `seconds`,
`frames`, `keep`, the `target` suggested, its fixations' times), the grid's `targets`, `scale`, and
the gaze over time (`trace`, about 3,000 points at most, each frame's cluster with it). With
`window` (within what was run through), `spread` or `radius`, it finds them again: a new `version`,
the grid as it is now.

**The run** (8.7) is a grid's (`procedure` `grid`): its frames are the kept clusters', each
tagged with the target typed in, and `fixations` says how: the stretch, `gaze_from`, the spread,
radius and shortest fixation, and each cluster (where it was, how long, its target's index, null when
discarded). Fitting it again works as for any grid. The models' `by` ends with "on fixations".

**Against the truth:** synthetic eyes at 250 Hz looking at a ±10° grid's targets, 0.7 s each, in
another order, nothing calibrated (`test_playback.cpp`): found through an average eye, nine clusters
in the order shown (scale 0.99), each suggested its right target; fitted, 0.06° per eye on left-out
targets, as live. Noisy video (`test_fixations.cpp`: 30 frames a second, 0.5° of noise, ±20°, the
gain 0.9 and the zero 6° off): the nine, and their targets.

*Not built:* targets suggested from a file that gives them (`oi/target`); a cluster split, or two
merged, by hand; targets typed in kept when found again; fixations found in each eye apart (an eye
that deviates); a stretch longer than a minute; live, on the last minute's frames.
#### 8.8.4 The eye model fitted from eye movements, by the iris

**Status:** a procedure, *From eye movements* (`movements`), the 3D eye model's fourth, below; the
test `tests/test_iris_fit.cpp` (hidden: `[.iris-fit]`) measures it and also makes the demo videos'
eye models (`[.sample-eye-models]`). It cannot fit kappa or a reference position, since it doesn't
know about targets. [D229](../decisions/229-torsion-through-the-cornea-the-eye.md)

- **The loss:** each frame's iris read through the eye model and its cornea (`IrisPattern`, 8.5.1),
  against one reference frame read through the same model; the mean peak correlation over the frames
  (a frame not read counts 0). If the globe is where it is and the size it is, the iris unwraps the
  same on every frame but for its torsion; wrong, each frame unwraps as if the eye were turned
  otherwise. The reference is re-read through every model tried, so it carries no model of its own.
- **The reference, from the frames alone:** no model and nothing known of the recording. Of the
  frames both eyes have, both pupils no faster than their medians (not in a saccade), the one whose
  less round pupil is roundest (the pupil ellipse's short axis over its long one: the eyes looking
  nearest the cameras). One moment for both eyes, so each eye's torsion is zero at the same moment:
  with each eye its own frame, the difference between the eyes' torsion at those two moments reads
  as a turn of the cameras. **One reference frame for the whole fit,** so that the loss does not
  jump where the best frame would switch among near-ties. [D238](../decisions/238-iris-fit-from-the-frames-alone.md),
  [D233](../decisions/233-torsions-rings-on-the-iriss-tissue.md)
- **The parameters:** each eye's globe, where it shows in the image and its size (its pixel size at
  the pupil); kappa, the reference direction and the camera stay the model's (as Calibrate by hand
  places them, 8.8.1). The size kept within 30 % of where it starts, a plain bound: the iris alone
  would let it grow until the eye barely turns, a weak optimum.
- **The fit:** from where Calibrate by hand starts (the first glint and the nearest light, the rig's
  size), a coarse look within ±45 px and ±15 % (the correlation falls off within 20 to 30 px), then
  Nelder–Mead. On every tenth frame of the demo videos (about 390 an eye), about a minute
  (`iris_fit.hpp`: the frames, the reference, the loss and the search, the procedure's and the
  experiment's).

**The procedure, *From eye movements*,** is meant mostly for videos that don't include a calibration
sequence: it works with what it has, with no targets and no interaction with the subject.
[D242](../decisions/242-from-eye-movements-a-procedure.md) A procedure that refines (`ProcedureInfo::refines`), the only
one, its run the eye model's own ([8.1.1](#811-calibration-runs)):

- **Frames as they come,** live or a file playing; no targets. The run asks for the cameras' images
  25 times a second and hands the frames that have them to its own thread, which refines. A frame set is kept when it
  adds eye positions (the pupils' places in 10 px bins, three a bin, 300 sets at most). Tracking
  stopping (a file that ended) leaves it to finish on what it has.
- **After the first 2 s and 30 sets:** the reference moment (above), kept; each globe from where
  Calibrate by hand starts (the placement in effect, else the first glint and the rig's nearest
  light, else the eye looking straight ahead), a coarse look, then rounds of Nelder–Mead (16 scores
  each) on the sets so far, both eyes at once.
- **It ends** when the eyes have turned at least 10° across horizontally and vertically (through the
  model so far: a floor, below which the eyes barely moved; how far they did is in the result), 100
  sets are kept, and each globe has stayed within 0.5 px and 1 % for 3 s; then the same
  fit from two other reference moments, whose spread is how well each globe is known (the reference
  frame moves it most, below). *Use it now* (`calibration.finish`) ends it with what it has; *Cancel*
  (`calibration.stop`) fits nothing. `calibration.refining` says how it stands (`phase`,
  `progress`, `message`; per eye the globe, its score each round, the sets kept, how far the eye
  turned, the spread once checked; the latest frame kept and each eye on it as the model so far
  places it, `"eye"` and `"orientation"`, as `calibration.preview` gives them).
- **The placement goes to Calibrate by hand's fit** (8.8.1): each globe's center and pixel size,
  the start's shape, kappa and corners, and the torsion reference from its reference moment
  ([8.5.1](#851-torsion-from-the-iris-pattern)). The model's `source` is "by the iris", each eye's
  `placed_by` "iris", its quality `by_iris` (per eye the sets, the reference frame, the score, how
  far the eye turned, the spread); its `basis` **by_the_iris**, a value of its own after `by_hand`:
  no target has checked it.
- **Measured** (the hidden tests `[.iris-fit]` and the app): on the demo videos playing,
  done on its own in 49 s, the left globe at (172.7, 111.7) px, within 3.5 px and 2.4 % with other
  reference moments, the right at (120.4, 92.9) px, within 2.2 px and 3.2 %; another run in the app,
  its reference moment another frame, (171.9, 111.5) and (120.7, 98.4) px, within 2.7 and 5.1 px: the
  runs differ by what each says it's known to. On the rendered eyes as live cameras, done in 30 s,
  the globes (−2.2, −1.3) and (+3.2, −3.1) px off the truth, the spreads 6.7 and 2.0 px.

The rendered frames of the tests go through the app's own steps (`oi.pupil.centroid` and
`oi.glints.blob`, as the demo's), nothing in them is made special, and the reference is chosen as
above. [D238](../decisions/238-iris-fit-from-the-frames-alone.md)

**Against the truth** (the realistic rendered eyes, their cornea ray-traced, through the app's steps:
160 frames, the eyes moving as the renderer moves them, about ±21° × ±12°; kappa 7.5° nasal, the fit
given the typical 5°; from what a setup knows: the median pupil, 30 and 39 px off the globe, and the
rig's pixel size): the globe within (−1.7, −3.9) px and 5.8 % of its size, the reference the
roundest pupil (frame 365, 0.994); the loss scores the fit above the truth (0.967 against 0.960),
the model against the eye drawn (below).

**On the demo videos** (torsion over the recording from frame 250, the reference the fit's, frame 50
for both eyes):

| The eye models | mean correlation | both eyes measured | left − right | the two eyes' gaze, left − right |
|---|---|---|---|---|
| where Calibrate by hand starts | 0.55 | 91 % | 0.29° | +23.6° horizontally, −0.4° vertically |
| fitted by the iris | 0.63 | 97.3 % | 0.26° | +7.1° (+5.7 to +9.5), +2.0° |

The fit never sees the other eye or a target, yet the eyes' gaze comes together: what's left
horizontally is about the vergence of a look 50 cm away with the typical kappa, and vertically
about the cameras' relative pitch the joint fit finds (+2.2°, below).

**The demo's eye models** (`sample-videos/JorgeEyeModels.json`) are this fit's: the left globe at
(172.3, 111.0) px, 0.0719 mm a pixel, the right at (119.7, 93.3) px, 0.0738 mm a pixel. Torsion
through them 95 % and 0.27° (8.5.1). [D233](../decisions/233-torsions-rings-on-the-iriss-tissue.md)

**How well the globe is known: to the reference frame.** The sandwich (below) says ±0.1 to 1 px; the
reference frame moves the globe far more. On the rendered eyes, the left globe lands (−1.7, −3.9) px
off with its own roundest frame, (−1.5, −3.2) px and 3.2 mm deep with another, and (−7.1, −9.8) px
and 9 mm deep with the frame both eyes share (below). On the demo videos the left globe lands at
(172.3, 111.0), (172.6, 115.2) and (170.9, 108.8) px with frames 50, 191 and 720 as references, and
the fit on the full-quality recordings (the same frames, lossless) 2 to 3 px from the compressed
ones' with the same rule, its reference frames another. A reference from several frames (8.5.1's
open question) is what this needs; until then the globe is known to some 5 to 10 px.

**Both eyes together** are one rigid model of the two eyes: the head's frame the eyes' own (the
point between them, y toward the left eye), each camera placed against its eye where its globe
shows and how far (the iris's fit, above), and turned in the head; each line of sight from the
pupil seen through the cornea, the eye turned as Listing's law says and by its torsion as measured,
kappa fixed in it. Two lines of sight that meet lie in one plane with the line between the eyes'
centers: their elevations about it are equal, whatever the distance. The disparity between them on
every frame both eyes have (soft L1), with the eye model's priors (kappa 2°, the rig's turns 10°),
by `fit_with_priors`. [D213](../decisions/213-both-eyes-fitted-as-one-rigid-model.md)

- **What the data determine** (how much of each parameter's spread the data give, against its
  prior): the **nasal kappa** (left and right opposite), because both eyes rolling the same way (a
  head roll) turns it into opposite vertical offsets; the **cameras' relative roll**, which tilts
  one eye's lines against the other's more the further the eye looks aside; and one **vertical
  alignment** between the eyes, a relative pitch of the cameras or a difference of vertical kappas:
  the data can't tell those two apart (correlated 0.98), so the fit keeps one, the relative pitch.
- **What they don't, held:** what the two eyes share, the cameras' shared turn (the head's reference
  direction: a target's) and a kappa both eyes share, which turn both lines of sight alike; the
  cameras' relative yaw, which only the distance looked at sets; the eyes' distance (the meeting
  doesn't depend on it); and the globes. Left free, each takes up other errors: the shared kappa
  goes to 15° and the cameras' shared yaw to 7° on the rendered eyes, and on the demo videos the
  globes to 20 mm from the camera, where the eyes barely turn and any lines of sight meet. So
  each globe is its own eye's, by its iris, and only the three determined numbers are fitted.
  [D214](../decisions/214-joint-fit-holds-what-data-cannot-tell.md)
- **Each globe by its iris** carries an uncertainty from the frames' own spread (the M-estimator's
  sandwich over blocks of about a second): ±0.1 to 1 px and ±0.02 to 0.2 mm. It measures the noise,
  not the reference frame's part (above) nor the model's mismatch. **What moves it** (a diagnostic,
  the assumptions taken away one at a time; measured with the reference made straight ahead and the
  truth's pupils, not yet repeated with the app's steps): not the search, kappa or the rig. With the
  truth's kappa and the cameras as they are the right globe is still (+1.6, −4.0) px and 2.4 mm off,
  and the loss is higher there than at the truth (0.9534 against 0.9519): the loss itself is biased.
  It follows the iris: the left eye drawn with the right's iris is (−1.8, −2.9) px and 2.2 mm off,
  and the right with a third iris (+1.4, −3.6) px and 2.0 mm; the same way in both eyes (deeper,
  lower, mirrored across). So it is the model against the eye drawn (one refracting surface against
  Le Grand's two, the iris's plane and root), by an amount the iris's texture sets: 0 to 5 px and 0
  to 4 mm on these eyes. The globes' uncertainty is that, not the sandwich's.

**Against the truth** (two rendered eyes through the app's steps, 160 frames, the eyes moving
together as the renderer moves them and rolled together up to ±10°; kappa 7.5° nasal, the 5° prior's
mean away; the fit given a rig with the cameras turned wrong, the relative roll −3°, pitch −1.5°;
each globe by its iris from its median pupil at the rig's distance, the reference frame 760 for both,
its torsion −5.2°): the globes (−7.1, −9.8) px and 9.0 mm deep, (+3.8, −4.4) px and 4.7 mm; torsion
within a median of 0.15° and 0.19°; the nasal kappa 8.7° ± 0.1, the relative roll −2.4° ± 0.2, the
relative pitch −4.2° ± 0.03, the vertical alignment taking the globes' errors.

**On the demo videos** (the rig's cameras 50 mm in front of each eye through a mirror, a guess for
these goggles; the lens's center taken at the image's, which a turn of the camera absorbs):

| | the vertical disparity, median (robust SD) | torsion left − right (robust SD) | both eyes measured |
|---|---|---|---|
| each globe by its iris, kappa typical, the rig's cameras | +2.2° (0.81°) | 0.67° | 97.3 % |
| the joint fit: nasal kappa 7.5° ± 0.1, relative roll −2.4° ± 0.1, relative pitch +2.2° | −0.02° (0.49°) | 0.60° | 97.3 % |

The two eyes then move together vertically through the whole recording; horizontally they converge
6° to 10.5° (5 to 95 %), a look 35 to 55 cm away with that kappa. The gaze spans about ±40° (1 to
99 %), wide, but the subject may have looked that far. The eyes' size is what the iris determines
least (the fits put it between 0.072 and 0.080 mm a pixel, its depth kept within 30 % of the rig's,
a plain bound), and it scales every angle by as much: about ±5 %, not the span. The relative pitch
follows the reference frame through the globes (+0.8° to +4.2° with different reference frames); the
nasal kappa 7.5° to 7.9° and the relative roll −1.7° to −2.4° throughout.

*Not built:* a reference from several frames; the binocular fit as part of the procedure; the iris
of eyes whose iris shows little texture; the pupil's own refraction for gaze (8.5.2).

#### 8.8.5 One fit, several kinds of evidence (draft)

**Status:** not built. [D215](../decisions/215-one-fit-several-kinds-of-evidence.md)

**One eye model, one fit:** each procedure gives the fit its evidence; the fit is the same. Each kind
determines some of the model better than the others:

| | targets (N points) | the iris over many frames | the two lines of sight meeting |
|---|---|---|---|
| where each globe is | yes, traded against kappa and the camera's direction | best | no |
| the eye's size | best, from the targets' spread | weak | no (degenerate left free, 8.8.4) |
| kappa, the nasal part | yes | no | yes, with torsion (a head roll) |
| the vertical alignment between the eyes, the cameras' relative roll | yes | no | yes |
| the direction both eyes share (straight ahead) | only targets | no | no |

**Each term weighed by its own spread:** the targets' gaze errors, the disparity's measured spread,
and each globe's iris fit by its sandwich (8.8.4) plus a floor for the model's mismatch (the
sandwich measures the frames' noise: ±0.3 px against 1 to 8 px off on the rendered eyes), the floor
a setting like the eye model's priors (`prior.*`).

**Each procedure updates what its evidence determines, the model in effect the prior for the rest**
[D216](../decisions/216-each-procedure-updates-what-it-determines.md); no order of authority:
- **From eye movements** (a stretch of a file, or live a few tens of seconds looking around,
  ideally with some head roll; no targets): the globes from the iris; with two eyes, the nasal kappa,
  the cameras' relative roll and the vertical alignment. When nothing in effect gives the direction
  both eyes share, **straight ahead is their median gaze, along the rig's forward axis** (as
  `sam.gaze.iris`'s whole file), set as the cameras' shared turn; gaze then reads its own
  basis, *movements*, until a target gives the direction. It fails where the task biases the gaze
  (a screen below the eyes, a monitor aside): a target corrects it.
  [D217](../decisions/217-straight-ahead-is-the-median-gaze.md)
- **One target:** after a grid or movements, the drift: it **shifts the globes** for the head
  having moved against the cameras, keeping size and kappa, and records how far off the model was. At
  one gaze position a globe that moved and a camera that turned look alike; the head moving is far
  likelier, so the globes move (an assumption, said so). Before anything else, it places an average
  eye. [D218](../decisions/218-one-target-shifts-the-globes.md)
- **A grid:** what targets determine (size, kappa with its shared part, the globes), with the iris
  and, for two eyes, the lines of sight meeting, from its own frames, as an option (on when the iris
  is read; off to compare).

**The pupil's size, later:** each eye's kappa at a reference pupil size plus a slope with size,
fitted when the pupil's size varies enough in the frames a fit uses, held at zero otherwise.
[D219](../decisions/219-pupil-size-as-a-kappa-slope.md)

*Open:* the iris's floor measured per setup, or a typed setting; the movements' stretch live (how
long, what to ask the subject).

#### 8.8.6 The grid repeated, and the error estimated on frames it was not fitted on

A gaze calibration reports what it does on frames it was **not** fitted on, by one mechanism for every calibration with targets
(`estimate_error`, `calibration_estimate.hpp`): its own `fit()` runs again on some of the run's targets and its gaze is scored on the
rest. A calibration has no code of its own for it; the 3D eye model's second stage and a regression's smoothing are chosen again inside
each refit. There is no separate validation procedure. [D568](../decisions/568-the-grid-repeats-and-the-error-is-estimated-by-leaving-a-pass-or-a-target-out.md)

- **Repeats.** `calibration.<component>.repeats` (1 to 10, 1 by default; beside the grid's five settings, **changing**, not promised
  with them): the whole grid shown that many times **in the same order**, each pass a complete set of the places, then the center again
  last **once**, not at every pass's end (8.12: the first look at it is often late). A 9-target grid with 3 repeats shows 28 targets. The settle and
  collect times apply to every target shown; the first target of the run has `calibration.first_settle` more. Each target says its
  pass: `pass` and `passes` in the status and the `target` events ([8.3](#83-targets-and-who-shows-them)), and the run keeps each
  target's pass (`target_pass`, [8.7](#87-the-calibration-record)). The center's extra look belongs to the last pass. A monocular run
  shows each place of each pass to the left eye, then the right; a run on a file has no passes.
- **One pass: leave one target out** (`method: leave_one_target_out`). Each target in turn, with every look at it (the center's two,
  both eyes' looks in a monocular run), is left out; the calibration is fitted on the others and scored on it. A target outside the
  convex hull of the others' places (the four corners of a 3 × 3 grid, the tips of a cross, the ends of a row) is scored by
  **extrapolation**, and says so (`extrapolated`), by a general rule and not by the grid's shape. The estimate reads high: a fit
  of the other targets is worse than the fit of all, and an edge is not the middle. On the synthetic eyes of the test (a smooth
  displacement the model has no term for) it is 0.80° against 0.59° for the fit's own error; the corners are not the only targets that
  read high.
- **Several passes: leave one pass out** (`method: leave_one_pass_out`). Each pass in turn is left out; the calibration is fitted on
  the others and scored on that pass: a **new look at every place calibrated**, from a calibration of one pass fewer than the real
  one. With two passes it is the split-half, each way round. It shows drift, slip and noise between passes (`per_pass`: the pass in
  which something moved has the largest error); it says nothing of places between targets. On the synthetic eyes of the test it
  agrees with the error of a calibration of two passes on a pass it was not fitted on (0.582° against 0.584°, 12 runs).
- **A target's error** is the angle between the direction the target has for that eye (8.12: each eye's own) and the gaze the
  fit without it gives for the **median** of the frames collected there: the calibration's accuracy, not the scatter of single frames,
  and not moved by a blink in the frames left out, which the fits themselves are robust to. For a calibration fitted on both eyes at
  once (`webcam.gaze.embedding`) the keys are `both` and the target is the one shown. A target looked at in every pass counts once: its
  error is the RMS of the passes'. **The totals** are the RMS over the targets, each counting once, and the largest; the **headline** is
  the larger of the eyes' RMS.
- **Where it is.** The calibration's first model (the eye model before the head model; the regression's) carries it in its
  quality, `estimate`, so it is in the calibration record ([8.7](#87-the-calibration-record)) and in `models.list`; the run's result
  (`calibration.status`'s `result`), the run's `end` event and `calibration.refit`'s answer carry it too. Always an object that says
  `estimated`: `method`, `passes`, `folds` (the refits made), `label` and `summary` (in words), `error_deg`, `max_deg` and `targets`
  per eye, `per_target` (`h`, `v`, `extrapolated`, `<eye>_deg`) and, with passes, `per_pass`. One target (drift correction) has none of
  its own and keeps the estimate of the model it corrects.
- **Not estimated, and why**, in the estimate's place, never a missing field: `{"estimated": false, "why": …}`. One target; placed
  by hand, refined from eye movements or taught by another tracker (no targets to leave out); a fit that cannot be made without a target
  (`a fit without a target said: …`, the fit's own reason: the eye model needs five looks, so a row of three places cannot be fitted without one); a fit
  that was not made (`not fitted`). When only some of the fits cannot be made, those targets are not scored and `note` says so.
- **What it does not do.** It does not hold or refuse a fit: the models take effect as they always did, whatever the estimate.
  It is no replacement for a check on a held-out task. The fit's own error, on its targets (the eye model's `error_deg`, the second
  stage's left-out error in its own table, a regression's smoothing choice), is still in the model, beside it, and the second
  stage's keep rule still decides on its own held-out error. Interfaces show the estimate as the headline: the result line, a table of
  every target in Models in effect, and beside each target on the gaze field ([UI-SPEC 12](UI-SPEC.md#12-calibrate)).

### 8.9 The camera calibration

**The pipeline never sees a mirror.** Every image the views, the steps, the recordings and the models see is as if a virtual
camera saw the eye directly. A camera behind a hot mirror gets its frames flipped left to right before anything sees them, in the same
pass as its `rotation` (`Frame::correct`: turned, then flipped, one copy; the frame says both in its `FrameInfo`), so no model, step or
overlay has a mirrored branch: the pupil moves left in the image when the eye turns to the subject's right, the subject's left is the image's
right, an eye turning clockwise as the subject sees turns counterclockwise in that image, and the nasal corner of the left eye is the image's left. A camera's pose and lens
describe the corrected image: the stored numbers are the plain camera's (its body's right is its image's right); where a mirror puts a
virtual camera is #97's. [D519](../decisions/519-the-pipeline-never-sees-a-mirror.md)

**The rig is the setup's; the eye model is the subject's.** The **rig**: each camera's lens, whether
its frames arrive flipped (it sees the eye through a mirror), where it is relative to where an eye usually is, what it's fixed to
(the head or the world), and the lights; the same for every subject, typed in once or the source's.
The **eye model**, fitted each session: where this subject's eye is relative to the camera (so the
pixel size at the eye and the camera's direction seen from it), the globe, the cornea and kappa,
starting from where the rig says an eye usually is. The iris's true width is the subject's
(the typical width, [8.13](#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)). [D79](../decisions/079-the-rig-and-the-subject.md)

**The settings** (`rig.hpp`), declared with the source's cameras: for each camera, `rig.camera<N>.*`,
`fixed_to` (`head` or `world`), `mirror` (the frames arrive flipped left to right: the engine flips them back, in the pass that applies the rotation, before anything sees them; a recording plays back with it off: its frames are already flipped back), `rotation` (0, 90, 180 or 270°: how the camera is mounted. The engine turns its frames clockwise by it before anything sees them: the views, the steps, the recordings (a recording plays back with 0: its frames are already turned). Every other number of the camera, the pose, the roll, the lens and the sensor's size, describes the image as turned and flipped back; `roll` is the small turn a calibration finds and never turns the image. While tracking, a change of either changes the data the steps run on (SPEC 7.3) and forgets the models; not while recording. A rotated or flipped camera's hardware ROI stays in its sensor's axes, so it can't be moved from the Cameras view, and *Center eyes* names a rotated one as not centered), its pose in the rig's frame (`x`, `y`, `z`: mm forward, to
the subject's left and up from the point between the eyes, the head at rest; `yaw`, `pitch`: where its axis points, Fick angles with the subject's signs,
SPEC 9.3, yaw 180 facing the subject; `roll`, the image's turn,
[8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)), its lens (`focal_length`, `pixel_size`, `principal_x`,
`principal_y`, `k1`, `k2`, `k3`, `p1`, `p2`, as OpenCV's, at their defaults (no distortion, the
center, square pixels) until the camera calibration or the device measures them; what uses them
takes more as it needs) and the sensor's whole size
(`sensor_width`, `sensor_height`, [8.12](#812-the-eyes-places-parallax-and-the-head)); shared, the
lights (8.9.1). Where the eyes are is the head model's
([8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)): a typical head's,
63 mm apart, until a calibration finds this subject's.

Each eye sees a camera from its own side and distance, worked out from the camera's pose and where
the eye is (a typical head's, else the head model's): nothing typed is from an eye. The rendered
eyes' presets place their cameras facing the eye they see, aimed at its pupil looking straight
ahead (`camera_facing()`); with nothing kept or given, a camera faces the eye it sees (a typical
head's) at 50 mm, its frames flipped (a mirror), an 8 mm lens on 3.45 µm pixels (`default_camera_rig()`). **The
pixel size at the eye** is a pinhole's at the pupil, `pixel_size × (distance − pupil distance) /
focal_length` (`CameraRig::mm_per_px(depth)`), `distance` from the camera to that eye's center (the Rig tab says it from the cornea's tip, 13.5 mm less on the typical eye, [D527](../decisions/527-the-rigs-distances-are-shown-from-the-corneas-tip.md))
and the pupil's distance the eye's (the eye model's; the default eye's, 10.4 mm, where eyes usually
are), the rendered eyes' exactly. The globes placed
in 3D (8.12) use the pinhole (focal length, pixel size, principal point, sensor size); the eye model's
own gaze is orthographic about the globe. *Not used yet:* the distortion. [D89](../decisions/089-lens-full-model-with-defaults.md)

**Distances are kept from the eyes' centers and shown from the cornea's tip.** The head's frame and the math are built on the eyes' centers of
rotation; what can be measured when a subject is placed is the cornea's tip. A distance of the rig along x (the screen's, `rig.screen.distance`, default 600 mm
from the tip, kept as 613.5 from the centers; each camera's `x`, and a light's forward place) declares `shown_offset` (`ParamDesc`, in `settings.describe` as `shown_offset`): the interface shows the
kept value less it and keeps what is typed plus it, and the Rig drawing's axes start there too, so the numbers on the cards read off the drawing; the camera card's readout is from the cornea too. The offset is the typical eye's, 13.5 mm
(`typical_cornea_tip_mm()` = the default eye's `apex_mm()`), not this subject's: the rig is the same for every subject. Files, scripts and the engine
hold the kept numbers. [D527](../decisions/527-the-rigs-distances-are-shown-from-the-corneas-tip.md)

**Steps read the rig from the settings' snapshot** (`SettingsSnapshot::rig()`;
[8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)): the `rig.*`
settings decoded when one changes, a part per camera with the lights copied in, the same object in
every snapshot until then. `calibration.list` lists, under `rig`, whether every camera is known
(`known`).
[D269](../decisions/269-the-rig-on-the-settings-snapshot.md)

**Kept with the profile:** the `rig.*` settings are the profile's like any other, saved with it, and
a change to them (typed, or a camera calibration) is an unsaved change; a built-in profile is kept by *Save as…*. Where the profile
gives none, the declared defaults: nothing is copied into the rig from a source when it is chosen, when a profile loads or at Start
([8.15](#815-the-rig-is-settings-sources-deliver-frames-draft)). The built-in profiles carry the rig of their camera type, and a rig is
started from one by copying its profile. A profile that is loaded puts the rig back as it has it (`reset_to_defaults` resets `rig.*` with
the rest). `rig.reset {"camera": N}` puts a camera's back as the profile has it (the declared default for a value it gives none),
`rig.reset {}` what they share. Nothing is kept on the computer. **Recordings and
calibration records keep a copy:** a recording's rig is the cameras' while it plays (the profile's set
aside); a calibration record's runs have the `rig.*` settings and each view's camera (`frames.cameras`), and a
refit uses both. The screen is part of the rig (`rig.screen.*`; Calibrate's *Targets are shown on*
shows the same numbers), its settings kept with the profile like the rest.
[D251](../decisions/251-rig-kept-with-the-profile.md), [D82](../decisions/082-rig-saved-with-the-cameras.md)

**Who reads it:** the 3D eye model (each camera's place and lens; the lights, for the cornea's center
from the glints) and every reader of where the globe is (8.12); `oi.head.sensor` and `oi.head.slip`; the
regressions (an average eye's map, the shift rule's range: 8.10); `sam.gaze.iris`; and every procedure
that shows targets, placed on the rig's screen (`rig.screen.*`).

**Settings · Rig** ([UI-SPEC 4](UI-SPEC.md#4-setup)), a view of the profile before
Data pipeline, draws the rig in 3D and edits it, with what every camera would see (`rig.preview`,
drawn by a source that simulates eyes, `SourceInfo::preview`). Its *Camera calibration* card
measures the cameras, all at once, by the iris or with the printed dot grid (below). In the Data
pipeline a *Rig* box at the start of the calibration band, with lines to what reads it, opens it.
[D81](../decisions/081-settings-rig-draws-the-rig-in-3d.md)

**How it's calibrated:** typed in, or the source's; or by the Cameras stage's
procedures, by the iris and with the printed dot grid (the old OpenIris's camera calibration tool:
[8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)).
[D80](../decisions/080-typed-in-first-a-tool-later.md), [D249](../decisions/249-with-the-printed-dot-grid.md)
*Not built:*

- **From the device:** a headset's own calibration of its cameras ([VARJO-SPEC](VARJO-SPEC.md)
  question 6). **The mirror checked by the images:** the pupil moving right in the corrected image as the eye turns to
  the subject's right says the setting is wrong; the printed grid does check it: a grid that looks mirrored in the corrected image says Mirror is set wrong. Neither asked for yet.

#### 8.9.1 The lights

The lights are the rig's, not each camera's, and are declared as the cameras are: `rig.lights` says how many (0 to 32, `kMaxLights`), and each light has its own
settings `rig.light<N>.x`, `.y`, `.z`, `.yaw`, `.pitch` and `.beam` (N from 1, as the glints' columns are; all 32 are always declared, as `rig.camera0` to `rig.camera7`
are, and the count says how many count; a light is never renumbered: one added is the last, and the last is the one removed). A light's place is in mm from
the point between the eyes (x forward, y right, z down), where it points (yaw and pitch, as a camera's: Fick angles with the subject's
signs, yaw + to the subject's right, pitch + up, 180 and 0 facing the subject) and its beam (the angle about that
axis at which its intensity is half, 1 to 89 degrees, 37 by default), all fixed to what `rig.lights_fixed_to`
says, the head or the world. A light reaches an eye by how near the eye is to its axis, cos^n with half at the beam, and
not at all behind it: the other eye's light lights this eye dimly or not at all. Only the numbers are stored. **The Rig tab's Aim control fills them in**
(`AimAt`, `aim_angles`, `aim_target_of`, `rig.hpp`), for a light as for a camera: *at the left eye*, *at the right eye* or *at the point between the eyes* write the yaw and pitch that point
from the thing's place at the typical head's eye or the rig's origin, never the subject's measured eyes; *custom* leaves them to type; the control shows the option the
stored angles match (within a quarter of a degree), else custom; a light that points at an eye keeps pointing at it when it is moved there. A light added by hand
starts pointing at the nearer eye. [D511](../decisions/511-a-light-has-a-direction-and-a-beam.md), [D539](../decisions/539-cameras-and-lights-are-declared-and-drawn-alike.md) The 3D eye model reads the lights' places: to place the globe by hand from the
glints ([8.8.1](#881-the-eye-model-placed-by-hand)), for the cornea's center the slip
follows (8.12), and for where the glint search looks for P1 (`eye_glint`, [P4-SPEC 7](P4-SPEC.md)).
[D78](../decisions/078-lights-are-the-rigs-not-cameras.md), [D201](../decisions/201-the-lights-stay-the-rigs.md)

**The lights change while tracking:** `rig.lights`, `rig.light<N>.*` and `rig.lights_fixed_to` are live like the rest of the rig (not while recording or calibrating).
The steps read the lights from the rig in the snapshot, which is decoded again when a rig setting changes, so they follow at the
next frame. A fit on the glints (the eye model with the glints in its pipeline, with P4 or not) was made with the other lights: it is forgotten when a
*person* changes them (the interface or a remote client; a source's own sync is not a person), and a fit on the pupil alone is
not. The glint step's number of glints follows the lights: an eye has one for each light that reaches it (`lights_reaching`: the eye, where the rig
expects it, is within the light's beam, the angle about its axis where its intensity is half), however many lights the rig has (at most 32), and a light
that doesn't reach the eye is not looked for in the pattern and not recorded (its `max_count` is the number of bright spots kept only where no light is known).
The engine's prediction of where each of those lights' glint is uses the lights' places; a light that no spot answers has no glint (the pattern matcher takes it
so). The eye model's fit and the calibrations take the same lights, those that reach the eye, as candidates for the glint they predict (`reaching_lights`), and the
eye model keeps the lights it was fitted with (`lights_mm`); while following the head, a step that finds the set now differs in number from the calibration's says so once in the log.
The set belongs to the rig: worked out when the rig changes (profile load, any `rig.*`), from the typical head's eye centers, never from a frame's head pose; a rig edited while
tracking changes the columns of the next recording and the field list of a stream when it restarts, never a recording under way ([D531](../decisions/531-the-lights-that-reach-an-eye-are-the-rigs-and-fixed-for-a-recording.md)).
[D277](../decisions/277-lights-change-while-tracking.md)

### 8.10 What a calibration reads

**Each calibration reads its own list,** fixed in its `declare()` (`require`,
`can_use`), and uses each one the pipeline gives. An optional input can be disconnected in its card
([18.3](#183-connections)); there are no other switches. [D83](../decisions/083-each-calibration-has-its-own-signals.md)
So `oi.gaze.eye_model` has three modes, and the pipeline says which: **the pupil alone** (its glints input
unconnected), **the pupil and the glints** (the pupil-to-glint vector), **the pupil, the glints and P4** (P1 and P4,
[8.8.2](#882-p4-in-the-eye-model); P4 needs the glints, the P1). Removing the glints step, or disconnecting its
input, is how a profile goes back a mode. [D602](../decisions/602-the-eye-models-mode-is-the-pipelines-no-use-glints-no-use-p4.md)

**The eye model knows its signals, each with its role,** and its fit does what it can with those
there; nothing to configure. The roles are the plan [D84](../decisions/084-eye-model-roles-are-the-plan.md); the last column is what it reads:

| Signal | Its role | Read now |
|---|---|---|
| Pupil center (required) | the eye's rotation: the pupil turns on a sphere around the globe's center | yes |
| Pupil ellipse | the pupil's axis from its shape: the rotation without the globe's place; over many frames, the globe's center | no |
| Glints, with the lights (8.9) | the cornea's center in 3D: follows the camera moving against the eye | to place the globe by hand; the pupil-to-glint vector; the eye's center for the slip (`oi.head.slip`, 8.12) |
| Iris size or ellipse | the eye's distance (the pixel size at the eye); its shape, the axis | the size, for the pixel size (8.13) |
| Eye corners (webcam) | where the eye is in the head | no |
| Torsion | the third angle of the eye's orientation | yes |

The eye model can read P4 too ([8.8.2](#882-p4-in-the-eye-model)): the P1 and P4 pair, when both are connected.

**A regression stacks all its inputs** in one vector (each point's x and y, a vector's numbers) and
regresses gaze on it. It learns their combination itself: given the pupil and a glint it finds
weights near 1 and −1, a little different where the system is a little nonlinear. The inputs go in
as they are, points or embeddings, their average not subtracted. It also fits without each optional
input; gaze from such a fit has a quality below 1 (8.8). [D85](../decisions/085-no-common-mode-in-a-regression.md)

**A regression's terms:** linear by default; quadratic, cubic and interaction terms are options,
off by default (`RegressionTerms`; `calibration.<component>.quadratic`, `.cubic`, `.interactions`,
not in `webcam.gaze.embedding`), on the standardized inputs, linear only past 12 inputs; λ chosen by
left-out targets. Cubic terms need more than 9 targets. [D86](../decisions/086-regression-terms-linear-by-default.md)

**The eye image's points moving together** are mostly the head moving against the camera. No
calibration takes that out itself: the slip estimator (`oi.head.slip`) finds the eye's center in the
image (from the pupil and a glint, or from `oi.eye.center`'s P1 and P4) and how far the head moved
against its cameras, which the eye model follows (8.12).

**A common shift of an eye image's points isn't gaze: a rule in the fit.** With the head still
through a grid, the eye never moves across the image, so any mix of the pupil and a glint (or P1
and P4) fits the targets equally well; the fit has to be told that the two go near 1 and −1, while
still letting them differ a little. The rule is a penalty on how much the fitted gaze changes when
all the points move together, over a few mm per rig; a quadratic form in the coefficients, so no
made-up frames, stated in the model. `RegressionOptions::invariant_shifts`: for every frame, each
of the 8 shifts of ±r px (x, y, both), r the range over the rig's pixel size at the eye; the
model's `invariance` and each eye's `invariance_px` say so. On the library's test a 15 px slip
leaves gaze within 0.3° with it, over 1° off without. **An option of each regression that reads
points in an eye image:** `oi.gaze.regression` with a glint (`invariance`, 3 mm by default, 0 off);
`webcam.gaze.embedding` does not follow the rule, its inputs not being points in an image. With the pupil
alone it has nothing to act on. [D88](../decisions/088-a-still-head-teaches-no-shift.md), [D90](../decisions/090-a-common-shift-is-a-fit-rule.md)

**With P1 and P4 in the pipeline the eye model reads them as two points, one model:** the head moves both images alike, which isn't gaze, and the eye's turn
moves them by different amounts (P1 as the cornea's center does, P4 as its own image does). In `oi.gaze.eye_model` with both connected, the 3D eye model with P4
(8.8.2, [P4-SPEC 9](P4-SPEC.md)): one joint fit of the pupil, P1 (the glint the eye model already has: the cornea reflecting the light) and P4 (the lens's back surface's reflection of the light, traced through the eye's surfaces), then the second stage's regression of what is left. There is no weight of P1 to fit: the head moves both images, and the traced optics move them as the head's move and the light's place make them; with the head's wander (8.5.3) a head that moved between targets is not read as gaze. A target sets nothing in P4.
[D91](../decisions/091-dpi-reads-p1-and-p4-as-points.md), [D590](../decisions/590-p4-joins-the-eye-models-one-fit-the-second-stage-takes-what-is-left.md)

### 8.11 Frames and references

Each part of the rig is fixed to the world or to the head: every camera, with its lights, and every
display. World-fixed: a desk camera, a webcam, a remote tracker, a screen (a chin rest keeps the head
still, but they're the world's). Head-fixed: a headset's or goggles' cameras, a scene camera, a VR
display. This matters for the head movement math and for what coordinate systems and references are
used. The two most distinct cases are a desktop screen and eye tracker, and a VR headset (the table
below). It covers [VARJO-SPEC](VARJO-SPEC.md) questions 9 and 10 and [21.9](#219-open-questions)
question 8; [8.12](#812-the-eyes-places-parallax-and-the-head) builds on it. [D87](../decisions/087-rig-parts-fixed-to-world-or-head.md)

**The frames are those of [SPEC 9.2](SPEC.md#92-3d-frames-calibrated-data):** the camera's (OpenCV),
the head's (x forward, y right, z down, origin between the eyes), the world's (the head's axes at its
reference, origin midway between where the rig says the eyes usually are), and the screen's (mm from
its center, x right, y up; and pixels). The rig says which frame each camera and the lights live in.
**A head-fixed camera** sees the eye in the head's frame, no head pose needed. **A world-fixed
camera** sees it in the world's: eye in head = (head in world)⁻¹ × eye in world, the head's pose from
the setup's one head step (8.12): `oi.head.fixed` with a chin rest or bite bar, `oi.head.sensor` with a
free head (a head tracker, or a webcam's view of the face through the camera's place in the rig).

| | Desktop screen and eye tracker | VR headset |
|---|---|---|
| Cameras, displays | fixed to the world | fixed to the head |
| The world's frame | the rig's: the head's axes facing the screen squarely | the headset's tracking space, its heading zeroed at rest |
| Head pose | `oi.head.fixed` (chin rest), or `oi.head.sensor` (webcam, tracker) | `oi.head.sensor`, from the headset |
| Eye in the head | the eye in the world, the head's pose undone | what the cameras see |
| A target's direction from each eye | from its place on the screen, the eye's place and the head's pose | from the display's geometry, in the head |
| Gaze on the display | where each line of sight meets the screen | where it meets the display, in the head |

Other rigs mix the two: a head-mounted tracker in front of a screen has the headset's eye math and
the desktop's screen, which then needs the head's pose. *Not built:* a display fixed to the head
(the targets are on the rig's screen, the world's, in every rig).

**A headset's world keeps gravity's up, and zeroes only the heading at rest:** pitch and roll
relative to gravity (what counter-roll and the otoliths care about), yaw relative to where the
subject faced at rest. Varjo's tracking space is taken to have gravity's up: to check on a real
headset. A desktop's world is the rig's: nothing to zero. [D93](../decisions/093-headset-world-keeps-gravity-up.md)

**Relative to:** the head, `oi/eye/angles`, `oi/eye/orientation`, the conjugate angles and the vergence
([SPEC 9.2](SPEC.md#92-3d-frames-calibrated-data)), in every rig: a world-fixed camera's view has
the head's pose undone, a head-fixed camera's is already in the head (the 3D eye model's, 8.12 part
5; *not built:* a regression's gaze in the head's frame, its targets being the rig's). The world:
`oi/head/orientation` (a quaternion), `oi/head/angles` and `oi/head/position`; the display: `oi/gaze/screen_point`; the
tracker's own space: `oi/head/tracker_pose`; the camera that sees the face: `oi/head/camera_pose`.
[D92](../decisions/092-eye-angles-relative-to-the-head.md)

**There is no gaze in the world as an output.** Where the subject looks in the room is the head's
orientation (`oi/head/orientation`) times each eye's in the head, and a step that needs it works it out inside: the screen
point meets a line of sight in the world with the screen, and is the output. Every angle output is in the head
(20). [D529](../decisions/529-the-eye-position-outputs-simplified-before-the-first-batch-is-promoted.md), which revises
[D94](../decisions/094-gaze-in-the-world-is-an-output.md)

| Reference (zero) | What it zeroes | Set by | A correction (one target with a model in effect) |
|---|---|---|---|
| The eye's straight ahead | each eye's angles | one target (8.8): the eye model's place, a regression's offset, P4's zero | re-takes it |
| The head, fixed (8.12 part 4) | the head's place in the rig: left, up, roll | every fit that places the eyes: the head model's `head` | re-takes it; keeps `at_calibration` |
| The slip's reference | the slip: where each eye's center was seen | the eye model's `center_seen_px`, with every fit that places the eyes | re-takes it |
| A head tracker's rest | the head's heading and position in the world | `oi.head.reference_fit`, with the one target (below) | re-takes it |
| The world's | the head's pose, where a line of sight meets the screen | a desk: the rig; a headset: its tracking space, the heading zeroed | none: it is the rig's |
| The torsion reference | torsion | the 3D eye model's procedures, with the model (8.5.1) | only when none is in effect, or its switch (`torsion_with_one_target`) says so |

**References and models.** A calibration does two things: it **fits a model**, what the
subject is (the eye's shape, kappa, the eyes' distance), and it **takes a reference moment**, what straight ahead
and the head at rest are, the zero. One target at the center takes a reference moment alone: a correction
re-takes the references and keeps the model. The zero is a direction in the head's frame, set by the moment the
subject fixates the reference target with the head at rest: head fixed, the head's axes (yaw and pitch assumed 0,
the screen's center straight ahead); head free, the tracker's rest heading. Angles stay relative to the head, so
each eye reads its own parallax at the center target (about 3° each at 60 cm).
[D278](../decisions/278-a-correction-keeps-the-model.md)

1. **A model is the subject's, and a correction does not change it:** the eye's shape and kappa are kept, and the
   eyes' distance has for its prior what the calibration knew of it, its posterior (`at_calibration`'s `priors`: the
   value and its spread). One principle, no rule: a grid measured it to a fraction of a millimeter, so it hardly
   moves, and how far apart the image puts the eyes is then evidence of how far the head is (its depth); a placement
   (by hand, by one target) hardly measured it, so the same fit lets it move. A reference belongs to a moment, and a
   correction replaces it. *The depth:* `rig.head_tolerance.x` is one variability, how far the head may be from
   where it was put, and one fit ignores it: a calibration holds the depth (one camera on each eye can't tell it
   from the eyes' distance, so its depth is the reference, 0, and the distance is measured at it); a calibration
   with another way to tell it (more than one camera on an eye, a measured eyes' distance) would not force it,
   and none of today's has one. A correction uses the tolerance, 10 mm by default, and finds the depth from the
   eyes' size, with the eyes' distance as the calibration knew it. *Measured* (rendered chin rest, the head moved
   3 mm forward with 2 mm left, 1.5 mm down and 2° of roll): the depth is found within 0.3 to 0.8 mm.
   *Not covered:* goggles with the pupil-to-glint vector get a depth move wrong (3.7° of gaze error
   before, 6.5° after, the eyes' distance beyond its spread); and the slip step knows nothing of the depth (its reading is off by 0.7 to 1.4 mm in the height
   when the head also moves forward), which the correction's message shows. The head's yaw and pitch stay pinned:
   a pitch looks like a vertical gaze offset in both eyes, and is folded into the height (0.18 mm per degree); a
   pitch about the chin's axis is not modeled. [D279](../decisions/279-head-depth-tolerance-one-variability.md)
2. **A correction keeps a sample of the head's displacement:** the head model's `corrections`, each `{time,
   since_calibration, since_last, slip}` (left, up, roll), the slip step's reading over the same frames in `slip`
   (null without the step). The slip predicts the move since the last reference (it re-takes its reference, the eye's center as seen then, `center_seen_px`, at
   each correction: the correction fits the whole displacement from the raw image, so it must start from zero
   slip, or the move is counted twice); what it missed is said in the message ("the slip step had predicted it to
   within 0.02 mm and 0.0°"). On the rendered eyes (`tests/test_drift_correction.cpp`) the correction finds the
   head within 0.01 mm and 0.06°, and the slip had it within 0.03 mm and 0.1°.
   [D280](../decisions/280-a-correction-keeps-a-displacement-sample.md)

*Not built:* a tracker's `at_calibration` (how far its heading has drifted since the calibration); the head pose
as its own record of six dimensions; a correction's `error_deg` is the model's without the slip step's following
(a correction does not read the slip), so with the slip on it reads larger than the gaze people saw.

**Zeros by rotations, never by subtracting angles:** a tracker's head in the world is
Rz(−heading at rest) × its pose, its position less the one at rest turned the same way; exact for a
rest posture pitched or rolled (VARJO-SPEC question 9).

**The eye's one target also zeroes the head:** looking at the center with the head at rest, one run
places the eyes (8.8) and, when a tracker measures the head, takes its heading; on a desk there's
nothing to take. A blended calibration (8.1): `oi.head.reference_fit` has no procedure of its own and joins
any `one_point` (`Calibration::joins`), keeping the tracker's median heading and position,
`oi/head/reference`, for `oi.head.sensor`. [D95](../decisions/095-the-one-target-also-zeroes-the-head.md)

### 8.12 The eyes' places, parallax and the head

Where each eye is in 3D, and what follows from it: each eye's own direction to a target (the
parallax), the head's pose, and the slip of the head against its cameras. For three kinds of setup:
head-fixed trackers (a chin rest, a bite bar; the most used), head-mounted trackers (goggles) and
VR headsets. It builds on [8.11](#811-frames-and-references); the sensors a
head-mounted tracker needs are [9.2](#92-sensors-are-sources-draft). Its parts carry the labels
the code cites (parts 1, 1b, 2a, 2b, 3, 4a to 4e, 5). Its decisions are in the log: [D108](../decisions/108-parallax-each-eye-own-direction.md), [D109](../decisions/109-head-gaze-zero-is-parallel.md), [D110](../decisions/110-eyes-places-default-from-the-rig.md), [D111](../decisions/111-head-fixed-head-is-the-rigs.md), [D112](../decisions/112-the-rigs-eyes-are-approximate.md), [D124](../decisions/124-screen-gaze-in-mm-and-pixels.md), [D125](../decisions/125-separate-tolerances-not-one-per-rig.md), [D126](../decisions/126-eye-model-alone-places-the-eyes.md), [D127](../decisions/127-an-eyes-place-is-three-numbers.md), [D169](../decisions/169-the-rig-is-known.md), [D170](../decisions/170-head-distance-yaw-pitch-assumed.md), [D171](../decisions/171-head-place-and-roll-from-eyes.md), [D178](../decisions/178-the-globes-in-3d-rigid-with.md), [D179](../decisions/179-the-head-is-fixed-or-measured.md).

**The setups**

| | Head fixed (chin rest, bite bar) | Head-mounted (goggles) | VR headset |
|---|---|---|---|
| Cameras, displays | fixed to the world | cameras on the head; a screen or a laser grid in the world | on the head |
| The head's pose: the setup's one head step | `oi.head.fixed`: where the rig puts the head, as the calibration found it | `oi.head.sensor` from a sensor (an IMU, 9.2: *not built*); none without one | `oi.head.sensor` from the headset's tracking |
| What moves against the cameras: the slip | the head in the chin rest, a drift through a session | the goggles on the head | the headset on the head |
| Each eye's direction to a target | from the target's place on the screen and the eye's place | as on a desk, the head facing the screen while calibrating | from the display, the target's distance and the eye's place |

**The frames, and who gives each transform** (SPEC 9.2's frames: camera, head, world, screen):

| Transform | What it is | Who gives it |
|---|---|---|
| camera → world (a camera on the world) or camera → head (on the head) | the camera's pose and lens (`RigCameraPose`) | the rig: `rig.camera<N>.*`, typed in or calibrated ([8.9](#89-the-camera-calibration)); a camera on the head moved by the slip (`CameraSlip`) [D169](../decisions/169-the-rig-is-known.md) |
| head → world | the head's pose, `oi/head/position` and `oi/head/orientation` (`HeadPose`) | the setup's one head step, never fitted; with cameras on the world, moved by the slip (`head_slipped`) [D179](../decisions/179-the-head-is-fixed-or-measured.md) |
| globe → head | each eye's center of rotation in the head's frame | the 3D eye model's calibration, every procedure: the head model's (`oi/head/model`) `place_mm` through its `head` |
| screen → world | the display | the rig |

The world is SPEC 9.2's: the head's axes at its reference (x forward, y right, z down), the origin
midway between where the rig says the eyes usually are. The eye's own frame (turning with it:
cornea, pupil, torsion) stays inside the eye model. The transforms are composed as rotations and
translations (`into_head`, `pose_in_head`, `head_slipped`, `cameras_slipped`), never as shifts in
the image (part 5).

**Part 1: the parallax**

- A procedure's targets are angles from the point between the eyes (h, v), each a point where
  that direction meets the screen at `rig.screen.distance`. **Each eye is fitted on its
  own direction to it.** `eye_target()`
  (`eye_places.hpp`) gives the Fick angles from an eye's place to a target; `eye_to_screen()` the
  way back. On a screen at 60 cm each eye turns about 3° inward to look at its center
  (atan(31.5 / 600)), and the vergence there is about 6° (3.6° at a headset's 1 m). [D108](../decisions/108-parallax-each-eye-own-direction.md)
- Before every fit, live and when fitting again from a file (from the file's settings, with any
  changed), the core sets each collected frame's `TaggedSample::eyes` (`place_eye_targets()`): each
  eye's direction to its target from where the eye model last found the eyes, else where the rig
  says they usually are (`eye_places()`). The 3D eye model and every regression's per-eye fit (its
  targets, its range, one target's drift, an average eye's map) use them; a fit of both eyes
  together (the webcam network's) uses the target as shown. The calibration record's runs keep both
  (`eye_targets`, [file-formats.md](../file-formats.md#calibration-files-calibrationsjson)).
- **Each eye's range** (`GazeRange`, `range_deg`; 8.8's outside) is the lowest and the highest h and v of its own
  targets, which are lopsided: the left eye's ±10° grid at 600 mm is −7° to +13°.
- **Two conventions.** Gaze relative to the head (`oi/eye/angles`, `oi/eye/orientation`, the conjugate angles, vergence) has zero looking parallel, straight ahead along
  the head's x axis, in every rig. Gaze on the screen (`oi/gaze/screen_point`,
  `conjugate_screen_point`) is where each eye's line of sight from its place meets the screen (both
  eyes together: from the point between them), in mm from the screen's center (x right, y up), with no degrees: the head's angles
  are the degrees, and the converters ([SPEC 9.4](SPEC.md#94-converters)) give a stimulus program's own units from mm. The line
  of sight is the world's (the head's orientation and the eye's in the head composed, worked out inside: no output is gaze in the world). The
  app's gaze dots are drawn the same way, and may show the pixel under the gaze from the display's resolution it knows (not an output).
  [D92](../decisions/092-eye-angles-relative-to-the-head.md), [D109](../decisions/109-head-gaze-zero-is-parallel.md), [D124](../decisions/124-screen-gaze-in-mm-and-pixels.md), [D529](../decisions/529-the-eye-position-outputs-simplified-before-the-first-batch-is-promoted.md)
- **Simulated eyes converge, as one subject.** A source that simulates eyes gives its
  `SimulatedSubject` (`FrameSource::subject()`, `simulated_subject.hpp`; a camera or a recording has
  none: its subject sees the targets on their own). A target is shown to it with its distance
  (`look_at`; `kFarAway`: both eyes along one line), and it turns each eye to the target from the
  places the source gives: the rendered eyes from their subject's eyes, the synthetic eyes and the
  simulated Varjo headset from a typical head's. The reaction (`kSimulatedReactionS`, 0.15 s of the
  frames' clock), holding still on the target and its tiny tremor are the subject's, once; what the
  eyes do while no target is held is the source's own (the rendered eyes' free movement converges on the screen at the rig's distance, [D593](../decisions/593-the-rendered-eyes-free-movement-converges-on-the-screen-at-the-rigs-distance.md)). The subject knows nothing of cameras or
  images, and is where realistic eye movements (saccades and the rest: the PI's VisiomLab eye
  movement simulator) would come in, in place of the sources' own free movement. *Not built*, not
  now. The head's geometry it reads (`eye_target`, `usual_eye_places`, the screen's) is in
  `eye_places.hpp`, with no calibration in it. [D246](../decisions/246-the-simulated-subject-once.md)
- *Not built:* a headset's targets at 1 m
  ([VARJO-SPEC 11](VARJO-SPEC.md#11-targets-in-the-headset-draft),
  [D467](../decisions/467-one-distance-for-every-headset-target.md)).

**Part 1b: where each eye is, from the eye models**

- **The rig is known:** the cameras' places, how they are turned and their lenses, typed in or
  calibrated; the head's pose in it is what isn't. Each camera points at the pupil of an eye where
  eyes usually are, looking straight ahead (a camera that sees both eyes: midway between them), and
  that pupil shows at the lens's center, placed in the image by the sensor's size
  (`rig.camera<N>.sensor_width`, `.sensor_height`; 0, not known, leaves the camera's pose unknown
  and the eyes where the rig says). `eye_center_from_image()` and `camera_seen_from()`
  (`eye_model.hpp`) are the pinhole of the rig's lens. [D169](../decisions/169-the-rig-is-known.md)
- **Each eye's place:** only the 3D eye model's calibration, by every procedure, places the eyes
  (the regressions read the places and don't change them): it puts the globe's center, where the
  fitted eye shows it in the image, on its camera's line of sight at the head's distance as the rig
  says (the screen's, `rig.screen.distance`, and the rig's distance from each camera). A grid and
  one target then fit again from there, with the eye's own direction to each target and the camera
  seen from there, until the place moves less than 0.02 mm (up to 4 passes). Placing by hand lifts
  the placed globe the same way, and takes the camera's direction from there unless the zero aims
  it. [D126](../decisions/126-eye-model-alone-places-the-eyes.md), [D170](../decisions/170-head-distance-yaw-pitch-assumed.md)
- **Kept in the head model, `oi/head/model`** (8.14), fitted beside the eye model: each eye's
  `place_mm` (in the rig's frame, as at calibration) and, from both, the head (`head`: `left_mm`,
  `up_mm`, `roll_deg`, `eye_distance_mm`), which the calibration's message states, and
  `at_calibration`, the same four numbers as the calibration found them: a correction (one target with
  a model in effect) keeps it and says how far `head` has moved from it. A fit that places no eye
  takes the head model in effect out.
- **The camera's direction isn't fitted:** a grid fits the eye's place in the image, the pupil's
  distance and kappa (fewer unknowns, and no trade-off with kappa); the camera's direction and roll
  are the rig's camera seen from the globe (`camera_from_globe`, part 5). The head's other two
  translations (sideways, up), its roll and the eyes' distance come from the eye models: where each
  eye is in the rig. So the rig must be right: on a bench, a rig 9° off in azimuth, 6° in elevation
  and 4° in roll left gaze about 3° off, even with a correction. [D171](../decisions/171-head-place-and-roll-from-eyes.md)
- **What matters most:** an eye's place is three numbers, in every rig, and all of them matter, some
  more than the others. *Sideways:* each eye's direction to a target (3 mm at 60 cm: 0.3°). *Up and
  down:* the head's roll, which moves one eye up and the other down (5° moves the eyes 2.7 mm apart
  vertically: an apparent vertical vergence of about 0.5° if left out). *Depth:* little for the
  targets, the most for the pixel size at the eye (10 mm nearer a camera at 50 mm is 20 %): the
  calibration's, as far as the camera has come nearer or gone since, the pupil's depth the eye's own
  (part 5). [D127](../decisions/127-an-eyes-place-is-three-numbers.md)
- **The Rig tab** draws a typical head's eyes, dashed, and this subject's eyes solid, where the head
  model has them, moved with the head (part 4e): the rig shows where eyes usually are, and a
  subject's eyes never sit exactly there. The rendered eyes' subject can sit off from where the rig
  expects it (RENDERED-EYE-SPEC 6). [D112](../decisions/112-the-rigs-eyes-are-approximate.md)
- Where eyes usually are is a typical head's: 63 mm apart (`kTypicalEyeDistanceMm`, the head
  model's default), half to each side (`usual_eye_places()`); no setting. The rig's places are a
  strong default, and the calibration measures the exact ones. [D110](../decisions/110-eyes-places-default-from-the-rig.md), [D181](../decisions/181-no-eye-distance-setting-in-the-rig.md)
- *Not built:* the eye's depth fitted, and the head's distance, yaw and pitch typed in;
  a source's own measure as the default (a headset's IPD: Varjo reports the one it's set to); the
  real sources' sensor sizes (the Varjo headset's, the webcam's, the Teledyne cameras'), typed in
  until then.

**Part 2: the slip** (2a, tracking it; 2b, following the head)

- **Each eye's center in the image** is worked out inside `oi.head.slip`, the one box that takes the
  information it can and decides whether the head slipped. It is where the eye's center of rotation
  is in the image, which moves when the eye moves against the camera and not when it turns
  ([UI-SPEC 5.6](UI-SPEC.md#56-the-roi-following-the-eye-draft)'s measure). q = (1 + k)·glint −
  k·pupil, with the first glint (the one the eye model's pupil-to-glint vector uses), mapped about
  the lens's center to the center's image by a 2 × 2 map (`SlipGeometry::to_center`; a single scale
  when the rig doesn't give its sensor's size), for each of the frames before. The steady center is
  the median over `pipeline.head.slip.window` (2 s, slow by design: a head sensor, not the slip
  box, measures fast head movements) of at most 200 of them, evenly spread: one frame's center
  wobbles a little as the eye turns. A step that gives `oi/eye/center` itself (`oi.eye.center`, from P1 and P4, which the eye model with P1 and P4 in its pipeline keeps as `center_seen_px`) is read in place of
  q when the profile has one. [D293](../decisions/293-one-box-for-the-slip-the.md)
- **k and the map from the rig** (`slip_geometry`, `slip.hpp`): the eye's shape (the eye
  model's, else the default's) where the head model has this eye (else a typical head's), moved
  through its camera's pinhole, with the nearest light's reflection. The 3D eye model's grid fits
  each eye's k, the one that keeps the center still across its targets, and keeps it as the
  cornea's center it measures (8.5); k comes back from the shape, the same, and later one-target
  runs keep the shape.
- **Which glint is the cornea's:** P1 is much brighter. With no light known, `oi.glints.blob`'s first glint is the nearest
  to the pupil of the spots with at least a quarter of the brightest's light; the others follow,
  nearest first, up to `max_count`, and no slot says which light. With the model's arrangement of the lights that reach the eye laid on the spots, slot k is
  light k (NaN when its glint isn't found; the slots aren't packed), an eye has columns only for the lights that reach it, and a spot that fits no light is not given
  (when the model can't place the lights in a frame, or none of the arrangement fits a spot, the nearest spots by nearness fill that frame's columns from the first, one for each light
  that reaches the eye, and claim no light). Telling the glints apart is open (the roadmap's *Which glint is which*).
  [D173](../decisions/173-first-glint-nearest-bright-spot.md)
- **Where the head was:** each fit, a grid or one target, keeps per eye where the slip estimator
  puts the eye's center while it collected (`center_seen_px`, the median, with the shape the model
  will have where the fit found the eye).
- **`oi.head.slip`** (part 4c), a frame-set step before the eyes, gives `oi/head/slip` for this frame,
  predicted from the frames before, read from the past (`reads_from_past`: the
  pupil's center and the first glint, so the step needs no output of a step that runs after it).
  From each eye's steady center, each eye's place moved along its camera's line of sight at its
  depth, against where `center_seen_px` puts it: how far that eye moved, left and up. The two make
  one move (`head_move_from_eyes`, `eye_places.hpp`): of the point midway between the eyes, and the
  line between them turning (right ear down +). One eye
  seen: its move, with the roll held from when both were; none in the window: the last slip, held;
  a new calibration starts from no slip. Fields: `left`, `up`, `roll`, `moved` (how far the eye
  that moved most has moved); no quality, no label of what moved, no flag of beyond the range:
  the rig says what moved (below) and `moved` against `pipeline.head.slip.range` (3 mm: the warning, a
  number of its own, apart from a regression's invariance range) says beyond, for whoever reads it. Not measured without
  the head model's `place_mm` and the eye model's `center_seen_px`. [D125](../decisions/125-separate-tolerances-not-one-per-rig.md), [D179](../decisions/179-the-head-is-fixed-or-measured.md)
- **What moved, from the rig** (the eyes' cameras' `fixed_to`, read where it is needed: the regression, the
  globe, the status bar; `cameras_on_head`, `eye_places.hpp`): cameras on the world (a
  desk, a chin rest), the head moved, and the eyes with it against a screen; cameras on the head
  (goggles, a headset), the cameras slipped on it.
- **Gaze follows it** (`calibration.gaze.eye_model.follow_head`, on): the eye model moves with the
  globe (part 5). Off: the model as calibrated, the slip still measured and warned about.
  [D172](../decisions/172-track-slip-first-then-follow-head.md)
- **The app's status bar** says *Head moved N mm* (*Cameras slipped N mm* with the cameras on the
  head), amber beyond the range.
- The center from P1 and P4 is `oi.eye.center` (P4-SPEC), kept as `center_seen_px` by the eye model with P1 and P4 in its pipeline; the
  slip estimator reads it when the profile has that step. A variant of the estimator, so a rig with P4
  has one box too, waits for the glint work to land.
- *Not built:* a center seen for a model placed by hand, so the slip follows a placement by hand;
  a regression's angles following the slip (its screen points do, part 4e); the ROI following
  (UI-SPEC 5.6); `oi.head.slip` in the built-in profiles.

**Part 3: the head in the world** (the head pose box of 8.11)

- **Who measures the head keeps their own pose:** a head tracker's in its tracking space,
  `oi/head/tracker_pose` (the Varjo source's; later an IMU's), and a camera's view of the face,
  `oi/head/camera_pose` (`webcam.face.mediapipe`'s, with the camera's index). The head in the world is
  `oi/head/orientation` (a quaternion), its angles `oi/head/angles` and `oi/head/position`. [D95](../decisions/095-the-one-target-also-zeroes-the-head.md), [D174](../decisions/174-build-the-head-pose-simply-first.md)
- **`oi.head.sensor`**, a head-free setup's head step, gives the head in the world every frame, from
  the first there is:
  - a tracker: Rz(−heading at rest) times its pose, its position less the one at rest turned the
    same way; pitch and roll stay relative to gravity. Until a reference is set, the world is the
    tracker's space [D93](../decisions/093-headset-world-keeps-gravity-up.md);
  - a camera's view of the face: the face's pose turned and moved by the camera's place in the rig
    (`rig_camera_pose`: x from the head toward the camera, z the image's up). The position is the
    point between the eyes: the face step's generic face has it at its origin, midway between its
    outer eye corners [D220](../decisions/220-face-position-between-the-eyes.md);
  - neither: not measured.
- **`oi.head.reference_fit`** sets a tracker's reference: a calibration with no
  procedure of its own that joins any `one_point` (`Calibration::joins`, a blended
  calibration, 8.1). When the gaze calibration's one target ends well, the core runs its fit on the
  same frames: the median heading and position over the run, `oi/head/reference` (`yaw_deg`,
  `position_mm`; the heading's spread as its quality), said in the run's message. No tracker:
  nothing set. [D179](../decisions/179-the-head-is-fixed-or-measured.md)
- **Profiles:** both Varjo profiles have `oi.head.sensor` and `oi.head.reference_fit`; the webcam's (MediaPipe)
  and the face video's (SAM) `oi.head.sensor` after the face step; the DPI rigs' (the profiles with P4) `oi.head.fixed`. The
  Monitor's head panel shows the head in the world (UI-SPEC 6.2).
- *Not built:* an IMU (sensors as
  sources, 9.2); a tracker's reference without a gaze calibration; fitting a calibration run again
  doesn't run the joined fits.

**Part 4: the globes in 3D, rigid with the head**

- **Two eye centers, never mixed.** A typical head's eye (`usual_eye_places()`), an average
  person's, places the cameras and lights and draws the rig; in the pipeline it is only the
  **default eye model**, in effect until a calibration finds the eye and marked so (`calibrated`
  false): a starting point (where the glint and P4 searches look, the slip estimator's geometry), never a
  measure; torsion and the eyelids don't use it. The **globe** is this subject's eye, as a
  calibration found it. [D178](../decisions/178-the-globes-in-3d-rigid-with.md)
- **The globes, set in the image and lifted to 3D** by every procedure (by hand, one target, a
  grid; part 1b). What's kept is what the calibration measured, in the head model: each globe in
  the rig's frame as it was then (`place_mm`), and the head those give when both eyes are placed
  (`head`). The globe in the head's frame is `head`⁻¹ × `place_mm`; the distance between the eyes
  is the distance between the globes. **Rigid with the head:** a globe in the world is the head's
  pose times its place, in a camera through that camera's pose; when cameras on the head slip, the
  globes move in their images.
- **The head, fixed or measured, never calibrated.** Head fixed: `oi.head.fixed`, where the rig puts
  the head (a chin rest or a bite bar, facing the screen), as the eye model's calibration found it
  (sideways, up, roll), forward, yaw and pitch 0, level at the origin before a calibration. Head
  free: `oi.head.sensor`, this frame, before the eyes. Everything reads `oi/head/position` and
  `oi/head/orientation` (the angles `oi/head/angles` are for people and files: the same rotation); no step means no head. [D111](../decisions/111-head-fixed-head-is-the-rigs.md), [D170](../decisions/170-head-distance-yaw-pitch-assumed.md), [D171](../decisions/171-head-place-and-roll-from-eyes.md), [D179](../decisions/179-the-head-is-fixed-or-measured.md)
- **The slip, predicted:** the one thing the eyes measure about where the head
  is against its cameras, from the past frames' eyes (`oi.head.slip`, part 2), for the search aids and
  the calibrated data alike. With cameras on the world it moves the head against them
  (`head_slipped`: the head's pose, then the slip); with cameras on the head it moves what's on the
  head against the head the calibration found (`cameras_slipped`, a `CameraSlip`: a rotation about
  the point between the eyes, then a translation), the head's pose untouched. [D179](../decisions/179-the-head-is-fixed-or-measured.md), [D178](../decisions/178-the-globes-in-3d-rigid-with.md)
- **Frame-set steps with the past** (parts 4b and 4c): they get the past window and the models, as
  eye steps do (`FrameSetContext`, `pipeline.hpp`: the frame set, the settings, the sample, the
  models in effect, and the past as far as the step declared, `reads_past`). An input read only
  from the past (`reads_from_past`, `"past": true` in the catalog) may come from a step that runs
  after it in a frame, and doesn't order the steps: `oi.head.slip` reads the eyes' centers so.
  [D179](../decisions/179-the-head-is-fixed-or-measured.md)
- *Later:* a head-free setup may calibrate how the headset sits on the head: camera → head, not the
  head's pose. With cameras on the head, the head the eye model's calibration finds is already how
  the goggles sit. [D179](../decisions/179-the-head-is-fixed-or-measured.md)
- *Not built:* the slip as six numbers (`oi.head.slip` measures left, up and roll; `CameraSlip` holds
  six), and how it's measured redone on these structures. [D178](../decisions/178-the-globes-in-3d-rigid-with.md)

**One accessor** (`globe_in_view`, `eye_model.hpp`; parts 4a and 4d): where an eye's globe is and
shows in one view, now: `globe_setup` once per view (the model decoded, the view's camera, the
rig's lights), `globe_now` every frame with the head and the slip, allocating nothing. It gives
whether a calibration found the eye (`calibrated`); the globe in the head's frame and where it
shows; the camera's direction, distance and roll seen from it; the pixel size at the pupil; the
lights from it; and `vector_zero` (part 5). A camera on the world sees it through the head's pose;
a camera on the head, through the rig as seen from the head the calibration found, moved by the
slip. An eye calibrated without the camera's pose has no 3D place and shows at the model's center,
in its own camera only.

**Every eye step reads it the same way** (`globe.hpp`, part 4e): `GlobeInputs` (the head this
frame, the slip and the eye model, each a can-use input) and `GlobeOf` (the view's globe, set up
again when the settings, the eye model or the camera change, placed every frame). The readers:

- The prediction of P1 (P4-SPEC 7) takes the eye in 3D (`GlobeOf::eye_now`, 8.5.3), the
  default eye's before a calibration; P4's rule takes the globe's center in the image;
- torsion and the eyelids take the eye in 3D (`GlobeOf::eye_now`), only when it's the calibration's
  in that camera (otherwise torsion samples the image and the eyelids work without the model);
  `oi.gaze.eye_model` moves its own eye's camera the same way, and gives P4's model the eye
  seen orthographically where the globe is (`GlobeOf::geometry`, part 5);
- `oi.head.slip` builds each eye's geometry about the eye where the calibration found it;
- the eyes against the screen (the eye model's and the regressions' screen points, `GazeOnScreen`; the Rig tab's solid eyes,
  Calibrate's and the screen's gaze dots): where the eye model found them, moved with the head's
  pose this frame when their camera is on the world (`eyes_with_head_pose`: the head now ∘ the head
  found⁻¹), then by the slip (`eyes_in_world`). An eye whose camera is on the head stays where it
  was found with either. *Not covered:* the screen doesn't say what it's fixed to, so a monitor in
  front of head-mounted cameras while the head moves, and a headset's display while the headset
  slips, are placed wrong.

**Part 5: the eye model in one chain of poses**

A camera, the head and an eye are each a pose and position, all related by matrices.
[D180](../decisions/180-eye-model-one-chain-of-poses.md)

- **One representation** (`geometry.hpp`): every rigid transform is a `Pose`, a
  rotation (a unit quaternion) and a translation, named by the frames it joins (`a_from_b`), composed
  by product and inverted, nothing else turning or moving a point; each camera is a `Camera`, its
  pose and its `Intrinsics` (a pinhole with square pixels: the focal length in px and the lens's center, in the image as the
  pipeline sees it); one vector type, `Vec3`, with its arithmetic. The head's pose,
  the slip of what's on the head, the rig's cameras (`rig_camera`, `rig_from_camera`) and the head
  from a face's pose are all of them. Angles are only where
  a person types them (the rig's yaw, pitch and roll) or reads them (Fick gaze, torsion, the slip's
  left, up and roll). The rendered eyes keep their own vector math: the truth the tests measure
  against doesn't compute with what it tests (it reads the rig's cameras, as the rig gives them).
  *Next:* the eye model's camera seen from the eye
  (`EyeCamera`'s azimuth, elevation and roll) as a pose, then the eye projected through the lens.
  [D204](../decisions/204-one-pose-type-one-camera-one.md)
- **The frames** are the table's at the top of this section: world ← head from the head step each
  frame (at calibration, the head the two eyes' places say); world ← camera or head ← camera from
  the rig, moved by the slip; head ← globe where the calibration put it.
- **The camera seen from the globe** (its direction, roll and distance) is one function,
  `camera_from_globe`, from the camera's pose in the head's frame, for the fits and for the globe
  each frame. Its roll comes from the pose's own image axes (its body's right is its image's right: the frames are flipped back).
- **The fits in the head's frame** (`in_head`): each eye's targets (its own direction to each) and
  its camera seen from it are turned into the axes of the head the calibration finds. That head
  comes from both eyes' places, so a fit runs in the head the last calibration found (else where
  the rig expects it), then again in the head it found when that's elsewhere (twice at most). Gaze
  is the eye's in the head. Until the fit has found where the eye is, each target is as the core
  worked it out, turned into the head's axes.
- **Every reader, every frame, the model where the globe is** (`GlobeOf::geometry`): the model as
  calibrated, moved as far as the poses have moved the globe since: its center in the image (the
  globe's; for the pupil-to-glint vector, `vector_zero`, the vector the eye's shape there shows
  looking at its camera, with the light nearest it), the camera's direction and roll as seen from
  the globe, turned by the one rotation that turned the poses' camera seen from the globe
  (`camera_turned`), and its size in the image: the pixel size at the pupil goes with the pupil's
  depth, (d − p) / (d₀ − p), d the camera's distance from the globe now, d₀ at the calibration, p
  the eye's pupil distance. Nothing moved: the model exactly. In another camera of the same eye, on
  the pupil: the model's eye where the globe shows there. `oi.gaze.eye_model` (`place_eyes`), torsion
  and the eyelids take it. [D203](../decisions/203-the-models-camera-follows-the-head.md), [D202](../decisions/202-the-eye-model-owns-its-shape.md)
- *Not built:* a regression's gaze in the head's frame (its targets are the rig's). (The pupil
  through the camera's lens is built, 8.5.3.)

**Tested against the truth** (`test_parallax.cpp`, `test_slip.cpp`, `test_calibration.cpp`,
`test_rendered_eye.cpp`, `plugins/dpi/tests/test_dpi_rendered.cpp`) on rendered and synthetic eyes and the simulated
headset: each eye within 0.27° at 600 and 400 mm, the vergence within 0.02°; a subject off where
the rig expects (2 mm, 1.5 mm, 3° of roll, eyes 3 mm closer) placed within 0.15 mm, gaze within
0.3°; the head moved after a grid, the slip within 0.02 mm and 0.06°, gaze still within 0.3° (3° to
14° off without following), torsion within 0.17°; P1 and P4 placed within 0.07 mm as the head
drifts; the headset's eyes in the head within 1° of the truth with the head turned ±30°.

*Later:* the fixate-and-move block
([8.6](#86-one-regression-for-gaze)), for goggles with a sensor and a free head. Left to do, last:
how the slip is measured.

**Open questions**

5. **The head's roll and the head's frame.** The line between the eyes gives the head's roll
   against the rig. The 3D eye model's gaze is the eye's in the head (part 5): its fits are turned
   into the axes of the head the calibration found. A regression's gaze stays in the rig's upright
   frame: whether it takes the roll out too (the eye in the head = the roll undone from the eye in
   the rig, torsion still relative to its own reference). Truer, but a place fitted to within 1 mm
   gives the roll only to within about 1°.

### 8.13 The iris as it looks: found at calibration, set by hand

**What it's for: a ruler.** From the image alone, a bigger eye and a closer camera look the same,
so one length has to be given. What a person can see is **how wide the iris looks in the image**, in
pixels; the millimeters follow through the eye's optics. So the truth is the pixels:
`Eye3D::iris_px`, per eye, the iris's width **white to white** (the limbus, where the cornea meets the
sclera: on the cornea's outer surface, so seen straight, with no refraction), the eye looking straight
ahead (`iris_width_px`: the limbus's ellipse's major axis through the camera, `limbus_in_image`). Its
true width, `iris_mm`, is what shows it so through the eye model (`iris_mm_showing`, `keep_iris`):
never typed in, never the other way round. The eye model draws the limbus as the iris's edge too
(8.5.3). [D153](../decisions/153-the-iriss-true-width-is-set.md), [D148](../decisions/148-iris-width-locked-while-calibrated.md), [D245](../decisions/245-the-iris-as-it-looks-in.md)

**Found at calibration** (`find_limbus`, `iris_limbus.hpp`; not a step: nothing per frame). Calibrate
by hand looks for the limbus on its frame, and From eye movements on its first (1 target and the grid
don't: they don't read the iris, below): on rays from the pupil's center in two fans of ±35° about
horizontal, where the lids leave it clearest, from just past the pupil to six pupil radii (or past
the limbus the eye model expects, whichever is farther: what's expected can be 2× off with an
unknown rig), the strongest few steps from dark to light (glints masked). The limbus is the ellipse
of the shape the eye model expects (turned by this frame's pupil; else round) that most rays agree
on, each counting its step's height, found among circles through three rays' steps (a step within
the iris, on a lash or a lid agrees with no circle the others make) and refined by least squares;
the round shape tried only when the expected one isn't kept (fans about horizontal can't tell a
shape's axes apart). Kept on a frame when two thirds of the rays agree, the step is at least 12
gray levels and the pupil lies within 0.12 of the radius of its center, both among the circles
tried and once refined: pupils sit a few tenths of a millimeter off their limbus's center, nasal and
up (Wildenmann & Schaeffel 2013), rarely past 0.6 mm, about 0.1 of a 5.9 mm radius, and seen from
the side through the cornea move little more (within 0.013 on the rendered eyes looking 20° off); a
circle through one side's limbus and a lid's or a corner's step on the other sits further off (0.12
to 0.19 on the demo videos' right eye, whose limbus nearer the nose barely shows). A calibration
takes the median over its frames, and only when the limbus showed on at least half of them and two
thirds of those agree within 3 %: otherwise its result says so ("found on 3 of 8 frames, 2 of them
agreeing: not used") and the width in effect stays (a step's measure, `oi/iris/size` from SAM,
comes first; then found; then the eye model in effect's). [D245](../decisions/245-the-iris-as-it-looks-in.md), [D240](../decisions/240-an-iris-size-procedure-replaced.md)

**Its width straight ahead:** what a frame shows is turned into `iris_px` (the eye straight ahead)
through the eye that gave the shape: the major axis found, over the expected's on that frame, times
the expected's straight ahead. Found only round where that eye expects an ellipse (across the iris,
not along its longest axis), a frame's width doesn't count. With no eye model in effect Calibrate by
hand finds it round on its frame and says so ("found on this frame, round"): across the iris, which
a turned eye foreshortens (the demo's right eye about 15° to the side: 161 px, 169 straight ahead).
The synthetic eyes draw their iris the typical width at their rig's pixel size (169 px).

**Calibrate by hand** shows it as a circle about the pupil's center (no distortion), as wide as
found on its frame (the steps found drawn as dots) or as the eye model in effect has it; not known,
faint, as wide as the iris the eye model draws, a hint. Its edge drags it (it stays on the pupil: on
a frame where the eye looks away, the pupil isn't the iris's center and the circle sits off it); its
width is typed in too (*Iris width in the image, px*). Sent with the placement (`iris_px`) when known
or set; the eye placed then takes the true width that shows it through the globe as sized. The iris
is set in Calibrate and not in the Eyes tab, which has no iris size: the calibrations find how the
iris looks, and the circle to match by hand is here. [D239](../decisions/239-iris-circle-stays-on-the-pupil.md),
[D147](../decisions/147-iris-set-in-calibrate-not-eyes.md), [D150](../decisions/150-no-iris-size-in-eyes-tab.md)

**Every procedure keeps it:** how the iris looks is a step's measure on the frames when one gives it
(SAM's `oi/iris/size`, its median), else what it found on its frames, else the eye model in effect's
`iris_px`. **The fits (1 target, the grid) don't read the iris:** the camera's calibration and the
rig (the head's pose) give the scale, and when they're off, the eye fitted is bigger or farther than
it is, its gaze the same after a grid (1 target keeps the gain the rig gives). The eye fitted keeps
the width it had (the typical one, or the model in effect's for 1 target), `iris_px` unset; nor do
they look for the limbus. The iris is for torsion, and for what's placed by it. Calibrate by hand
starts the globe sized by the iris when it's known. From eye movements tries every globe with its
iris kept, so torsion's rings stay on the tissue the image shows. [D252](../decisions/252-the-fits-do-not-read-the-iris.md)

**No setting:** the width expected is a constant of the typical eye, 11.7 mm (`kTypicalIrisMm`):
what By the iris assumes to make a camera's scale (8.14 (d)), a fit's prior for the eye model's
iris, and the scale before any eye model (the iris finder's band, the largest pupil, the lids). A
subject's true width is only ever measured: the eye model's `iris_mm`, when the cameras' scale comes
from elsewhere (typed in, a board); calibrated by the iris, it gives the width assumed back. Other
calibrations (`sam.gaze.iris`, an average eye's map) use the eye model's width in effect, so the models
share one ruler, else the typical width. [D248](../decisions/248-no-typical-iris-setting-the-screen.md)

**The largest pupil is the iris:** `oi.pupil.centroid`'s rays look as far as `iris_radius_px`: half the
eye model's `iris_px` when a calibration found the eye in that camera and it knows how the iris
looks, else the width a calibration uses over the pixel size at the pupil (the eye model's, else the
rig's; the whole eye region when neither is known). The eyelid step scales by the same radius
(`IrisRadiusOf`), its search's constants expressed in iris radii (24.3). Torsion has no iris radius
of its own: its rings run from the pupil's edge toward the limbus brought onto the iris's plane
through the eye model (8.5.1). The iris's outline, where no step measures it on a frame, comes from
the eye model: `sam.iris.segment` gives its ellipse only on frames it measured.
[D175](../decisions/175-the-largest-pupil-is-the-iris.md), [D149](../decisions/149-torsion-has-no-iris-radius.md)

**Measured.** The finder (`test_iris_limbus.cpp`) on the ray-traced eyes, gazes ±20° × ±15°: found
on 25 and 24 of 25, within 0.17 and 0.20 % of the truth's limbus (median size), one misfit 11 % too
wide (the left eye 20° to the side, a circle through the lids' steps). On real infrared it's harder:
on the demo videos (320 × 240) the left iris on all of 12 frames sampled, 170 to 173 px; the right
on 8 of 12, 3 of them a wrong circle (216 to 222 px against about 168); on a Varjo XR-4 recording
(640 × 480, from below through the eyepiece, many glints) the left on 3 of 12 frames (about 180 px),
the right on none. Hence the agreement a calibration asks for. On those frames the demo's right eye
model expected the iris 208 px wide, the Varjo's 360: the eye models' scale, not the iris, was off.
A typical eye on the bench's rig, 11.7 mm, looks 168.9 px white to white against 169.1 px from the
limbus's depth straight. On the rendered eyes with their limbus's true width in the image as a
step's measure, a grid with the true width expected gives the iris 11.54 and 11.55 mm (truth 11.7)
with the pupil distance 10.54 and 10.57 mm (truth 10.4): off by as much the other way, the image
fixing their product (within 1 %), gaze within 0.18°.

*Not built:* **the scale frame by frame** (a tracked iris giving the pixel size on every frame,
where the camera's distance changes; the eye model takes it once); **measuring the width** (the
iris's width in the image times the rig's pixel size); **the scale from the glints** (the cornea's
size against their spacing); the outline from the eye model (8.13.1).

#### 8.13.1 The iris's outline from the eye model (draft)

**Status:** draft; question 1 open; not built. [D151](../decisions/151-a-basic-iris-step-gives-the-outline.md)

**What's there.** Torsion samples the iris on rings around the pupil's center
([8.5.1](#851-torsion-from-the-iris-pattern)), out to a limbus it works out by itself (8.13),
assuming the iris is centered on the pupil; the eyelids take their scale the same way. Torsion is
meant to read `oi/iris/ellipse`, whatever step gives it ([3.4](#34-ids-and-names)).

**Proposed: a basic iris step, `iris.eye_model`** ("Iris from the eye model"), in the core, one per
view, after the pupil:

1. **It gives the iris's outline,** `oi/iris/ellipse`, every frame: the limbus as the eye model in
   effect shows that eye, from the frame's pupil and the model's width, as the eye model's overlay
   draws it (`eye_in_image`). Without an eye model, not measured.
2. **Not centered on the pupil.** The limbus is 10.86 mm from the center of rotation, the pupil
   10.4 mm, so as the eye turns the iris's center moves off the pupil's (0.23 mm at 30°, about 5 px
   at 0.045 mm per pixel), an ellipse narrower the more the eye is turned. A subject's pupil off the
   iris's center only a step that finds the iris sees.
3. **Not the iris's size:** it doesn't write `oi/iris/size`, where a calibration takes the pixel size
   from (8.13); made from the model's pixel size, it would only give the model back its own.
4. **Torsion reads the outline only,** from this step or one that finds the iris: rings from the
   pupil's edge to the outline, around the outline's center
   ([8.5.2](#852-raw-torsion-and-torsion-in-3d)), on the eye through the eye model. [D152](../decisions/152-torsion-rings-around-the-outlines-center.md)
5. **The eyelids get their scale from it,** and the app draws it as the step's overlay.
6. **Profiles:** each with torsion gets the step; the demo's torsion reference is remade.

Cost: a few square roots per frame and eye. **Tested against the truth** (the rendered eyes): the
outline within a pixel or two of the rendered limbus at 0°, 15° and 30°, its center off the pupil's
by the model's amount; torsion as good as 8.5.1's numbers; on eyes whose pupil is off the iris's
center and changes size, no torsion from the pupil moving.

**Questions**

1. **Name and place:** `iris.eye_model`, a core step, "Iris from the eye model" (recommended)?

### 8.14 The cameras' models and the head model, in place of the rig (draft)

**Status:** draft; built except what is marked *Not built* and *Later* below.
[D185](../decisions/185-the-cameras-models-and-the-head.md)

**Why.** The rig is the setup, the head model the subject. What the rig says is where the point
between the eyes is in it, and each camera is placed from that point; a person's eye distance
(63 mm) is not the hardware's, so the distance to the actual eyes depends on the head model, which
includes the distance between the eyes. 8.12 already measures the eyes (the distance between the
eyes is the distance between the globes), so no eye distance is typed in. [D171](../decisions/171-head-place-and-roll-from-eyes.md)

**Three things, each with its owner** (frames as SPEC 9.2):

| What | It places | From | Whose | Kept in |
|---|---|---|---|---|
| **The cameras' model** | each camera: its lens (focal length, pixel size, principal point, sensor size, distortion), its pose, whether it sees through a mirror, what it's fixed to, and the rig's lights (copied in) | the point between the eyes with the head at rest: the rig's frame | the setup: typed in (`rig.camera<N>.*`), or the source's own (a rendered rig) | the rig on the settings' snapshot (`SettingsSnapshot::rig()`), a part per camera [D200](../decisions/200-the-cameras-model-the-sources-output.md) |
| **The head model** | each eye's center of rotation, and where the head was when the calibration found the eyes | the point between the eyes: the head's frame | the subject: a typical head (eyes 63 mm apart, level) until a calibration finds this one | a model fitted by the 3D eye model's calibration |
| **The head's pose** | the head's frame in the rig's, each frame | — | the setup's head step | `oi.head.fixed` or `oi.head.sensor`, and the slip (8.12) |

Each camera's distance to its eye is then worked out (the camera's pose, the head's, and the eye's
place in the head), never typed. There is no eye distance setting: before a calibration the eyes
are at the typical head's distance, after it at the head model's; the rendered eyes' subject has
its own (a setting of that source: the simulated truth). [D181](../decisions/181-no-eye-distance-setting-in-the-rig.md)

**The lights** are typed once, `rig.lights`, `rig.light<N>.*` and `rig.lights_fixed_to` (8.9.1: the lights are the
rig's), each light already from the point between the eyes; the rig puts them all in each camera's
part, so a step reads its camera's lights from there. Which lights make glints in which camera
isn't said: every camera has every light, and each light's own direction and beam (8.9.1) say which reach an eye: the eye is within the beam (`lights_reaching`),
and an eye has glints only for those.
[D201](../decisions/201-the-lights-stay-the-rigs.md)

**The calibration** measures the head model. Before one: the cameras from the rig, the typical
head, the head where the head step puts it, give each eye's usual place (the default eye model, the
targets' directions from each eye, where to search). The 3D eye model's calibration finds where
each eye's center is in the rig's frame through its camera (`place_mm`, 8.12 part 1b), as the head's
pose and the eyes' distance: the head's six dimensions, each a deviation from where the head step
puts it with a prior mean 0 and a width (the rig's, `rig.head_tolerance.*`), and the eyes' distance
(the eye population's), are what its fit solves for, both eyes together (8.5.3). A width of 0 holds
a dimension: by default the depth, yaw and pitch, which the images can't tell. `place_mm` per eye is
the head's pose applied to the eyes' distance, as the model reports it. The fit gives where the head
was (the midpoint and the roll of the line between the eyes: `oi/head/model`'s `head`) and this
subject's eyes in the head (the head model). After it, `oi.head.fixed` gives the head found, and every
reader takes each eye from the head's pose and the head model. Where nothing measures it (the
webcam's regressions, one eye only), the typical head stays; a webcam's eye distance could later be
measured in its image, with the iris's width as the ruler (8.13). [D271](../decisions/271-the-eyes-priors-as-ratios-the.md)

**The head model.** `oi/head/model` is the head model, a model of its own: per eye its `place_mm`
and the head found (`head`: `left_mm`, `up_mm`, `roll_deg`, `eye_distance_mm`). `oi.gaze.eye_model`
fits it beside the eye model (one step fits both, [3.3](#33-models)): each
procedure's fit gives the eye model, then the head model from where it found each eye; a fit that
places no eye takes the head model in effect out. A typical head (`kTypicalEyeDistanceMm`, 63 mm)
stands in until then: `usual_eye_places()`, `eye_view()`. Readers: `oi.head.fixed` (the head found),
`oi.head.slip` (each eye's place, with the eye model's `center_seen_px`), the regressions (which don't
read the eye model), the globe's accessor (`GlobeInputs`, `globe_setup`), the core aiming each fit's
targets (`place_eye_targets`), the app's gaze dots. `oi.head.reference_fit`'s model, the tracker's zero, is
`oi/head/reference`. [D182](../decisions/182-the-head-model-is-its-own-model.md)

**Each camera's pose** is a full pose from the point between the eyes, the shift included (a
goggle's camera has its 31.5 mm or so to the side in its place): `x`, `y`, `z` (mm, the rig's frame)
and its orientation in the world frame, the Euler angles of the camera's own axes (its axis, its image's right and down) as
Fick angles (SPEC 9.3): `yaw` and `pitch` of its axis (yaw + to the subject's right, pitch + up; 180 faces the subject), then `roll`
about it, + clockwise seen from behind the camera (its image turns the other way). Roll is part of the orientation like the other two, not a
quantity of its own: the setting's help and every other text say it so
([D525](../decisions/525-radians-point-px-target-roll.md)). An eye's distance, direction and image turn from its
camera are worked out from the pose. `CameraRig` holds `x`, `y`, `z`, `yaw`, `pitch` and `roll`
(`rig.camera<N>.*`, kept so in `rigs.json`: `position`, `yaw`, `pitch`, `roll`).
`camera_body_axes()` turns the angles into the camera body's axes (its axis, its image's right and
down) and `set_camera_orientation()` back.
`eye_view()` works out everything an eye sees of its camera from the pose and where a typical head's
eye is (`camera_from_globe()`: its direction, distance and image turn, and the pixel size there,
`CameraRig::mm_per_px(distance)`), so a camera reads the same with or without the sensor's size.
`camera_facing()` places a camera at a distance and direction from an eye, aimed at its pupil;
`camera_seen_as()` places it so an eye sees it as a given `EyeCamera`. The built-in profiles' rigs:
the rendered eyes' cameras' own axes (`rendered_camera_rig()`, from a rendered setup's `ipd`, so they agree with
their subject whatever it is; the tests read it too), the synthetic eyes, the sample videos and the
simulated headset 50 mm in front of the eye each camera sees, a webcam
600 mm in front of the point between the eyes; with nothing given, `default_camera_rig()`,
50 mm in front of the eye it sees. Settings · Rig draws the rig's frame at the point between the
eyes (+x forward, +y right, +z down, as arrows), each camera at its pose with a line where it points
and a tick for its image's up, and says what the angles' signs mean; its preview renders the camera
where its pose puts it, aimed where it points (the eye may not be centered;
`RenderedCameraParams::posed`). The rendered eyes draw every camera from its pose as the rig gives it at Start
([8.15](#815-the-rig-is-settings-sources-deliver-frames-draft)); what draws without a tracker takes a camera's pose from a rendered setup's
place (`RenderedRig`'s `position`, `forward`, `right`, `down`) and gives the same pose as its rig. [D190](../decisions/190-each-cameras-full-pose.md)

**The rig on the settings' snapshot, no cameras' model.** `SettingsSnapshot::rig()` is the rig,
decoded by the settings when a `rig.*` value changes and the same object in every snapshot until
then (a step compares the pointer); `make_rig()`, `Rig::known(n)`. A step reads the rig there, not a
model, and says what it reads it for with `d.reads_rig(note, needs_known)`; the helpers take the
rig (`eye_view_of()`, `eye_view_in()`, `globe_setup()`, `globe_in_view()`, `iris_radius_px()`), and
`GlobeInputs` declares it, so every step that places the globe reads it (`oi.torsion.iris`,
`oi.eyelids.edges`, the glint and P4 searches). Its readers: `oi.gaze.eye_model`, the regressions, `sam.gaze.iris`,
`oi.pupil.centroid` (the largest pupil before a calibration), `oi.head.sensor`, `oi.head.slip`. The screen
stays in `rig.screen.*` (the target display's, later). In the Data pipeline the source's card opens
Settings · Rig. Where the rig came from and whether the cameras are known are listed under `rig`.
What each camera sees is a rig setting too, `rig.camera<N>.sees`, declared with the cameras. A step
that reads the rig reads what the settings say, whether or not the camera is known. [D269](../decisions/269-the-rig-on-the-settings-snapshot.md),
[D269](../decisions/269-the-rig-on-the-settings-snapshot.md)

**(d) The Cameras stage.** What a picture of an eye can't give is the scale at the eye, mm per
pixel: the camera's calibration. It has its own stage, and nothing can be done if there is no
calibration for the cameras; camera calibration stays only in the settings, and the log says that
procedures were run. [D247](../decisions/247-the-cameras-stage.md)

- **The settings are the one store.** `rig.camera<N>.*`, kept per camera in `rigs.json` (the
  setup's), say each camera's lens, pose and lights and **how they're known**:
  `rig.camera<N>.calibration` = `typed` (typed in, or a source's exact numbers), `iris` (by the
  iris, below), `board` (the printed dot grid, below), or `none`. No file of its own: the log says
  what each procedure set, from what; recordings keep the settings.
- **The cameras are known when no camera is `none`** (`Rig::known`). Until then every calibration
  that declares it needs the cameras (`needs_known`) isn't ready ("the cameras aren't calibrated")
  and can't start. The steps in pixels (the pupil, the glints, the lids) don't need it, so a camera
  is calibrated on them.
- **The lens in pixels:** `focal_px`, its axis at the sensor's center (`sensor_width`,
  `sensor_height`) moved by `principal_x`, `principal_y`; the focal length in mm and the pixel's
  pitch in µm are not kept (a calibration measures pixels).
- **By the iris** (the setup's, ballpark: a property of the setup, not of the subject; the iris size
  is the subject's, but here it only maps pixels to mm, which is the camera's, to get things
  ballpark, and it works for the next subject). The subject looks into the camera, so each iris
  shows round; on that frame each eye's iris is marked as a circle about its pupil (the finder
  proposes it, 8.13). **Only the focal length changes:** the camera stays where the rig has it and
  points where it points, its lens center and distortion as they were; its focal length is what
  shows the default eye's iris (the subject's typical 11.7 mm, a camera that sees both eyes the
  irises' mean), at its usual place and looking into the camera, that many pixels wide; its sensor
  is the frame's size. The distance is the rig's, said, not typed.
  [D253](../decisions/253-iris-calibration-changes-only-the-focal-length.md)
- **Typed in** opens Settings · Rig, where the numbers are: one of a camera's measured numbers typed
  makes it typed in.
- **With the printed dot grid:** the old OpenIris's *Tools > Camera calibration*
  (`CameraCalibrator.cs`, `CameraCalibrationTarget.cs`, its form and manual page) ported, the PI's
  code, with its instructions and the link to the PDF to be printed. Eye cameras see 3 to 4 cm with
  a few mm in focus, so a page of flat dot grids faces the cameras where the eyes go and moves in
  known steps along the head's forward axis. **The page** is the old OpenIris's
  `OpenIris-calibration-targets.pdf` on its website (`kTargetPdfUrl`, `dot_grid.hpp`): three sizes
  of grid (A 1 mm pitch, B 1.5 mm, C 0.75 mm), each a pair for the two eyes 63 mm apart, missing
  dots at each grid's center (where the pupil goes) saying which grid and whose, so swapped cameras
  and a Mirror set wrong (the grid looks mirrored in the corrected image) are caught, and two 150 mm rulers for the printer's scale.
  **Its view** takes the gaze field's place, in three steps. *What's needed*: the old manual's
  page, the PDF's link, the rulers as measured, the eye's center behind the page (10 mm), and the
  distance from the camera to the page, assumed only when every view is at one position (the rig's
  to start). *Views of the page*: each camera live, its dots and the grid's center drawn, and each
  capture the frames averaged (20) at the position typed (`cameras.target`). *Results*
  (`cameras.by_target`): per camera, its views one 3D object in the rig's frame (the eye's center
  where the head model has it), fitted at once (`camera_by_target`, `fit_with_priors`): the focal
  length (held at what the dots' size gives at the distance assumed with one position), k1, the
  camera's distance and direction from the eye's center, and its turn; kept, the lens's center and
  the pixels' shape (square), which a view this narrow can't measure, the mirror setting, what it's fixed
  to and the sensor's size. Shown with their error: the fit's RMS (px, and µm at the page), each
  view's, and each number's standard error from the residuals (each dot's error independent: a lower
  bound). *Apply* sets every camera, `board`, all or none, in the profile's rig and logged, and
  the rig is drawn as Settings · Rig draws it. No OpenCV: finding the dots (a local threshold,
  round blobs, each center weighted by its darkness, numbered by walking the lattice) and the fit
  are the core's. k1 is kept in the rig; nothing reads the distortion yet. On grids ray-traced
  through a known camera, blurred and noisy (`test_camera_target.cpp`): the focal length within
  0.01 %, the distance within 0.01 mm, the direction within 0.002°. Not yet
  tried on a printed page. [D249](../decisions/249-with-the-printed-dot-grid.md)
- **How it's known is read, not typed:** Settings · Rig says it in words ("Calibration typed in",
  "approximated by the iris's size", "with the printed dot grid", "Not calibrated"), for the whole
  rig, in its *Camera calibration* card, with the two ways to measure every camera at once (*By the
  iris*, *With the printed dot grid*: each opens its steps in Calibrate, while tracking) and *Forget*,
  which makes every camera's `none` (not per camera: the entire rig). A person typing one of a
  camera's measured numbers (its pose, its lens, its distortion; not the mirror or what it's fixed
  to, stated, never measured) types it in: the change brings `rig.camera<N>.calibration` = `typed`
  with it, as one change (the settings' `set_brings`, for changes from the interface or a remote
  client, never code's). [D254](../decisions/254-camera-calibration-is-for-the-whole-rig.md)
- **The screen is the rig's too:** `rig.screen.monitor`, `.distance` and `.width`, kept with the
  lights (the profile's rig, what the cameras share). Start calibration's *Options* shows it as the
  rig has it, and opens Settings · Rig to change it. [D248](../decisions/248-no-typical-iris-setting-the-screen.md)
- **Sources fill a camera's settings only when nothing is kept for it:** the synthetic, rendered
  and Varjo sources their exact cameras (`typed`); a video file its frame's size, `none`; the demo
  videos their own calibration by the iris.
- **The eye model never fits or makes a camera:** its fits don't fit the focal length or the lens's
  center, and Calibrate by hand makes no lens of its own.
- **In Calibrate** ([UI-SPEC 12](UI-SPEC.md#12-calibrate)): while a camera isn't calibrated, a card
  on top, its three procedures; then one line, how they're known, and *Recalibrate*: most people
  never do this, and it doesn't crowd the calibrations they do (as Calibrate by hand, under *Other
  ways*).

**Later:** the screen as the target display's model; the eye's regions, without copies (3.2).

*Not built:* an eye-distance slider in Settings · Rig, for display only, to see where the cameras
and the lights fall against eyes further apart or closer: said so beside it, never kept, never read
by a step. [D189](../decisions/189-settings-rig-does-not-draw-a-head.md), [D183](../decisions/183-eye-distance-slider-for-display-only.md)

### 8.15 The rig is settings, sources deliver frames (draft)

**Status:** **steps 0, 1 and 2 are built** (below), step 3 is not. The rig is in the settings and
not in the live object class; the source stays the source of frames. [D288](../decisions/288-rig-is-settings-sources-deliver-frames.md)

**One owner per fact**

| Fact | Owner | Kept in |
|---|---|---|
| Where the cameras and lights are, how each one sees: pose, lens, mirror, `fixed_to`, `rotation`, `sees`; the lights; the screen | the rig | `rig.*`, the profile's settings |
| How many cameras there are, and their type (one type for all) | the rig | `rig.cameras`; the profile's `source.type`, a source's ID, shown as the camera type |
| Which device each one is, how it runs: serial, ROI, exposure, gain, frame rate, trigger | the source | under the source's address, `source.<its ID without oi>.` ([25.4](#254-settings-addresses)): `source.cameras.webcam.*`, `source.spinnaker.cameras.*` |
| What a camera did | the frame, and the source's report | `FrameInfo`, `CameraReport`; no source writes a setting for it |
| A simulator's world: the subject's eye, how it moves and looks, the camera's noise and blur | the simulator | under its address too (`ParamDesc::simulation`): `source.cameras.rendered.*` |

A camera has two branches on purpose: `<the source's address>camera<N>.*` is the device, `rig.camera<N>.*` is where it is and how it
sees. Nothing is copied between them.

**Standard settings** ([D538](../decisions/538-standard-settings-the-core-declares-what-components-share.md)). What every camera of
every source has is declared by the core (`standard_settings.hpp`), not by each source: a source says which it offers and its limits
(`FrameSource::frame_rate_limits()`, `camera_controls(camera)`; `declare_source_settings` declares them beside the source's own extras
from `declare_settings`, and refuses a source that declares a setting outside its address, [25.7](#257-the-check)), and the core reads the values back (`read_camera_values`, `read_frame_rate`). A setting declared from a
standard says which (`ParamDesc::standard`, in `settings.describe`) and is `stable`: what is common to a kind of component is what is
promised. The name, type, units, help and named values are the core's; the range and the default are the source's.

| Standard | Setting | Type, units | Named value |
|---|---|---|---|
| `source.frame_rate` | `<address>frame_rate` (`source.cameras.webcam.frame_rate`) | double, Hz | 0: the source's own rate; carries the source's typical modes (below) |
| `source.trigger` | `<address>trigger` (`source.spinnaker.cameras.trigger`) | bool: *free running* / *hardware synced* | none; declared by a source that can trigger its cameras together (`FrameSource::trigger_default()`, the default), which does it its own way |
| `camera.device` | `<address>camera<N>.device` (`source.spinnaker.cameras.camera0.device`) | int | none: the device's number in the system's list, from 0 (camera N starts at N) |
| `camera.roi.x`, `.y`, `.width`, `.height` | `...camera<N>.roi.x` ... | int, px | x, y −1: centered; width, height 0: the whole sensor |
| `camera.size.width`, `.height` | `...camera<N>.size.width` ... | int, px | none: what to ask for, the camera gives the nearest |
| `camera.exposure` | `...camera<N>.exposure` | double, ms | 0: as long as the frame rate allows |
| `camera.gain` | `...camera<N>.gain` | double, dB | none |

**Typical modes** ([D585](../decisions/585-the-rig-sets-how-the-cameras-run-modes-frame-size-rate-exposure-gain-and-which-previews.md)): a source may declare a few
(`FrameSource::frame_modes()`: width, height, frame rate), which travel in the `modes` of the `source.frame_rate` setting's description; the interface offers
them in a drop-down with Custom, and a pick sets the rate and every camera's size (`camera.size.*`, else `camera.roi.width|height`) as one change. A mode is not a
setting and not checked against the limits (a camera gives the nearest it has); the webcam declares 640 × 480, 1280 × 720 and 1920 × 1080 at 30 Hz, Spinnaker its default
(720 × 450 at 500 Hz), the simulators none.

The trigger (D585) was the Spinnaker plugin's own setting at the same path; it became a standard without changing its path or default, so it is now stable.

A named value is offered where the source's range reaches it. A camera offers a window (Spinnaker, the simulators), a size (a webcam), both
or neither. **A serial number is an extra** of a source whose devices have one (`source.spinnaker.cameras.camera<N>.serial`): when it is not empty
it names the physical device and wins; the source writes `device` to match the camera it found, and a person's change of `device`
(from the app or a remote client) clears the serial, so a number never disagrees with a serial left behind. The webcam is a camera like
the others (`source.cameras.webcam.camera0.device`, `.size.width|height`, `source.cameras.webcam.frame_rate`). **The calibrations' grid is a standard
too** (`calibration_grid.hpp`): `targets`, `amplitude`, `aspect`, `settle` and `collect`, under each calibration component's prefix, which
gives the counts it can fit on and its defaults, and also `stable`. Stages and analysis have none: nothing there shares a meaning; a test
holds the convention that a `blur` is an int in px, for every component: the rendered eyes' optics, whose blur is a Gaussian's σ
and a decimal number, have `optics_blur`.

**What goes**

- **The source's offers:** there are none. `FrameSource` has no `camera_rig()`, `rig_shared()`, `camera_key()`, `rig_key()` or
  `eye_population()`, and the engine copies nothing into `rig.*` when a source is installed, a profile is loaded or tracking starts (there is no
  `Tracker::sync_rig`, no `rig.origin` in `calibration.list`); a profile's `subject.population` says the kind of eye. A camera added in the Rig
  tab and a *New* profile take the one declared default (`Tracker::give_default_cameras`: `default_camera_rig()`, a camera 50 mm in front of its
  eye through a mirror, and what it sees, which is the source's own fact). [D509](../decisions/509-sync-cut-rig-is-the-profiles.md)
- **The rig and a profile load:** the rig is the profile's and resets with it (`reset_to_defaults` keeps only the machine's
  settings). `rig.camera<N>.sees` is the profile's value, else its declared default (the left eye for camera 0, the right for camera 1,
  nothing for the others: all eight are declared when the tracker is made); the tracker does not follow the source's idea of what a
  camera sees. `eye_mapping()` stays for the regions an object has of its own.
- **The source's own count:** no source has a setting for how many cameras it has (the Spinnaker source had one), there is no rendered `rig` preset's count, and the synthetic eyes' fixed
  two is their limit, not their choice. The rig says how many (next).

**What does not change:** a source's device settings and its live handling of them (Spinnaker applies ROI, exposure and gain
between frames, and still writes the serial and the centered ROI back: `Tracker::views()` cuts regions from the requested ROI
and depends on that); `eye_mapping()` for the regions an object has of its
own (the latency test's half images, a recording's); `use_source(object)`, for an object that was told its ID; **the registry that makes the source from the
profile** (`SourceRegistry`, the core's sources and the plugins'): that is the factory, and no other is
added; recordings, calibration records, and the steps, which read `SettingsSnapshot::rig()`.

**The rig's values** are the profile's, else the declared defaults. Nothing is copied from a source at install, load, Start or
reset. `rig.reset` puts back the profile's values, as now.

**How many cameras: the rig.** `rig.cameras` is the count (1 to `kMaxCameras`, 8, and the type's own limit, below), changed while idle,
the profile's: a profile that gives none has its type's own count. A camera is a position in that list, `rig.camera<N>`, N from 0; the Rig tab adds
one (it appends, with the declared default) and removes the last; a camera in the middle is re-pointed at another device
or set to see nothing, never removed, so the indices of the samples, the per-view settings, the eye regions, the calibration
records and the recordings never shift. **All eight entries are always declared** (`declare_rig_cameras`) and `rig.cameras` says how
many count: `make_rig` counts it, and nothing depends on the order a profile's keys are read in (`rig.camera0.*` sorts before
`rig.cameras`). Code that finds a camera's settings by the prefix `rig.camera` tests for the digit that follows (`is_camera_rig_path`):
`rig.cameras` starts with it too. **The factory** is `SourceInfo::create(spec, cameras)`, reached by `Tracker::make_source` through `SourceRegistry::create`, which tells the source its ID: it is given the
count as a value, from the profile's `rig.cameras` (else 0: the type's own; never the live settings), and builds the source with that
many cameras. `load_profile` makes the source first, so a bad profile leaves the setup untouched. A type's own limits are its
`min_cameras` and `max_cameras`, checked by `make_source` before anything changes with a refusal that says them (`Settings` keeps the
first declaration of a path, so they cannot be the range of the shared `rig.cameras`): the synthetic eyes 1 to 2 (camera 0 draws the
left eye, camera 1 the right), a headset exactly 2, a webcam exactly 1, Spinnaker 1 to 8 (it has no count setting of its own: its
leader choice and `planned_cameras()` read the given count), the rendered eyes 1 to 8. Hardware refuses to start with fewer
cameras found (*"need N cameras, M connected"*). A source whose cameras are files' (the demo videos, videos, a recording) refuses a count
that is not the files'. **A running setup changes its count through one function,** `Tracker::set_camera_count`, which `settings.set`
of `rig.cameras` and the Rig tab's *Add camera* and *Remove camera* come to: it makes the profile's source again with the
new count (refused, with the reason, before anything changes; idle only, not while a file plays), the cameras there were keep their
rig and what they see, and a camera added takes the declared default.
**A file playing brings its own cameras:** `rig.cameras` follows an installed source (a file, or an object a test gives with
`use_source`), the profile's comes back with its cameras when the file closes (it is among the settings set aside, `describes_source`),
and videos in place of the cameras keep the profile's count (loading a profile with another is refused while they are open).
**What the file owns of the rig** (`PlaybackState::owns`) is all of it for a recording with steps of its own and for a file a reader
gives, and, for videos and a recording with no steps (no profile of its own), only what opening it set (`given`: the sidecar's keys, the eye
regions it cleared, the count a source follows): the rest is the profile in use, so a change to it while the file plays (a camera
calibrated by the iris) is the profile's, an unsaved change, saved with the profile and kept when the file closes
[D601](../decisions/601-a-file-with-no-profile-of-its-own-plays-under-the-current-one-and-its-rig-changes-are-the-profiles.md). **Start
refuses a rig whose count is not the source's.** **The rendered eyes are given the rig's count** like every source, and draw the rig's cameras (below). **The Rig tab's *Cameras* card**
has the *Camera type* (the profile's type's title, read only: one type for all the cameras, chosen with the profile and never changed
in the Data pipeline), the count with *Add camera* and *Remove camera* (idle only, not while a file plays, within the type's
limits, `source.describe`'s `camera_type`).

**A profile is a rig.** The built-in profiles carry their rig values as a user's profiles do (`rig.cameras` where it is not 2, each camera's
`rig.camera<N>.*` that differs from the declared default, `rig.lights` and each `rig.light<N>.*` that differs, `rig.lights_fixed_to`, `subject.population` of the synthetic eyes), checked
in. The other eyes' profiles are made by `plugins/other_eyes/make_profiles.py`, which writes their rig the same way (from the species' globe). A
person who wants a rig like one copies its profile (*Copy*); a recording's rig is its sidecar's. The presets of the simulators build a rig from a
setup without a tracker (`rendered_camera_rig()`, `rendered_rig_shared()`, `synthetic_camera_rig()`), for the tools that draw (`eye_model/eye_portrait.cpp`,
`tools/render.cpp`, `tools/eye_figure.cpp`) and for the tests (`tests/rig_support.hpp`); no source offers them.

**New profile.** `profile.new {name, type}` makes a profile from scratch (*New* on the start screen; *Copy* is the copy of the profile in
use): the camera type, no steps and every other setting at its default, and the declared default camera for each of the type's cameras. A type that names files (the videos, a recording) is not one to start a profile from.
`engine.describe` lists the camera types a profile can start from (`camera_types`): the sources that a profile's source object can make
and that name no files. Every source is in one registry, the core's (the synthetic and the rendered eyes, the demo videos, videos, a
recording, a webcam, the latency test's) as the plugins', each with its family and method, a title, a summary, its limits and how it makes
its source ([25.6](#256-sources)); one command chooses any of them, `source.set`. The latency test's has nothing to make it from a
profile: its tool makes it. `source.describe` gives the profile's `camera_type` (its ID as `type`, its title and limits).

**What a simulator is:** something that gets an eye model from the settings, a camera pose with the
lights, and renders images; nothing else. Its eye comes from the settings: the eye population
(`subject.population`) and the subject's own (how it moves, blinks, looks at the targets, how it looks). Its cameras' poses and the
lights come from the rig, **as of Start**, handed to it once as a value. It renders through the camera's own settings (frame rate,
noise, blur, exposure, gain, ROI), as any camera source does. **It keeps no arrangement of its own:** no count, no placements, no
LEDs, since the rig says how many cameras there are and where the lights are, and a simulator that kept its own would have a
second copy to disagree. Changing the rig while tracking then moves what the engine believes and never what the camera sees
(a test that wants truth and belief apart sets the rig, starts, then changes it). The basic synthetic eyes are the
exception: they draw in 2D from constants, for speed (two cameras at most), use no pose and no lights, and the rig their profiles
have is their belief. [D289](../decisions/289-simulators-take-eye-and-rig-from-settings.md)

**How the rendered eyes draw the rig.** The source is handed the rig in `open()`, which Start calls: it reads each camera's pose, lens, mirror and
sensor, the lights and `rig.camera<N>.sees` from the settings' snapshot (`hand_rig`) into its parameters, once, and draws from those until the next
Start. **A camera behind a mirror gets a mirrored picture**, the world as the rig says it at Start, as hardware would give it; the tracker's live flip
(`rig.camera<N>.mirror`, 8.9) corrects it, so a change of `mirror` while tracking shows in the pipeline at once and in the picture the source draws
only at the next Start, like any rig change in a simulation (a mismatch shows until restart). The Rig tab's previews (`rendered_rig_preview`) show
the picture the app shows later, the mirror's flip already undone (nobody looks at the raw one), so a change of Mirror does not change the preview. A source that has not been opened and is asked for a picture (an idle *Center eye*) takes the rig the first time it is asked. The count is the
factory's, as for every source (a profile's `rig.cameras`, else 2). Each camera is drawn at its pose (the preview's posed camera,
`rendered_rig_preview`, is the same path: it hands one camera and the rig's lights), with its focal length in pixels on the renderer's pixels,
**its own sensor** (`rig.camera<N>.sensor_width|height`; `source.cameras.rendered.width|height` for a camera that gives none), **the eyes it draws** (its
`sees`: one eye on the whole sensor, both eyes the left on the right half, anything else the sensor's noise on black) and **every light of the
rig**, each with its own axis (its yaw and pitch, 8.9.1) and beam, fixed in the rig and not turned toward the eye drawn: the light's disc faces along its axis, the
surfaces it lights are lit by its beam at the angle they make with it, and its reflections in the cornea and the lens are as bright as its beam
is toward the eye (none when the eye is behind its axis). Up to 8 cameras and 8 lights, and a rig with more lights is refused at Start with the number. The subject's eyes are the world's (`ipd`,
`eyes_wider`, the head's place and roll), so `ipd` places no camera: a wider subject sits differently in the rig. What the rig says a camera is fixed
to is the engine's belief and moves nothing in the simulation; the principal point and the distortion are not drawn. The source has no setting
for a setup, a rig preset, the eye of a one-eye rig, a light preset, or a custom camera or LED. Its world's settings are `led_radius` (the profiles
whose lights have other discs than 1.5 mm carry it: the five-camera bar's 5 mm, the camera for both eyes' 6 mm, the DPI bench's 5 mm) and
`led_power`, the subject's, and each camera's device settings (`roi.*`, `exposure`, `gain`). The presets stay in code for what draws without a
tracker (`rendered_camera_rig()`, `rig_shared()`, the portraits, the render tool and the tests), and the built-in profiles' rig values were made
from them. [D510](../decisions/510-rendered-eyes-draw-the-rigs-cameras.md)

**Lights: one list.** `rig.lights` and `rig.light<N>.*` (with `rig.lights_fixed_to`) are the only list of where the lights are and where they point: typed, a
profile's, or calibrated. A light is a position, a direction and a beam, like a camera's pose and lens; a simulator's light also has a radius
and a power, which are the world's (`source.cameras.rendered.led_radius`, `led_power`). The Rig tab draws a light's axis and its beam as it draws a
camera's axis. [D511](../decisions/511-a-light-has-a-direction-and-a-beam.md)

**A camera's own pose; slip per camera.** No rig pose and no rig-fixed step. A camera already has its pose in 3D, and
`fixed_to` stays per camera. The slip correction could later apply to each camera, each moving on its own: a direction, not
planned.

**Requested and actual** (the ROI can change over time, especially when the hardware sets it, and exposure
and gain are auto or manual depending on the camera). A setting is what was *requested* and stays so; the frame carries what the
camera *actually* used, and never the request in its place. The frame has its ROI already (`FrameInfo::roi`, recorded); step 0
adds `exposure_ms` and `gain_db` (NaN: the camera can't say; a column each in `_frames.tsv`, 16 bytes, no allocation). The core
never models auto: in auto the delivered value varies. A source says what it applied in its **report** (`CameraReport`, asked
for, not per frame: the device, the sensor's size, the ROI, exposure and gain applied, a note when they differ), shown beside
the request in the Cameras tab. [D296](../decisions/296-step-0-of-8-15-built.md)

**Order of work** (one worktree of its own, `rig-settings`, from `main` once the source-layout move has landed, merged by a
merge commit; each step builds, passes the tests, updates the docs and this section, is checked in the app, and is committed)

0. **Per-frame facts and the camera report:** `FrameInfo::exposure_ms` and `gain_db`; the two columns in `_frames.tsv`
   (`recording/recording.cpp` writes, `read_frames_tsv` in `sources/camera_video.cpp` reads by name), `docs/file-formats.md`; the synthetic and rendered eyes fill them
   with what they simulate, Spinnaker with what the camera applied (read back after setting it, or chunk data: to check on the
   cameras), the others NaN; `CameraReport` in `source.describe`; the Cameras tab shows the actual beside the request. Tests: a
   recording keeps each frame's values and plays them back; a source that can't say records NaN; a limited request reports the
   value applied.
1. **The count (built):** `rig.cameras` as a setting (the eight entries, `make_rig`, the digit test), the factory given it, each type's
   limits, add and remove camera in the Rig tab, *Camera type* in the Rig tab; the Spinnaker source's own count setting is gone. *New profile* from
   scratch (`profile.new`) and *Copy* for a copy of the profile in use.
2. **Cut the sync, and the rendered eyes draw the rig (built):** the built-in profiles carry their rig values, written once from the offers'
   code (every built-in profile); the tests that need a source's geometry give the rig by hand (`tests/rig_support.hpp`) or load a profile
   that has it; there is no `sync_rig`, and nothing of the rig is kept through a profile load; `sees` follows the profile; a file reader gives
   its file's rig in its session's settings, as a recording's sidecar does. **The rendered eyes draw the rig's cameras and lights** (the
   largest piece; the synthetic eyes have no geometry and draw in 2D). [D510](../decisions/510-rendered-eyes-draw-the-rigs-cameras.md)
3. **Delete the offers (built):** `FrameSource` has none of the five virtuals and no source overrides one; a camera added and a *New* profile take the
   declared default; the one-off tool that wrote the built-in profiles' rig values is gone. [D514](../decisions/514-the-sources-offer-no-rig.md)

**Step 0 (built).** Everything the step names, and nothing of steps 1 to 3; no setting was renamed.

- **The frame:** `FrameInfo::exposure_ms` and `gain_db`, default NaN (the pool resets a frame's info, so a source that
  doesn't fill them gives NaN); two doubles, no allocation. Filled by the synthetic and rendered eyes (with `grab_full_frame`
  too) from each camera's `exposure` and `gain` settings, the values they draw with; by the Spinnaker source from the camera
  (below); NaN from Varjo, the webcam and the file sources (video, samples, recording, OMLab).
- **`_frames.tsv`:** `exposure_ms` and `gain_db` after `lines`. A value the camera can't say is written **`NaN`**, as the samples file
  writes a missing value, never blank, never 0; `read_frames_tsv` reads by name and takes a blank cell, `NaN` and an absent
  column alike as NaN (no code for old files: that is how it already read). **An `.oivid` holds a frame's number, times,
  region and size, not `lines`, exposure or gain**: a recording's `OividReader` takes those three from the session's
  `_frames.tsv` the first time a frame is read (row i of the camera, when its frame number is the record's, else the frame
  plays without them). `lines` therefore plays back from an `.oivid` recording too, as from an `.avi` or a standard
  video. The `.oivid` format is unchanged; `docs/file-formats.md` has the columns. Checked for other readers: `clients/` has none;
  `openiris2-convert` goes through `read_frames_tsv` (a session converted from a standard video to `.oivid` keeps its
  `_frames.tsv`, from which the values play); the examples in `docs/file-formats.md` read by name.
- **The report:** `CameraReport` (device, serial, sensor size, ROI, exposure and gain applied, note) and
  `FrameSource::report(camera)`, default none, in `source.hpp`; `source.describe` gives it as each camera's `report` (a value
  the camera can't say is `null`; ENGINE-SPEC 5.7, `docs/remote.md`). The synthetic and rendered eyes fill it from their own
  settings, read as they are when it is asked (a small shared `simulated_camera_note`); the Spinnaker source keeps a copy
  under `report_mutex_`, a lock of its own, written only by the camera's own thread between frames and by `open()`, so a report
  never waits for `mutex_`, which `open()` holds while the cameras open.
- **What the simulators limit:** the window (at least 16 px, inside the sensor) and the frame rate (never above 1 / the
  longest exposure); each says so in its note ("window cut to fit the sensor", "frame rate limited by the exposure"). They
  limit neither exposure nor gain: Settings refuses a value out of the declared range, so what they apply is what was asked.
  The test for a limited exposure therefore uses a test camera that cuts it (`LimitedCameras`), through `source.describe` and
  its frames.
- **Spinnaker, built on this computer and never run on a camera.** The SDK is installed here, so the plugin compiles and links,
  with no warning from the changed files; no FLIR camera was at hand. **What it sends per frame:** the source enables the
  chunks `ExposureTime` and `Gain` (as it does `OffsetX/Y` and the line status) and reads them with each frame; the SDK defines both
  chunk selectors, but **whether the BFS-U3-04S2M and BFS-U3-16S2M-CS firmware sends them is not known**: if a model refuses, it
  logs once (*doesn't send its exposure or gain with each frame*) and the frame carries what was **read back from the camera** after it
  was set (`ExposureTime.GetValue()`, `Gain.GetValue()`, after `SetValue` and the frame rate, at open and on each live change; the
  camera's automatic exposure and gain are off, so that holds until the source changes it), never the request. The request is
  clamped to the camera's range, and the exposure to the frame period less 0.1 ms (`exposure_us_asked`, in
  `spinnaker_plan.hpp` with the note it gives, `applied_note`, tested on every computer: "exposure limited by the frame rate",
  "…to the camera's range", "gain limited…", "window position set to the camera's steps and range"). What the source keeps
  as `asked_` is the request. To check on the cameras: that `chunk.GetExposureTime()` and `GetGain()` don't throw, and
  that the read-back exposure follows the frame rate.
- **The Cameras tab:** under the exposure and gain rows of a camera whose report differs from the request, a dim line,
  *applied 1.9 ms* or *applied 48 dB*, with the note on hover; the note under the controls; the device and serial on hover
  over *Camera N* (UI-SPEC 5.2). The ROI is shown as the camera sent it (the frame's size beside the sensor's). The rule for "differs" is one pair of functions (`exposure_differs`, `gain_differs`, `source.hpp`) the
  app and the Spinnaker note share.
- **Tests** (`tests/test_camera_report.cpp`, and the plan test): a synthetic recording keeps each camera's exposure and gain on
  every row and plays them back (through `OividReader` and through the playing source, paused at three positions); a source that
  can't say records `NaN` and plays `NaN`; `_frames.tsv` is read by name (a blank cell, `NaN`, a short row); the report in
  `source.describe` (none for a source that gives none; the applied value and the note for a camera that limits; the synthetic
  window and frame-rate limits; the rendered eyes'); the two simulators' frames carry what they simulate.

**What it costs.** Mostly deletion, and one piece of work: the rendered eyes take their cameras from the rig. The deletion: the sync (about 70 lines of `tracker.cpp` and four members), five virtuals and their
overrides, `rig.origin`. Added: the rig values in the built-in profiles. No setting is renamed (so no coordination with ROI following), no plugin interface change beyond fewer virtuals (plugins
are rebuilt per version, as always). Nothing per frame. Concepts: one removed (*the source offers a rig*, with its keys and its
given-or-typed inference), none added (a profile already is a rig).

**The duplication that remains, and why**

- A camera's two branches, device and placement: different facts, nothing copied.
- A camera's sensor size, in three places with three meanings: the device's (`CameraInfo`, the report), the rig's
  `sensor_width|height` (what the lens model believes), a simulator's `width|height` (what it draws).
- `sees` and `eye_mapping()`: `sees` says which eyes a camera sees; `eye_mapping()` is the regions an object has of its own.


## 9. Frame sources

Frame sources are as [SPEC 12](SPEC.md#12-plugins) describes them, here in terms of outputs:
frames, the **views** (which camera and region shows each eye, [4.1](#41-views)), capabilities,
and for seekable sources pause, seek and step. A source may also **output measures directly** (a
smart camera, an FPGA, a headset's head pose, [SPEC 22.1](SPEC.md#221-fpgas-and-smart-cameras)):
it declares them like a step, and steps read them from the step `source` (9.1). A sensor at a rate
of its own (an IMU, a head tracker) is to be a source of its own (9.2, draft). A source is a
component with a family, registered and named as the others are ([25.6](#256-sources)).

### 9.1 A source's own outputs

What a source's hardware measures with each frame (the Varjo headset's head pose and gaze,
[VARJO-SPEC 10](VARJO-SPEC.md#10-the-head-and-varjos-gaze-from-the-source), whose decisions in
10.8 are this design) are the source's outputs:

- **Declared like a frame-set step's,** in the optional `FrameSource::declare(Declarations&)`
  (`provide<T>()` of any scope, `describe()`), called whenever the pipeline is built, so what it
  gives may follow settings that apply at Start.
- **Written on the live thread, first:** `FrameSource::write(const FrameSet&, SampleBlock&)`, for
  each frame set before the frame-set steps, by the frames' numbers, times or positions; called only
  for a source that declares outputs. It must not block, nor allocate after a run's first frame.
- **The source is producer 0, step ID `source`** (`kSourceStep`), whatever its ID (`oi.cameras.webcam`, `varjo.cameras`; it is the step's `component`), so connections
  hold when a recording replaces it; always there, giving the cameras' images and its own outputs
  (the rig is in the settings, [8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)). Inputs connect to
  it as to any step ([18.3](#183-connections)); one connected to it for what this source doesn't
  give (a headset's head pose, synthetic eyes in its place) connects by the rule again, as one
  connected to a step that isn't there. Profiles don't list it, and it can't be added or removed;
  it runs before the four lists (`StepGroup::Source`). `pipeline.list` has it first in `order` and in
  `steps` with `list` `"source"`; `source.describe`'s `outputs` include its own; its columns have
  the plain names ([18.8](#188-files-names-and-commands)). The app names it *Source*.
- **Recorded** as any output, the sidecar's `columns` naming their `step` `source`, their
  definitions in its `outputs` ([18.10](#1810-output-definitions-load-with-their-module)). A frame
  set the live path skipped ([SPEC 7.3](SPEC.md#73-paths-and-threads)) has no sample, so its values
  aren't kept ([D464](../decisions/464-source-outputs-recorded-in-the-samples-only.md)).
- **Replayed:** the recording source declares the outputs of those columns
  (`Declarations::provide(const OutputDef&)`, the definition from the sidecar when this build lacks
  it), reads them when it opens, and writes each frame's row, found by camera 0's recorded frame
  number, through `SampleTable::write` (the opposite of `numbers()`): statuses, qualities and values
  as recorded; a frame with no row, *not measured*. The steps connected to `source` run as live.
- **Per frame set only** ([D465](../decisions/465-varjos-gaze-stays-one-value-per-frame.md)). A stream at its own rate (Varjo's gaze)
  waits for sensors as sources ([9.2](#92-sensors-are-sources-draft)) and the streams of
  [23](#23-time-streams-and-steps-that-read-over-time-draft).

### 9.2 Sensors are sources (draft)

**Status:** draft; question 1 open; not built. Sensors are sources, as the Varjo plugin's head pose
and gaze show; they are not the auxiliary sensors of [SPEC 12.1](SPEC.md#121-types) (none built).
Head-mounted trackers need this for the head ([8.12](#812-the-eyes-places-parallax-and-the-head)).
[D113](../decisions/113-sensors-are-sources-of-their-own.md)

**What's there.** A profile has one source, the cameras tracked together
([SPEC 7.3](SPEC.md#73-paths-and-threads)), one frame set per sample. The Varjo headset gives, with
each frame set (9.1), the head's pose that came with the frame (`oi/head/tracker_pose`, which
`oi.head.sensor` reads) and Varjo's gaze and pupil nearest the frame (`varjo/eye`, `varjo/pupil`,
off with `source.varjo.cameras.gaze`). Nothing reads a sensor at its own rate.

**Devices and sources** (proposed, question 1):

- **A device** is what a component opens once and runs (a headset, the cameras on one bus, an IMU, a
  DAQ, a recording being played); it splits what comes in into sources. The rig
  ([8.9](#89-the-camera-calibration)) stays a description with no code; the device is what runs.
- **A source is one stream a device gives:** **cameras** (frames, views, and outputs with each
  frame, 9.1: `FrameSource`) or **a sensor** (outputs at its own rate, each value with its time). A
  Varjo headset is one device with three sources: eye cameras, head pose, gaze. A sensor is not a
  component type of its own (SPEC 12.1; SPEC 8's *aux sample*).
- **The profile lists sources,** `"sources": [{"type": "varjo.cameras"}, {"type": "varjo.head"},
  {"type": "varjo.gaze"}]`, in place of `source`; leaving one out is how a profile does without it,
  with no setting for it. The camera source makes the frame sets, which pace the samples (one per
  profile, for now); every other source is read at the frame set's time.
- **In the step plan** each source is a producer under its name, inputs connecting to it as to any
  step ([18.3](#183-connections)). A recording gives each source back under the same name (cameras
  from the videos, sensors from their files); videos in place of cameras
  ([SPEC 16.1](SPEC.md#161-videos-replace-cameras)) replace only the camera source.
- **Time:** each value on the engine's clock, offset and drift fitted as for cameras
  ([SPEC 17.1](SPEC.md#171-timestamps)). A source says its rate.

**Read at the frame set's time** (the exposure's): live, the newest value at or before it, never
waiting; a value an earlier frame set had is *held*; none within two of the sensor's periods, *not
measured*. Reprocessing uses the same rule; interpolating waits for
[23](#23-time-streams-and-steps-that-read-over-time-draft). A step that needs a sensor's whole
stream (a VOR gain from a 1 kHz gyroscope) is an analysis component, which reads it as a stream (23). [D128](../decisions/128-reprocessing-reads-a-sensor-as-live.md), [D155](../decisions/155-analysis-components-stay-a-kind-apart.md)

**Recorded at its own rate:** a file per sensor in the session folder (`<session>_<source>.tsv`,
[SPEC 15.1](SPEC.md#151-session-folder)): its time, then its outputs' columns, named as the samples
file's, listed in the sidecar; the value each frame set read is in the samples file too. Playing a
recording replays each sensor's file as that source, by its times. [D158](../decisions/158-streams-in-their-own-file-and-the-samples.md)

**Varjo's head pose is a source of its own,** *Varjo head* ([D129](../decisions/129-varjo-head-pose-is-its-own-source.md)): the device gives the pose
that came with each eye-camera frame as the source's value at that frame's time, so the frame
set's read finds exactly it (or the SDK's pose at its own rate, if it has one), recorded whole.
Varjo's gaze likewise (*Varjo gaze*), at its own rate. 9.1 stays for what truly comes with a frame
(a smart camera's measures). **In the app** the Data pipeline starts with a box per source, and
*Add* offers sources ([UI-SPEC 13.4](UI-SPEC.md#134-adding-to-the-data-pipeline)). **Cost:** one
lookup per sensor read per frame set; per sensor, a thread or callback filling a buffer.

**To build, in this order:** devices and several sources in a profile; a sensor's buffer and the
read at the frame set's time; recording and replay; the Varjo device's three sources, on the
simulated headset (its truth tests the rest), then the headset, the first real sensor
([D130](../decisions/130-the-first-real-sensor-is-varjo.md)), `oi.head.sensor` reading *Varjo head*; an IMU for goggles, later.

**Questions**

1. **Devices and sources** (proposed above): whether that's the form, and whether a profile may
   have a sensor and no cameras.

## 10. What every component can declare

Besides its inputs and outputs (models among them, [3.3](#33-models)), each component can declare, in
the same `declare()` ([3.10](#310-at-run-time-the-sample)):

- **Settings,** each with type, default, range, units and help
  ([SPEC 13.3](SPEC.md#133-declared-settings)), plus:
  - **per eye** or one value ([UI-SPEC 8.1](UI-SPEC.md#81-per-eye-settings));
  - a **preview** the interface draws on the eye's image while the setting is hovered or changed,
    which makes it a subject parameter, shown in the Eyes tab
    ([UI-SPEC 8.2](UI-SPEC.md#82-subject-parameters)): a **tint** of the pixels a gray level
    selects (below, above, or a band around it, optionally on the image smoothed as the step does),
    a **circle** (the setting as radius, diameter or area), or a **range**'s two circles. Values
    come from the setting or other settings by path; circles are centered on a point output
    (`oi/pupil/center`) or the image's center, optionally with a `label` written beside each (a glint search's: "P1", "P4"). It's data the component catalog carries, so the Help and
    remote clients see it, and a new stage brings its previews with no change to the interface
    ([D40](../decisions/040-a-settings-preview-is-declared-as.md));
  - a **typed** number (a port, a camera's index: a box, never a slider), **named values** shown
    as words ("All cores" for 0 threads), a **path** to a folder or file (an interface offers its
    dialog), and a **list of points** (`ParamDesc::points`: a row of number boxes per point)
    ([UI-SPEC 13.3](UI-SPEC.md#133-setting-controls));
  - **groups** (`Settings::declare_group`, after the parts): settings that are one thing (a
    rectangle, a range, a place), drawn as one row and changed as one, checked as a whole; the parts
    stay settings with their own paths, and per-eye parts make a group per eye.
- **Settings are in physical units, never pixels** (mm, mm², deg/s): a pixel count breaks whenever
  the camera, lens, distance or a view's resampling changes. A **duration or a window is in seconds** (exposure and `live_spin`
  stay in ms); a **size at the eye is in mm**, by the scale of the globe in view; only an **image filter's kernel is in px**
  (it suppresses the sensor's noise, which is per pixel). [D523](../decisions/523-settings-units-seconds-mm-at-the-eye-px-for-filters.md) To convert, **every view carries its
  scale** (mm per pixel at the eye), frame by frame, like its corners ([4.1](#41-views)), given by
  whoever defines the view: per camera from the source or measured once; per frame by a face stage
  (from the face's size, or better the iris); derived for a resampled view. A starting value per
  camera, `cameras.N.mm_per_px`, defaults by role. Stages convert their settings with it every
  frame; approximate is enough. Measures stay in image coordinates (px).
  [D20](../decisions/020-settings-are-in-physical-units-mm.md) *Not built:* some
  settings are still in pixels (the pupil's step, `pipeline.pupil_approx.blob.step`, and the networks' input sizes); views carry no scale
  and there's no `cameras.N.mm_per_px`. The pixel size at the eye
  comes from the rig ([8.9](#89-the-camera-calibration)) or how wide the iris looks
  ([8.13](#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)), read by the calibrations and the pupil
  step's reach. **[open]** How a stage that keeps state in pixels across frames handles a scale
  that changes.
- **An overlay:** what a step draws on the eye's image **all the time**, a list of **marks** made
  from its outputs' fields (`d.overlay(OverlayMark)`): data, not code, so any interface draws them
  from the sample, a remote one too. Marks are drawn in the order the steps run, in image
  coordinates, so they go wherever the image is drawn (a crop, the whole sensor, an image resampled
  from a tilted square). Kinds:
  **spot** (a point, optionally a ring its diameter field gives, or its area field in px², the diameter of that disk; each item of a list, or each point
  of a polygon with its diameter from a vector field), **cross** (a center), **contour** (a radial
  field, gaps and faint dots where unseen), **ellipse** (full axes, angle in degrees), **outline**
  (a closed polygon), **square** (a center, its side and turn from number fields: where a step
  searched), and **eye**, the 3D eye model with its pose: its field a quaternion, the eye's
  orientation (`oi/eye/orientation`'s), `model` the eye model it draws (`oi/eye/model`), `follow` the step's setting that says whether
  it follows the head and the slip (`…follow_head`), `step` its grid's spacing; the interface works
  out the rest where it draws, nothing of it in the sample (`EyeModelOnImage` for any interface in
  C++: the models in effect from `calibration.list` and the rig from the settings, the head and the slip
  read by name), and draws it in the kind's own look, fine lines with no shadow
  ([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens)). Each has an output, a field by
  name and a color (`#RRGGBBAA`); optionally a **label** and a number field after it (`value`:
  "Face 0.93"), the words said when the output isn't measured (`missing`: "Pupil not found"),
  a **layer** (`layer`: "fitted shape", no comma or slash) that makes the step's marks sharing it a check of their own in the interface's
  Overlays list, apart from the step's own marks ([D549](../decisions/549-an-overlay-has-layers-each-its-own-check.md)), and
  for a frame's output the field naming its camera (`camera`). In the eye views the marks are
  clipped to the image. `components.describe` gives each component's
  `overlay`; the interface reads fields by name (`read_output_of_view`, `find_field`) and draws
  nothing of its own about what was found. The pupil, glint, P1 and P4, eye-center, eyelid, face
  and iris steps declare theirs; `oi.torsion.iris` none, the ring and wedges it fits kept in an
  output of their own (`oi/torsion/rings`) for debug images. A calibration's every-frame step declares one the same way: the
  3D eye model (`oi.gaze.eye_model`) its eye mark. A setting's **preview** is the other drawing: from settings,
  while they change. [D11](../decisions/011-each-plugin-provides-an-overlay-as.md), [D235](../decisions/235-the-eye-models-overlay-is-the.md),
  [D230](../decisions/230-the-eye-model-on-the-image.md), [D291](../decisions/291-the-glint-stage-draws-where-the.md), [D177](../decisions/177-torsion-draws-only-its-spoke.md)
- **Debug images:** pictures a step makes of its own workings, for people
  (`d.debug_image(DebugImageDef)`: an id, a title, help, the values drawn black and white, or
  `stretch` from the image's own darkest to its brightest), data the catalog carries
  (`debug_images`), so an interface lists them with no code about the step. In `process()`,
  `v.debug(handle)` gives this frame's buffer (`DebugImage`: width × height numbers, NaN where
  nothing was seen, how tall a row is drawn against a column's width) **only while debug mode is
  on (`debug.enabled`, [SPEC 13.2](SPEC.md#132-layers)) and an interface on this computer looked at
  that image within the last second**; otherwise null, for one atomic read and no clock. The step
  fills it and marks it made; the core publishes it once the step ran (`DebugImages`,
  `debug_image.hpp`), and a buffer the interface still holds isn't written over. Asking for the
  newest (`Tracker::debug_image`, `Client::debug_image`) is what says it's looked at: there's no
  start or stop, so a closed image or a gone interface stops it within a second, and debug mode
  turned off stops them all from the next frame. **Local only:** never in the sample, a
  recording, a stream or the remote API; a remote client has none. Eye steps on the live path
  only, for now. `oi.torsion.iris` declares three ([8.5.1](#851-torsion-from-the-iris-pattern)).
  The Debug tab shows them ([UI-SPEC 14](UI-SPEC.md#14-debug)). [D234](../decisions/234-debug-images-and-debug-mode.md)
- **Traces** (which measures make Monitor panels, with units and a suggested scale,
  [UI-SPEC 6.1](UI-SPEC.md#61-trace-panels)), **commands** for the remote API
  ([SPEC 14](SPEC.md#14-commands-and-remote-control)), and **one optional panel** with its own draw
  function, in the Debug or Monitor tab, for what the declarations can't show (a torsion polar
  plot). Everything else in the interface is drawn from the declarations. *Not built:* all three.
  The Monitor offers any output by its ID, a line per number field (a polygon, radial or vector field is a drawing: no line); no component adds
  a command (one command chooses any source and one lists a source's devices, `source.set` and `source.devices`, [25.6](#256-sources)).

`declare()` also gives its descriptions (`describe`, 11.2), the events it emits (`emits`), its
procedures (`procedure`), and how far back or ahead it reads the samples (`reads_past`,
`reads_ahead`, [23](#23-time-streams-and-steps-that-read-over-time-draft)). A source declares its
settings in `declare_settings()`. [D10](../decisions/010-each-plugin-declares-everything-settings-inputs.md)

## 11. Defining and documenting

### 11.1 Output definitions

- **Each output is defined once, in its own small JSON file,** independent of any component
  (`docs/outputs/oi/pupil/center.json`): ID, display name, kind, status, descriptions, what its
  quality means, fields with units, array sizes. Producers and consumers both refer to it, as with
  ROS's message files ([12](#12-prior-art)). The core's library is `docs/outputs/`; a plugin's own
  is its `outputs/` folder ([18.10](#1810-output-definitions-load-with-their-module)). JSON, like
  profiles and sidecars, read by C++, Python and MATLAB. [D9](../decisions/009-outputs-are-defined-once-in-their.md)
- **The build generates the C++ types** from them (`openiris_outputs_gen`, run by CMake), measures
  and models alike (`oi::out::PupilCenter`, `oi::out::EyeModel`), so a component can't write a field
  that isn't defined; recording sidecars take their column descriptions from the same files
  ([3.10](#310-at-run-time-the-sample)).
- **A measure's `scope`** (`view`, `eye` or `frame`) decides how many of it each sample holds.
- A new output brings its definition file; changing a definition's fields means a new ID
  ([3.4](#34-ids-and-names)).

```json
{
  "id": "oi/pupil/center", "name": "Pupil center", "kind": "measure", "scope": "view", "status": "proposed",
  "user": "Where the center of the pupil is in the image.",
  "developer": "Area centroid of the pupil region, defined for any shape (SPEC 10.2), image coordinates (SPEC 9.1).",
  "quality": "The fraction of the pupil's edge that was seen, 0 to 1: lower when an eyelid or a reflection hides part of it.",
  "fields": [{"id": "center", "name": "Pupil center", "type": "point", "units": "px", "signs": {"x": "+ right", "y": "+ down"}}]
}
```

### 11.2 Two levels of description

Every component and output (models included) has two descriptions ([D12](../decisions/012-two-levels-of-description-for-users.md));
a setting has one, its `help`:

- **For users:** what it does and when to use it, in plain words ("Finds the pupil. Works for
  most desktop eye trackers with infrared light.").
- **For developers:** the contract and how it works: inputs, outputs, models, the algorithm,
  assumptions, references.

A component also has a **short line,** at most 60 characters, for lists ("Head pose typed in, for a
chin rest or bite bar"): `describe(name, summary, user, developer)`, given by `components.describe` as
`summary` and shown by the Add card and the Settings view
([UI-SPEC 13.4](UI-SPEC.md#134-adding-to-the-data-pipeline)). A test checks every component has one.

### 11.3 Where the documentation appears

Everything shown is generated from the declarations and definition files, so it can't drift from
the code. `openiris2 --describe [component]` prints `components.describe`'s JSON (with `kinds` and
`modules`): descriptions, inputs, outputs, settings, procedures, overlay, as GStreamer's
`gst-inspect` does ([12](#12-prior-art)); remotely, `components.describe` and `outputs.describe`; the
app's Plugins tab reads the same, and its Add card says what a step needs that nothing gives yet.
*Not built:* readable text from `--describe`, and reference pages generated per component and per
output (`docs/outputs/README.md` is written by hand).

## 12. Prior art

The structure is a known pattern, a **dataflow graph** ("pipes and filters"), borrowing from
mature frameworks:

| Here | MediaPipe | GStreamer | ROS |
|---|---|---|---|
| A plugin declares inputs and outputs | a calculator's `GetContract()` | an element's pads | a node's topics |
| Checked when a profile loads | graph validation | caps negotiation | — |
| Output definitions in their own files | — | — | message files (`package/msg/Type`) |
| Models | side packets | properties | parameters |
| Describe command | — | `gst-inspect` | `ros2 interface show` |
| Profiles | graph configs (`.pbtxt`) | pipeline descriptions | launch files |

In eye tracking, **Pupil Labs** Pupil Capture orders its plugins by a number and fits its 3D eye
model over time; **Bonsai** is a dataflow language of neuroscience labs. OpenIris 2 adopts none of
them: **lists of steps,** not a general graph, the order worked out once, no loops
([18](#18-steps-and-connections)); a view's stages run back to back on one thread, not
queued between nodes on a thread pool (a 0.2 ms median at 1000 Hz); eye-tracking semantics (views,
held values, documented columns, recordings reprocessed). Their models (MediaPipe's face
landmarks) can run inside a stage.

### 12.1 Splitting into views and joining them

How others run a step per camera or eye and join the results ([19](#19-eyes-views-and-where-steps-run-draft)):
ROS launches a node per camera namespace and pairs messages by nearby times (`message_filters`);
MediaPipe joins by equal time stamps by default and splits with `BeginLoop` / `EndLoop`; Bonsai's
joins are operators the user picks, which can pair different moments; GStreamer splits with `tee`,
and NVIDIA DeepStream's `nvstreammux` batches several cameras into one call of a network. OpenIris 2
**joins by the same frame set** (as MediaPipe), **runs a step as many times as the setup's views**
([19.4](#194-cameras-and-views)), and may **batch** a step's views into one call
([19.7](#197-not-in-this-draft-open); not built).

## 13. Changes to the main specification

Where this document and [SPEC.md](SPEC.md) still differ:

| SPEC | There | Here |
|---|---|---|
| [10.1](SPEC.md#101-core-measures), [10.4](SPEC.md#104-iris) | The iris's true radius in mm is fixed in the eye model, estimated during calibration | How wide the iris looks (px) is measured (found at calibration, set by hand); its true width is the eye model's, what shows that through the eye; the width assumed is a constant, 11.7 mm, no setting; each model records the width it was made with ([8.13](#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)) |
| [8](SPEC.md#8-data-model), [12.1](SPEC.md#121-types) | Auxiliary sensors: a plugin type, an *aux sample* at its own rate | *Draft:* a sensor is a source of a device, read at each frame set's time ([9.2](#92-sensors-are-sources-draft)) |

## 14. Decisions

This specification states the current design, in the present tense, with no history. The decisions
behind it (when each was taken, by whom, what was considered and not taken, why, what was tried and
measured) are in the [decision log](../decisions/README.md), one small file per decision. A mark
such as `D12` after a rule links to the entry that explains it.

## 15. Open questions

Numbered as other documents cite them; a number is not reused.

1. **Calibration details** ([8](#8-calibration)): how a target is accepted (a stable fixation,
   not a fixed time), and how fits report quality to a program that shows the targets (the error
   per target). *(The presenters' messages are settled, [D563](../decisions/563-a-program-that-shows-the-targets-follows-the-run-openiris-leads.md).)*
2. **Combining an eye's views** when no joint step does it (two cameras per eye, each with a
   one-view pupil step): the calibration's job (eye model, triangulation), or an eye step reading
   its views ([19.2](#192-one-rule-a-step-is-about-one-thing-and-runs-once-for-each), not built)?
4. **Auxiliary sensors** (IMU, DAQ): streams at their own rates, and how steps and analysis
   components use them. Drafted in [9.2](#92-sensors-are-sources-draft) (sensors are sources) and
   [23](#23-time-streams-and-steps-that-read-over-time-draft) (streams).
5. **The core facets** in [docs/outputs/oi/](../outputs/README.md): a review of each.
6. **Variable counts:** glints are a variable number of items per frame (one for each light that reaches the eye), recorded as numbered
   columns up to a declared maximum, or the rig's lights. Is that enough for every case (a list of blobs from an ML
   detector)?
7. **The Debug tab** in [UI-SPEC](UI-SPEC.md): image outputs, debug images and plugin panels.
   Debug images are specified ([10](#10-what-every-component-can-declare), [UI-SPEC 14](UI-SPEC.md#14-debug),
   [D234](../decisions/234-debug-images-and-debug-mode.md)); image outputs and plugin panels in it are still open.
8. **Both eyes' point on the screen** near the screen: the mean of the two eyes' (now) or where
   their lines of sight cross ([D68](../decisions/068-both-together-mean-of-the-eyes.md)).
9. **An eye model from a regression's fit:** whether an eye model can be backtracked from a
   regression's map ([16.4](#164-calibration-by-regression-on-features)); and which calibrations the
   fixate-and-move block is on for by default ([8.6](#86-one-regression-for-gaze)).

## 16. Learned models

A pure machine-learning method looks different from a geometric one: a network, trained once,
turns a picture into numbers that mean nothing by themselves, and a fit on each subject turns those
numbers into something measured. Two plugins run networks: `webcam` (MediaPipe's, and with ONNX
Runtime SaccadeJS's eye network: `webcam.eyes.saccadejs`, `webcam.gaze.embedding`) and `sam` (SAM 2.1, 16.6).

### 16.1 Running networks

- **ONNX Runtime** runs them, the same on Windows, macOS and Linux: Microsoft's prebuilt library,
  pinned by hash in `cmake/deps.txt`, shipped with the program. OpenCV's DNN module runs the
  MediaPipe networks; it can't run every network (SaccadeJS's uses an operation it lacks).
  [D42](../decisions/042-learned-models-run-with-onnx-runtime.md)
- **What computes is part of the method.** The CPU is the default: the same numbers everywhere,
  offline and live. An accelerator computes in lower precision, so its numbers differ slightly: the
  stage's `runtime` setting (`CPU`, or `CoreML` on macOS), recorded (16.2). *Not built:* DirectML,
  CUDA. Each network has a bounded thread budget (`threads`, 4 by default), so it leaves cores to
  the cameras and the live thread.
- **Speed:** a stage runs inline like any other ([6.3](#63-rates-are-internal)): SaccadeJS's takes
  about 30 ms per frame on an M2 Pro with 4 threads, about a webcam's 30 Hz. On a slower machine
  tracking skips frames (counted); offline processing computes every one. [D47](../decisions/047-a-slow-stage-runs-inline-like.md)

### 16.2 Model files are data

The weights decide the numbers as much as the code does. Every component that loads a model file
notes it (`openiris/model_files.hpp`): what it is, its **SHA-256**, the published release it
matches (from a list shipped with it, as SaccadeJS's `releases.json`), its path and what runs it
("ONNX Runtime 1.31.1, CPU, 4 threads"). The log gets a line; recordings and calibration records
write the list (`model_files`), next to the program's build ([SPEC 5.1](SPEC.md#51-version-numbers)).
Model files are in `models/`, each folder with its license and a README saying where they came from.
[D43](../decisions/043-every-learned-model-file-is-recorded.md)

### 16.3 Feature outputs

- A network's **embedding** is an output like any other, of the field type `vector` (up to a
  declared length, with a count; recorded as columns when the record list names it): `oi/eyes/embedding`, 128 numbers
  per frame for SaccadeJS, with the network's own rating of the frame as its **quality** (0 to 1,
  low in a blink). [D44](../decisions/044-feature-vectors-a-networks-embedding-are.md)
- **Its meaning depends only on the network.** The same ID from another network is a different
  space: a calibration model fitted on it records the network's SHA-256 and isn't applied to
  another's numbers. Its length can differ between networks, not within a session.
- **Binocular outputs:** a picture spanning both eyes gives one output per frame set (scope
  `frame`); so does whatever is fitted on it (`oi/gaze/conjugate_screen_point`).

### 16.4 Calibration by regression on features

`webcam.gaze.embedding` ([8.6](#86-one-regression-for-gaze)) maps the feature vector to gaze in degrees
from straight ahead (and on the screen, their projection at the display's distance), with no model
of the eye: SaccadeJS's ridge regression, no intercept, every frame weighted by its quality,
penalty 3, 13 targets. Its quality is reported on the frames fitted and **for each target predicted
by a fit without it**, the honest number. It's valid for the network, the screen distance and the
head position of the calibration. A reference tracker can teach it in place of targets
([OMLAB-SPEC 5.1](OMLAB-SPEC.md#51-arkit-as-the-teacher)), leaving out frames with the head turned
away; that's the only use of head pose ([8.12](#812-the-eyes-places-parallax-and-the-head)).
*Not built:* head pose as an input when the calibration varied it, and a warning when the head
moves away otherwise. Later: backtrack an eye model from the fit ([15](#15-open-questions), 9).
[D45](../decisions/045-webcam-gaze-from-saccadejs-de-leeuw.md)

### 16.5 Preparing the input exactly

A network gives numbers that look fine and mean nothing when its input isn't prepared exactly as
in training. So a learned stage reproduces its authors' preprocessing **in their arithmetic**:
OpenCV on ARM resizes, equalizes (CLAHE) and converts to gray with different rounding than the x86
OpenCV SaccadeJS trained with (tens of gray levels apart after CLAHE), so `webcam.eyes.saccadejs` writes
the x86 arithmetic out (ported from SaccadeJS's `crop.ts`), and the sources convert color to gray
in OpenCV's x86 BT.601 arithmetic on every platform. Tests check it byte for byte against the
authors' reference images (`plugins/webcam/tests/data`). The face mesh that finds the eyes is a
port too; its crop can differ slightly from SaccadeJS's in a browser, which only a comparison on
the same video can measure. [D46](../decisions/046-a-learned-models-preprocessing-is-reproduced.md)

### 16.6 A segmentation network for videos

The `sam` plugin (off at first): `sam.iris.segment` and `sam.head.skin` (eye stages), `sam.gaze.iris`
(calibration), and two profiles, *Video of the face (SAM)* and *Video close-up (SAM)*. Videos of
eyes in visible light (phones, clinical videos such as NOVEL's) have far more detail than
MediaPipe's iris network uses (each eye at 64 × 64), and a close-up has no whole face for its face
detector. Meta's SAM 2.1, a general segmentation network, needs neither training nor a face:

- **Image mode, frame by frame:** SAM 2.1 small's image path in ONNX (encoder 138 MB, decoder
  17 MB) at 1024 × 1024, prompted from the last frame where the iris was found (a box around its
  circle, clicks on the lids above and below it that aren't it, that frame's mask), and again for
  the sclera. [D107](../decisions/107-sam-image-mode-with-an-iris-circle.md)
- **The iris is a circle on its edge next to the sclera.** Lids cut the iris's mask (so its
  center isn't the iris's) but never with sclera beyond, so the circle is fitted to the
  mask's edge where the sclera's mask lies just outside.
- **The iris doesn't change size.** Its usual radius (the median of recent good frames) sizes the
  prompts and refuses circles more than 15% off it; when a frame's circle fails, the center alone
  is fitted at that radius. A circle must be darker inside than beside it; after a loss, the iris
  is looked for again as the darkest disc of its usual size.
- **Color.** `sam.iris.segment` gives SAM the eye's colors when the camera has them (SPEC 8.1). In gray a
  dark iris's mask bleeds into the lash line unless the clicks on the lids keep them apart; in
  color SAM separates them on its own. Whether the clicks are still needed in color is untried.
  [open]
- **Strong side gaze with a light iris** is the weak case: the masks catch the pupil or a sliver,
  and the stage reports failed. [open]
- **Slow, and fine for files:** about 1 s per eye and frame on the CPU, 0.2 s with CoreML on an
  M2 Pro, so offline (SPEC 16.5), not live. The networks load once per program, shared by a file's
  calibration and processing. Running processes stopped silently when another compiled a CoreML
  model. [open: reproduce and report]
- **Model files aren't in the repository** (155 MB): `plugins/sam/export_onnx.py` makes them from
  Meta's checkpoint (Apache 2.0); `models/sam2/README.md` has their SHA-256. How they ship is
  [open].
- **Rough angles without targets** (`sam.gaze.iris`): the iris width a calibration uses (the eye
  model's, else the typical width, [8.13](#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)) gives the scale and a reference gives
  straight ahead (one target, or the median over the whole file), on the core's eye model with
  kappa zero. The head's shift, roll and distance are taken out through the eye's corners on a
  face, or on a close-up through `sam.head.skin`, which follows the skin around each eye as a shift,
  roll and scale (`sam/head/skin`; no network, 20 to 40 ms per eye and frame). With neither, the angles
  are in the camera's frame. Trials so far: `plugins/sam/README.md`.

## 17. Loading plugins

A plugin is code the core doesn't need: a step with a heavy or optional dependency, a camera with
its maker's SDK, a calibration or an analysis beyond the basic ones. Each is a library (a
**module**: `.dylib`, `.dll`, `.so`) that every OpenIris 2 program loads when it starts, or is built
into the core (17.2). Someone without a camera's SDK or ONNX Runtime builds and runs the rest; a
lab can add a plugin to an installed copy without rebuilding it. Plugins are turned on and off per
computer ([21](#21-turning-plugins-on-and-off)). [D48](../decisions/048-plugins-are-modules-loaded-when-a.md)

### 17.1 What stays in the core

The core (`src/core`, `openiris_core`) keeps what every setup needs, and nothing that brings a
dependency beyond OpenCV's basic modules ([21.2](#212-what-stays-in-the-core)). The rest are
plugins, each in its folder of `plugins/` with a README:

| Plugin | Gives | Needs |
|---|---|---|
| `webcam` | `webcam.face.mediapipe`, `webcam.eyes.mediapipe`, `webcam.iris.mediapipe`; `webcam.eyes.saccadejs`, `webcam.gaze.embedding` | OpenCV's dnn and calib3d; ONNX Runtime for SaccadeJS |
| `events` | `events.saccades.velocity`, `events.blinks.status` | |
| `sam` | `sam.iris.segment`, `sam.head.skin`, `sam.gaze.iris` | ONNX Runtime |
| `smoothing` | `smoothing.gaze.smooth` | |
| `spinnaker` | the source `spinnaker.cameras` (Teledyne cameras), `openiris2-spinnaker` | Spinnaker SDK |
| `varjo` | the source `varjo.cameras` (headsets, and a simulated one) | Varjo's SDK for a headset (Windows) |
| `omlab` | the file reader `omlab.cameras` (OMLab Mobile's recordings) | |
| `eyelink` | the file readers `eyelink.cameras.eyelink3` and `eyelink.cameras.glasses` (EyeLink eye images, folders of JPEGs) | OpenCV's imgcodecs |

A plugin's folder also holds its tests, its profiles ([22.4](#224-profiles-from-plugins)) and its
own output definitions (`outputs/`, [18.10](#1810-output-definitions-load-with-their-module); the
`oi/` library is the core's). Its model files are in `models/` ([16.2](#162-model-files-are-data)).

### 17.2 Built as modules or built in

- **Modules** (the default, `OPENIRIS_BUILTIN_PLUGINS=OFF`): the core is a shared library that
  every program and plugin links, so they share one copy of the registries, the log and the
  settings. Each plugin is a module `openiris-<plugin>` in the build's `bin/plugins`.
- **Built in** (`ON`): the plugins are compiled into the core, then a static library: one
  self-contained program per tool. No module is loaded then.
- **A plugin is the same code either way:** one registration function, written with `OI_PLUGIN`
  (`openiris/plugin.hpp`), which the build makes the module's entry points or an entry in the
  core's list of built-in plugins.
- **Each can be left out** (`OPENIRIS_PLUGIN_<NAME>=OFF`), and leaves itself out, saying so, when
  its dependency isn't found (the Spinnaker SDK, ONNX Runtime, OpenCV's dnn module).

### 17.3 The entry points

`OI_PLUGIN(name, version, description) { … }` makes the module's two C functions:

- `oi_plugin_info()`: a plain C struct (`OiPluginInfo`) read before any of the module's C++ runs:
  the **plugin API version** it was built for, its name, version and description, the **core
  fingerprint** and **compiler** it was built with, and the core's build (`0.1.0+b427aaf`).
- `oi_plugin_register(oi::PluginContext*)`: registers its output definitions
  ([18.10](#1810-output-definitions-load-with-their-module)), then its pieces as built-in code does
  (`StageRegistry`, `FrameSetStageRegistry`, `CalibrationRegistry`, `AnalysisRegistry`,
  `SourceRegistry`, `FileReaderRegistry`), then its profiles; non-zero with a message, or an
  exception, says it failed.

Everything a module registers is stamped with its name, which `components.describe` shows (`plugin`). Modules
are never unloaded.

### 17.4 Built for this core, or refused

A plugin uses the core's classes directly, so it works only with the core it was built against,
**with the same compiler** (and standard library, and on Windows runtime). The loader checks, in
order, and refuses a module with the reason in the log and `plugins.list`:

1. **The plugin API version** (`OI_PLUGIN_API_VERSION`, 2, raised when the entry points or
   `OiPluginInfo` change).
2. **The core fingerprint** (`OI_CORE_ABI`): a hash of the core's **interface headers**
   (`src/core/include/interface`, 22.2) and generated output types, made at every build.
   Changes to `.cpp` files and to the other headers of the core don't change it. In practice: **build
   plugins with the same version of OpenIris 2 as the program that loads them**. [D575](../decisions/575-the-plugin-interface-is-a-list-of-headers-the-sdk-carries-and-the-fingerprint-hashes-only-those.md)
3. **The compiler** (`OI_COMPILER_ID`: compiler and major version, standard library, runtime;
   Apple's has no version, its major changing with each Xcode while its libc++ keeps its ABI, so any
   Xcode's will do, not tried across versions): *"built with GCC 13, libstdc++; this core with
   AppleClang, libc++ ABI 1: build it with the same compiler"*. [D569](../decisions/569-the-plugin-sdk-is-an-installed-tree-and-an-archive-any-xcode-will-do.md)
4. **The name:** a module whose plugin is already loaded from an earlier folder is skipped.

A module the system can't load (a missing dependency such as the Spinnaker SDK, the wrong
architecture) is reported with the system's message. Nothing a refused or failed module would
provide is registered; the program runs without it. [D49](../decisions/049-a-module-is-refused-unless-it.md)

### 17.5 Where plugins are looked for

In this order; the first copy of a plugin wins:

1. **`$OPENIRIS_PLUGINS`:** folders separated by `:` (`;` on Windows), for development and tests.
2. **With the program:** `plugins` next to it (the build's `bin/plugins`); on macOS also
   `OpenIris2.app/Contents/PlugIns` and `plugins` next to the app; on Linux `../lib/openiris2/plugins`.
3. **The user's plugins folder,** for plugins added to an installed copy:
   `~/Library/Application Support/OpenIris2/plugins`, `%LOCALAPPDATA%\OpenIris2\plugins`,
   `~/.local/share/openiris2/plugins`; not the data folder, which a cloud service may sync. The
   tests leave it out (`$OPENIRIS_NO_USER_PLUGINS`). [D50](../decisions/050-installed-copies-load-plugins-at-run.md)

Only files named `openiris-*` with the system's library extension are loaded, so a plugin's own
dependencies can sit next to it; an off plugin's module isn't opened ([21.3](#213-on-and-off)). On
Windows a module's folder, then `PATH` (vendor SDKs), is searched for its dependencies; on macOS
and Linux its run-time search path, set by the build.

### 17.6 Models next to the program or the plugin

One lookup for every plugin's model files (`model_folders()`, `openiris/app_folders.hpp`): a path
below a models folder (`saccadejs/eye_embedding.onnx`), looked for in `$OPENIRIS_MODELS`; the copy
installed with the program (`OpenIris2.app/Contents/Resources/models`, `models` next to the program
on Windows, `../share/openiris2/models` on Linux); `models` in each plugins folder (17.5), so an
added plugin brings its models; `./models`; and last the source tree's `models`.

### 17.7 When a plugin is missing

A plugin can be missing: not built (no SDK), refused (17.4), off, or removed. Then:

- **The program runs** with what's there. The log lists the folders searched and each module,
  loaded or not and why; so do `plugins.list` and `engine.describe` (`plugins`).
- **A profile** with a step whose plugin isn't there loads, the step kept in place with its
  settings and connections, not run, and tracking doesn't start until it's removed or replaced
  ([21.4](#214-where-an-off-plugin-goes)): *"webcam.eyes.saccadejs isn't available (plugins that didn't
  load: webcam, …): remove it, or replace it with another plugin"*. Nothing is left out quietly.
  [D176](../decisions/176-a-profile-with-a-step-whose.md)
- **Settings** belong to the plugin's step ([18.7](#187-settings)): without it they aren't
  declared, and the profile's values are kept as they are. No setting has an old name: nothing is
  kept for backward compatibility while OpenIris 2 is being built. [D63](../decisions/063-no-backward-compatibility.md)
- **Recordings** list the modules loaded (`plugins` in the sidecar: name, version, file, the core
  build). A recording plays back without them; reprocessing it as recorded needs them, and says so.

### 17.8 What it costs

Nothing per frame: plugins are called through virtual functions, and a call into a module is the
same call. Loading happens once, before the first profile is applied. The shared core adds an
indirection to calls from the programs into it, not inside it, where the live path runs.

### 17.9 Untested

- **Windows:** built and run with Visual Studio; the modules load and the app tracks. The core
  exports every function (`WINDOWS_EXPORT_ALL_SYMBOLS`) and has no global variables, which would
  need `OI_CORE_API`; past 65,535 exported symbols it would need explicit exports. Not tested: the
  plugin SDK and the package ([building](../building.md)).
- **Linux:** designed (`dlopen` with `RTLD_NOW | RTLD_LOCAL`, `$ORIGIN` search paths), not tested.
- **Packages:** the macOS app carries its modules in `Contents/PlugIns`, with search paths that
  find the core and their dependencies there.

## 18. Steps and connections

The components a profile uses are **steps**, each with its own ID, and every input of every step
is **connected** to one step that produces it (`openiris/steps.hpp`).

### 18.1 The words

| Word | Means | Example |
|---|---|---|
| **Plugin** | What's turned on or off on a computer, as a whole ([21](#21-turning-plugins-on-and-off)): a set of components, shipped with OpenIris 2 or added by a lab | `events`, `webcam`, `sam` |
| **The core** | What's always there: the engine and the components every build has ([21.2](#212-what-stays-in-the-core)). Not a plugin, but listed first beside them | `oi.pupil.centroid`, `oi.gaze.eye_model` |
| **Component** | One thing a plugin or the core gives, with an ID and a kind: what it reads, what it produces, its settings | `oi.glints.blob`, `oi.p4.blob`, the profile *DPI binocular rig* |
| **Kind** | What sort of component: a **source** (makes frames), a **file reader** (plays a recording made elsewhere; in `components.describe` it is of the kind `source`, as the source it opens, [25.6](#256-sources)), a **stage** (every frame: one view, an eye, or the frame set, [4.2](#42-scopes)), a **calibration** (fits models), an **analysis** (works on samples), a **profile** (steps, their connections and settings); a **consumer** (records or sends data) *isn't a kind yet* | `glints.p1` is a stage |
| **Step** | A component in use in a profile (its source, stages, calibrations, analysis): one block in the Data pipeline, with its own ID | `oi.glints.blob`; a second copy is `oi.glints.blob-2` |
| **Connection** | Which step feeds one input: always an output with the input's own ID | P4's "P1" input ← `oi.glints.blob` |
| **Module** | The file a plugin is built as ([17](#17-loading-plugins)), unless it's built in | `openiris-events.dylib` |

A plugin also brings the definitions of its own outputs ([18.10](#1810-output-definitions-load-with-their-module));
they aren't components. Lists of components (the app's Plugins tab, [docs/plugins.md](../plugins.md))
are grouped by plugin, the core first. There's no limit on the number of steps, nor on how many
produce the same output (a model excepted: one step fits each, [3.3](#33-models)). **"Stage"** is
the developer's word, and the code's (`Stage`, `FrameSetStage`, `StageRegistry`); people see
plugins, components, steps and connections.

The code and its files use the same words: `components.describe` lists the
components and `plugins.list` the plugins; a profile's step, a calibration record (version 8), a
calibration's result and the learned model files name a component `component`; a declaration and
the samples file's producers name the step that made them `step`; the interfaces are `FrameSource`, `Stage`,
`FrameSetStage`, `Calibration` and `Analysis`; the change notice for the steps in use is `steps`.
[D232](../decisions/232-plugins-and-their-components.md) A component registers with its **family**
(a function of the tracker, declared once) and its **method**, and the engine composes its ID from
them ([25](#25-names)).

### 18.2 Why steps and connections

Every component declares its inputs and outputs ([2](#2-one-rule-inputs-and-outputs)), so where a step
runs follows from what it reads, and nothing else places it. So a component is placed by what it
produces (P1 and the blob finder both give glints), any number of measures can be added, a component
that does several things is one step (the webcam iris stage: the iris, the pupil, the eyelids), and
a new kind of image needs no list of its own ([SPEC 22.4](SPEC.md#224-retinal-images)). Several
producers of one output allow the blob finder's glints for the eye model next to P1 for P4, or two
pupil finders compared. [SPEC 2](SPEC.md#2-principles) principle 7 ("simple over general") holds
at run time: the live path runs a fixed list, worked out when the pipeline changes.
[D61](../decisions/061-steps-and-connections-no-slots.md)

### 18.3 Connections

**Every input of every step is connected to one step that produces it**, shown in its card (18.5)
and saved in the profile. Nothing is matched behind the scenes.

- **By ID:** an input is fed by an output with the same ID. A connection chooses only **which step**
  among those that produce it, run before this one (18.4), and don't read from it. An input made
  before this frame (a model, an output of earlier frames) may come from a step that runs later,
  and doesn't order them ([3.3](#33-models)). An ID has one type (18.10).
- **An input the profile doesn't connect** reads the first step in the profile that produces its
  ID, in its list or one before; so does one connected to a step that isn't there, or to the
  source for what this source doesn't give ([9.1](#91-a-sources-own-outputs)). An optional
  input can be set to none. Adding or removing a step reconnects by this rule; changing a step's
  component (`pipeline.replace`) keeps the connections from the outputs the new component also produces.
- **Consumers** ([3.8](#38-consumers-recording-streams-remote-clients)) have no connections: the
  recording, remote samples and Monitor panels take an output from every step that produces it
  (18.8); the app's overlays and readouts read the first in the order they run (18.12).

### 18.4 The order steps run in

**The order follows from the connections:** a step runs after every step it reads from, worked out
when the pipeline changes (a sort that keeps the profile's order where the connections don't
decide); the profile is written back in that order. Each frame: the source's own outputs (the step
`source`, [9.1](#91-a-sources-own-outputs)), the frame-set steps, each eye's steps (both eyes at
once), the calibrations' every-frame part, the eye steps that read ahead (behind the live path, so
they may read gaze, [23.3](#233-the-direction)), then analysis on its own thread
([7](#7-analysis-components)) and the consumers. So a frame-set stage can't read an eye stage's
output, and a stage reads a calibration only through its model, fitted on frames before.

### 18.5 The block's panel (the app)

A block's card shows its **inputs**, each with the step it comes from (a menu where several could
feed it, *None* for an optional one; a required input nothing produces says what to add: *"Needs P1,
which no step produces. Add Glints (P1) first."*); **Read by**, the steps reading its outputs; its
**Component**, a menu of those of its kind that produce one of the same outputs; its settings (a shared
one, 18.7, in the last card that uses it); and **Remove this step**. The diagram's lines are the
connections. The **Add** card ([UI-SPEC 13.4](UI-SPEC.md#134-adding-to-the-data-pipeline)) lists
one kind's components, with a search, each with what it needs first if anything; a stage in use can
be added again. Adding never replaces anything.

### 18.6 Several steps producing the same output

Allowed: the blob finder's glints for the eye model and P1 for P4; two pupil finders, the
calibration reading the one its input is connected to; the same component twice with other settings
(`oi.glints.blob-2`); a filtered eye image next to the camera's (*not built:* images aren't step
outputs yet, [3.2](#32-images)). A frame-set or eye component can be used any number of times, a
calibration or analysis component once in its list, and one step fits each model.

### 18.7 Settings

- **A step's own settings are at its address:** its list's area, then its ID without the core's
  `oi` ([25.4](#254-settings-addresses)): `pipeline.` for frame-set and eye steps
  (`pipeline.glints.blob.max_area` for the step `oi.glints.blob`, `pipeline.glints.blob-2.max_area`
  for a second copy, `pipeline.smoothing.gaze.smooth.window` for a plugin's), `calibration.` and
  `analysis.` for the others (`calibration.gaze.eye_model.targets`).
- **A family's shared settings sit at the family:** `pipeline.pupil.threshold` and
  `blur`, and `pipeline.glints.threshold`: the subject's parameters, per eye, set once in the Eyes
  tab and kept when the pupil component changes. The family's record declares them, and a step
  reads the ones it needs through it (`shared_eye_setting`, `families.hpp`), whatever its own
  family. Everything else a step declares is under its own address
  ([25.4](#254-settings-addresses)). [D51](../decisions/051-a-plugins-settings-are-named-after.md),
  [D545](../decisions/545-every-id-has-three-parts-who-family-what.md)

### 18.8 Files, names and commands

- **Profiles:**

  ```json
  "pipeline": {
    "eye": [
      {"step": "oi.pupil_approx.blob"},
      {"step": "oi.glints.blob"},
      {"step": "oi.pupil.centroid"},
      {"step": "oi.p4.blob", "inputs": {"oi/glints": "oi.glints.blob", "oi/pupil/center": "oi.pupil.centroid"}}
    ]
  },
  "calibration": [{"step": "oi.gaze.eye_model", "inputs": {"oi/glints": "oi.glints.blob", "oi/p4": "oi.p4.blob"}}]
  ```

  `component` is added when it differs from `step` (`{"step": "oi.glints.blob-2", "component":
  "oi.glints.blob"}`); a step can be just its component's ID, as the built-in profiles are written;
  `"inputs": {ID: null}` leaves an optional input unconnected. The engine writes every connection
  back (the example shows two). `pipeline` holds `frameset` and `eye` only.
- **Columns** keep their plain names when one step produces an output. When several do, the first
  in the order they run keeps them, so traces, streams and scripts still find them; the others'
  end in `__` and their step's ID, characters other than letters and digits made `_`
  (`left_glints_1_position_x__glints_blob_2`), and the sidecar's `columns` give each one's `step`.
- **Recordings:** the sidecar's `pipeline`, `calibration` and `analysis` hold the steps with every
  connection, so a session can be reprocessed exactly.
- **Commands** ([remote API](../remote.md)): `pipeline.set`, `pipeline.add`, `pipeline.remove`,
  `pipeline.connect` (`"from": null` for none), `pipeline.replace` (another component of the same kind
  in a step's place), `pipeline.list` (the steps, their order, each input's connection and
  `candidates`, the `missing` steps); `calibration.set` and `analysis.set` take the same steps.

### 18.9 The check

When the pipeline changes and when a profile loads, the core checks that every required input is
connected to a step that produces its ID and runs before it (unless made before this frame), that
there's no loop, that one step fits each model, and that no step of the live path reads one that
reads ahead ([23.4](#234-what-follows)): *"oi.p4.blob needs oi/glints: no component in the profile provides
it"*, *"oi.p4.blob reads oi/glints from oi.pupil.centroid, which doesn't produce it"*, *"these steps read each
other's outputs in a loop: …"*. Problems are listed ([3.10](#310-at-run-time-the-sample)) and
tracking doesn't start until they're fixed; `pipeline.connect` refuses a connection that makes one.

### 18.10 Output definitions load with their module

A module can produce IDs the core wasn't built with: a lab adding a plugin with a new output
needn't rebuild the core. [D62](../decisions/062-output-definitions-load-with-their-module.md)

- **A module carries the definitions it uses** that aren't the core's (a lab's plugin reading
  another plugin's output carries that one too, and declares that plugin's family as the same record
  ([25.1](#251-families)): an output registers only with its family declared, whichever of the two
  modules loads first). Its build (`oi_add_plugin`, or `openiris2_add_plugin` with the
  plugin SDK) makes their C++ types (`<plugin>/outputs.hpp`) from its `outputs/` folder, with the
  core's generator; the core keeps the `oi/` library ([`docs/outputs`](../outputs/README.md)).
- **`OI_PLUGIN` registers them when the module loads,** all or none, complete
  (ID, name, fields with types and units, size and place of each field, the fields' hash,
  [3.4](#34-ids-and-names)), in two moments: **checked before the plugin's body,** for all that
  does not need the plugin's families, and **registered after it,** when the body has declared the
  families they are in ([25.1](#251-families)). One that a component of the body gives or reads is
  registered when that component is.
- **Clashes are caught before the body.** The same ID with the same hash is one output (two labs' plugins can
  both produce `lab/spots/blob`); with another, the module is refused, naming both: *"lab/spots/blob is defined
  differently by lab_a (fields x, y, diameter) and lab_b (fields x, y)"*. The core's come first,
  then the modules in the order found; the first stays. A module can't define an ID in `oi/`, and
  an ID that has not an output's form is refused then too
  ([25.7](#257-the-check), point 2; the build refuses the form earlier still, when it generates the
  definition's type). The body of a module refused this way never runs: it registered nothing.
- **An output of a family nobody declared is refused when it registers,** after the body: the
  module is refused, the components it had registered taken out (as for any refusal in the middle of
  a registration, [25.7](#257-the-check)).
- **Files carry the definitions they need,** so they read without the modules: a recording's
  sidecar (`outputs`, with their layout), a calibration record (each run's inputs' `definition`, which a
  refit registers if this build lacks it). A remote client gets them in `samples.layout`. A
  definition read back this way has its form checked and its family not asked for: the build that
  made the data declared it, in a plugin that may not be loaded here (`OutputCatalog::add_carried`).
  When a module later defines the same output, its family is asked then.
- **Nothing per frame:** an output's index is given when it registers, plugins keep typed access
  (`oi::out::PupilCenter`), and a step's handles point where its connections chose. The core's
  fingerprint ([17.4](#174-built-for-this-core-or-refused)) doesn't cover a module's outputs.
- `outputs.describe` gives each definition's `source`: `core`, a module, `remote` or `calibration
  file`.

### 18.11 What it costs

Connections become places in the sample when the pipeline changes; per frame, a stage reads its
inputs where they are.

### 18.12 Not built yet [open]

1. **A step that needs both eyes' results** (a binocular stage after the eye steps): for now
   analysis or calibration. **Proposed (draft):** a frame-set step placed after the eyes by what it
   reads ([19.2](#192-one-rule-a-step-is-about-one-thing-and-runs-once-for-each)).
2. **A second copy with its own subject parameters** (two pupil finders with different
   thresholds): shared settings are shared by every step that reads them.
3. **Consumers choosing a step** (`step:output ID`): none can name one, and a plain ID that
   several steps produce isn't refused.

### 18.13 Tests

Tested (`tests/test_tracker.cpp`, `test_output_store.cpp`, `test_profiles.cpp`,
`test_plugins.cpp`): the built-in profiles load; two producers of one output; the order from the
connections; an input from a later step refused; a second copy connected, and its readers
reconnected when it's removed, its columns named after it; a module's own output loaded, and one
defining it differently refused. *Not tested:* a loop refused, a module's own output recorded, a
recording read with its module gone.

## 19. Eyes, views and where steps run (draft)

**Status:** partly built (views, 19.4); what isn't is 19.6's *not built*.

It builds on views and scopes ([4](#4-views-and-scopes)) and steps
([18](#18-steps-and-connections)), and answers 18.12's first question (a step that needs
both eyes' results): the calibration gives them ([20](#20-gaze-each-eye-both-together-and-vergence)).

### 19.1 What's missing

- **Steps sit in fixed lists:** `pipeline.frameset` (before the eyes), `pipeline.eye` (once per
  view), `calibration`, `analysis`. A connection to a step that runs later is refused, so only a
  calibration's every-frame part runs after both eyes.
- **Nothing combines an eye's views:** each is tracked on its own; the calibrations read each
  eye's first view.
- **No camera scope:** outputs are about a view, an eye or the frame set (`Scope`).

### 19.2 One rule: a step is about one thing, and runs once for each

| Thing | How many | Example |
|---|---|---|
| **The frame set** | one | everything this instant |
| **A camera** | one per camera | camera 2, the scene camera |
| **An eye** | left, right, or both: the eyes some view sees | the left eye |
| **A view** | one eye in one camera ([4.1](#41-views)) | the left eye in camera 0 |

- **Every output is about one thing** (its scope): the pupil center a view, a calibrated gaze an
  eye, a both-eyes gaze the frame set, a face mesh a camera.
- **Every step is about one kind of thing** (its component says which) and **runs once for each**:
  the pupil step per view, a 3D pupil per eye, SaccadeJS per frame set. *Now,* the profile's
  list says which.
- **A step reads what's about its own thing, what contains it and what it contains,** never a
  sibling's: a view never sees another view, an eye never the other eye.
- **The order follows the connections** (18.4); **things that don't read each other run at the
  same time.** *Now,* the live thread and its helper run the two eyes, each eye's views in
  turn.

So a step's place follows from what it's about and reads: **before the eyes** ("split"), a
frame-set or camera step that eye steps read (the face mesh, the eye regions); **after the eyes**
("join"), a frame-set step reading eye outputs (*not built;* both eyes' gaze and vergence are the
calibration's, [D70](../decisions/070-gaze-outputs-of-the-same-calibration.md)); **combining an eye's cameras,** an
eye step reading its views (*not built*). Models carry one frame to the next ([3.3](#33-models));
analysis runs on samples, on its own thread ([7](#7-analysis-components)).

### 19.3 The two kinds of "both"

Both are frame-set outputs; what they read tells them apart:

- **Joint:** from one image of both eyes, never split into eyes: SaccadeJS's strip, a view of both
  eyes (`EyeRegion::both`) → `oi/eyes/embedding` → `webcam.gaze.embedding`'s gaze.
- **Combined:** from each eye's results, after them: vergence, one gaze from the two eyes'.

A calibration gives what its inputs allow (20.3).

### 19.4 Cameras and views

- **What each camera sees makes the views** (`rig.camera<N>.sees`: `left eye`, `right eye`,
  `both eyes`, `face`, `scene`, `retina`, `nothing`): a view of the eye it sees, or of each eye in
  its region; a face, the views its steps give. **Any number of cameras may see an eye,**
  each giving it a view, up to 8 (`kMaxViews`).
- **A step can define views** on a camera that sees the face: it says
  (`ViewsGiven`) whether it gives **each eye's** (`webcam.eyes.mediapipe`) or **one of both eyes**
  (`webcam.eyes.saccadejs`), so the sample's layout is known when the profile loads, and sets their
  regions every frame. A view of both eyes comes after the eyes'; no eye step runs on it.
- **The eyes are those some view sees:** a camera on the left eye only tracks, and the app shows,
  the left eye. A profile whose steps define no views has no eyes.
- **Views are named by eye and camera** ("left · camera 0"), the left eye's first, each eye's in
  camera order; the sidecar records each one's eye, camera and region (*not built:* a both-eyes
  view's region on each frame). In columns an eye's first view keeps the plain names
  (`left_pupil_center_x`), its others are numbered (`left_2_pupil_center_x`).
  [D64](../decisions/064-extra-views-numbered-after-the-eye.md)
- **An eye's subject parameters** (its pupil threshold) are each view's own, `<setting>.left_2`…
  (UI-SPEC 8.1), starting at the first view's value; a profile loads them last.
  [D65](../decisions/065-subject-parameters-are-each-views-own.md)

### 19.5 Examples

Each view of an eye has its own instances of the eye steps, run in turn on its eye's thread.

| Setup | Cameras | Views | Steps, by what they're about |
|---|---|---|---|
| One camera per eye (or one eye, or one camera for both) | 0 left, 1 right | L·0, R·1 | view: pupil first pass, glints, pupil · eye: gaze |
| Two cameras per eye | 0, 1 left; 2, 3 right | L·0, L·1, R·2, R·3 | view: pupil (×4) · eye: gaze from the first view (*not built:* a 3D pupil from both) |
| Eye cameras and a scene camera | 0 left, 1 right, 2 scene | L·0, R·1 | view: pupil · *not built:* markers on camera 2, where on the scene each eye looks |
| Webcam (MediaPipe) | 0 face | L·0, R·0, from eye regions | frame set: face mesh, head, eye regions · view: iris · eye: gaze |
| Webcam (SaccadeJS) | 0 face | one of both eyes | frame set: face mesh, SaccadeJS · its both-eyes gaze |

### 19.6 What changes

**In the core:** frame sets hold views ({eye, camera, region or corners}), from what each camera
sees and the views steps declare, and profiles let several cameras see an eye. *Not
built:*
1. **Scopes:** frame set, camera, eye, view, each component declaring its own; each step runs once per
   thing of that kind.
2. **One list of steps,** `steps`, as what each step is about comes from its component; `analysis`
   stays its own, and a calibration's every-frame part is placed like any step.
3. **The schedule,** from the connections and the things, when the pipeline changes.

**In the app:** the Eyes tab shows a panel per eye some view sees, its views side by side, and a
box says how many times it runs ("× 4 images, 2 per eye"). *Not built:* the Data pipeline in a row
per kind of thing (it has bands), boxes left to right in the order they run; with no eyes, the
Eyes tab showing the cameras.

### 19.7 Not in this draft [open]

2. **More than two threads,** for rigs with many cameras at high rates.
3. **The rig's geometry** (where each camera is) as a model, and the procedure that fits it, for a
   3D pupil from two cameras.
4. **A joint step on two views' images,** once images are step outputs ([3.2](#32-images)).
5. **The eye regions step's settings:** the margin around the eye's corners (2.3 eye widths) and
   the image size (the iris step's) are fixed; its smoothing is `webcam.eyes.mediapipe`'s.
6. **Batching:** a step per view that takes all its views in one call, so a network runs once per
   frame, as DeepStream batches cameras ([12.1](#121-splitting-into-views-and-joining-them)).

## 20. Gaze: each eye, both together, and vergence

What a calibration gives for each eye, for both eyes together, and how far apart the eyes point
(19.3's two kinds of "both").

### 20.1 What's there and what's missing

Every calibration that gives each eye's angles (`oi.gaze.eye_model`, `oi.gaze.regression`,
`sam.gaze.iris`) gives both together and the vergence too (20.3); `webcam.gaze.embedding`, on a joint input,
both together only. The point on the screen, each eye's and both eyes', comes from the 3D eye model
(`oi.gaze.eye_model`: [8.5](#85-the-basic-sets)) and from the regression (`oi.gaze.regression`);
`webcam.gaze.embedding` gives both eyes' alone, and `sam.gaze.iris` none. Which eye saw each target is in 20.4. Missing: both together from where the
lines of sight cross, a profile's choice of angles. [D68](../decisions/068-both-together-mean-of-the-eyes.md), [D69](../decisions/069-torsional-vergence-inside-the-vergence-output.md)

### 20.2 The outputs

Four angle outputs, all **in the head frame** ([SPEC 9.2](SPEC.md#92-3d-frames-calibrated-data); the head's own turn is in none of
them), each with the three Fick angles (SPEC 9.3: horizontal `h`, vertical `v`, torsion `t`) and the **Listing torsion**
(`listing_torsion`: the deviation about the line of sight from Listing's law's orientation there, so `t` has the false torsion
Listing's law has at oblique gaze and `listing_torsion` has not), then the screen points. No output is gaze in the world.

| Output | Scope | Fields | What it is |
|---|---|---|---|
| `oi/eye/orientation` | eye | quaternion | **Each eye's** orientation in the head, as one rotation (3D eye model only). |
| `oi/eye/model_angles` | eye | h, v | **Each eye's** angles from the 3D eye model alone, before its optional second stage (8.5.3); the same as `oi/eye/angles`' h and v without one. [D547](../decisions/547-the-eye-models-gaze-may-have-a-visible-ridge-second-stage.md) |
| `oi/eye/angles` | eye | h, v, t, listing_torsion | **Each eye's** angles in the head. h and v from a regression or from the 3D eye model's orientation (moved by its second stage when one is fitted, 8.5.3); t and the Listing torsion only when torsion is measured (a regression has none; the eye model has it with the torsion step), else NaN, the eye model's orientation then being Listing's law's, an assumption that stays in the quaternion. Quality: 1, or less when a reduced model stood in for a missing input (8.6). |
| `oi/gaze/conjugate_angles` | frame | h, v, t, listing_torsion | **Both eyes together,** in the head: where the subject looks, as well as what's measured allows. The exact half-way rotation of the eyes (the spherical mean of their orientations in the head, not the mean of their angles), as Fick angles H, V, T; its Listing torsion is that of the half-way rotation itself; t and the Listing torsion NaN unless torsion is measured in every eye used (a regression has none); its quality the lowest of the eyes'. |
| `oi/gaze/vergence` | frame | h, v, t, listing_torsion | **How the eyes differ:** the exact relative rotation of the eyes in the head, left against right (q_left · q_right⁻¹), as Fick angles (H, V, T: SPEC 9.3), h > 0 converging; its Listing torsion is the left eye's minus the right's (each a deviation about its own line of sight from Listing's law: the cyclovergence beyond Listing's law); t and the Listing torsion NaN unless torsion is measured in both eyes. For small angles it is each eye's angles, left minus right. |
| `oi/gaze/screen_point` | eye | point | **Each eye's** point on the screen, in mm from its center (x right, y up): where its line of sight in the world, worked out inside, meets the screen. The line is the one `oi/eye/angles` gives, from the eye's place (8.5, *The point on the screen*). |
| `oi/gaze/conjugate_screen_point` | frame | point | **Both eyes'** point on the screen, in mm: the mean of the two eyes' points (20.3), or fitted on both eyes directly (`webcam.gaze.embedding`). No vergence on the screen. |

With h positive to the subject's right, converging makes left minus right positive without a sign flip:
h > 0 is converging and v > 0 is the left eye higher. The Listing torsion of the two together is the half-way rotation's own,
not the mean of the eyes': for eyes that obey Listing's law and converge symmetrically at elevation both are 0, while the Fick
torsional vergence there is not (3.28° at 10° each way, 20° up): that is the reason it is there
(`tests/test_calibration.cpp`, "the Listing torsion of the eyes together and of the vergence"). [D66](../decisions/066-conjugate-names-both-eyes-together.md), [D67](../decisions/067-vergence-left-minus-right-signs.md), [D529](../decisions/529-the-eye-position-outputs-simplified-before-the-first-batch-is-promoted.md)

### 20.3 Who gives what

**Both together is a sense of where the subject is looking:** almost always there, in angles or
on the screen, the best that what's measured allows.

| Calibration | Each eye | Both together | Vergence |
|---|---|---|---|
| Per eye, both eyes calibrated | yes | from the two eyes | yes |
| Per eye, one eye only (a monocular rig, or one eye not calibrated) | that eye | that eye's | no |
| Per eye, both calibrated, one lost this frame (a blink, its pupil not found) | the other | none | no |
| Joint (`webcam.gaze.embedding`) | no | fitted directly | no |

The core's `BothEyesGaze` (`calibration.hpp`) does it for every calibration, declared with its
outputs and filled from its per-eye angles at the end of `apply()`: both together is the half-way
rotation of the eyes the calibration gives angles for (a model of the eye, a view of it:
`EyeGaze::calibrated`: the normalized sum of the two orientation quaternions, in the head's axes),
on a frame that has them all (angles and screen points); with one, that eye's. With two, none on a frame
that lost one: the other alone would jump by half the vergence (about 3° at 60 cm, and a saccade
detector reading it would see a saccade), and anything standing in for the lost eye would be a
guess. The vergence is the relative rotation of the eyes, left against right (q_left · q_right⁻¹), none when
an eye isn't measured; the quality is the lower eye's. *Not built:* a model that knows better (the eye model, from where the lines of sight cross)
giving its own; later, a filter giving a running prediction of binocular gaze in 3D, as its own step
and output. **[open]** Whether the half-way rotation or the crossing point is the better default for
both together at near targets (now, the half-way rotation). [D68](../decisions/068-both-together-mean-of-the-eyes.md), [D231](../decisions/231-both-eyes-together-need-every-eye.md)

### 20.4 Which eye saw the target

One setting for the whole run, `calibration.target_eyes`, under *Start calibration*'s *Options* in the
Calibrate tab ([UI-SPEC 12](UI-SPEC.md#12-calibrate)), for a setup that can show a target to one
eye (an occluder, a headset, a haploscope). [D209](../decisions/209-which-eye-sees-each-target.md)

| Value | Shown as | Targets |
|---|---|---|
| `binocular` (default) | Binocular | each to both eyes |
| `monocular` | Monocular, both eyes | each place twice in a row, to the left eye then the right: (t1, L), (t1, R), (t2, L), … (2N targets) |
| `left`, `right` | Monocular, left (right) eye only | each to that eye |

With more than one target, in every mode, the center is shown again last, to the same eyes: a
target of its own (N + 1 shown, 2N + 2 monocular), both looks fitted (`shown_to_eyes`). And the
first target stays longer: `calibration.first_settle` (1 s by default) is added to its settle, under
*Start calibration*'s *Options*. [D255](../decisions/255-center-shown-again-first-target-longer.md)

**The luminance behind the targets** is a setting of the calibration, `calibration.background` (0 black to 1 white, a fraction of the
display's range; 0.5 by default: the desktop's mid-gray, 0x7F), read by every display that shows targets (the desktop's target window; a headset's
field, `FrameSource::show_background`). Its option `calibration.background_variation` is *off* by default, or a *sweep* (a sinusoid between `background_min` and
`background_max`, one cycle in `background_period`, 8 s as in Hooge et al. 2021, from the darkest, so a target starts where the last ended) or *steps*
(`background_steps` levels, each held for the period over their number), counted from each target's appearance, so every target sees the whole range of
pupil sizes. The target is collected for at least a cycle (`collect` = the larger of the procedure's and the period), since a pupil follows a change in two or three seconds. The run
tells the displays the level as it changes (`RunControl::show_background`) and its status says it (`background`, what the target window draws, the bullseye
contrasting with it). The run keeps it (`background` in the calibration record: the variation, level, range and period) with **the pupil sizes it covered**, per eye (the 5th
and 95th percentiles and the extremes of the pupil's diameter in mm at the pupil, and their range): what the pupil-size term of the gaze can be told from the eye's offset by
([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens)). When the background varied and an eye's pupil covered under 1 mm, the result says so (*its size's effect on gaze
cannot be told from the eye's offset*) and the record keeps the warning. A headset's profile sets `calibration.background` to what the headset is used at: the Varjo profiles
set 0 (black). [D283](../decisions/283-the-luminance-behind-the-calibrations-targets.md)

- **Each target says which eyes see it** (`TargetEyes`: both, left, right): the library's targets
  run ([8.1.1](#811-calibration-runs), `calibration_runs.cpp`) expands the procedure's targets when
  it starts, shows each to its eyes (`RunControl::show_target(..., eyes)`, which tells the source:
  a headset draws it for those eyes only), and tags each frame collected (`TaggedSample::seen_by`);
  what it hands back says the mode and each target's eyes (`RunCollected::eyes`, `target_eyes`).
  Settle and collect are per target; progress counts the expanded list. On a file, the
  next frame is one target seen by the eyes the setting says; a stretch of a file, its fixations
  and the reference tracker are binocular.
- **A per-eye fit uses only the targets its eye saw** (the eye model's and the regressions' per-eye
  fits read only those frames). A joint fit (the regressions' both-eyes group, `webcam.gaze.embedding`)
  uses only targets both saw: none in a monocular run, so it doesn't fit.
- **One eye only keeps the other eye's model:** after every fit, live or a refit, the core puts
  back the other eye's part of each model the fit gives (`values.left` / `values.right`, a
  regression's `values.groups.*`) as it was in the model in effect, none when there was none
  (`keep_unseen_eye`). The eye model holds the head where the head model in effect has it: one
  eye's place doesn't find it, and the other eye's model is in its frame.
- **The order, monocular:** the same place to the left eye, then the right, so what slips or
  drifts over the run falls on both eyes alike, and each switch uncovers an eye as an alternate
  cover test does.
- The covered eye is still measured and recorded: where it points while the other fixates is the
  deviation behind the cover (a phoria), worth a measure of its own later.
- **Said everywhere:** the events (`target 3 at (−10.0, 10.0) deg (left eye)`),
  `calibration.status` (the targets run's `eyes`: its mode; `seen_by`: this target's), the result
  (`eyes`), `calibration.list` (`eyes`: the next run's), and the run (`eyes`, `target_eyes`,
  [file-formats.md](../file-formats.md#calibration-files-calibrationsjson)); a refit reads them, a
  file without them is binocular. On a file, one frame is taken: monocular with both eyes is
  refused. Simulated subjects look at every target with both eyes.

### 20.5 Shown

- **Monitor:** the *Eye horizontal* and *Eye vertical* panels show left, right and both together
  (white), all in the head; vergence is a panel added by its output (*Add panel*, `oi/gaze/vergence`).
- **Calibrate:** the plot shows each eye and both together (white); the overlay on the screen is
  one dot per eye, both together only when no eye has its own (a webcam network).
- **Recordings:** `gaze_conjugate_angles_h`, `_v`, `_t`, `_listing_torsion`, `_quality` and `gaze_vergence_h`, `_v`, `_t`, `_listing_torsion`.

### 20.6 Decisions

The decisions of this section are in the log: [D66](../decisions/066-conjugate-names-both-eyes-together.md),
[D67](../decisions/067-vergence-left-minus-right-signs.md), [D68](../decisions/068-both-together-mean-of-the-eyes.md),
[D231](../decisions/231-both-eyes-together-need-every-eye.md), [D69](../decisions/069-torsional-vergence-inside-the-vergence-output.md),
[D70](../decisions/070-gaze-outputs-of-the-same-calibration.md).

## 21. Turning plugins on and off

Each plugin is turned on or off on a computer; an off plugin isn't loaded, so nothing of it is
offered anywhere. What stays in the core is 21.2; the switches are a Plugins tab in Settings
([UI-SPEC 4](UI-SPEC.md)). [D96](../decisions/096-plugins-on-and-off-per-computer.md)

**Why.** With every plugin offered, every list of choices shows a lab with two infrared cameras
webcam networks, simulators and a headset it doesn't have; and what a lab may never use (saccades
and blinks, where it may want its own) doesn't belong in the core, where it can't be removed.

### 21.1 What a plugin is

- **Everything that's a choice comes from a plugin,** as its components ([18.1](#181-the-words)):
  sources, file readers, stages, calibrations, analysis and profiles. The core is the engine, the
  files it plays, the synthetic eyes and one infrared path (21.2).
- **Tools are not components.** A tool is a window or a command of its own, opened from the main
  menu, apart from the pipeline. The core has one, the latency test (a window, and
  `openiris2-latency`: a simulated loop with known delays); there is no latency profile. A plugin
  can add a tool, off at first, the way the latency test is a tool in the core. *Not built:* a
  plugin declaring a tool (backlog issue #76: how it is declared, where it shows in the menu,
  whether the latency test moves into a plugin). [D297](../decisions/297-latency-test-is-a-tool-not-a-profile.md)
- **Shipped or added:** *shipped* plugins are built from `plugins/` and installed with the program
  ([17.2](#172-built-as-modules-or-built-in)); *added* ones are a lab's own, in the user's plugins
  folder ([17.5](#175-where-plugins-are-looked-for)).
- **A plugin is turned on and off as a whole,** with all it gives (`webcam`: the face, the eye
  regions, the iris, SaccadeJS's network and calibration). [D97](../decisions/097-a-plugin-is-a-set.md)

### 21.2 What stays in the core

| Stays in the core | Why |
|---|---|
| The engine, the registries, the loader and the catalog, settings, profiles, recording and replay, the log, the remote API | Everything else plugs into them |
| The sources that play files and test: video files and the sample videos, recordings, the basic synthetic eyes and the rendered eyes; webcams | Playing a file is the engine's ([SPEC 16](SPEC.md#16-offline-processing)); every test runs on synthetic eyes; webcams need only OpenCV's video module |
| One infrared path: `oi.pupil_approx.blob` (the first pass), `oi.pupil.centroid`, `oi.glints.blob`, `oi.eyelids.edges`, `oi.torsion.iris`; the calibration `oi.gaze.eye_model` (with torsion's reference) | A plain build tracks, calibrates and measures torsion; the live path's reference speed ([D100](../decisions/100-the-core-keeps-one-infrared-path.md), [D103](../decisions/103-torsion-stays-in-the-core.md)) |
| `oi.gaze.regression` (the regression on the pupil, and a glint) | The usual method, and the webcam path's ([D106](../decisions/106-the-default-calibration-is-per-path.md)) |
| The head: `oi.head.fixed`, `oi.head.sensor`, `oi.head.slip`, `oi.head.reference_fit` | One head step per setup ([8.12](#812-the-eyes-places-parallax-and-the-head), [D179](../decisions/179-the-head-is-fixed-or-measured.md)) |
| The shared math: the regression ([8.6](#86-one-regression-for-gaze)), the eye model's geometry, both eyes' gaze ([20](#20-gaze-each-eye-both-together-and-vergence)) | Plugins use it (`webcam.gaze.embedding` the regression; the eye model's second stage too) |

The rendered eyes are in the core beside the basic ones, so the two can become one source with a
model to choose (`source.cameras.rendered.model`: `ray traced` or `simple`). *Not built:* the basic eyes'
tests moved to the rendered source and the basic eyes removed; the profiles split into core and
advanced. [D154](../decisions/154-rendered-eyes-in-the-core.md)

Everything else is a shipped plugin: on at first, `events` (saccades and blinks), `webcam`
(MediaPipe's face, eye regions and iris; with ONNX Runtime, SaccadeJS and `webcam.gaze.embedding`),
`spinnaker` (Teledyne cameras, built only with the SDK), `omlab` (OMLab Mobile's recordings) and `eyelink` (EyeLink eye images);
off, `varjo`, `sam` (SAM 2.1's iris, `sam.gaze.iris`) and `smoothing`. The Profiles list starts
with the core's twelve built-in profiles, the webcam plugin's two and the Teledyne cameras' five. [D101](../decisions/101-infrared-and-webcam-paths-at-first.md), [D105](../decisions/105-spinnaker-on-sam-and-smoothing-off.md)

- **The default analysis** is every analysis that says it runs by default
  (`AnalysisInfo::by_default`, `default_analysis()`): `events`' two, none when it's off. A profile
  that names no analysis, and a new tracker, run it; the core registers none.
- **The app names no plugin.** Each describes itself: a step's card is titled as its plugin says,
  a source, the core's or a plugin's, is listed under its title and line (`SourceInfo::title`, `summary`), with *Look
  for devices* when it lists them (`SourceInfo::devices`, `source.devices`), and *Fit to the screen*
  changes the setting a procedure names (`ProcedureInfo::amplitude_setting`). An off plugin leaves
  no trace, and the app works with plugins it has never heard of.

### 21.3 On and off

- **Per computer,** the one the engine runs on: `plugins.json` in the preferences folder
  (`preferences_folder()`), read by the loader so the app and `openiris2-serve` agree. It holds
  only what someone chose (`{"sam": true, "varjo": false}`); any other plugin is as it is at first.
  [D96](../decisions/096-plugins-on-and-off-per-computer.md)
- **At first,** a shipped plugin is on or off as its build says (21.2): its title, line, what it
  gives and `ON_AT_FIRST` are in its `oi_add_plugin(…)`, written into the core
  (`shipped_plugins()`), and its module is named after it (`openiris-sam.dylib`), so an off one is
  listed without opening it (and loading its SDK). An added plugin is on: someone put it there to
  use it. *Not designed:* installing asking what the computer is for. [D99](../decisions/099-few-plugins-on-at-first.md)
- **Off means not loaded at start:** no SDK, nothing registered, no settings, nothing in any list.
- **Turning one on loads it at once,** or puts its pieces back; **turning one off takes its pieces
  out of every registry at once** (`Registry<Info>`: sources, frame-set and eye steps,
  calibrations, analysis, file readers, profiles), and it isn't loaded at the next start; a module
  can't be unloaded ([17.3](#173-the-entry-points)). Only while not tracking, and never the core
  or a plugin the profile uses (the switch names its steps). Who gave a piece stays known, for
  messages: *"varjo.cameras (it comes from Varjo headsets, which is off: turn it on in Settings, Plugins)"*.
  Built in (`OPENIRIS_BUILTIN_PLUGINS`), off only takes a plugin's pieces out. [D102](../decisions/102-a-change-takes-effect-at-once.md)
- **Commands:** `plugins.set {"name", "on"}`; `plugins.list` (`on`, `shipped`, `title`,
  `provides`, `in_use`); the notice `plugins.on` ([ENGINE-SPEC 5.2](ENGINE-SPEC.md#52-change-notices));
  `profile.list`'s `needs`, each profile's plugins that are off.
- An off plugin's source is not chosen: `source.set` refuses its ID and names the plugin that is off, as for a step. No
  plugin can replace a piece of the core's: an ID starts with what registers it ([25.2](#252-the-form-of-an-id)).

### 21.4 Where an off plugin goes

- **Lists:** none of its pieces is offered; it's in the Plugins tab only (*not built:* under *Off*
  in the Plugins tab's list).
- **Profiles:** one that uses it is listed and marked ("(needs Varjo headsets)"), built-in or the user's (`events` off
  marks SAM's two and the Teledyne cameras' four), and choosing it offers to turn the plugin on. The profiles a
  plugin brings are not listed while that plugin is off: its module isn't loaded at the start, or they were taken
  out with it (21.3). [D584](../decisions/584-a-profile-that-uses-an-off-plugin-is-listed-marked-built-in-or-the-users.md) (D98 hid the built-in ones.)
- **A step whose plugin isn't here** (off, or not in this build): the profile loads, the step stays
  in its place with its settings and connections, saved unchanged, marked *Not available*, and
  isn't run. Tracking doesn't start (`plugin_problems`: "… isn't available (…): remove it, or
  replace it with another plugin") until it's removed or replaced, or its plugin is on;
  `pipeline.list` gives it under `missing`. A step a command adds must have its plugin. No step is
  renamed for a plugin that changed: the person decides. [D176](../decisions/176-a-profile-with-a-step-whose.md)
- **Recordings** made with it still play: their samples carry their output definitions
  ([18.10](#1810-output-definitions-load-with-their-module)). *As recorded* needs it, and offers
  to turn it on from the profile list (*not built:* from the reprocessing window).
- **Calibration files** whose models came from it load with a message naming it, its models not
  put in effect (*not built:* the message).

### 21.5 The Plugins tab

Settings' *Plugins* tab, between *Active profile* and *System* ([UI-SPEC 13.1](UI-SPEC.md#131-the-tabs)),
in three columns ([D578](../decisions/578-plugin-help-is-the-plugins-tab-no-separate-window.md)): on
the left the core and the plugins *Shipped with OpenIris 2* and *Added on this computer*, each with a
switch and its title (amber when it can't load, [17.4](#174-built-for-this-core-or-refused),
[17.7](#177-when-a-plugin-is-missing)); in the middle the chosen plugin's components by kind; on the right the page of what is chosen: a plugin's (whether it loaded and from where, the steps that use it, its version), a component's,
a kind's, or the overview of what plugins and components are. The switches grey while tracking and
for a plugin the profile uses; one that can't load can be turned off, which stops its message.

### 21.6 What it costs

Nothing per frame: an off plugin is simply not there. Fewer modules loaded starts faster and uses
less memory.

### 21.7 What's left

The *not built* notes of 21.3 and 21.4, and the open question of 21.9.

### 21.8 Tested

`tests/test_plugins_on.cpp`: each shipped plugin registers what its `GIVES` says; an off plugin
isn't loaded at start, its pieces leave every list when turned off and come back when on; the
profile's plugins can't be turned off; built-in profiles needing an off plugin are hidden, the
user's marked; with every shipped plugin off the core alone tracks and calibrates synthetic eyes;
a recording made with a plugin now off plays back.

Every test runs with every plugin on: the tests and the tools ignore the computer's
`plugins.json` (`set_plugins_all_on()`, `$OPENIRIS_PLUGINS_ALL_ON`), and the tests use a
preferences folder of their own (`tests/test_environment.cpp`), so a result never depends on what
someone turned off.

### 21.9 Open questions

1. **[open]** SaccadeJS is in `webcam` ([21.2](#212-what-stays-in-the-core)), so it is on wherever
   ONNX Runtime is built in. Is that wanted, or should SaccadeJS's steps be off until asked for (a
   plugin is a set, [21.1](#211-what-a-plugin-is))? [D105](../decisions/105-spinnaker-on-sam-and-smoothing-off.md)

### 21.10 Decisions

The decisions of this section are in the log: [D96](../decisions/096-plugins-on-and-off-per-computer.md),
[D97](../decisions/097-a-plugin-is-a-set.md), [D98](../decisions/098-off-plugin-profiles-hidden-or-marked.md), [D99](../decisions/099-few-plugins-on-at-first.md),
[D100](../decisions/100-the-core-keeps-one-infrared-path.md), [D101](../decisions/101-infrared-and-webcam-paths-at-first.md),
[D102](../decisions/102-a-change-takes-effect-at-once.md), [D103](../decisions/103-torsion-stays-in-the-core.md),
[D104](../decisions/104-saccades-and-blinks-an-analysis-plugin.md), [D105](../decisions/105-spinnaker-on-sam-and-smoothing-off.md),
[D106](../decisions/106-the-default-calibration-is-per-path.md).

## 22. Plugins built outside OpenIris 2

A lab's own plugin, an *added* plugin in the user's plugins folder ([21.1](#211-what-a-plugin-is)), is
built in its own repository against the **plugin SDK** that comes with each OpenIris 2: a plugin
compiles against the core's headers and links the core. The shipped plugins are built with the same
recipe, and any plugin can bring its own profiles. The author's guide is the SDK manual
([docs/manual/sdk](../manual/sdk/README.md)).
[D569](../decisions/569-the-plugin-sdk-is-an-installed-tree-and-an-archive-any-xcode-will-do.md)

The plugin interface favors performance (it is still being thought about): a plugin uses the core's
C++ classes directly and is rebuilt for each version of OpenIris 2's headers
([17.4](#174-built-for-this-core-or-refused)), rather than going through a stable binary interface
that would cost on every call. What a plugin *declares as data* (its outputs, settings, components
and profiles) follows the marks of [what is promised](../interfaces.md) and starts as changing.
[D116](../decisions/116-plugin-interface-favors-performance.md)

### 22.1 In short

- **OpenIris 2's build makes the plugin SDK** (22.2): an installed tree, and an archive of it for
  each platform that goes with the release.
- **A plugin can bring its own profiles,** as it brings its output definitions
  ([18.10](#1810-output-definitions-load-with-their-module)) (22.4).
- **A profile's check names no source,** so a profile from any plugin loads (22.12).

### 22.2 The plugin SDK

- **What it is:** the install component `OpenIris2_sdk` (`cmake/Sdk.cmake`):
  `cmake --install build --component OpenIris2_sdk --prefix DIR`, and `cmake --build build --target
  sdk_package` for `OpenIris2-sdk-<version>-<platform>.zip` (`.tar.gz` on Linux) with its SHA-256, made
  by the same build as the app's package and attached to the same release. None when the plugins are
  built into the core (`OPENIRIS_BUILTIN_PLUGINS`): a static core can't share itself with a module.
  It can be moved: no path of the computer, the build or the source is in it.
- **The plugin interface is a folder of headers.** The core's headers are in three folders of
  `src/core/include`, each with the `openiris/` prefix, so no `#include` names its folder: `interface`
  (what a plugin may include: the SDK carries it and the fingerprint hashes it, 17.4), `engine` (what a
  program that runs the engine, or a lab's check of its plugin, includes: `tracker.hpp` and what it pulls
  in, and the rendered eyes: carried, not hashed) and `internal` (the core's own: not carried). A plugin's
  module sees the interface alone, so it cannot include another header, and changing an engine or an
  internal header does not make plugins be built again. An interface header includes only interface ones,
  an engine header no internal one, and the plugins of this repository include only the interface's:
  `scripts/check-public-headers.py`, a quick test, and the SDK's test compiles each layer with only what
  it may see. At first the interface is what the shipped plugins' modules include, each header with what
  it includes (46 of the 80 headers), the engine 15 and the core's own 19; it says nothing about what
  stays unchanged between versions. [D575](../decisions/575-the-plugin-interface-is-a-list-of-headers-the-sdk-carries-and-the-fingerprint-hashes-only-those.md),
  [D576](../decisions/576-the-plugin-interface-gets-header-folders-by-layer-in-one-library-not-separate-dlls.md)
- **Its layout,** the same on every platform (Windows has the DLLs in `bin`): `include/openiris` (the
  public headers and the three generated ones: `outputs.hpp`, `core_abi.h`, `build_id.h`),
  `include/engine/openiris` (the engine's, for `OpenIris2::engine`), `include/nlohmann` (the JSON library) and `include/onnxruntime`; `lib` (the core, `libopeniris_core`
  or `openiris_core.lib`, and ONNX Runtime); `bin/openiris_outputs_gen`; `lib/cmake/OpenIris2`
  (`OpenIris2Config.cmake`, its version file, and the recipe `OpenIris2Plugin.cmake`);
  `share/openiris2/example` (the example plugin, `tests/kit/example`) and `share/openiris2/licenses`
  (OpenIris 2's and what the SDK carries).
- **A project finds it** with `find_package(OpenIris2)` and `CMAKE_PREFIX_PATH` (or
  `OpenIris2_DIR=<sdk>/lib/cmake/OpenIris2`). It gives `OpenIris2::core`, the core and its headers
  (the generated ones and the JSON library's included; the rendered eyes,
  `openiris/rendered_eye.hpp`, so a plugin's tests read their exact truth); `OpenIris2::onnxruntime`
  when the build has ONNX Runtime, the copy the program runs models with, so the process has one
  ([16.1](#161-running-networks)); `OpenIris2::outputs_gen`, for the plugin's `outputs/` folder;
  `OpenIris2_VERSION` and `OpenIris2_BUILD` (`0.1.0+b427aaf`: the build of the headers); and
  `openiris2_add_plugin(<name> ENTRY <file> SOURCES <files…> [DESCRIPTION …] [VERSION …]
  [LIBRARIES …] [INCLUDE_DIRECTORIES …])`: the module `openiris-<name>` with its `outputs/` and
  `profiles/` folders, and its code as a library of its own, `oi_plugin_<name>`, for its tests.
- **The core and ONNX Runtime in it are for linking.** A module records them by their own names
  (`@rpath/libopeniris_core.dylib`) and finds the program's, already loaded, so the SDK has to be of
  the program's build (17.4). Their own libraries (OpenCV, which the core links privately) are not in
  it: a program that links the SDK's core runs only where they are found, the computer that built
  OpenIris 2 (22.8). The SDK carries no OpenCV, and a plugin that needs it brings its own.
- **The core's compiler:** configuring with another (its name or major version; Apple's has no
  version, 17.4) stops with a message naming the one the SDK was made with, rather than building a
  module [17.4](#174-built-for-this-core-or-refused) would refuse.
- **One recipe for every plugin:** `oi_add_plugin` is built on the same parts, plus what only a
  shipped plugin has: its TITLE, DESCRIPTION, GIVES and ON_AT_FIRST ([21.3](#213-on-and-off)), being
  built into the core, and its TESTS in `openiris_tests`.
- **Tested:** the test "plugin kit: …" (`tests/kit`) installs the SDK of the build being tested,
  moves it, builds the example plugin (`tests/kit/example`: a step with a setting, a step that
  runs a network, outputs, a profile) outside the main build against the moved copy, loads it and
  tracks with it, and checks that the package's files name no path of the source or the build and that
  every header of the SDK compiles together. Not without ONNX Runtime (the example runs a network).
  The installed app loads a plugin built so, with every other plugin off.

### 22.3 Where the module goes

- **Installed:** `cmake --install` copies the module (and its `models/` folder,
  [17.6](#176-models-next-to-the-program-or-the-plugin)) as it is into the user's plugins folder
  ([17.5](#175-where-plugins-are-looked-for)): `~/Library/Application Support/OpenIris2/plugins` on
  macOS, `%LOCALAPPDATA%\OpenIris2\plugins` on Windows, `$XDG_DATA_HOME/openiris2/plugins` on Linux
  (its search path, `@loader_path` or `$ORIGIN`, is set when it's built: rewriting it at install
  can break its signature on macOS). There it's an added plugin, on at first, under *Added on this
  computer* in the Plugins tab ([21.5](#215-the-plugins-tab)). While developing it,
  `OPENIRIS_PLUGINS` points at its build folder, where the build puts the `models/` folder beside
  the module, so the lookup finds it in each plugins folder.
- **When OpenIris 2's headers change,** the module is refused with *"rebuild it"* (17.4), which the
  Plugins tab shows.
- **OpenIris 2's own tests don't look in the user's plugins folder** (`OPENIRIS_NO_USER_PLUGINS`),
  as they don't read the computer's `plugins.json` (21.8); the programs do. The build's own plugins
  folder is cleared, when CMake runs, of any `openiris-*` module the build doesn't make.

### 22.4 Profiles from plugins

- **A plugin's `profiles/` folder** holds profile files in the format a user saves
  ([SPEC 13.1](SPEC.md#131-profiles)). Its build puts them in the module, which registers them when
  it loads; one that isn't valid fails the plugin.
- **They're listed with the core's built-in profiles,** read-only, with what they need
  ([21.4](#214-where-an-off-plugin-goes)), and go and come back with the plugin
  ([21.3](#213-on-and-off)). Of two with the same name, the core's come first, then the plugins' in
  the order they load; a later one is left out, with a warning naming both.
- **The core keeps only the demo's profiles** (`src/core/profiles/`, the *Demo* group): the basic synthetic eyes at 1000 Hz and the realistic synthetic eyes with one camera
  for both eyes, one camera per eye and one camera on one eye (monocular), and the *Torsion video* (the sample videos, torsion on). The others that use only the core (the noisy fast basic eyes, three and five cameras and the simple five
  cameras) are the `experimental` plugin's, which brings only profiles
  ([D609](../decisions/609-the-cores-profiles-are-the-demo-group-the-rest-are-the-experimental-plugins.md)); and the *Standard IR cameras* profiles (one camera per eye, for both eyes, on one eye) on the core's `oi.cameras.standard` are the `standard_cameras` plugin's, on from the start ([D611](../decisions/611-the-standard-ir-profiles-are-a-profile-only-plugin-on-from-the-start.md)); and the `eyelink` plugin's two, *EyeLink 3* and *EyeLink Glasses*, are on the same standard cameras, because a profile can't name a file reader (the file plays in place of the profile's cameras, [SPEC 16.8](SPEC.md#168-files-a-plugin-reads)): a plugin that gives only file readers is checked as one that gives no component ([D615](../decisions/615-the-eyelink-profiles-are-on-the-standard-cameras-with-the-pictures-own-size-and-one-assumed-scale.md)). A
  profile that uses a plugin comes with it: `webcam`'s two, `sam`'s two, `varjo`'s two,
  `spinnaker`'s four; one that uses two plugins comes with the one it's for. A test checks
  it. The DPI profiles (the two synthetic rigs and the binocular one) are the `dpi` plugin's, a plugin that brings only them, though P4 and the eye model's reading of it are the core's:
  DPI is the kind of rig, not the core's ([D599](../decisions/599-the-dpi-profiles-are-the-dpi-plugins.md)). Each folder's README says why their settings are what they are. [D132](../decisions/132-profiles-live-in-their-plugins.md)
- **`profile.list` names the plugin that brings each** (`plugin`), and the start screen groups them
  by it, under the plugin's title ([UI-SPEC 4](UI-SPEC.md#4-setup)).

### 22.5 P4, in the core

P4, the fourth Purkinje image, is the core's, not a plugin's: Ryan Ressmeyer's dual Purkinje method,
re-implemented from a reading of his GPL-3.0 plugin for OpenIris, credited (him, his paper and his
repository) in [P4-SPEC](P4-SPEC.md). Its stages (`oi.p4.blob`, `oi.eye.center`) are in the core's stage registry,
its outputs are `oi/p4…`, its gaze is the 3D eye model's, when P1 and P4 are in the pipeline ([8.8.2](#882-p4-in-the-eye-model)), and the
profiles that use it keep "DPI" in their names: the two synthetic rigs (the core's) and the real one (the
Teledyne cameras', the Spinnaker plugin's). It builds on what any component builds on: the pupil and glint thresholds
(`declare_pupil_threshold()`, `declare_glint_threshold()`), the synthetic eyes' P4 (`source.cameras.synthetic.p4`) and the
rendered eyes' `dpi` setup (the P4 bench's rig).
[D114](../decisions/114-dpi-ships-with-openiris-2.md), [D115](../decisions/115-dpi-credit-only.md), [D597](../decisions/597-p4-is-an-option-of-the-eye-model-its-stages-are-the-cores.md)

### 22.6 Building a plugin outside OpenIris 2

With the compiler the SDK was made with: `cmake -S <plugin> -B <plugin>/build
-DCMAKE_PREFIX_PATH=<the SDK>`, then `cmake --build`, `ctest` and `cmake --install` (into the user's
plugins folder). On Windows the same with Visual Studio, in Release: not yet run (22.10).

### 22.7 What it costs

Nothing per frame: a module is a module. Building: an outside project builds only its own plugin
and tests, in seconds. The SDK is 52 MB unpacked and 16 MB zipped on macOS; ONNX Runtime is 44 MB of it.

### 22.8 Open questions

1. **License.** Decided ([D554](../decisions/554-the-license-is-agpl-3-or-later-clients-mit-docs-cc-by.md)):
   OpenIris 2 is AGPL-3.0-or-later with no plugin exception, so a plugin that links the core is under
   the AGPL (or the GPL-3.0, which the AGPL's section 13 lets combine with it) too, and a closed
   plugin is not allowed. P4's code is written from a reading of Ryan's GPL-3.0 plugin
   ([SPEC 23.1](SPEC.md#231-in-this-specification) 3). **[open]** four items, tracked in
   [issue 139](https://github.com/ocular-motor-lab/OpenIris2/issues/139): an exception for linking
   the vendor SDKs (Spinnaker, Varjo), who holds the rights under a CLA, the copyright line ("The
   OpenIris 2 authors" is a placeholder; source files carry no header), and a source offer in the
   packages, the SDK's included.
2. **A runnable SDK [open].** A check program of a lab's own that links the core runs only where the
   core's libraries are found (22.2). Making the SDK's core run by itself, with its libraries bundled
   as the app's are, or a check that runs inside the program, is not decided; until then a plugin
   from a package is tested by loading it into the program.
3. **OpenCV for a plugin [open].** The SDK carries none; a plugin that needs it brings its own,
   which makes two copies in the process unless they are the same file. Not tried.

### 22.9 Decisions

The decisions of this section are in the log: [D114](../decisions/114-dpi-ships-with-openiris-2.md), [D115](../decisions/115-dpi-credit-only.md),
[D116](../decisions/116-plugin-interface-favors-performance.md), [D569](../decisions/569-the-plugin-sdk-is-an-installed-tree-and-an-archive-any-xcode-will-do.md).

### 22.10 What's left to build

- **The SDK on Windows and Linux:** the import library (`openiris_core.lib`) and the DLLs in `bin`
  are written, not run; OpenIris 2 itself builds on Windows ([17.9](#179-untested)). Linux: not
  tried. The release's packages are made by hand on each platform
- **A profile that can only play files says `"video_only": true`** ([SPEC 13.1](SPEC.md#131-profiles)): the `eyelink` plugin's
  two do, because the EyeLink pictures exist only as saved folders of JPEGs and the standard cameras in them only stand in for the
  file. `profile.list` gives `video_only` for it, `profile.status` gives `video_only` and `start_refused` (the reason `tracking.start`
  would be refused now, empty when a file is open), and `tracking.start` is refused with that reason while no file is open. The
  fact is in the profile, so a copy of one is video-only too and no plugin or source is special-cased
  ([D617](../decisions/617-a-video-only-profile-plays-files-and-never-starts-live-tracking.md)).
  ([building](../building.md)).
- **Apple's compilers across versions:** only one Xcode has been tried (17.4).
- **The interface smaller:** `pipeline.hpp` and `settings.hpp` stop pulling in the eye model, the rig,
  `geometry.hpp` and `frameset.hpp` (the 22 headers a plugin with no calibration needs, 46 for the shipped
  plugins' modules); a rule that a patch release leaves the interface folder untouched, with a test against
  the tagged release's fingerprint; the six headers that change most frozen first. No separate DLLs. Not built.
  [D576](../decisions/576-the-plugin-interface-gets-header-folders-by-layer-in-one-library-not-separate-dlls.md)

### 22.11 Where it is in the code

The recipe, `openiris2_add_plugin` and its parts (`openiris2_plugin_code`, `_outputs`, `_profiles`,
which the tests' own modules use too), is `cmake/OpenIris2Plugin.cmake`; `oi_add_plugin` is in
`plugins/CMakeLists.txt`. `cmake/Sdk.cmake` makes the SDK (the install rules, `OpenIris2Config.cmake`
from `cmake/OpenIris2Config.cmake.in`, the version file, the target `sdk_package` with
`cmake/SdkArchive.cmake`). `ProfileRegistry` and `built_in_profiles()` (the core's, then the
plugins') are in `openiris/profiles.hpp`. The SDK's test is `tests/kit/` ("plugin kit: …",
`run.cmake`, the example in `example/`, the check in `kit_check.cpp`); the manual's pages excerpt
the example, and `scripts/manual.py check` says when an excerpt is no longer in its file.

### 22.12 A profile's check names no source

**Why.** A check that knew the sources by name would make the core name plugins, which it mustn't
([21.2](#212-what-stays-in-the-core)), and would refuse a profile whose source comes from any other
plugin: a plugin built outside OpenIris 2 couldn't bring one, and a user's profile saved with its
source would drop out of the list without a word, which [17.7](#177-when-a-plugin-is-missing)
forbids.

**The rule.** `validate_profile()` checks a profile's shape, not what's on this computer:

- **`source`** is an object with a `type` that is a non-empty string. The core's own sources'
  fields are checked (`video` needs `files`, `recording` needs `folder`); a plugin's source checks
  its own when it's made, failing the load with its message.
- **Whether the source exists** is said where it is for steps: from a plugin that's off, a profile
  that uses it is marked "Needs …" (21.4), and the profiles that plugin brings aren't listed; from no plugin here,
  choosing it fails naming the type and the plugins that didn't load (17.7), e.g. *unknown source
  type "lab_camera" (plugins that didn't load: …)*.

**Open question for the PI [open].** A user's profile whose source or steps come from a plugin that
isn't on this computer, or from an added plugin that's off (the core doesn't open it, so it can't
know what it gives, [21.3](#213-on-and-off)), is listed *unmarked*; only choosing it says what's
missing. Should the list mark it too, for example *"Needs lab_camera, which no plugin here gives"*?

## 23. Time: streams, and steps that read over time (draft)

**Status:** a step reads the samples before its own and after it (23.8 steps 2 and 3). Streams are
not built (23.8 steps 1 and 5).

It is about streams at a sensor's own rate ([9.2](#92-sensors-are-sources-draft)) and about steps
that depend on time, on the past and the future as the circumstances need. Most of the pipeline is
a calculation independent for each frame; interpolating sensors of different rates is a small
version of the rest. [D134](../decisions/134-one-pipeline-clock-streams-beside-it.md)

### 23.1 What's there

- **One timeline: the frame sets.** One sample per frame set ([3.10](#310-at-run-time-the-sample));
  each step computes from that frame set's images, the outputs before it, and the window of samples
  it declared (23.3). State that isn't a window stays inside steps
  ([SPEC 11.3](SPEC.md#113-rates-and-state)): torsion's last 3 s of patterns (8.5.1), the eyelids'
  corners (24.4).
- **Analysis components** ([7](#7-analysis-components)) are a kind of their own, not steps with
  windows: they see every sample in order on their own thread, so a slow one never delays a frame
  and drops samples rather than stall tracking, and they run again from a recording's samples alone;
  one that needs future samples (`causal()` false) is refused (none needs them yet). Their events
  have two times, when it happened and when it was decided ([3.9](#39-events)).
  [D155](../decisions/155-analysis-components-stay-a-kind-apart.md)
- **Data at other rates has no place yet:** sensors (9.2), Varjo's gaze (one value per frame,
  [VARJO-SPEC 10.8](VARJO-SPEC.md#108-decisions), [D465](../decisions/465-varjos-gaze-stays-one-value-per-frame.md)), cameras that run free
  ([SPEC 7.3](SPEC.md#73-paths-and-threads)), a retinal tracker's strips, several per frame set
  ([SPEC 22.4](SPEC.md#224-retinal-images)).

### 23.2 What's wanted

Sensors at their own rate, interpolated at a frame set's time; filters and smoothing, zero phase
too; filling a blink's gap; detection over a window; several values per frame set; the same numbers
live and reprocessed; the live path's latency unchanged.

### 23.3 The direction

**One pipeline clock, streams beside it, and steps that say how much time they read.**
[D134](../decisions/134-one-pipeline-clock-streams-beside-it.md)

1. **The frame sets are the pipeline's clock.** One sample per frame set; the steps of one frame
   keep their latency.
2. **Streams** (*not built*): a timeline of its own, values each with its time on the engine's
   clock, from a sensor source (9.2), a camera that runs free, or a step that gives several values
   per frame set. Its outputs are declared and defined as any outputs (3.4, 11.1); a stream the
   pipeline reads is recorded whole in a file of its own (`<session>_<stream>.tsv`), and the value
   each frame set read is in the samples file too; consumers subscribe by name (the recording,
   remote clients, LSL, shared memory, the Monitor at the stream's rate): a remote client gets it at
   the stream's own rate, in messages of their own
   ([ENGINE-SPEC 5](ENGINE-SPEC.md#5-the-interface-protocol)), and LSL an outlet per stream.
   [D158](../decisions/158-streams-in-their-own-file-and-the-samples.md), [D159](../decisions/159-streams-reach-remote-clients-at-their-rate.md)
3. **Steps declare a window:** how far back they read (the past) and how far ahead (a lookahead),
   in ms; a step of one frame has both at zero. The step's declaration sets it ([D135](../decisions/135-the-step-declares-its-own-window.md)):
   `Declarations::reads_past(ms, note)` and `reads_ahead(ms, note)` (the declaration is in ms), or `reads_past_setting(path,
   note)` and `reads_ahead_setting(path, note)` for one of its own settings, read at Start (a window setting is in seconds, like every
   duration setting: [D523](../decisions/523-settings-units-seconds-mm-at-the-eye-px-for-filters.md)).
   `components.describe` gives each step's `past` and `ahead`.
   - **The past is handed over.** Eye steps and frame-set steps may declare one. When tracking
     starts the core sizes a ring of the last samples for the longest window of the live path, at
     the cameras' rate (a quarter more, within 60 s), with room in the sample pool; the live thread
     adds each processed sample (a reference, nothing copied); a jump empties it. A step reads
     `ViewContext::past`: `past.at(1)` the previous sample to `past.at(past.count())` the oldest
     within its window, by the camera's clock (by the frame period without one); its own earlier
     outputs through its Out handles, and with `reads_from_past` an output only from earlier samples,
     even one a later step gives ([8.12](#812-the-eyes-places-parallax-and-the-head)). What
     isn't a measure stays in the step. *Not built:* torsion's patterns in the window.
   - **A lookahead is a delay.** A step that reads ahead runs that far behind the newest frame set,
     never on the live path, after the calibrations so it may read gaze (`run_rank`), on a thread of
     their own (`oi-ahead`, `lookahead.hpp`) whose ring is sized at Start for the longest past plus
     delay. Each step processes the sample its **delay** behind the newest: its lookahead plus the
     delay of any step that reads ahead whose outputs it reads (23.4). It gets `ViewContext::past`
     and `ahead` (`ahead.at(1)` the next sample …), no image. Real time, a full queue drops the
     sample, counted (`ahead_dropped`); offline the live path waits. Only eye steps read ahead, and
     none that uses `oi/image/eye` or `oi/image/color` (the frames are gone by then). [D156](../decisions/156-lookaheads-live-as-a-declared-delay.md)
   - **The sample is ready in stages** (3.10): published, then each step that reads ahead adds its
     outputs to the same block. A consumer that chose those outputs gets the sample once they're
     there (a listener, `Tracker::on_sample(callback, outputs)`; the recording; the analysis; the
     Monitor's traces); the others don't wait. *Not built:* shared memory, remote clients and LSL
     get each sample at publish, so those outputs reach them as not measured.
   - **The same live and reprocessed:** a lookahead is a delay, not a mode, so the numbers are the
     same but where a recording's samples stop. A step may also declare a longer lookahead used only
     when reprocessing (filling a blink's gap whole, which live would wait the longest blink for),
     `reads_ahead_when_reprocessing(ms)` or `reads_ahead_when_reprocessing_setting(path)`; the
     sidecar says which window each output was made with. [D157](../decisions/157-a-longer-lookahead-only-when-reprocessing.md)
   - *Not built:* **steps that read a whole recording** (a two-pass filter, a refit over the
     session): only when reprocessing, refused live.

| Step | Past | Lookahead |
|---|---|---|
| The pupil, glints, gaze: one frame | 0 | 0 |
| The infrared eyelids ([24](#24-infrared-eyelids-the-first-step-that-reads-over-time)) | 2 s | 0 |
| The slip estimator (`oi.head.slip`): each eye's steady center and the slip | 2 s (`window`) | 0 |
| Smoothing gaze, zero phase (`smoothing.gaze.smooth`) | 0.02 s (`window`) | the same |
| *Not built:* a sensor at the frame set's time: newest before; interpolated | one sensor period | 0; one sensor period |
| *Not built:* saccades; filling a blink's gap | its window | its decision delay; the longest blink |

### 23.4 What follows

- **A delay goes along connections.** A step reading an output with a lookahead is behind by that
  much too. A step of the live path (eye steps of one frame or with only a past, frame-set steps, a
  calibration's `apply()`) can't read a delayed output: the load check refuses the connection, by
  the rule or by name, rather than delaying the live path quietly.
- **Each output's delay is known:** `pipeline.list` gives each step that reads ahead `reads_ahead`
  (`past_ms`, `lookahead_ms`, `delay_ms`, `reprocessing_lookahead_ms` when longer); the Data
  pipeline shows it after each sample, its outputs marked +ms; the sidecar's `lookaheads` give each
  one's outputs, window, delay and `window` (`live` or `reprocessing`).
- **Late outputs keep their times:** stamped with the sample's time, not with when they arrived.
- **Where the samples stop** (the source's end, tracking stopping, a seek, a file looping), the
  samples waiting are processed with what there is; `Ahead::cut()` and `Past::cut()` say the window
  was cut short, and the outputs say `cut_short`. After a jump the ring is emptied and the steps
  that read ahead are reset, so the windows fill again.

### 23.5 What it costs

Memory: each window's history, sized at Start (a 1 kHz sensor over 1 s: a thousand values). Time:
nothing for the steps of one frame; a step that reads ahead runs on its own thread, its outputs as
late as its delay. Files: one per stream, when built.

### 23.6 Other ways considered

The ways not taken are in the log: [D134](../decisions/134-one-pipeline-clock-streams-beside-it.md).

### 23.7 Questions

The decisions of this section are in the log: [D155](../decisions/155-analysis-components-stay-a-kind-apart.md),
[D156](../decisions/156-lookaheads-live-as-a-declared-delay.md), [D157](../decisions/157-a-longer-lookahead-only-when-reprocessing.md),
[D135](../decisions/135-the-step-declares-its-own-window.md), [D158](../decisions/158-streams-in-their-own-file-and-the-samples.md),
[D159](../decisions/159-streams-reach-remote-clients-at-their-rate.md).

### 23.8 Built in this order

1. *Not built:* streams from sensor sources (9.2): their buffers, the recording, replay, the read at
   the frame set's time, with the Varjo headset's head and gaze.
2. The window of the past, the infrared eyelids the first step on it. Tests: `test_past.cpp`.
   [D139](../decisions/139-memory-first-then-the-eyelid-step.md)
3. Lookaheads: the sample ready in stages, the delay along connections, the delay shown,
   and the first step that reads ahead, `smoothing.gaze.smooth` in the `smoothing` plugin (off at first):
   each eye's gaze averaged over ±`window` (0.02 s), zero phase, as `smoothing/gaze`; cut short,
   both sides to the shorter one. *Not built:* interpolating sensors (it waits for step 1). Tests:
   `test_lookahead.cpp`, `plugins/smoothing/tests/test_smoothing.cpp`.
4. Analysis components as steps: not done; they stay a kind of their own. [D155](../decisions/155-analysis-components-stay-a-kind-apart.md)
5. *Not built:* steps that write streams, with the first retinal step.

## 24. Infrared eyelids: the first step that reads over time

`oi.eyelids.edges`, a core eye step (`src/core/stages/stages_eyelids.cpp`, no settings), finds both lids
and the eye's corners on infrared cameras in every frame, through lashes and blinks.
[D136](../decisions/136-an-eyelid-step-under-a-millisecond.md)

### 24.1 Why

Blink kinematics and the eye's opening at 500 to 1000 Hz need a step well under 1 ms a frame and
view, on the lid through lashes and mascara: the webcam's (`webcam.iris.mediapipe`) takes milliseconds on
color faces, SAM (`sam.iris.segment`) about 0.2 s a frame. And it's the first step to read its past through
the core's window (23.3).

### 24.2 What it gives

Per view:

- `oi/eyelids/opening` ([SPEC 10.5](SPEC.md#105-eyelids)): each lid's y at the pupil's column and
  the opening, px (closed, the gap the lashes leave); on an eye model, in degrees too (24.10).
- `oi/eyelids/landmarks`: **the lids' shape as three points each:** the eye's two corners, shared
  (which is inner follows the eye: the image is a camera facing it), and the upper lid's highest point and the
  lower lid's lowest. The corners are where the lids' parabolas meet, held as their median over 2 s,
  since they're fixed on the head while one frame's estimate wanders; outside the image, they're
  extrapolated. [D137](../decisions/137-the-lids-shape-as-three-points.md)
- `oi/eyelids/outline`: each lid the parabola through the corners and its extreme, 32 points, the
  corners at 0 and 16. The overlay draws it and the corners.

Status: good when both lids are found, failed otherwise (the one found still given); quality, the
lesser of the lids' agreement (the lower lid, in shadow, fails more often). It requires the pupil
(`oi/pupil/center`, `oi/pupil/size`) and can use the iris's outline (`oi/iris/ellipse`; else the
iris's width, the subject's or the eye model's, over the pixel size at the pupil: `IrisRadiusOf`)
and the glints (masked).

### 24.3 How, per frame and view

Sizes in px are for an iris radius of 80 px and scale with the iris. For each lid a **band** of 16
columns, 5 px wide, across ±0.405 iris radii around the pupil's column (the last reliable pupil's,
in a blink), from 0.45 iris radii on the far side of the pupil's center to 1.53 iris radii outward.
Only rows the camera sends count. [D241](../decisions/241-the-eyelids-scale-from-the-iriss.md)

1. **Lashes out first.** Lashes run roughly up and down, the margin side to side: a closing along
   each row (a maximum, then a minimum, 9 px, wider than a lash) keeps the margin; then the band is
   smoothed sideways (7 px).
2. **Candidates in each column,** up to six, none on the pupil's own circle: a **rise** past the
   iris's level plus 0.3 of the way to the skin's (a **fall** where the skin is darker than the
   iris); and a **dark valley** darker than the iris, since in infrared the upper margin is a thin
   dark line along the top of the iris, the lashes above it (the rise to the skin lands on the
   lashes' top). The iris's and skin's levels are running means over about a second; the
   skin's is learned only from a band that shows skin: its brightest standing out beyond the iris's
   own brightest (the 95th percentile beside the pupil) at least as far as that stands above the
   iris, or its outer part (beyond 1.08 iris radii) darker than the iris. A band with little skin (a
   lid near the window's edge) would lower it toward the iris's texture. The lids must be in the
   picture (24.10's Open); the realistic profile's window shows both (320 × 300 from y 90).
   [D223](../decisions/223-the-realistic-profiles-window-shows-both.md), [D138](../decisions/138-lids-found-every-frame-not-matched.md)
3. **What most columns agree on.** Triplets of candidates across the columns (enumerated, at most
   6000, so live and reprocessed agree) each propose a parabola, kept if it's an arch no tighter
   than a circle of 1.26 iris radii (the iris's edge is tighter). The count of columns with a
   candidate within 3 px decides, at least 6 of 16. Among the curves with 75 % of the best count,
   the **innermost** wins, since what lies outward of the margin is lid and lashes; last frame's lid
   breaks near-ties (4 px). Then least squares on the agreeing columns.
4. **Leaving last frame's lid needs support:** a move of more than 6 px needs at least as many
   agreeing columns as the best curve near last frame's lid.
5. **Through the corners:** once held, each lid is the parabola through them and its extreme.

Nothing is matched between frames. [D138](../decisions/138-lids-found-every-frame-not-matched.md) Cost: 0.13 ms of CPU a frame and eye in the median,
0.22 ms at the 99th percentile, mostly the filtering.
**The lids must be in the picture:** a window cropped tight around the pupil leaves them out; a
camera turned 90° puts them along the rows, which cost little.

### 24.4 What it reads over time

- **Past:** `reads_past` 2 s (23.3): the last reliable pupil's center, the pupil's usual size (one
  much smaller is a lid over it), last frame's lids. Where the lids met isn't a measure, so the step
  keeps it itself, in a ring sized once; the levels are state of its own (SPEC 11.3).
- **Lookahead: none,** nor when reprocessing. [D140](../decisions/140-no-eyelid-lookahead-for-now.md)
- **A seek** empties the window and resets the step: the corners are held again after 2 s.

### 24.5 Testing

The sample videos (24.6) as a regression test (`test_eyelids.cpp`: how often each lid is found, its
jitter and jumps; 24.9, 24.10); the rendered eyes' truth (`test_rendered_eyelids.cpp`, with lashes
and with `source.cameras.rendered.mascara`, an option of the rendered eyes that gives thick, dark lashes
[D141](../decisions/141-mascara-an-option-of-rendered-eyes.md)); the speed (hidden `[.timing]` tests). *Not built:* rendered eyes at 1000 Hz through
saccades and blinks, with the lid's speed; real recordings against frames marked by hand; this step
live against reprocessed, and after a seek.

### 24.6 Tried on the sample videos (2026-11-15)

A Python prototype of 24.3 on the old OpenIris's sample videos (`JorgeLeft.mp4`, `JorgeRight.mp4`:
40 s, 100 Hz, 320 × 240, infrared, eye movements in every direction and one blink), whose numbers
are the regression test's bar. [D138](../decisions/138-lids-found-every-frame-not-matched.md)

| | Left eye | Right eye |
|---|---|---|
| Upper lid found | 100 % of frames | 98.6 % |
| Lower lid found | 96.0 % | 96.0 % |
| Upper lid's frame-to-frame change, median | 0.27 px | 0.35 px |
| Upper lid moves over 10 px in a frame (the blink's included) | 26 | 18 |


### 24.7 Not built

- **A small neural network for anchoring,** trained on infrared eyes the rendered eyes make, with the
  lids' truth: if the edges aren't enough.
- **Filling the pupil's gap during a blink,** a step with a lookahead of its own (23.3).

### 24.8 Decisions

The decisions of this section are in the log: [D137](../decisions/137-the-lids-shape-as-three-points.md),
[D138](../decisions/138-lids-found-every-frame-not-matched.md), [D139](../decisions/139-memory-first-then-the-eyelid-step.md),
[D140](../decisions/140-no-eyelid-lookahead-for-now.md), [D141](../decisions/141-mascara-an-option-of-rendered-eyes.md).

### 24.9 The free arches' numbers

Without an eye model, on the sample videos (3960 frames each): the upper lid found in 100 and
97.9 % of frames, the lower in 97.7 and 96.9 %; median frame-to-frame change 0.36 and 0.43 px; 17
and 10 moves over 10 px, the blink's included. On the rendered eyes (an iris 256 px across):
the upper lid 1.4 to 2.2 px from the truth, the lower 3 to 4 px, the upper 5 to 6 px with mascara;
the corners, extrapolated, wander 70 to 110 px from the truth (24.10).

### 24.10 The eyelids on the eye model: each lid on the globe, through the corners

On an eye model each lid is held to a sphere around the eye and to the corners, one number a frame,
so a lash line or the iris's edge can win only if it fits them.
[D160](../decisions/160-the-lids-held-to-a-sphere-on-the-model.md)

**When:** only with an eye model a calibration fitted or a person placed
([8.8.1](#881-the-eye-model-placed-by-hand)), on the pupil or on the pupil-to-glint vector (in 3D
its center is the eye's either way); else the free arches. [D163](../decisions/163-lids-on-the-globe-only-with-a-model.md) The step reads the model
where the globe is this frame, moved with the head and the slip
([8.12](#812-the-eyes-places-parallax-and-the-head) part 4), through the camera's lens
([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens), `GlobeOf::eye_now`):
a point on the lid sphere shows where the camera's pinhole puts it, and a point in the image is
where the camera's ray through it meets the sphere first (`eye_sphere_point`).

**The geometry.** The lids' margins lie on a **lid sphere** around the center of rotation, a little
bigger than the globe: through the cornea's apex (the eye model's shape, 13.5 mm typical), or as far
out as placed corners. The eye's **corners** are two points on it, fixed on the head. Along a lid
the azimuth goes evenly from corner to corner, and the elevation rises from the corners' line
toward its **peak's**, m, as a quarter sine to a power, the lid's **fullness** (1 a sine, below 1
fuller near the corners). The peak sits over where the eye points, by a fraction and an offset. m,
seen from the eye's center, is the lid's one number a frame: `upper_deg` and `lower_deg` (and
`opening_deg`) of `oi/eyelids/opening`, unmeasured without an eye model; the other outputs as in
24.2.
[D162](../decisions/162-one-lid-sphere-bigger-than-the-globe.md), [D168](../decisions/168-a-fuller-arch-its-fullness-fitted.md), [D164](../decisions/164-each-lids-elevation-in-degrees-too.md)

**Per frame:** 24.3's steps 1, 2 and 4. Each candidate gives the lid through it at once; agreement
within 3 px, the innermost, the support rule; then the mean of the agreeing columns' m, each
weighted by how far a degree moves it. When too few agree, the free arch's point at the pupil's
column gives the lid. **0.10 ms** a frame and eye in the median, 0.16 ms at the 99th percentile.

**Each lid's form,** found over the first seconds: its fullness (0.3 to 1.2), how far its peak
follows the eye (0 to 1) and the peak's offset (within 15°), from 40 frames' free arches 50 ms
apart, by Nelder and Mead's simplex, one step a frame; 0.7, half-following, until then. Kept
through a seek; a new eye model starts again.

**The corners:** part of the eye model (`oi/eye/model`'s `lids`: each corner's Fick angles, the
sphere's radius, and `placed`, whether a person put them; every fit keeps it with them). The
degrees rest on them, so `oi/eyelids/opening` says which they are, *typical* or *placed*. Every eye
has the **typical corners** until a person moves them (`typical_corners`): 55° either side of
straight ahead, the inner one 2° below and the outer one 3° above, on the sphere through the
cornea's apex; the rendered eyes' directions, which are typical (real eyes vary, more than the step
can tell). Every fit keeps the model in effect's (their sphere outside the eye's cornea). Moved in
*Calibrate by hand* ([UI-SPEC 12](UI-SPEC.md#12-calibrate)): two squares per eye that move with the
globe, to drag where the lids meet, beyond the image too (`calibration.placing` offers them where
the model in effect, else the typical eye placed as the start says, shows them; `calibration.place`
takes them); each corner's direction where the camera's ray through it meets the sphere, as the
lids are drawn back. The step doesn't look for them.
[D161](../decisions/161-the-lid-corners-found-and-moved-by-hand.md), [D167](../decisions/167-corners-beyond-the-image-placed-by-hand.md), [D207](../decisions/207-the-eyes-corners-are-typical-until.md), [D241](../decisions/241-the-eyelids-scale-from-the-iriss.md)

**On the rendered eyes** (the model placed where the truth puts the globe, an iris 260 px across,
medians; their lids aren't exactly this shape):

| | On the model, the typical corners | Corners placed at the truth |
|---|---|---|
| Inner corner, from the truth | 6 px, fixed | 0 |
| Outer corner | 6 px, fixed | 0 |
| Upper lid at the pupil's column | 2.1 px | 2.4 px |
| Lower lid | 3.8 px | 3.5 px |
| Each lid's elevation (upper, lower) | +1.2°, −1.0° | +1.1°, −0.7° |

The typical corners are the rendered eyes' own directions, so on them they're off only by the
sphere (13.5 mm, the rendered lids' 13.8): the table says the lids are right through the corners,
not how far a real eye's corners are from the typical ones.

**On the sample videos,** with eye models (the globe fitted by the iris, 8.8.4; the corners by eye)
in `sample-videos/JorgeEyeModels.json` (made again by the hidden test `[.sample-eye-models]`;
measured with the globes from the glints): the upper lid found in 100 and 98.6 % of
frames, the lower in 100 and 99.8 %; median frame-to-frame change 0.21 and 0.30 px; 20 and 13 moves
over 10 px (the free arches: 24.9). The lower lids are straighter than they are when the eye looks
far aside (about 10 px off). [D165](../decisions/165-sample-videos-eye-models-placed-by-claude.md)

**Open:** a lid out of the picture (a window cut inside the iris) can be put on the iris's texture or
the pupil's edge: until skin has shown it isn't looked for, but once it has (the lid seen before,
or a reflection passing for skin), its level stands; telling a band that shows no skin from one
that does, frame by frame, isn't robust; the lower lid hugs the cornea's bulge under the pupil,
which one arch between far corners can't follow; how far real eyes' corners are from the typical
ones (moved by hand); the lookahead (24.4).

## 25. Names

**Status:** decided 2026-11-29
([D545](../decisions/545-every-id-has-three-parts-who-family-what.md), which lists every name),
built in steps ([#115](https://github.com/ocular-motor-lab/OpenIris2/issues/115)). **Built:** the
families and their registry (25.1), every output's and every component's ID (25.2), the settings'
addresses (25.4), the calibrations' names (25.5), sources as components (25.6), the check, its
nine points (25.7), and what a stable component promises, with the components and the two
outputs promoted for 0.2 (25.8). A calibration is one component, as it was (25.5). **Not built:**
the event types' definitions (25.8). Each part below says which it is.

Outputs, components and settings are named by one model, so that a name can be checked and what is
promised ([interfaces.md](../interfaces.md)) holds together.

### 25.1 Families

**A family is a function of the tracker:** measuring the pupil (`pupil`), finding where it is
(`pupil_approx`), finding the lights' reflections (`glints`), where the head is (`head`), where the
eyes look (`gaze`), delivering the cameras' frames (`cameras`). It is what a component does, not
what it gives: a component gives outputs of any family.

- **Declared once, as data:** a record in a registry with its name, what it does in words, and the
  settings its members share (25.4). The core declares its own, a table (`core_families()`,
  `families.hpp`); a plugin declares the ones it adds in its body, before the components that are
  in them (`declare_family`: `saccades` and `blinks` by `events`). A family declared
  twice is the same record, or the second module is refused, the reason naming both.
  `components.describe` lists them (`families`: the name, what it does, what declared it, the
  shared settings).
- **Every component and every output belongs to exactly one.** A family may have only outputs
  (`image`, `target`), and members of several kinds: `head` has stages, a fit, measures, two models
  and, with sensors ([9.2](#92-sensors-are-sources-draft)), sources. An output's family is the
  second part of its ID, and a plugin's output may be in a family of the core's (`sam/head/skin`,
  `omlab/gaze/look_at`, `mediapipe/face/detection`).
- **Not a class.** A kind is a class and a registry ([18.1](#181-the-words)); every concrete class
  derives straight from its kind's base class.

### 25.2 The form of an ID

| | Form | The core's | A plugin's |
|---|---|---|---|
| **Output** (data) | `<library>/<family>/<what>`, with slashes | `oi/pupil/center` | `smoothing/gaze` |
| **Component** (code) | `<who>.<family>.<method>`, with dots | `oi.pupil.centroid` | `smoothing.gaze.smooth` |

- **Slashes are data, dots are code and settings:** a name says which it is, and no component ID
  is an output ID (an output's has no dot, a component's no slash).
- **An output's library** says who defines it ([3.4](#34-ids-and-names)): `oi`, a plugin, or a
  library several plugins share (`mediapipe`, compiled into the core and no plugin's). A family's
  one output in a library may stop at two parts (`oi/glints`, `oi/p4`). Every part is lowercase
  letters, digits and underscores. A definition's file is at its ID's path
  (`docs/outputs/oi/eye/model.json`, `plugins/smoothing/outputs/smoothing/gaze.json`), and its C++
  type is named from the ID after the library (`out::EyeModel`, `out::smoothing::Gaze`).
- **The pictures are a family,** `image`: the eye's (`oi/image/eye`), a camera's whole frame by
  what it sees (`oi/image/face`, `oi/image/scene`, `oi/image/retina`), the colors
  (`oi/image/color`). The eyes' regions in a whole frame are in the family that finds the eyes
  (`oi/eyes/regions`), and a model is in the family it serves (`oi/eye/model`, `oi/head/model`,
  `oi/head/reference`, `oi/torsion/reference`, `oi/gaze/regression_model`): no family `model`.
- **A component registers with its family and its method, and the engine composes the ID,** putting
  first the name of what registers it: `oi` for the core, else the plugin
  (`StageRegistry::instance().add({"pupil", "centroid", …})` is `oi.pupil.centroid`). No component
  says its own ID: the registry tells it to each one it makes (`Component::id()`). Every part is
  lowercase letters, digits and underscores. IDs are unique across kinds: a profile's steps are one
  namespace ([18.8](#188-files-names-and-commands)). A second copy of a step is `oi.glints.blob-2`.
- **A plugin's own component of a family may stop at two parts,** as an output may, when a method
  would only repeat the plugin: `spinnaker.cameras`, `varjo.cameras`. A plugin has at most one
  such in a family; another stands beside it with three parts. The core names every method. (The
  two-part ones of today are the plugins' sources, 25.6: `spinnaker.cameras`, `varjo.cameras`,
  `omlab.cameras`.)
- **What kind of output an ID names** (a measure, a model, an image, a region) is its
  definition's `kind`, never its ID: nothing reads a kind from a prefix or a spelling. The engine
  asks the definition (`OutputDef::kind`), the app the definitions the engine describes
  (`outputs.describe`), and the generator makes every kind's type the same way. *Not built:* the
  event types, which have no definitions yet ([3.9](#39-events)): the app still tells an event by
  the start of its type's name (`event/`).
- **A plugin's name starts everything it declares:** its components, their settings and the
  outputs of its own library. It may not be a family's name (25.3).

### 25.3 Names made from an ID

A name made from an ID leaves the core's `oi` out and keeps a plugin's name: a column
(`left_pupil_center_x`, `left_p4_predicted_position_x`,
[18.8](#188-files-names-and-commands)), the suffix of the columns of a second step that gives an
output (`…__glints_blob_2` for the step `oi.glints.blob-2`) and a setting's address (25.4). So the
core's names are the short ones, and **no plugin is named like a family**:
`pipeline.glints.blob.blur` can only be the core's.

### 25.4 Settings addresses

- **A component's own settings:** `<area>.<ID>.<name>`, the area being its kind's (`pipeline` for
  the stages, `calibration` for the fits, `analysis`, `source`): `pipeline.pupil.centroid.angles`,
  `pipeline.p4.blob.edge_margin`, `source.cameras.webcam.camera0.exposure`. A second copy of a
  step has its own (`pipeline.glints.blob-2.blur`). One function makes it (`settings_address`). A
  plugin's two-part source has its settings right under its plugin and family
  (`source.spinnaker.cameras.camera0.serial`), which is where the address of a three-part one beside
  it would begin (25.7 says what the check asks of that).
- **A family's shared settings:** `<area>.<family>.<name>`, declared by the family's record, one
  value for every method: `pipeline.pupil.threshold`. They are what the subject's eye looks like to
  this camera, set once and kept when the method changes. A component of another family may read
  them (`oi.pupil_approx.blob` reads the pupil's).
- **A kind's standards** ([8.15](#815-the-rig-is-settings-sources-deliver-frames-draft)) are the
  third thing shared: one declaration, a value in each component, under its address.
- **Nothing else:** a component declares no setting outside its own address but a family's shared
  one, and no setting's address is the start of another's. A step is declared once, on
  settings of its own, when it registers: one that declares anything else is refused then (25.7). A
  source is checked each time its settings are declared, and refused then (25.6).

### 25.5 A calibration is one component

*As built.* A calibration is one component of the kind calibration, in the family of what it does
(`gaze`, `head`). It has two parts:

- **Its procedures and its fit,** which show the targets and make its models. It is what
  `calibration.start` names.
- **Its every-frame part** (`apply()`), which reads the models and gives the calibrated data. The
  engine runs every calibration's after the eye steps ([18.4](#184-the-order-steps-run-in)). A
  calibration may have none: `oi.head.reference_fit` makes a model that `oi.head.sensor` reads.

Its settings are all under `calibration.`, at its ID, those its every-frame part reads included
(`follow_head`). A model is data that any step may read, so another reader of a calibration's
model is a step of its own, and several steps may read one model.
[D553](../decisions/553-a-calibration-is-one-component-the-split-is-dropped.md)

The core has two gaze calibrations, and a profile uses one: the eye model (`oi.gaze.eye_model`)
and the regression (`oi.gaze.regression`, [8.6](#86-one-regression-for-gaze),
[D552](../decisions/552-the-regression-stays-in-the-core-an-alternative-to-the-eye-model.md)).

**Each is named by its method,** as every other component is (*built*):

| Calibration | ID | Its settings | Its model |
|---|---|---|---|
| The eye model's | `oi.gaze.eye_model` | `calibration.gaze.eye_model.*` | `oi/eye/model` (and `oi/head/model`, `oi/torsion/reference`) |
| The regression on the pupil, and a glint | `oi.gaze.regression` | `calibration.gaze.regression.*` | `oi/gaze/regression_model` |
| Gaze from the iris's shape (the `sam` plugin) | `sam.gaze.iris` | `calibration.sam.gaze.iris.*` | `sam/gaze/iris_model` |
| SaccadeJS's regression on the network's embedding (the `webcam` plugin) | `webcam.gaze.embedding` | `calibration.webcam.gaze.embedding.*` | `oi/gaze/embedding_model` |
| The head's reference | `oi.head.reference_fit` | none | `oi/head/reference` |

`oi.head.reference_fit` is a fit and nothing else, and its name says so. A profile and a calibration
record made before the names (profile version 5, record version 8) are refused, and nothing is
converted (25.8).

### 25.6 Sources

*Built* ([#115](https://github.com/ocular-motor-lab/OpenIris2/issues/115), its third step).

A source is a component with a family: what it measures. Every source of today is in `cameras`;
a head tracker is in `head` (`varjo.head`, [9.2](#92-sensors-are-sources-draft): how a device
splits into streams is open there, and the names do not depend on it).

| | ID | Its settings |
|---|---|---|
| The basic synthetic eyes | `oi.cameras.synthetic` | `source.cameras.synthetic.*` |
| The realistic synthetic eyes | `oi.cameras.rendered` | `source.cameras.rendered.*` |
| The sample videos, as live cameras | `oi.cameras.samples` | `source.cameras.samples.frame_rate` |
| Videos in place of the cameras | `oi.cameras.video` | none |
| A recording | `oi.cameras.recording` | none |
| A webcam | `oi.cameras.webcam` | `source.cameras.webcam.*` |
| The latency test's simulated camera | `oi.cameras.latency` | none |
| Teledyne cameras (the `spinnaker` plugin) | `spinnaker.cameras` | `source.spinnaker.cameras.*` |
| A Varjo headset (the `varjo` plugin) | `varjo.cameras` | `source.varjo.cameras.*` |
| An OMLab Mobile recording (the `omlab` plugin): a file reader, and the source it opens | `omlab.cameras` | none |
| An EyeLink 3's or an EyeLink Glasses' eye images (the `eyelink` plugin): a file reader each, and the source it opens | `eyelink.cameras.eyelink3`, `eyelink.cameras.glasses` | `frame_rate`, only for a folder with no times |

- **Registered like any component:** with its family and its method in `SourceRegistry`, the core's
  (`register_builtin_sources`) and a plugin's alike, the engine composing the ID
  ([25.2](#252-the-form-of-an-id)). A file reader ([SPEC 16.8](SPEC.md#168-files-a-plugin-reads))
  registers the same way in `FileReaderRegistry`, and the source it opens has the reader's ID.
  Both are of the kind `source`, and an ID is taken across every kind.
- **Told its ID:** no source says its own (`FrameSource` has no `name()`). The registry tells it to
  each one it makes (`SourceRegistry::create`), and a source made another way is told the ID it is
  registered under before it is used (`tell`): the one a file reader opens, the latency test's, a
  tool's or a test's own made with its parameters. `tell` refuses an ID the registry has not, and a
  source that was told none is refused when its settings are declared.
- **Its settings follow its ID:** under `source.<its ID without oi>.` ([25.4](#254-settings-addresses),
  `FrameSource::settings_prefix()`), the standards of its cameras
  ([8.15](#815-the-rig-is-settings-sources-deliver-frames-draft)) and its own. A source writes no
  path of its own: it makes each from its address.
- **Checked when it is made, not when it registers:** a step is made from nothing, so its
  registry declares it once on settings of its own. A source is made from a profile's source object
  or from a file, which a registration has not, so it is checked as soon as the engine has it
  (`check_source_settings`: by `make_source`, for a file opened to play, and for an object given to
  `use_source`), before anything of the setup changes: declared on settings of its own, which it
  keeps, and refused if it was told no ID or declares a setting that is neither under its address
  nor a family's shared one (25.7). `declare_source_settings` checks again before it declares on the
  engine's settings. `components.describe` gives such a source with why it is refused (`problem`)
  and none of its settings, and describes the others.
- **In `components.describe`,** kind `source`, with its family and method like any component, the
  file readers beside the sources. A source that can be made without a person's files says its
  settings and what it gives: its cameras' images as it says each camera sees, and its own outputs.
  Each also says `files` (its source object names files), `reader`, `devices` (it lists its
  devices), `camera_type` (a profile starts from it, and `source.set` chooses it), `source_object`
  (what its source object holds besides its type), `min_cameras` and `max_cameras`. In the interface inventory ([interfaces.md](../interfaces.md)) each is a
  component, `changing`.
- **One command chooses a source,** `source.set {"type": "<ID>", …}`, given what a profile's
  `source` object holds, and one lists a source's devices, `source.devices {"type": "<ID>"}`.
  `source.set` refuses a source whose object names a person's files (videos, a recording:
  `playback.videos` and `playback.open` open those, on the engine's computer only), a file reader's
  ID, and a source that only its tool makes (the latency test's).
- **A source object holds its type and what the type says it reads** (`SourceInfo::object_keys`:
  the sample videos' `files` and `frame_rate`, the videos' `files` and `loop`, a recording's
  `folder` and `loop`; the others their type alone). What else a source has are its settings (a
  webcam's device and size). **A key that is not one of them** is refused by `source.set`, where it
  was just written, with the keys the object holds; a profile that has one loads, keeps the key as
  it was given (so saving it loses nothing a later build wrote) and lists it among what it says
  when it loads: rule 1 of [interfaces.md](../interfaces.md), a profile with a key this build does
  not know loads with a warning.
- **The step ID of the source in use stays `source`** ([9.1](#91-a-sources-own-outputs)); its
  `component` is the source's ID.
- **What plays in place of the cameras** is named by its source's ID (`playback`'s `kind`, and
  `derived_from`'s in the sidecar of a session made from a file): `oi.cameras.video`,
  `oi.cameras.recording`, or a file reader's (`omlab.cameras`). It is `status`'s `source` while the
  file plays; `playback` being there says that a file stands in for the profile's cameras.

### 25.7 The check

The engine refuses at registration, and one test holds for every build, that:

1. a component ID has three parts, the first what registered it, the second a declared family (a
   plugin's may have two, one at most for each family);
2. an output ID is `<library>/<family>` or `<library>/<family>/<what>`, the family declared;
3. no two components share an ID, and no component ID is an output ID;
4. every setting a component declares is under its own address or is a family's shared setting;
5. no setting's address is the start of another's (the eye's suffix apart);
6. no plugin, and no area's own setting, is named like a family;
7. a family declared twice is one record;
8. a setting named like a standard of its component's kind is declared from it
   ([8.15](#815-the-rig-is-settings-sources-deliver-frames-draft));
9. a component marked stable requires only stable outputs
   ([D546](../decisions/546-a-stable-component-promises-its-stable-outputs-and-no-new-need.md), 25.8):
   what it can use when it is there is not asked. A procedure marked stable is a stable component's,
   each input it lists is an output there is, and each it needs is stable.

It does not check that a component's outputs are in its family: they need not be.
`components.describe` lists the families of what each component gives (`gives_families`).

*Built:* the nine points (`tests/test_names.cpp`), for the sources as for the steps: a source's
ID (points 1 and 3), its settings (4, 5, 6) and its cameras' standards (8); no source is marked
stable, so point 9 is the steps'. When
something registers, the registry refuses a component whose name or settings do not follow them,
and one that is marked stable, or has a procedure marked stable, and does not follow point 9
(`promise_problems`)
(`register_component`, `families.hpp`; a source's settings are checked each time they are declared,
`declare_source_settings`, 25.6), the family registry a family declared as another record
or named like a plugin, the output catalog an output whose ID has not the form or whose family
nobody declared (`output_id_problem`; `OutputCatalog::add` and `intern`, and the core's own when
the catalog is made), and the loader a plugin named like a family or like the core (`oi`, `core`).
The form alone is also refused when the build generates a definition's type
(`openiris_outputs_gen`), and point 3's second half follows from the forms: an output's ID has
slashes and no dot. A module's own outputs are checked for their form before its body and registered
after it, where it declares its families ([18.10](#1810-output-definitions-load-with-their-module)). A module refused this way has
the components it had registered taken out, its sources and file readers among them, and the families it declared forgotten (its
output definitions stay, as for any module whose registration fails), and its
reason says what is wrong and names both sides.

**A two-part ID and one beside it.** A plugin's only component of a family may have two parts, and
another of that family stands beside it with three (`register_component`: the same two parts again
are the same ID, refused as taken). The first one's address is then where the second's begins
(`source.spinnaker.cameras.` and `source.spinnaker.cameras.x.`). The check says of that what point
5 says and no more: no setting's address is the start of another's, so the first has no setting
named `x`.

**A definition read back from data is checked for its form only** (a recording's, a calibration
record's, a remote engine's layout): its family was declared by the build that made the data, in a
plugin that may not be loaded where it is read, and the data must read without it
([18.10](#1810-output-definitions-load-with-their-module)).

### 25.8 Not built, and open

*Built:* the calibrations' names (25.5). *Built with the sources* (25.6, and the list in
[D545](../decisions/545-every-id-has-three-parts-who-family-what.md), *Settled when sources were built*): what plays in
place of the cameras is named by its source's ID; the rendered eyes' optics have `optics_blur`, so a
setting named `blur` is a whole number of pixels in every component
([8.15](#815-the-rig-is-settings-sources-deliver-frames-draft)); `engine.describe` lists every
source, by `id`.
*With the build so far:* a profile is version 6 and a calibration record version 9 (a profile of version 5 and a record of version 8 named the gaze calibrations, their settings and the regression's model another way; a profile of version 4 its source and the source's settings); one made
before names outputs, components or settings another way and is refused, nothing is converted
([D63](../decisions/063-no-backward-compatibility.md)). A recording's version did not rise
([interfaces.md](../interfaces.md): its text files' keys and the stable outputs' columns did not
change; the columns of the renamed outputs, none of them stable, did). A session recorded before
does not open all the same: its calibration record is of the earlier version.
*Built* ([#115](https://github.com/ocular-motor-lab/OpenIris2/issues/115), its fifth part):
**what a stable component promises** ([interfaces.md](../interfaces.md),
[D546](../decisions/546-a-stable-component-promises-its-stable-outputs-and-no-new-need.md)). Its
ID, kind and family; each stable output it gives, a list that grows as outputs are promoted; and
that it will never require an input it does not require now. So it may require only stable outputs,
and the mark is refused otherwise (25.7, point 9). What it reads when it is there is not promised,
and neither are its settings: a component's mark (`Declarations::mark`) is the component's alone,
and a setting is promised by its own address. In the promised facts a stable component has
`provides` for each stable output it gives and `requires` for each input it requires, and the test
of those facts reads `requires` the other way from every other fact: the engine may come to have
fewer than are recorded, never more.

**Stable for 0.2** are three stages, `oi.pupil.centroid`, `oi.glints.blob` and `oi.torsion.iris`,
and the core's two gaze calibrations, `oi.gaze.eye_model` and `oi.gaze.regression`
([interfaces.md](../interfaces.md) has the table of what each gives and requires).

- **A calibration promises as a stage does:** what the component requires (`oi/pupil/center`, for
  both) and what its every-frame part gives that is stable. Its models are drafts and have no fact.
- **And some of its procedures, each by a mark of its own** (`Declarations::mark_procedure`): the
  procedure's ID under its calibration, and that it will never need an input it does not need now.
  Marking a calibration marks no procedure. Stable are `grid` and `one_point` of each of the two;
  the eye model's `by_hand` and `movements` are changing (*From eye movements* needs
  `oi/pupil/ellipse`, which is not stable, and would be refused the mark). A procedure names its
  inputs by ID, so each one a stable procedure lists is looked up, among the component's own inputs
  and the outputs registered, and one that is no output is refused.
- **The marks are each calibration's own.** The eye model's calibration marks itself and its
  procedures, with P4 in the pipeline or not (P4 is an optional input). The regression's are set by its own class (`GazePupil`, through
  `declare_promise`), not by the base class it shares with SaccadeJS's (`webcam.gaze.embedding`).
  Every plugin's calibration, and each of its procedures, is changing.
- **The regression gives both eyes' outputs through the code it shares with the eye model's
  calibration** ([20.3](#203-who-gives-what)): the conjugate angles and point on a frame where
  every eye it has a fit for is measured, the vergence where both eyes are; their torsion is never
  measured, a regression having none.

With them, two outputs
([D548](../decisions/548-an-estimator-is-a-whole-frame-stage-the-regression-moves-to-the-webcam-plugin.md),
points 4 and 5):

- **`oi/torsion/angle`** has one field, its angle. The ring of iris `oi.torsion.iris` reads and the
  wedges it fits (`inner`, `outer`, `wedges`, `wedge_size`) are an output of their own,
  `oi/torsion/rings`, which that step gives on the frames where it measures the torsion and which
  stays changing: it is how this one method shows itself, and another torsion method need not give
  it.
- **`oi/image/eye`** is one eye's luminance image, its depth what its source gives. It is 8 bits
  from every source today; the definition says so and does not promise it.

A recording's version did not rise with them: no stable output's column changed. The columns of
torsion's rings, which a recording has only when its record list names their output by its ID, are
named from `oi/torsion/rings` (`left_torsion_rings_inner_1_x`; `left_torsion_angle_inner_1_x`
before), and a recording that keeps everything has a status column for the new output. Neither the
profile's nor the calibration record's version rose: no ID in them changed. A calibration run made
before keeps `oi/torsion/angle` as it was defined then, which the engine notes when the record is
checked, as for any input whose definition changed since
([8.7](#87-the-calibration-record)). *Built:* the eye model's every-frame part also
gives the point on the screen ([8.5](#85-the-basic-sets)).
**[open]** The event types, which have no definitions yet ([3.9](#39-events)) and take this form
when they do; devices and streams
([9.2](#92-sensors-are-sources-draft)), decided with the Varjo milestone.
