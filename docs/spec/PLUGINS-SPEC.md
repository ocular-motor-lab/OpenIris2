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

---

## 1. Goals

- **Simple cases stay simple.** One camera per eye and a pupil tracker must look and feel like
  that, to users and to plugin authors. Complex setups (a webcam that finds the face first,
  several cameras per eye) add pieces; they don't make the simple pieces harder.
- **Extending OpenIris 2 shouldn't mean editing the core.** A new stage (iris, torsion, DPI, an ML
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
as one that measures it (`head.fixed`, a head-fixed setup's head, in place of `head.sensor`,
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
  measure is a **named list of fields**, each with a name, a type and units (`dpi/p4`: `p4`, a
  point in px, and its `size`); each becomes a column of the recording, or goes to its shapes file
  ([SPEC 15.3](SPEC.md#153-data-files)). Each has a **status** (`good`, `no_pupil`, `blink`,
  `held`… [SPEC 10.7](SPEC.md#107-status-and-quality)) and, when the component can tell, a
  **quality** (0–1).
- **Every measure is available on every frame.** A stage that doesn't update a measure on some
  frames ([6.3](#63-rates-are-internal)) repeats its last value marked **`held`**, with the frame
  it came from, so analysis can tell a repeated value from a new one; the files write it as the
  status `held`. *Not built:* no stage holds a value; one that doesn't run on a frame leaves its
  outputs `not_measured`.

### 3.2 Images

- **The cameras' images,** the source's step's outputs: `image` from a camera on an eye,
  `frame/face` (`frame/scene`, `frame/retina`) from one that sees more, and `color` beside them
  from a camera that gives it, kept only while a step reads it ([SPEC 8.1](SPEC.md#81-pixels-and-color)).
  A face step gives the eye regions (`views`) and the eye images cut along them (`image`). A step
  requires or can use them as any input (`require<out::Image>()`, `can_use<out::Color>()`),
  connected to what provides them (18.3), and gets them from its context: an eye step its view's
  `EyeImage`, a region of the frame (no copy, [4.1](#41-views)), a frame-set step the frame set.
  They live **for one frame**, never in the sample. A step that needs color, on cameras that give
  only gray, has an input nothing provides; one that reads ahead can't read an image
  ([23.3](#233-the-direction)).
- *Not built:* images a step gives later steps (a mask, edges), computed once and shared; showing
  them live in a Debug tab ([15](#15-open-questions), question 7). Debug-only images, computed
  only while someone watches, at **no cost when nobody looks**, are built (2026-11-21,
  [10](#10-what-every-component-can-declare)).
- **Draft (2026-11-18, the PI: *"We need to add image as a possible input output between steps,
  not just sources"*):** an image is an input and an output like any other (3.3's rule for models):
  a step provides one (its definition's kind `image`, with its pixel type and size), and later
  steps of the same frame require or can use it, connected to it (18.3). The cameras' source
  provides the cameras' (`image`, `frame/face`…, `color`: the color kept only when a step is
  connected to it, as now), so `uses` goes, and `samples` with it (every sample has its times).
  **No copies** for consistency's sake: a camera's image stays a view of its frame (`EyeImage`); a
  step's has room kept with the view's steps (or the frame set's, for a frame-set step), sized
  when tracking starts, never allocated per frame. One frame long, never in the sample or the
  recording; a step that reads ahead can't read one. The first: `torsion.iris`'s iris pattern,
  internal to its computation now, for its reference later (8.5.1). The eye's regions stay as they
  are for now (the PI: *"Eye regions is a mess … I don't want just create something that would
  create extra copies just to be consistent"*; [8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)).
- **As built (2026-11-19): (b).** An image a step gives is a `StepImage` (width × height numbers,
  NaN where nothing was seen, `flags`, a status): `v.write(ImageOut)` hands the step this frame's
  buffer, which each view keeps from frame to frame (`StepImages`), and `v.get(ImageIn)` an earlier
  step's. A procedure whose component reads an image gets each frame's with the frame, by reference: the
  live thread hands the frame's images to it, the analysis thread keeps those of the frames it
  collects (`TaggedSample::images`, read with `image(in, view)`) and lets the others go. A view
  whose last image is still held takes another from its pool (`StepImagePool`), so nothing is copied
  and nothing allocated once the pool holds what a procedure keeps (the PI: *"Pooled, held"*). Only
  procedures with targets get images (not a whole file's teaching). `torsion.iris` samples its
  pattern straight into `oi/torsion/iris_pattern`; its kept patterns and `Models::complete` go.
  Since 2026-11-22 no procedure reads a step's image: the torsion reference keeps the camera's crop
  ([8.5.1](#851-torsion-from-the-iris-pattern)), a run holds the cameras' images of the frames it
  asks for ([8.1.1](#811-calibration-runs)), and `TaggedSample::images` went.
- **Built in three parts** (2026-11-19, the PI: *"Go for part 3"*): (a) the images and regions
  declared and connected as outputs, `uses`, `gives` and `samples` gone; (b) an image a step gives,
  `torsion.iris`'s iris pattern, which `torsion.reference` reads, so the `Models::complete`
  exception goes; (c) the sinks connected as steps' inputs are (3.8).
- **As built (2026-11-19): (a).** The definitions' kinds `image` and `region` are types like the
  others (`out::Image`, `out::Color`, `out::FrameFace`, `out::Views`; `OutputKind`, no fields, never
  in the sample): `provide` gives an `ImageOut`, `require` and `can_use` an `ImageIn`. The core
  declares the cameras' images as the source's step's outputs (`camera_images()`: as each camera
  sees, `rig.camera<N>.sees`), so every source is a step; `source.describe`
  gives them as the cameras see now, before tracking starts declares them again. `eyes.mediapipe`
  provides `views` and `image`, `eyes.saccadejs` `views`; `face.mediapipe` and `eyes.saccadejs`
  require `frame/face`, `iris.mediapipe` `views`, the eye steps `image`, `iris.sam` can use `color`.
  `Declarations::uses` and `gives` go, with `samples` and `targets` (no definition: every sample
  has its times; the procedures' targets are their own). The checks read the inputs: the source
  keeps color when a step reads it, and a step that reads ahead can't read an image or a region.
  The Data pipeline's lines from the cameras' box follow the connections too (an eye image a face
  step cuts isn't the camera's). Eye steps still read their view's image from the context
  (`ViewContext::image`); reading an image through its handle comes with (b).

### 3.3 Models

- **Slow state, fitted from many frames, now and then,** by a calibration's procedure
  ([8.1](#81-collect-fit-apply)): a calibration, a 3D eye model, the torsion reference, a head
  tracker's pose at rest.
- **A model is an output and an input, as a measure is** (the PI, 2026-11-18: *"it should be only
  inputs and outputs"*). The step that fits it provides it; the steps that read it require it or
  can use it, with the same calls (`provide`, `require`, `can_use`) and a generated type
  (`out::ModelEye`); the definition's `kind` says where it lives. A reader is connected to the step
  that fits it as any input is ([18.3](#183-connections)), even one that runs later: a model is
  fitted on frames before. This is how feedback works without loops.
- **One step in a profile fits each model:** two would replace each other's, so the load refuses
  it; and what a step fits isn't also an input of its own. Steps reach models only through their
  handles (`Models`), and write only those they fit.
- **Kept by the core, not in the sample:** the last of each, by ID. A new model applies from the
  next frame on, as a settings change does ([SPEC 13.4](SPEC.md#134-applying-and-logging-changes)),
  and is logged. A step reads the one in effect when it runs, even if nothing in the profile fits
  it now. The iris width a calibration uses is the eye model's in effect, else the typical width
  set ([8.13](#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)). Analysis components get no models.
- **The rig is not a model** (2026-11-24): the cameras' lenses and poses, the lights and the screen are
  settings (`rig.*`), and the settings' snapshot holds them decoded (`SettingsSnapshot::rig()`, 8.9,
  [8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)); there is no model of
  them to keep in step, to clear or to save (the calibration record's runs keep the settings).
  `calibration.list` says whether every camera is known and where the rig came from, under `rig`.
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
  with OpenIris 2, `dpi/p4` with the DPI plugin. The prefix names **where the definition lives, not
  who produces it**; only the core defines `oi/` outputs. **IDs describe the output, not the
  component:** two stages that provide `oi/pupil/center` are interchangeable, and each input is
  connected to one of them ([18](#18-steps-and-connections)).
- **An ID means one fixed list of fields:** changed fields, new ID. A **hash** of the fields
  catches a definition changed without one: the same ID with another hash refuses the module that
  brings it ([18.10](#1810-output-definitions-load-with-their-module)). A recording keeps each
  recorded output's definition, the step that made each column and each plugin module's version.

### 3.5 Small outputs: facets

**Outputs are small and specific.** The pupil is several **facets**, each with its own ID:
`oi/pupil/center`, `oi/pupil/size`, `oi/pupil/contour`, `oi/pupil/ellipse`.

- **Consumers require exactly what they use; producers provide what they compute**
  (`pupil.centroid` all four, an ML segmenter perhaps only a contour), never fields filled with NaN.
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
(`dpi/p4`…) are read only by components that require them. Otherwise they're like any output: recorded
when a step makes them and the record list names them
([3.8](#38-consumers-recording-streams-remote-clients)), drawn through the marks steps declare.
Whether core outputs should always be columns, `NaN` when nothing produces them, is **[open]**
([SPEC 23.1](SPEC.md#231-in-this-specification), question 9). *Not built:* a converter from the old
OpenIris's data to them.

| Family | Facets (field types: [3.7](#37-geometry-types)) |
|---|---|
| `oi/pupil` | `center` (point), `size` (area, diameter), `contour` (radial), `ellipse`; `oi/pupil_approx`: a first pass's `center`, `size` |
| `oi/glints` | one output: a list of glints, each with a position, a size, its light and its Purkinje image |
| `oi/eyelids` | `opening` (each lid at the pupil's column), `outline` (polygon), `landmarks` (corners, lid extremes), `profile` (no step gives it yet) |
| `oi/iris` | `center`, `size` (diameter), `ellipse`, `contour` (radial; no step gives it yet) |
| `oi/torsion`, `oi/eye` | `angle` (raw, in the image); `center` (the eye's center of rotation in the image) |
| `oi/head` | `orientation`, `position`, `slip`, `tracker_pose`, `camera_pose` |
| `oi/gaze` | per eye `angles`, `eye_orientation`, `direction`, `screen_point`, `world`; both eyes `conjugate_angles`, `conjugate_screen_point`, `vergence`, `reference` ([20](#20-gaze-each-eye-both-together-and-vergence)) |
| others | `oi/face/detection`, `oi/face/landmarks`, `oi/eyes/embedding`, `oi/target`, the models (`oi/model/…`) |

### 3.7 Geometry types

Fields can have a **geometry type**. Each has a fixed recorded form, so the recorder stores any
output made of them without code from the step, and the overlay marks a step declares
([10](#10-what-every-component-can-declare)) draw them.

| Type | Examples | Recorded as | Drawn by the mark |
|---|---|---|---|
| `point` | pupil center, a glint | `_x`, `_y` columns | `cross` or `spot` |
| `ellipse` | iris, a pupil ellipse | center, full axes, angle (5 columns) | `ellipse` |
| `radial` (N angles) | pupil or iris contour | N radii around a center, NaN where unseen (shapes file) | `contour` |
| `profile` (N columns) | eyelid shape | N heights at fixed columns, NaN where unseen (shapes file) | — |
| `polygon` (up to N points) | eyelid outline, face landmarks | points and a count (shapes file) | `outline` or `line` |

Plain types complete the list: `number`, `label`, `vector3`, `quaternion`, `euler` (three angles in
a declared sequence, such as Fick `ZYX`), `list` (up to a maximum number of items, such as glints)
and `vector` (up to N numbers, in the shapes file: a network's embedding,
[16.3](#163-feature-outputs)). The full table is in [outputs/README.md](../outputs/README.md).

### 3.8 Consumers: recording, streams, remote clients

Anything that takes outputs without producing outputs for other components is a **consumer**: the
recording, remote clients' sample streams, shared memory and the Lab Streaming Layer (LSL) bridge,
the Monitor. **Consumers choose what they take from the same catalog of outputs, by the same
IDs**, the way a component declares its inputs.

**The recording** takes the profile's `record` list of output IDs, with wildcards
(`"record": {"outputs": ["oi/pupil/*", "oi/glints"]}`; `["*"]` when it says nothing); the command
`recording.outputs` sets it for the next recording.

- **Only what's produced** (decided 2026-11-08): outputs on the list **and made by a step of the
  profile** have columns, named from their IDs (`left_pupil_center_x`,
  [file-formats.md](../file-formats.md#samples-_samplestsv)), with a status column and, when the
  definition says what quality means, a quality column; the others are absent, not NaN. The sidecar
  lists each column's output, field and step. *Not built:* a message for a listed output that
  nothing produces.
- **Where each kind goes:** measure fields to the samples file; geometry and vectors to the shapes
  file (`recording.shapes`); events to the log (and so the session's copy of it); the models in effect at the start to the
  sidecar, each change to the log as an event.
- **Always kept,** whatever the list: frame timing, events and commands, settings changes, the
  models and every calibration run. The camera videos can be turned off (`recording.raw_video`);
  the session then can't be re-tracked offline.
- **Recording chooses what is kept, not what is computed:** an output nobody takes is computed and
  dropped.

**Remote clients** choose with `outputs` in `remote.subscribe` (TCP) and `remote.udp`, by default
`oi/pupil/center`, `oi/pupil/size`, `oi/gaze/angles` and `oi/head/orientation`; a sample is one flat
JSON object keyed like the samples file's columns. Shared memory gives that default set (*not
built:* choosing its outputs), and the LSL bridge reads it, a channel per field. **Each consumer
gets each sample as soon as every output it chose is there** ([3.10](#310-at-run-time-the-sample)).

**Draft (2026-11-19, the PI):** a consumer's inputs are connected as a step's are ([18.3](#183-connections)),
so one rule covers what a step and a sink read (*"for sinks. I think they should use the input/output
structure"*); the Data pipeline still draws the sinks apart, as now: a box each listing what it
takes, with no lines (*"We don't need arrows for them"*). Not built: with part 3 of the inputs and
outputs ([3.2](#32-images)).

### 3.9 Events

**Events record that something happened:** a saccade started, a blink ended, a calibration target
appeared. Unlike measures, they're **sparse**, and they have **two times,** both on the host clock:
when it happened (a saccade's onset, dated back by how long before the deciding sample it was on
the camera's clock) and when it was decided, once the detector was sure. The difference is the
detection latency, which matters for gaze-contingent experiments. Its frame number is the sample
that decided it. A component declares its events by name (`emits("event/saccade_start")`); their
fields are free JSON (`data`), kept all the way. *Not built:* event definitions in
[docs/outputs](../outputs/README.md), and spans as a start and an end sharing an ID.

**Events are not inputs.** They go only to consumers: the recording's events file, `_events.tsv`
(`happened_time`, `type`, `data`), for the types the record list has; remote clients (pushed live, for
saccade-contingent stimuli), LSL markers (stamped when it happened) and the Monitor's traces. They are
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
plugin's own library (`dpi/…`) is its `outputs/` folder. A model's type has no members: the core
keeps the model as JSON. The JSON files stay the one source.

```cpp
eye_model_ = d.can_use<out::ModelEye>(…);           // declare(): inputs, a model and a measure,
approx_ = d.can_use<out::PupilApproxCenter>(…);
center_ = d.provide<out::PupilCenter>(…);           // and an output (pupil.centroid)
const auto a = v.get(approx_);                      // process(): through the handles
v.set(center_, {.center = {x, y}}, status, quality);
```

**The layout,** made when the profile loads and passes the check ([5](#5-requirements-and-checks)),
gives each output instance of each step that provides it a **slot** in one block of memory per
frame. How many instances follows from the definition's `scope`: per **view** (raw
measures in a camera's image), per **eye** (gaze) or per **frame** set (head); a component writes the
instances it's responsible for, whatever its own scope ([4.2](#42-scopes)). A slot holds a status,
`held`, its producer, a quality and the frame it was measured on, then the fields; lists and
shapes take the room their definition gives (a `capacity`, the size in use set by a setting such as
the glints' `max_count`). Each frame starts empty: every slot `not_measured`, its fields NaN.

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
those outputs `skipped`.

**Consumers read through the layout's field table:** every output instance's fields, with name,
type, units and position. One writer makes the samples file's columns, the shapes and remote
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
  finds the eyes on every frame. The last one wins. The webcam: `face.mediapipe` finds the face,
  `eyes.mediapipe` gives each eye's region, level with its corners, and `iris.mediapipe` (per view)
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
  them, measures and models alike ([3.3](#33-models)): `pupil.centroid` bounds the largest pupil by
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
  *"torsion.iris needs oi/pupil/center: no step in the profile provides it"*. The profile loads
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

| Item | Example: `pupil.centroid` | Example: `face.mediapipe` |
|---|---|---|
| Scope | one view | frame set |
| Uses | `image` (luminance, any camera) | `frame/face` |
| Requires / can use | can use `oi/pupil_approx/center` and `size` (else its own first pass), `oi/model/eye` | — |
| Provides | `oi/pupil/center`, `size`, `ellipse`, `contour` | `oi/face/detection`, `oi/face/landmarks`, `oi/head/camera_pose` |
| Settings | threshold, smoothing (blur), smallest radius (per eye)… | the minimum score, the field of view |
| Overlay marks | the pupil contour, the center | the face's outline and score, where the mesh searched |

A step that works better in color can use `color` (`iris.sam`: `can_use<out::Color>()`); one that
can't work without requires it. *Not built:* traces declared by a step.

### 6.3 Rates are internal

The core doesn't schedule stages at different rates. A stage that is too slow for every frame (a
torsion or ML stage, face detection on a large frame) decides by itself when to work, and on the
other frames repeats its measures as `held` ([3.1](#31-measures)); offline it can work on every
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

**Saccades read gaze** (decided 2026-11-11, the PI): `saccades.velocity` (the `events` plugin)
requires **the gaze of both eyes together** (`oi/gaze/conjugate_angles`,
[20](#20-gaze-each-eye-both-together-and-vergence)), always, not the pupil's center in pixels
nor each eye's gaze (the PI: "saccades should always use the binocular gaze"). Its threshold is in
deg/s, its amplitudes and peak speeds in degrees, its events for both eyes (`"eye": "both"`). Every
gaze calibration gives that gaze, from one target on
([8.8](#88-one-target-and-a-model-from-the-start)); until then there are no saccades. So the
SaccadeJS profile names `saccades.velocity` alone (it has no pupil for blinks), and the latency
test, with no gaze calibration, names no analysis. **The threshold is 30°/s by default** (the PI),
the common value for real eyes; the synthetic eyes' smooth movement reaches about 70°/s, so their
tests set 100°/s.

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
(`sample_time`: a camera's clock; the host's without one), so the subject's seconds count however
fast the frames are processed; the source's simulated subject is shown it (`FrameSource::subject()`,
[8.12](#812-the-eyes-places-parallax-and-the-head): the synthetic and rendered eyes and the simulated
headset look at it, from their newest frame's time on), and an event is emitted per target, so a stimulus
program can follow. Calibrated gaze goes to `oi/gaze/angles` and both eyes' outputs
([20](#20-gaze-each-eye-both-together-and-vergence)). The commands:
`calibration.list/set/start/stop/status/placing/place/fixations/files/load/check/refit`,
`models.list/reset`.

The calibrations: in the core `gaze.eye_model` (the 3D eye model, which also sets torsion's
reference), `gaze.pupil` and `head.reference`; `gaze.dpi` (the `dpi` plugin), `gaze.embedding` (`webcam`) and `gaze.iris`
(`sam`, [16.6](#166-a-segmentation-network-for-videos)). *Not built:* presenters other than
the app's window (8.3), validation ([UI-SPEC 11](UI-SPEC.md#11-open-questions)), fit steps shared
between components (8.1), `oi/model/viewing` and the screen projection (8.5). Details are still open
([15](#15-open-questions)).

### 8.1 Collect, fit, apply

A calibration is a procedure that runs now and then, not on every frame:

1. **Collect.** For a period, samples are **tagged** with what is known about them: "looking at
   the target at (+10°, 0°)", "straight ahead", or, placed by hand, what was placed
   ([8.8.1](#881-the-eye-model-placed-by-hand)); on a file whose targets aren't known, each
   fixation's target typed in afterwards ([8.8.3](#883-n-targets-on-a-files-fixations)). They're saved with the calibration,
   recording or not, so it can be fitted again offline ([8.7](#87-the-calibration-record)).
2. **Fit.** Off the live thread, **fit steps** turn tagged samples into models: a **reference**
   (zero), averaging a stretch where the truth is zero (the head at rest, the torsion reference
   image), or a **model fit**, a regression over targets or geometry (the 3D eye model).
3. **Apply.** At the end of the pipeline, every frame, cheap: raw measures plus the models in
   effect give calibrated measures (`oi/gaze/*`).

**Blended** calibrations are several fit steps run on one collection. A calibration may
join another's procedure (`Calibration::joins`): when the run ends well, the core runs its fit
on the same frames and adds its models to the run's. `head.reference` joins any `one_point`, so a
gaze calibration's one target also sets a head tracker's rest ([8.11](#811-frames-and-references),
decision 4). *Not built:* fit steps building on each other's models (eye model → kappa → gaze) in
dependency order, and fit steps shared between components; a grid's center target doesn't set a
separate zero.

#### 8.1.1 Calibration runs

(2026-11-22; the PI: *"calibrations in general, are parallel threads that run temporarily. They
should be very similar to a tracking pipeline … just in parallel"*; *"this has to be a complexity
reducing change"*; *"dont call it procedure call it calibration or calibration procedure"*.) A
procedure that starts makes a **run** (`CalibrationRun`, `calibration_run.hpp`):
`Calibration::run(info, options, core)` returns it, by default the library's run for what the
procedure declares (`library_run`); the 3D eye model makes its own for *Calibrate by hand* and *From
eye movements*. The core has one path for every run, where it had a mode for each kind of procedure
(targets, the held frame, teaching over a file, fixations on a file, one target over a stretch, the
next frame, refining), each with its own collecting, status and ending:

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
  core fits as before: `Calibration::fit` on the tagged samples, the joins, the file, the models, the
  event; one way to fit, also when fitting again from a file. A command that ends the collecting
  (`calibration.place`) answers once fitted, whichever thread took what it collected. A run may outlast tracking
  (`outlasts_tracking`: a file that ended, *From eye movements* finishing on what it has).
- **The library's runs** (`calibration_runs.cpp`): at targets (settle, collect, each sample
  tagged); on a file, the next frame (1 target), one target over a stretch
  ([SPEC 16.9](SPEC.md#169-reprocessing-what-plays-from-the-playback-bar)), a grid on the subject's
  fixations ([8.8.3](#883-n-targets-on-a-files-fixations)), and teaching over the whole file (every
  n-th frame, 12,000 at most).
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
| `oi/model/eye` | per eye: the eye's place in the image, its shape (the pupil's distance from the center of rotation, the cornea's center and radius), the camera seen from the eye, kappa, the iris width it was made with | `gaze.eye_model`, `gaze.dpi` |
| `oi/model/head` | the head model: per eye its center of rotation in the rig as found, and the head those give (8.14) | `gaze.eye_model`, `gaze.dpi` |
| `oi/model/head_reference` | a head tracker's heading and position at rest | `head.reference` |
| `oi/model/torsion_reference` | per eye: the iris at zero torsion, one frame's crop and its pattern read through the eye model | `gaze.eye_model`, with the eye model (8.5.1) |
| `oi/model/gaze_pupil`, `oi/model/gaze_embedding` | a regression's maps (8.6) | `gaze.pupil`, `gaze.embedding` |
| `sam/model/gaze_iris` | per eye: the iris straight ahead, the pixel size | `gaze.iris` |

*Not built:* `oi/model/viewing`, what the subject looks at (nothing known, a screen, a head-fixed
display or a scene camera) and its geometry; the screen is the settings `rig.screen.*`
(`monitor`, `distance`, `width`).

### 8.3 Targets and presenters

Most calibrations are **behavioral, with N targets**. The **protocol** (which targets, in what
order, how long, when a target is accepted) is separate from the **presenter** that shows them:

- **The tracking computer:** a full-screen OpenIris window on `rig.screen.monitor`.
- **A remote interface:** the same window, on the computer of an interface connected over the
  remote API ([ENGINE-SPEC 5.11](ENGINE-SPEC.md#511-calibration-targets-three-places)).
- **A separate program** (a stimulus program). Either OpenIris leads ("show target k at (x, y)",
  the client replies when it's on screen, so the tags have the right timing) or the client leads
  ("target at (x, y) now"), and reports its display geometry (`oi/model/viewing`).
- **None:** for references only ("look straight ahead", or a button press).

The engine times each target itself: settling, then collecting, each a fixed time, and nothing
comes back from the window. A stimulus program can follow `calibration.status` and the target
events. *Not built:* presenters registering, a reply when a target is on screen, targets the client
leads, a client's display geometry, *None* (every procedure shows a target), and a target accepted
on a stable fixation. The messages are question 1 of [15](#15-open-questions).

**Where a target is drawn:** a target is the Fick angles of the line of sight to it, as gaze is
([SPEC 9.3](SPEC.md#93-rotations)). On a flat screen square to straight ahead at distance d, it's
where that line meets the screen: x = d·tan H, y = d·tan V / cos H (`fick_to_screen`). So a target
toward a corner sits a little higher or lower than one straight above or below (5.7 mm at (15°, 15°)
and 600 mm). The regressions' screen point and the gaze shown on the calibration screen use the
same. The PI chose Fick over angles symmetric in horizontal and vertical: "sometimes there is no
screen … I think fick is easier to document".

### 8.4 Component roles

| Role | Inputs | Outputs |
|---|---|---|
| **Protocol** | the presenter, accepted-fixation measures | tagged samples |
| **Fit step** | tagged samples, models | models |
| **Apply stage** | measures, models | calibrated measures |

All of it runs through commands, so the Calibrate tab, a remote stimulus program and offline
re-fitting are equal clients. One calibration has all three roles (8.1).

### 8.5 The basic sets

Three sets of components cover most labs (agreed 2026-11-09). They differ in how they find the eye and
the head and in what the subject looks at, and share the eye model:

| Step | Infrared, head fixed | Webcam (MediaPipe) | Head-mounted and VR |
|---|---|---|---|
| Frame set | — | `face.mediapipe`, `eyes.mediapipe` | — (*not built:* a scene camera) |
| Head | `head.fixed` | `head.sensor`, from the face | none needed; `head.sensor` from the headset, with `head.reference` |
| Eye | `pupil.centroid.approx`, `glints.blob` (optional), `pupil.centroid` (with its ellipse) | `iris.mediapipe` (the iris as the pupil) | as infrared, glints recommended (they follow slippage) |
| Scale at the eye | the subject's iris width ([8.13](#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)) over its width in the image when a step gives it, else the rig's | from the iris (*not built*) | as infrared |
| Torsion | `torsion.iris` (its reference from the eye model's procedures) | — (the image is too small) | `torsion.iris` |
| Gaze | the 3D eye model | the same (its profile uses `gaze.pupil` for now) | the same, following slippage |
| Where gaze lands | the screen projection (*not built*) | the same | a display's or scene camera's projection, or none (*not built*) |

**The head** comes from the setup's one head step, before the eyes
([8.12](#812-the-eyes-places-parallax-and-the-head) part 4, decision 17): `head.fixed` (a chin
rest or bite bar: where the rig puts the head, as the eye model's calibration found it) or
`head.sensor` (a tracker's pose through its rest, `oi/model/head_reference`; or the face's through the rig's
camera). Nothing about the head is fitted.

**The eye model** (`gaze.eye_model`, `eye_model.hpp`): per eye, its shape (`EyeShape`): the pupil
turns on a sphere around the center of rotation (the entrance pupil's distance, the eye's size),
the cornea is a second sphere along the axis (its center's offset and its radius). The model holds
its own defaults, Le Grand's 10.4, 5.7 and 7.8 mm, in one place: every step reads the shape from
the model, the default's before a calibration, and what a calibration doesn't measure follows the
eye's size in proportion (`scaled_to`; the cornea's apex, offset plus radius, is where the lids'
sphere starts). The PI: *"everything should come from the eye model. And it is the model itself
that should have default values, not everywhere in the code"*; and of the cornea, *"isn't that
fitted too? when p1 is available?"*: the first glint (P1) shows the cornea's center, so a grid with
glints fits the cornea's offset in the eye in 3D, the glints at its targets by the law of
reflection (8.5.3, `eye_glint`). The cornea's radius follows the size: two lights' glints would
measure it (*not built*). Kappa, between the pupil's axis and the line of sight (5° nasal by
default), is a turn fixed in the eye: the eye is turned as Listing's law says for its line of sight,
then by its own torsion about it, and kappa takes its line of sight to its pupil's axis in every
position (`eye_orientation()`, `kappa_turn()`; back from the pupil's axis, `line_of_sight()`, exactly
in a few iterations). Kappa as an offset of the Fick angles, as it was until 2026-11-19, put gaze up
to 0.8° off at 30° up and torsion 0.4° (the PI: *"Yes, start with kappa"*, *"Listing's law"*). The eye is
in 3D, fixed in the head, seen through the rig's camera exactly ([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens)):
its pupil through the camera's pinhole, the camera moving around it as the head and the slip move
it. With `use_glints` it reads the pupil-to-glint vector, the glint the nearest light's reflection
on the cornea, which follows the camera moving on the head. Every frame it gives the eye's orientation in the head frame
(`oi/gaze/eye_orientation`, `oi/gaze/direction`, `oi/gaze/angles`): one orientation, built from the
pupil's axis and the measured torsion in the camera's frame and turned into the head's (8.5.1),
gaze and the Fick torsion read from it; without torsion, Listing's law's in the head's frame.
With the cameras on a measured head it gives gaze in the world (`oi/gaze/world`); with
`follow_head` (on by default) each model moves with its globe as the head step and the slip say.
Its procedures:

- **One target** (`one_point`, the default): the default eye gives roughly right gaze from the
  start; one look at the center places each eye's center (its depth with its prior, moved by the
  iris's width when that clearly disagrees), keeping what a grid fitted (so it re-zeroes after the
  camera moved). Enough for many tasks, and the only calibration some setups can do.
- **A grid** (`grid`, 3 × 3 by default, at least 5 targets seen): the eye's center, its size, kappa
  and, with glints, the cornea, each with its prior (8.5.3; the camera's pose stays the rig's). Its
  error at the targets is the model's own, and what the model leaves stays its error: no
  polynomial on it (the PI, 2026-11-21: deleted; on the rendered eyes, a ±10° grid, it had taken
  the error at the targets from 0.13° to 0.11° linear and 0.08° quadratic, and made it worse
  everywhere else: between the targets 0.21° → 0.25° and 0.31°, beyond them to 20° 0.23° → 0.31°
  and 0.44°). An empirical stage with a physical reason (the pupil's size, say) would be a step of
  its own, chosen and labelled.
- **By hand**, with no target ([8.8.1](#881-the-eye-model-placed-by-hand)).

**Targets are angles,** in the head frame, from the point between the eyes; each eye's fit uses its
own direction to them at `rig.screen.distance` (parallax, 8.12). *Not built:* targets
placed from `oi/model/viewing` (a screen and the head's pose, so a webcam's subject may move; a
display's or scene camera's geometry; or angles directly: a laser grid), and **the screen
projection**, an apply stage in the profile only when there is a screen: from each eye's direction,
its globe, the head's pose and the screen's geometry, where each line of sight meets the screen
(`oi/gaze/screen_point`, mm and pixels); likewise a display's or a scene camera's. Gaze in angles
never depends on them. The regressions write their screen point themselves (8.6).

**Torsion** needs the eye model: the iris pattern turns with the eye, but its image is also
distorted by the eye's rotation and the camera's projection, which the model undoes
([8.5.1](#851-torsion-from-the-iris-pattern)).

**Head-mounted and VR** uses the infrared set's eye stages. The cameras move with the head, so the
eye in the head frame is the result; the head in the world (walking, VR) comes from the headset
through `head.sensor` (Varjo's source gives it, [9.1](#91-a-sources-own-outputs),
[VARJO-SPEC](VARJO-SPEC.md)), and the headset slipping is followed from the glints (`head.slip`, the slip
estimator, 8.12). Headsets that give only their own gaze come in through a source that outputs
measures ([9](#9-frame-sources)). *Not built:* the head from an IMU ([15](#15-open-questions)); the
globe refitted slowly from the pupil's ellipses; a VR display (`oi/model/viewing` from the
application) or a scene camera (whose projection needs how far the subject looks); targets the
application leads, with gaze sent back fast for rendering, or markers seen by a scene camera.

#### 8.5.1 Torsion from the iris pattern

`torsion.iris` (per view) measures torsion from the iris pattern against a reference. The method
grew from OpenIris's (Otero-Millan et al., 2015: the iris unwrapped around the pupil, corrected with
the eye model, cross-correlated with a reference), written fresh from this description rather than
ported: the old code is AGPL, Johns Hopkins' and UC Berkeley's, and OpenIris 2's license is still
open ([SPEC 21](SPEC.md#21-compatibility-and-code)). On the ray-traced eyes, a median error of 0.02°
(95 % within 0.04°) with the eyes moving ±15°; 0.05° (0.21°) up to 30° off the camera's axis; 0.07°
(0.22°) with the lids over the iris; read through the cornea (2026-11-21), 0.05° (0.35°) with the
lids, the goggles slipped 2 mm and rolled 2° 0.07° (0.16°), rolled 8° the camera's 0.05° (0.14°);
on the iris's tissue (below, the same day), 0.05° (0.29°) with the lids, the rest the same.
On the demo videos (a head roll, cameras still), through their eye models fitted by the iris
(8.8.4) on the iris's tissue, the two eyes agree within 0.27° (robust SD), both measured in 95 % of
the frames with the reference 1 target takes over the steadiest look (2026-11-22, the video's frame
220 for both eyes; 97 % with the reference *Set torsion reference* took there, each eye's frame with
the most iris seen times the pupil's roundness) (0.25 to 0.29° with other reference frames for the fit, or on the full-quality
recordings; through the eye models fitted on the earlier rings, 0.29° and 96 %; on rings at a fixed
share of the iris's radius, 0.27° and 95 %; with the globes placed from the glints, a light assumed
at the camera, 62 %; read in the image, until 2026-11-21, 0.59° and 87 %).
**Only with an eye model** (the PI, 2026-11-21): torsion is the eye's rotation about its line of
sight, which only an eye model says where it is; read in the image, the angle also holds Listing's
law's own torsion and the camera's view. Without one, `oi/torsion/angle` isn't measured; the
reference is set with the eye model, by its procedures (below).

- **The pattern, every frame:** the iris on rings around the pupil (`rings`, 8) every degree
  (`step`), each ring the mean of circles across its band (up to 8), so every pixel of the band
  counts (`IrisPattern`). **On the iris's tissue** (2026-11-21; the PI: the whole iris, the pupil's
  edge to the limbus, and how it stretches with the pupil): from 15 % to 70 % of the way from the
  pupil's edge to the iris's root, Daugman's rubber sheet (1993), so a ring stays on the same tissue
  whatever the pupil's size. The pupil's edge is `oi/pupil/ellipse`'s longest half-axis, which the
  oblique view doesn't shorten (from its area, the band slid along the tissue as the eye turned: the
  lids' 95th percentile 0.39°, the demo's 0.31°); without it, no torsion. Both ends on the real
  iris's plane: the pupil's half-axis through the model's magnification, and toward the limbus (half
  the model's iris width, 8.13) through the same magnification: a fixed place on the tissue near
  the iris's root, which no image shows, the band chosen against it (the PI, 2026-11-22: *"The root
  is not visible ... Should just use limbus?"*, and *"limbus, same tissue"*). Le Grand's root (where
  his iris's plane meets his posterior cornea, 5.51 mm, 6 % farther out), tried that day, put the
  band where the lids and lashes cover more: the demo both eyes measured 94.1 % against 95.4 % (its
  eye models fitted again; the same each run), with the lids over the iris a 95th percentile of 0.51°
  against 0.41 to 0.48° (that test gives one or the other run to run, by the frames it gets), the
  rest the same. Compared with the pupil's size from its area: on the ray-traced eyes,
  whose pupils change size, a median of 0.020°
  against 0.029° on rings at a fixed share of the iris's radius (from 1.25 pupil radii to 85 % of its
  radius), and with the pupil more than 1 mm off the reference's 0.020 to 0.026° against 0.046°. On
  the demo videos, whose pupils barely change (0.92 to 1.06 of the reference's), a peak correlation
  of 0.63 either way, and the eyes agree within 0.29° against 0.27°. Reaching nearer both edges
  (2 % to 98 %) matched worse (0.57): the pupil's edge moves with every error in its size, and the
  limbus, the lids and lashes cover the outer iris. The sheet is linear: the iris stretches more near
  the pupil than near its root, which neither the demo (its pupil barely changes) nor the ray-traced
  eyes (drawn with the linear sheet) can test. Through the eye model
  (fitted on the pupil, where the globe is now), the samples lie on the real iris's plane in the
  eye's own frame, the eye turned as Listing's law says for its pupil's axis (kappa fixed in it),
  seen through its cornea (2026-11-21; `eye_optics.cpp`): one refracting surface, the cornea's
  sphere with the keratometric index 1.3375, the pupil's axis where the camera's ray bent by it meets
  the real pupil, and the real pupil's plane where the cornea shows it at the entrance pupil looking
  straight on (9.84 mm from the center for Le Grand's 10.4, magnified 1.13: no new number), where
  each ring shows worked out on a grid of radii and angles and interpolated between. So the eye's
  rotation, the oblique view and the cornea's bending are undone (the iris's distortion a simple
  cornea predicts, once and twice around, 1.7° at 30° on goggles, is no longer left to the wedges): the torsion is the eye's own, its
  deviation from Listing's law about the line of sight (the turn found about the pupil's axis,
  carried to the line of sight exactly), written in the image's sense as `oi/torsion/angle` is
  defined, the iris as wide as the model was made with (8.13). **It is the
  camera's:** the model is there to undo the distortion, not for the eye's pose (the PI,
  2026-11-19: *"for distortion purposes, not for 3d pose determination"*). The model is placed
  where the eye is now (the head, the slip), so the image is sampled where the iris is, but the
  Fick angles are read in the camera's frame: the head's as it stood against the camera at the
  calibration (the eye's axes turned back by `GlobeInView::camera_turn`, how the camera has turned
  in the head's frame since). The eye's torsion in the head is `oi/gaze/eye_orientation`'s third
  angle: `gaze.eye_model`'s every-frame step builds the eye's orientation in the camera's frame
  (its line of sight turned back there, and the torsion), turns it by the same rotation into the
  head's, and reads the Fick angles there (`torsion_in_head()`): exact for any gaze and any turn
  (the PI: *"Yes, make it exact"*), where subtracting the camera's roll is off by up to a degree or
  more for a large roll and the eye far from the axis it turned about. On the rendered goggles
  slipped 2 mm and rolled 2°: a median error of 0.17° (95 % within 0.24°); rolled 8°, the eyes up
  to 40° off center: the camera's 0.07° (0.48°), the head's 0.33° (0.71°), most of it what
  `head.slip` makes of the roll (about 7.65° of 8°).
- **Masked:** outside the image, glints (their radius plus 2 px), lashes (dark), each ring's
  outliers (the lids: beyond 3.5 robust deviations). **Filtered:** each ring minus its moving average
  over 30°, divided by its spread (median absolute value) and clipped at 1.5: without the clip a few
  strong edges (a lid, a lash, a reflection) outvote the faint texture (on the demo videos the frames
  failed went from 44 % to 12 %).
- **Torsion:** first the whole iris, the shift within `max_torsion` (±25°, the PI 2026-11-19: *"It is
  possible to have more torsion"*; it was 15°; the camera's torsion, so it covers the head's roll
  before a camera on the world too) that best matches the
  reference by normalized cross-correlation; quality, its peak (0 to 1); `failed` below
  `min_quality` (0.3), under 30 % of the samples valid, or the peak at an end of the range;
  `not_measured` without a reference. Then 12 wedges of 30°, each one's peak within 6° of the whole
  iris's: a window, not a limit on torsion. A wedge is a twelfth of the pattern, so its own
  correlation has spurious peaks far off; near the whole iris's peak is where its share of the
  distortion (a degree or two) can put it. A wedge's shift is the torsion plus a distortion smooth around the iris (once around from
  the pupil off the iris's center, twice from the oblique view and the cornea) plus its own errors. A
  robust fit of s(θ) = τ + a₁ cos θ + b₁ sin θ + a₂ cos 2θ + b₂ sin 2θ gives τ: each wedge weighed by
  its peak's height times sharpness, the harmonics held near zero (a ridge, 0.1) where the wedges
  can't tell them from τ, wedges beyond 1.5° weighed down (Huber); repeated once with each peak
  sought near the fit. Too few wedges: the whole iris's shift. **The distortion terms stay,
  reported** (`IrisPattern::distortion()`, deg): with the cornea modeled, they are what the eye model
  doesn't account for, not a correction in its place. On the ray-traced eyes about 0.05°, and fitting
  them or not changes nothing; on the demo videos, through their eye models fitted on these rings
  (8.8.4) and against their reference's frames, a median size of 0.61° once around and 0.40° twice
  around in the left eye, 0.38° and 0.32° in the right (through the eye models fitted on the earlier
  rings, 0.56° and 0.40°), and dropping them makes the eyes agree worse. Once around is this frame's
  rings' center against the reference's, relative to the iris (a pupil off the iris's center alike in
  every frame doesn't show: the reference has it too). The left demo eye's is steady, and it is the
  reference frame's own: against references from frames 190 to 200 it is about −0.5° (horizontal),
  shrinking through the steady look (about −0.2° from 230 to 240), and from anywhere else in the
  recording it falls to the frames' own noise, a median size of about 0.3 to 0.4°. About 0.02 mm on the iris, a fraction of a pixel: a
  reference from one frame carries its pupil center's error into every frame's once-around term,
  fitted out of the torsion but not out of the whole iris's correlation. It draws nothing on the eye:
  the eye model's grids turn with the torsion (the PI, 2026-11-21: *"the red torsion line can go. The
  cornea and sclera already shows the torsion quite well"*); the ring and the wedges' weights are in
  the output ([10](#10-what-every-component-can-declare)).
  Its **debug images** (10, in debug mode, the PI: *"a debug image to see the undistorted iris"*):
  the iris now in gray (each ring's gray levels as read, before filtering: `IrisPattern::read`'s
  `gray`, drawn from its darkest to its brightest), the iris now as compared (the filtered
  pattern) and the reference's pattern, rings × angles in the iris's true proportions at the
  band's middle, so torsion is a sideways shift between the last two and what the eye model
  misses is features that don't line up the same way all around.
- **The reference** (`oi/model/torsion_reference`, per eye; 2026-11-22, the PI: *"the torsion
  reference image should be part of the eye model"*, kept as torsion's own model, *"it can have it's
  own memory"*): one frame's iris, its raw crop (a square 1.3 iris radii across: `image`, its `roi`
  and `pixels`) with the pupil and the glints' masks, and its pattern read on it through the eye
  model fitted with it, so the step needn't read it again (the PI: *"keep both, the raw frame and
  the iris pattern"*). **The 3D eye model's procedures set it**, with the eye model, each from its
  own frame (the PI: *"all of them should set the torsion reference, they probably have a good way
  of doing it"*): *Calibrate by hand*, the frame held; *From eye movements*, its reference moment;
  a grid, the frame at the center target where both pupils are steadiest and roundest
  (`steadiest_at_center`); *Drift correction* the same, but only when none is in effect or its
  switch says so (*Also set the torsion reference*, `calibration.gaze.eye_model.torsion_with_one_target`,
  off; shown on and locked while none is in effect: the PI, *"Checked by default when there is no
  torsion reference. Unchecked when there is one already"*; off, the reference in effect stays, and a
  1 target is the drift check). Its `by` and `fitted_at` are the eye model's. *Set torsion
  reference* (`torsion.reference`) is gone. The torsion step measures against the stored pattern
  while the eye model it was read through is in effect (the same `fitted_at` and `by`, rings and
  step); otherwise it reads the crop again through the eye model in effect, once, kept in its own
  memory. **A limit:** torsion is zero at the reference's moment, while a grid's kappa is fitted at
  the targets' mean torsion; where the two differ, gaze turns kappa by the difference. With the
  rendered eye's torsion swinging ±2° through the grid, gaze after the head moved is 0.50° off
  (median, each frame's worse eye) against 0.42° with no torsion measured; with its torsion held
  while calibrated, 0.33° (the pupil-to-glint vector 0.08°, against 0.29°): tests/test_slip.cpp.
  Fitting kappa at the reference's torsion would remove it (open). Its model holds the crop and
  the pattern, in the model. The *Demo video* profile loads the videos' eye models, then 1 target
  (`JorgeEyeModels.json`, then `JorgeOneTarget.json`, made by the tests tagged `[.sample-eye-models]`
  and `[.demo-calibration]`): frames 190 to 240, the steadiest look, the subject looking at the
  center throughout (one target over a stretch of a file, [SPEC 16.9](SPEC.md#169-reprocessing-what-plays-from-the-playback-bar)),
  the switch on, so torsion is measured from the first frame.
- **Cost:** up to 8 × 360 × 8 samples and 51 shifts a frame and view (±25° at 1°); about 0.15 ms on
  the demo videos measured with 31 (±15°): the correlation's share grows by about two thirds. Through
  the cornea, a read of the rendered eyes' iris (larger in the image) takes 0.77 ms against 0.43 ms
  straight.

**Compression costs torsion:** each eye's frame-to-frame noise is 0.15° on uncompressed
recordings, 0.19° at CRF 12, 0.27° at CRF 18 (OpenIris 2's MP4 default,
[SPEC 15.4](SPEC.md#154-video)), 0.42° with B-frames; `.oivid` and FFV1 are lossless. Against
OpenIris 1's method on the same recordings it jitters half as much while fixating, and its eyes
agree twice as well.

**Open questions:** the iris's stretch with the pupil beyond the linear sheet, on recordings whose
pupil changes size; a reference from more than one frame, so that no one frame's pupil center is in
every frame's once-around term; the wedges' jitter on a soft iris; torsion from a pupil–glint model; the lids from the eyelids step
([24](#24-infrared-eyelids-the-first-step-that-reads-over-time)).

#### 8.5.2 Raw torsion and torsion in 3D

**Status:** decided 2026-11-16 (decisions 1 and 2), revised 2026-11-21; built. The 2026-11-16 draft
had the raw angle read in the image, with or without an eye model, the model turning it into the
torsion in 3D; the PI, 2026-11-21, on finding the eye model counting Listing's law's torsion twice
for a reference read in the image: torsion only with an eye model (8.5.1). So:

- **Raw torsion** (`torsion.iris`, `oi/torsion/angle`): the iris read on the eye through the eye
  model, the eye's own twist beyond Listing's law about its line of sight, in the camera's frame, in
  the image's sense. Not measured without an eye model.
- **Torsion in 3D** (`gaze.eye_model`, `oi/gaze/eye_orientation`): the eye's orientation in the
  head, Listing's law for its line of sight and the raw torsion, its third angle the torsion.

**Decisions** (the PI, 2026-11-16):

1. **Separate panels in Monitor** (built 2026-11-21): *Torsion*, a panel kind like *Gaze
   horizontal*: the torsion about the line of sight in degrees, each eye, from the eye orientation.
   The raw angle is a panel of its own (*Any measure*, `oi/torsion/angle`), named *Raw torsion*.
2. **A reference away from primary position is discounted by Listing's law** (the PI: *"Ideally we
   should try to get a reference near primary position, but we may not and if thats the case we
   discount it"*): read on the eye with Listing's law's turn undone, a reference's torsion is what
   Listing's law gives at its gaze by construction. *Not tested yet:* a reference taken looking 15°
   aside and up against the rendered eyes' truth.

**The cornea's distortion, from the eye model** (the PI, 2026-11-16: *"not sure if it would be
helpful to set the current eye model as a prior somehow"*): built 2026-11-21 more directly than the
draft's prior on the wedges, the iris read through the model's cornea (8.5.1), where it shows worked
out each frame on a grid, so the wedges' distortion once and twice around is what the model's
cornea doesn't account for, still held near zero. *Not built:* gaze's pupil through the cornea (the
model's pupil is the entrance pupil, straight through the pinhole: 0.24° off the true axis at 20°,
0.63° at 30° on goggles, for a simple cornea).

#### 8.5.3 The eye model in 3D, through the camera's lens

The PI, 2026-11-20: *"wouldn't it be better to just use intrinsic and extrinsic matrices?"*; on the
fits, *"I worry some parameters are not identifiable but maybe a way to deal with that is with
strong regularizations that may be tunable. Distance to the eyes should go with the typed in value
unless there is clear data contradicting"*, and *"for some parameters we have a very strong prior,
for others we have a flat prior"*. It replaces the eye model seen orthographically in the image (a
center in px, a gain, the camera's azimuth, elevation and roll as seen from the eye, a pixel size),
which moved in the image as the head moved: its center shifted, its camera's angles turned, its gain
scaled with the distance.

**The model, per eye** (`oi/model/eye`): the eye fixed in the head, the camera moving around it.
- **The eye:** its center of rotation (mm, the rig's frame, the head as the calibration found it);
  its shape (8.5: the pupil's distance, the cornea's center and radius); kappa (a turn fixed in the
  eye); turned as Listing's law says about the head's forward axis (primary position).
- **The camera, as the model has it:** the rig's camera (its pose and its lens, `Camera`,
  `geometry.hpp`) in the head's frame as the calibration found it, with what the calibration
  corrected: a by-hand zero's turn of its axis; the lens's center when the rig doesn't give the
  sensor's size.
- **Through it, exactly:** a line of sight gives the eye's orientation, its pupil's axis (kappa), the
  pupil (the entrance pupil, on its sphere) and where the camera's pinhole shows it; back, the
  camera's ray through the pupil seen meets the pupil's sphere, which gives the pupil's axis and the
  line of sight. The pupil seen through the cornea away from the axis isn't modelled: it stays in the
  model's error (about 0.1° to 0.2° on the rendered eyes within ±10°, 0.23° to 20°).
- **The pupil's size** (the PI, 2026-11-25: *"the pupil term should become part of the eye model as it can be considered a subject constant from that paper"*): the pupil's
  center shifts in the iris's plane as the pupil opens and closes (the pupil-size artefact, Hooge et al. 2021), **`PupilSizeTerm`** (`Eye3D::pupil_size`, `pupil_size` in the
  eye's record): by `(shift + slope · g) (d − reference)` mm in the eye's own frame (right and up as the subject sees; it turns with the eye), `d` the pupil's apparent diameter
  (mm, its pixels times the rig's size of one at the eye, moved with the head as `GlobeInView` says), `g` the pupil's axis off the direction to the camera (degrees along the
  camera's right and down: the paper's artefact falls with that angle, monotonically over −12° to 12° in all four participants). Six numbers per eye, linear in the pupil's
  size (the paper fits lines, over about 3 to 4.5 mm in its figures, and tests no higher order), zero at `reference_mm`, the median size of the calibration, so the eye's
  offsets are where they were at that size. Through the camera `eye_project(…, diameter_mm, …)` adds the shift to the pupil's point; back, `eye_pupil_axis(…, diameter_mm, …)` and
  `eye_pupil_without_size_term` take it off the pupil seen (a few rounds: it depends on the gaze). Gaze from the pupil, and the pupil of the pupil-to-glint vector, take it;
  P1 and P4 (DPI's signal) do not have it, nor does anything that reads the pupil only to look somewhere (the glint search, the eyelids, the overlay). **Fitted only when the run
  moved the pupil's size**: a calibration whose pupil's 5th to 95th percentile covered at least `kMinPupilRangeMm` (1 mm: the background varying, 8.4) gives each target as three
  observations, the medians of its frames with the smaller, middle and larger pupils (each a third of the target's weight, so the rest of the fit is as it was), and the six
  parameters join the joint fit with a ridge toward none (widths 0.1 mm per mm for the shift, the paper's biggest slope at the camera's axis of 0.67°/mm over about 10 mm of the
  pupil's distance; 0.005 mm per mm per degree for the slope); the record's `priors` say each one's value, spread and the data's share, and `fitted` lists `pupil_size` when the
  data gave more than half of the shift. A run at one size leaves the term out of the model, and the pupil's size is not used. A drift correction keeps it. The model's error at
  the targets is the targets' (each counts once). **Not yet:** the rendered eyes do not decenter the pupil, so only the model's own forward test and a grid on its synthetic
  eyes check it; real recordings with a varying background have not been fitted; the second stage's visible regression on what the model leaves is after it.
- **Every frame:** the camera where the head step and the slip put it in the head's frame (what
  `GlobeOf` already works out), the eye where it was: no adjustments in the image.
- **On the image** (the PI, 2026-11-21: *"Can the eye model gaze step add an overlay of the model on
  top of the eye image?"*): its overlay is the model itself, an **eye** mark ([10](#10-what-every-component-can-declare);
  the PI: *"a special new type of overlay that is a 3D model with pose … It is important enough"*;
  *"it is never data"*). Nothing of it is in the sample: the interface works it out where it draws
  the frame, from what's already there (`EyeModelOnImage`), the eye model in effect, placed as the
  head and the slip put it when the step follows them (`follow_head`: `GlobeOf` with the head and
  the slip read by name, `head_now`, as the step's own `place_eyes`), turned as
  `oi/gaze/eye_orientation` says (the gaze given, the measured torsion included), on the view its gaze is from (`eye_in_image`). It reads as the model's parts in 3D (the
  PI: *"the cornea spheres, the iris plane, and the globe sphere … not too crowded, but with some
  3D feeling"*; *"thinner lines without outlines and maybe more lines"*; *"just the part of the
  cornea that is outside of the sphere of the globe"*; *"we do need to display the iris ring, the
  intersection of the two spheres does not need a ring"*), in fine lines with no shadow, clipped to
  the image in the eye views (the PI: *"in the eyes view let's not draw outside the frame of the
  image"*):
  - the globe's sphere: its outline (where the camera's rays graze the sclera's sphere) and a
    grid fixed in the eye, meridians and parallels every 15° about the pupil's axis from the
    limbus back, where they face the camera, so it bends as the eye turns and turns with its
    torsion (`sphere_grid`);
  - the cornea: the same grid on its cap, its sphere's part outside the globe's, from its apex to
    the limbus, twice as sparse so each of its meridians goes on from every other one of the
    globe's, in dots (*"dots for cornea for sure"*); the limbus, where the two spheres meet, is the
    iris's edge (below);
  - the iris: its edge as it shows, the limbus, white to white (2026-11-22, the PI: *"The root is
    not visible, right? so in a way it doesn't matter for anything. Should just use limbus?"*):
    where the cornea meets the sclera, on the cornea's outer surface, so seen straight, the circle's
    exact ellipse through the camera (`limbus_in_image`), what a photo shows as the iris's edge, what
    the calibrations find and Calibrate by hand's circle matches (8.13). On the rendered eyes it is their limbus within 0.003 % in width and
    0.001 px at every gaze within ±20°. The arcs seen in a line, the rest in faint dots: the part the
    globe turns away from the camera (none until the eye is about 59° from it, the limbus 31° off the
    pupil's axis). Until 2026-11-22 the edge drawn was the one torsion reads toward, on the iris's
    plane through the cornea: it showed at 0.93 of the limbus (0.935 on the rendered eyes), so
    placing by hand to it made the globe 7 % too big (an [open] item here since 2026-11-21); no image
    shows that edge.

  - the pupil's axis, a line from the pupil (the model's entrance pupil) to the cornea's apex, both
    on it in 3D (the PI: *"the center of the pupil is always aligned with the tip of the cornea
    right? I wonder if it would look good to connect them"*): a point when the eye faces the
    camera, longer the more it turns away (the apex 3.1 mm in front of the pupil in the default
    eye).

  No center (the PI: *"let's not draw the cross for the center, not useful"*). Through a pinhole a
  circle in 3D shows exactly as an ellipse (`circle_in_image`), and a sphere's outline is such a
  circle (`sphere_in_image`). The iris costs about 20 µs per eye each time it's drawn (its
  refraction), only where an interface shows the eye. Where the drawn iris sits off the iris, the
  model is off: its place, its size, or the subject's iris width. Only on that view: another camera
  of the same eye shows none.
- **Glints** (with `use_glints`): the first glint is the nearest light's reflection on the cornea by
  the law of reflection (the rig's lights; none: a light at the camera), and gaze is the eye's
  orientation whose pupil and glint show the vector seen, solved each frame. The cornea is its
  sphere out to the limbus: a reflection whose normal is farther from the axis than the iris's edge
  (`cornea_cap_rad`: the eye's shape and its iris's width, 48.6° for the default eye) is none.

![The eye model: its parts and their numbers from above, and drawn over a rendered eye through the camera](../images/eye-model.svg)

*The eye model as built (2026-11-21), drawn by `openiris2-render --eye-model-figure docs/images/eye-model.svg`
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

**The fit: each parameter with a prior** (as built; revised below) (maximum a posteriori): a mean and a width; width 0 holds
it, no width leaves it to the data alone. The widths are settings
(`calibration.gaze.eye_model.prior.<name>`), so a setup can trust what it knows.

| Parameter | Prior | Width (default) |
|---|---|---|
| The eye's depth (forward) | where the rig says (its cameras' typed distances) | 2 mm: held unless the data clearly say otherwise |
| The eye's place across (left, up) | where the head model or a typical head has it | 10 mm |
| The eye's size (pupil distance) | 10.4 mm | 1 mm |
| The cornea's center | in proportion to the size | from the slip estimator's k when the glints show it (8.5) |
| Kappa | 5° nasal, 0 vertical | 2° |
| The camera's pose and lens | the rig's | held; a by-hand zero turns its axis; its center free when the rig doesn't give the sensor's size |

The data: the pupil at each target (0.25° each, in px at the eye's gain), and the iris's width in
the image when a step gives it, against the subject's iris width (8.13; its spread, 0.4 mm). **The
size and the depth trade off** wherever the camera is far: the image shows their ratio; the
perspective (the eye's depth against the camera's distance) and the iris's width tell them apart,
the more the nearer the camera. Each parameter's report: its value, its prior, its spread after the
fit, and how much of it the data gave (1 − the spread after over the spread before); `fitted` lists
those the data gave more than half of.

**The fit, revised (2026-11-24; built in part: *As built*, below).** The PI, on the six widths above: *"I think this is
ok to have as a statistical model, we do want prior means and tolerances. With the caveat that they
covary and not sure how to input that. Maybe everything should be scaled by the globe's size … one
free parameter of scale. Then a bunch of priors that are how much of a fraction of that scale you
are"*, then *"I think the ratios is the way to go. That captures the covariance cleanly"* and *"I think
eyeball radius is the scale. It's easy to understand"*. Two changes, and what they leave out.

**1. The eye as a scale and fractions of it.** Each prior is a mean and a width, as above (a normal near
its mean, Student's t's tail), but the eye's parts are in units of its radius `R`, so a bigger eye has
a bigger cornea and the covariance is in `R`, not in six independent widths in mm:

| Parameter (per eye) | Prior mean | Width |
|---|---|---|
| The eyeball's radius `R`, the scale (mm) | the population's: 11.8 mm for an adult human, half the axial length of 23.6 mm (not the 13.5 mm from the center of rotation to the apex) | a fraction of its mean |
| The pupil's distance from the center `B` | a fraction of `R` (0.80 for the human: 9.45 mm, the vertical reach) | a fraction of `R` |
| The cornea's center from `B` | a fraction of `R` (0.40: 4.7 mm) | a fraction of `R`; it moves only when the glints show it |
| The cornea's radius | a fraction of `R` (0.65: 7.8 mm) | held, as the cornea's share is now, until the glints measure it |
| Kappa, horizontal and vertical | 5° nasal, 0 (the population's) | degrees |
| The vertical-to-horizontal reach ratio `ρ` (below): how much smaller a turn up shows than the same turn aside | the population's (0.82, [docs/eye-population.md](../eye-population.md)) | 0.10, absolute: a ratio, so no fraction of `R` |

The image gives combinations (the pupil's distance from the center sets the gain: its pixels per
degree), and the fractions' widths split each between `R` and the fraction, so what the data can't
tell apart is decided by what the population says is likely, in one place. The iris isn't fitted
(the PI: *"No need to fit the iris yet … a recurrent topic that we may optimize in the future"*).

**The eye's two centers** (the PI: *"to look at targets 20 deg apart vertically the pupil apparent motion
will be typically less than moving horizontally … how can we have different centers?"*, then *"I
think we need that parameter, it is among the easiest to fit probably and one that will account for a
lot of error"*). The model until now is one sphere: the pupil is `center + pupil_distance × axis`,
so the same excursion in the image for the same angle up as aside (to the camera's perspective).
An eye turns about two axes, and they needn't meet: Fick's gimbal turns it about a vertical axis
fixed in the head (through `A`), then about a horizontal axis it carries (through `B`), `B` in front of `A`
by `d` along the line of sight at the primary position. With `B` the eye's center (what
`Eye3D::center` is now, the globe's) and `s` the pupil's distance from it:
- the pupil's position is `B(ψ) + s · axis`, with `B(ψ) = A + d · (cos ψ, sin ψ, 0)`, ψ the azimuth of the
  pupil's axis: **the whole eye, the globe and the cornea with the pupil, moves `d · sin ψ` sideways**
  as it turns aside (0.34 mm at 20° for 1 mm), and does not move for a turn up or down;
- the pupil's reach is `s + d` aside (its circle about `A`) and `s` up and down (its circle about
  `B`), so the **vertical-to-horizontal ratio** `s / (s + d)`: for `d` = 1 mm and `s` = 10.4 mm, 20° up
  is 3.56 mm of the pupil's motion and 20° aside 3.90 mm, 0.91 of it (the human's measured centers give about 0.82, 2 mm apart);
- `ρ` = 1 is today's model. **The parameter is the ratio** (the PI: *"the new parameter should be a ratio as
  well, how much smaller the ratio of vertical is with respect to horizontal"*), `ρ = s / (s + d)`: with no
  unit it needs no `R`, its prior is its own, and `d = s (1/ρ − 1)` follows (mm, shown read-only). A
  horizontal and a vertical gain existed before, typed in px/deg (the *Gaze (fixed gain)* calibration, gone
  2026-11-11) and as the regression's two maps; the 3D eye model had none.

**The whole body, from the start** (the PI: *"it would be better to think of a nice way to do the whole
body version first"*; and *"this implies that the center of the eye effectively translates a bit when
looking in one direction relative to the other"*: yes, the globe's center is a function of where the
eye looks, here sideways for a turn aside and not at all for a turn up or down).

- **The kinematics in one place.** `Eye3D::center` becomes `rest_center` (where the eye is in the head
  at the primary position: placement, the head model, the lids, the depth prior), and the eye's parts
  take their place from the gaze: `center_at(axis)` (the globe's center) and `on_axis(axis, mm)`
  (`center_at(axis) + mm × axis`: the pupil, the cornea's center and apex, the limbus). Renaming the field
  makes the compiler list the readers (about 55), each deciding whether its point is **attached to
  the eye** (it turns with the gaze: the pupil, the cornea, the limbus and the iris's plane, the
  globe's outline and grids, the glints) or **to the head** (it doesn't: the lids, the eye's place, the
  head model, the slip's reference). `ρ` = 1 makes the two the same, so every test stays as it is.
- **The inverse** (the gaze from a pupil seen) is closed-form under the law below: the camera's ray meets
  the pupil's ellipsoid, and the axis is read from the point. A head-fixed sphere (the lids') takes
  `rest_center`, as now.
- **One law for the truth and the model:** the rendered eye (`rendered_eye.cpp`, now about one fixed
  center) and the synthetic sources move their eye by the same function, so a subject drawn with
  `ρ` < 1 is the test of the fit's `ρ`, and the glints it renders are the test of the cornea's move.
- **The slip.** The eye's center seen in the image (inside `head.slip`; `dpi.center`) is the rest center plus
  what the gaze moves it: today a turn aside reads as slip, up to `d · sin ψ` (0.34 mm at 20°, about
  15 px at the default camera); with the law in the model, the slip step takes it out.

**The law: the globe's center follows the horizontal part of the gaze** (the PI: *"I think fick and
helmholtz are good for descriptive purposes but it is not good to use them for kinematics like
this"*; *"we just need to figure out the inverse kinematics of how to rotate and translate the globe to
make the visual axis point at the calibration targets"*). The orientation is Listing's, as now
(`eye_orientation`: Listing's turn from the primary position, and the torsion about the line of sight);
the translation is a function of the pupil's axis `g` (a unit vector in the head's axes, `e_x` the
primary position) and nothing else, no angles in a chain, no order, no history:

`center_at(g) = rest_center + d · P_h (g − e_x)`, `d = s (1/ρ − 1)`, `P_h` the projection on the horizontal plane (x, y).

So the pupil is `rest_center + (s I + d P_h) g − d P_h e_x`: **an ellipsoid** about `rest_center − d e_x` with
semi-axes (`s / ρ`, `s / ρ`, `s`), the pupil's reach `s / ρ` aside and `s` up and down, and the vertical to
horizontal ratio `ρ`. `ρ` = 1 is a sphere, today's model. Sideways for a turn aside, `d · g_y`; the
vertical part of a turn moves the globe's center by nothing but the depth of `d (g_x − 1)`. An oblique
turn needs no rule: the law is linear in `g`.

*Against the chains it replaces* (a computed check, `d` = 1 mm, `s` = 10.4 mm): the globe's center
agrees with the Fick chain's within 0.06 mm at 20° aside and 20° up and 0.13 mm at 30° and 30° (identical
on a turn aside, 0.06 mm of depth on a turn up) and so does the pupil, by the same amounts (it is the
center plus `s · g` in both), so what the chain would say about oblique turns is within what the data
can tell. A rule that makes the pivot's depth a function of the
turn's axis in Listing's plane agrees on a turn aside and up, but is off by 0.25 mm at 20° and 20°, and
its translation has a cusp at the primary position (the axis is undefined there): not used. The Helmholtz
chain, equally a description, puts the globe's translation vertically where the Fick puts it sideways; the
pupil can't tell them apart, and neither is used: **no second parameter** (the PI: *"I don't think we need
to fit that second parameter. The differences must be tiny"*).

**Inverse kinematics of a target.** The forward law gives the pose (orientation and position) for a gaze;
what a calibration needs is the gaze that points the visual axis at a target: the direction from the eye to
the target is the line of sight; Listing's turn and kappa give the pupil's axis `g` (`pupil_axis_of`, as now);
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

**2. Where the eyes are: the head with every dimension, and the eyes' distance.** The two eyes'
centers are six numbers; the images show four of them, each eye's left and up. Depth trades with
the size (the image fixes their ratio, as the PI said 2026-11-21), the head turned about the line
through both eyes (its pitch) moves neither, and its yaw is only the eyes' depths differing.

The head is a pose, **all six dimensions**: its position (x forward, y left, z up, mm) and its
orientation (yaw, pitch, roll, deg, as a camera's, SPEC 9.3) about the point between the eyes, as a
**deviation from where the head step puts it** (the rig's head when there is none). Each dimension
is a parameter with a prior mean 0 and a **width, which says whether it is fitted: width 0 holds it**
(what `fit_with_priors` already does), so no dimension is special-cased. The PI: *"to be generic maybe
the head should have all the dimensions, we should just use the width to control which ones are
pinned. So you have a prior vector [0 0 0], with width [0 a b] for position and similar for
orientation angles where only roll has non-zero width"*. The defaults are the ones the images can
tell: position widths **[0, a, b]** (depth held, left and up free) and orientation widths **[0, 0, c]**
(only the roll free), the PI: *"I would pin the depth, pitch and yaw … Then fit the 2 positions and 1
head roll as those are the ones that really change the position of the eyeballs in the images"*, and
*"right now the depth should be pinned and all the variance goes into the size. When we work with
multiple cameras and/or lights maybe we'll try to fit both"*: that is a width above 0 for the depth
(and the yaw) of a setup that can tell them. A dimension given a width the data can't use stays at
the prior mean and the report says so (`from_data` 0: the fit says it is as unknown as before).

The eyes' distance is the eyes' own, not the head's: the distance between the centers of the
eyeballs (the PI), prior a multiple of `R` from the population (5.34 for the human: 63 mm, ANSUR II's 63.3 ± 3.6). Each
eye's center is the head's pose applied to (0, ±eyes' distance / 2, 0). Both eyes are fitted together.

**A width is how far the head may be from where the rig puts it, ±** (the prior's standard deviation
about 0; the fit moves a dimension that far for the data's sake before the prior pushes back, and
beyond that the t's tail gives way to clear data). **The widths are the setup's, not the subject's** (a chin rest holds the head to a couple of mm, a
headset to ten, a desk tracker less): six settings in the rig, one row like a camera's pose
(UI-SPEC 13.3), `rig.head_tolerance.x`, `.y`, `.z` (mm) and `.yaw`, `.pitch`, `.roll` (deg)
**[open: names]**. Defaults: left and up 10 mm (today's width across), roll 5° **[open]**, the others 0.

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
  from one eye's two numbers; the priors decide, and the unseen eye keeps the head model in effect's,
  as now.

**Relative angles survive wrong absolutes** (the PI: *"I like those consequences, they are all about who
absorbs what error when one of the assumptions is wrong. We should make sure we are still able to
fit and get good relative angles of eye motion even if some of the absolutes are off"*). How far an
eye turned between two targets comes from the data, the pupil's pixels at the targets (the gain),
and never from an assumption that can be off; a wrong absolute shows in the millimeters and in
kappa, said so where reported, not in the angles. In the pinhole model the image of an eye is
unchanged when the eye, its offset and its distance are scaled together, so **with the depth held, a
rig depth off by a factor k (or a lens's focal length off by 1/k) is absorbed exactly by scaling `R`,
the eye's offsets and the eyes' distance by k**: a check on that model (five targets within ±10°,
the camera 30, 50 and 70 mm away, the depth −10 % to +20 % off) fits the size 9.4 to 12.5 mm for
10.4 and gets every relative angle within ±25° right to 0.000°. What can spoil it is a prior pulling
`R` back toward the population's: it has to stay loose against the gain (about 1 % from a grid), and the
report says how far it moved the fit.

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

**What goes and what's read.** The six settings `prior.depth`, `across`, `size`, `cornea`, `kappa`
and `iris` go, without aliases: the means and widths of the eye are the population's (8.5.4), those of
the head's the rig's (`rig.head_tolerance.*`). **[open]** whether a profile may change a population's width.

**Placing by hand** (8.8.1) stays in each eye's image (the PI: *"I still want to place the center of the
globe in each eye image, not to edit the IPD and the head parameters. Those should be set
algebraically … It is much easier to do things by hand in the image"*): the globe's center, two
numbers in pixels for each eye, four in all, as many as the fit finds of where the eyes are
(the eyes' distance, the head's left, up and roll). Each center's ray meets the head's depth (the
rig's: 0 for the fit's default width) and gives the eye's place; the head's left, up and roll and the
eyes' distance are then **worked out from the two places, exactly** (what `add_head_model` does
now), never set by hand. The eye's size is drawn in the image too (the globe's edge, or the
iris's circle) and sets `R` through the pixel size at that depth and the population's iris fraction
(iris radius over `R`, 0.49): one number per eye, as in the fit. With one eye placed the other keeps the
head model in effect's (the population's without one), and the roll is held. With a depth width
above 0 the iris's width may move the eye along its ray, as far as that width allows (today's
behaviour, with today's 2 mm). **[open]** whether that is the right reading of a hand-drawn iris, as
the iris isn't fitted.

**What a person sees: millimeters and pixels, never ratios** (the PI: *"the ratios should be displayed
as mm sliders not as ratios. And displayed as pixels in the overlays"*). The population file holds the
fractions; the model keeps millimeters, as `oi/model/eye` does (`pupil_distance_mm`, `cornea_offset_mm`,
`cornea_radius_mm`), and so do the sliders that type them in (Calibrate by hand's advanced numbers) and
the fit's report (each parameter's value, prior, width and spread, a fraction's width times `R`). The
overlays are drawn through the camera, so in pixels: the globe's outline, the iris's width.

**Tested** on the bench's eyes and the rendered eyes, each subject drawn from the population's
distributions with a seed (8.5.4): the fit's reported spreads cover its errors; a rig depth off by
x % moves `R` by x % and gaze by nothing, and a head yawed or pitched moves kappa by as much, with their widths 0; given a width and a second camera, the depth is found.

**As built (2026-11-24)** (the PI: *"then in this thread, implement all the changes planned"*):
- **The kinematics, in one place.** `Eye3D::center` is `rest_center` (the head's: placement, the head model, the lids, the
  slip's reference; a compiler-guided rename of every reader), with `reach_ratio` ρ and `primary_pitch_deg`. What turns with
  the eye reads `eye_center_at(eye, axis)` and `eye_on_axis(eye, axis, mm)` (free functions, as `eye_project` is). The law is about
  **the visual axis** (the PI: *"the kinematics should be done with regard to the visual axis"*): the center follows the horizontal
  part of the line of sight at zero torsion, found from the pupil's axis through kappa (`line_of_sight`, the move kept for the last
  gaze), so at the primary position the globe is at rest even with kappa, and the pupil and the cornea's apex, on the pupil's axis, are
  points of the body. The inverse (`eye_pupil_axis`): the ellipsoid in closed form as the first guess, then the ray against the pupil's
  sphere about the center at that gaze until it settles (a few rounds). Checked: the two ways agree to 1e-9° over 200 random gazes, ρ = 0.8, with
  kappa, in both mirror modes.
- **Listing's primary position** is in the same kinematics: `primary_pitch_deg` (locked at 0) pitches the frame Listing's law holds in
  (`eye_orientation`, `listing_torsion`, `line_of_sight` take it, and the law's reference follows). The readers that have an eye pass
  its own; the measured-torsion path in the camera's frame (`orientation_from_axis`), the 2D `EyeGeometry` and the readers' default eye
  (`GlobeOf`) are pitch 0 only. **Not yet:** L2, with vergence.
- **The rendered eye moves by the same law** (`RenderedEyeParams::reach_ratio`, the source setting `reach_ratio`): the globe's center
  follows the horizontal part of its visual axis, the camera, the lights and the lids staying in the head. Against it the eye model with the
  same ratio puts the pupil within 3 px (one center: 21 px, 6.5° off) and its axis back within 0.9°, as with one center.
- **The fit** has the eye as a scale and fractions: the globe's radius `R`, the cornea's center and radius and the pupil's offset behind the limbus's
  plane over `R` (the iris held at its fraction; the limbus's plane and the pupil's distance follow, `EyeShape::from_cornea`; 2026-11-24, before it the pupil's distance was a
  fourth number of its own), the reach ratio, kappa; the priors are the subject's population's (below) and the head's tolerance. The depth is held by default (`rig.head_tolerance.x`
  0); left and up take the tolerance's widths and, marginally, the eyes' distance's and the roll's (`Priors`, `make_priors`).
  `fit_with_priors` returns the posterior covariance, so a part in mm (a fraction times `R`) has its spread (`spread_of`): the
  report (`priors`) gives each part in mm, with the prior's width and the data's share. The six `prior.*` settings are gone (no aliases).
- **`rig.head_tolerance.{x, y, z, yaw, pitch, roll}`** are the rig's settings (mm and deg; defaults 0, 10, 10, 0, 0, 5), saved with the
  rig (`rigs.json`: `head_tolerance`); a run records them, so a fit again gives the same model.
  The Rig tab has a **Head** card for them (2026-11-24, the PI: *"will the tolerances for head position be added to the rig settings?"*): six rows, forward
  (depth), left, up, yaw, pitch and roll, under *Screen*; they are in *Show all settings* too. Not looked at on screen yet.
- **Outliers are left out, and said** (2026-11-24; `fit_with_clipping`, `ResidualGroup`, `ClipOptions`). A grid's observation can be wrong where the
  model is not: the glint stage picked a bright spot that is not the cornea's (a target's glint 35 px from the model's, in one run in three of the
  head test), and a sum of squares follows it: the head came out 0.4 mm and 0.7° off. The joint fit's data are groups (an observation's pupil, x and
  y; its glint). After the fit, the worst group is left out and the fit made again, while one is **far from the model** (more than 5 spreads: its two
  residuals' length) **and far from the others of its kind** (more than 3 times the median of the same eye's pupils or glints, so a model that misses
  every group alike is not taken for outliers); an eye with fewer than six of a kind leaves none out (one target, a few), and at most a quarter of a
  kind goes. What went is **reported**: the eye model's `rejected` (the input, the target, how far from the model's and the others' typical, in px) and
  the calibration's message (*"right: left out the glint at (7.8°, −6.9°), 33 px from the model's (the others 4.0 px)"*); the gaze error the
  calibration reports is still over every target, the dropped one included. **[open]** the same for the one-target fit (one observation: nothing
  to compare with) and for pupils on the wrong blob, which the limit would also catch.
- **Populations.** `EyePopulation`, `EyePopulations` (`eye_population.hpp`): the adult `human` (docs/eye-population.md, default) and the
  schematic `le-grand` (one center, ρ held at 1: the rendered and synthetic eyes' truth, the tests'); `subject.population` selects one;
  a source says which it draws (`FrameSource::eye_population()`: the rendered and synthetic eyes' is `le-grand`), and the setting follows
  it when the source is chosen (a source that draws none, a camera, leaves it as it is: **[open]** a person who chose the demo eyes keeps `le-grand` on a camera until they change it). Fits and placements start from the population's eye (shape, ρ, kappa, iris width).
- **The head fit, both eyes together** (2026-11-24, the PI: *"ok do the head fit next"*; `fit_eyes`, `fit_jobs`): the head's six dimensions
  (x, y, z, yaw, pitch, roll) each a deviation from where the rig puts it, with the rig's tolerance for a width (0 holds it), and the eyes' distance,
  are parameters of one fit over both eyes' pupils (and glints), the eyes' own (the radius, the pupil's distance, the cornea over
  it, the reach ratio, kappa, the glints' offset) beside them. **The eyes' distance is `ι · R̄`, a multiple `ι` of the eyes' mean radius** (the PI:
  *"IPD should be also written as a proportional constant to the eyeglobe size … otherwise we could end up with two different sources of scale"*): the
  eyes' lateral positions scale with `R`, so a wrong distance to the camera, absorbed by `R`, takes the eyes' distance with it and nothing
  fights it; the rig's typed distances stay the one other scale (the depth, held). Each eye's center is the head's pose applied to its place's
  depth and height and ±`ι R̄ / 2`. With one eye seen, the eyes' distance and the roll are held (one eye's place has nothing to say of them). The
  fit reports the head (`head.priors` in the head model: each dimension it moved and the eyes' distance in mm, with the prior's width, the
  spread after and the data's share) and each eye its own parts in mm. Checked on the rendered eyes with the head 2 mm left and 1.5 mm low,
  rolled 3° and the eyes 3 mm closer: the eyes' places within 0.15 mm and the roll within 0.04°.
- **Not built.** The readers' default eye before a calibration (`GlobeOf`), `usual_eye_places` (63 mm) and the cameras' default eye still use the
  constants (Le Grand's, equal to the `le-grand` entry). The rendered eye's geometry is Le Grand's constants, not drawn from a population (only ρ is
  a parameter): a population drawing it (the species' plugin) is. A fit's starting eyes' distance is the population's, not the head model in
  effect's. The Settings tab that selects and edits the eye model (below) is not.

**Readers** take the eye through the camera: torsion samples the iris on its plane, the eyelids
place the lids on their sphere, DPI predicts P1, the slip's geometry. Each takes the eye from
`GlobeOf::eye_now` (8.12 part 4): the eye model's, its camera moved as the head and the slip have
moved it; before a calibration the default eye's, for where to look only.

**What stays in the image** (the PI, 2026-11-21: *"Placing should stay in 2D, the 3D is just whatever
the default or the typed in distance gives you. There is never going to be enough info to know the
depth of the eye and the size. Maybe when there are multiple cameras seeing the eye there is
something we can do about it. But not yet."*): placing by hand is a drawing on the image (the
globe's center and size, the corners) and its start from the first glint; the eye in 3D is put on
the camera's ray through the center placed, at the depth the typed or default distance gives,
moved only when the drawn size clearly disagrees (8.8.1). A component's own signal (8.8.2) gets the eye
seen orthographically about where it is, which is what its signal's model needs, and DPI's P4 rule
works in the image (P1, the pupil and the globe's center). With one camera the eye's depth and size
trade off; more cameras of one eye could tell them apart, later.

**Built in four steps** (2026-11-20), each leaving every test passing: (1) the eye through the lens
and the fit with priors, tested against the rendered eyes; (2) the fits and gaze on the pupil; (3)
the pupil-to-glint vector; (4) the readers.

**Step 4, the readers** (2026-11-20): `GlobeOf::eye_now` gives the eye in
3D in the view's camera this frame (the eye model's, kept with the globe's setup; in another camera
of the same eye, that camera where it is now; before a calibration, the default eye: a typical eye
where the rig says eyes usually are, its kappa nasal). Torsion samples the iris through the lens,
in the camera's frame (the camera put back where it was at the calibration, the eye moved the other
way); the eyelids place the lids on their sphere through the lens (`eye_sphere_point`: where the
camera's ray meets a sphere about the eye's center), and corners placed by hand are turned into
directions the same way, so they're drawn back exactly where placed (1e-11 px, from 10 px seen
orthographically); DPI's predicted P1 is the nearest light's reflection on the cornea (`eye_glint`)
of the eye whose pupil shows at the rough center, within 0.3 mm of the rendered truth on the true
eye and half the misplacement on the rig's (`glints_of_lights` goes).

**Steps 2 and 3, built** (2026-11-20, `gaze.eye_model`): the fits and gaze through the lens, on the
pupil and on the pupil-to-glint vector (gaze from the vector solved each frame, Newton's method from
the pupil's own axis). The glints count on the vector, and in a grid for the cornea; when the rig
doesn't give its lights, a light at the camera is taken and the glints' offset from it fitted
(`glint_offset_px`), so only how they move counts. When the rig doesn't give the camera (its sensor's
size, as for videos of unknown setups), its lens is the model's own: its focal length fitted with the
depth where the rig's distances put it, its center in a grid. Each prior is a normal near its mean
with Student's t's tail (4 degrees of freedom): the typed distance holds unless the data clearly
disagree (an iris 40 % larger in the image than the rig's distance allows moves the eye there).
Placed by hand, the eye is on the camera's ray through the center placed, where the globe's size and
the rig's distance agree; the zero turns the camera's direction as seen from the eye, its roll kept.
On the bench's eyes in 3D, by hand and one target after it exact to 1e-3°; a grid with glints
gives the cornea's share of the eye's size to 0.5 %, and the size and the depth as the priors
split them 50 mm from the camera. The globe moved with the head and the slip, exact to 1e-12 px.

**Step 1, built** (`Eye3D`, `eye_project`, `eye_pupil_axis`, `eye_model.hpp`; `fit_with_priors`,
`prior_fit.hpp`): through the pinhole and back exactly (1e-9°). Against the rendered eyes (the
goggles, 70 mm, the pupil refracted by the cornea), Le Grand's numbers as they are put the pupil
within 2.9 px and its axis within 0.97°; fitted to a 5 × 5 grid of where the pupil shows (the center
with its priors, the size, kappa), gaze within 0.16° over ±20° × ±15°, with no correction, against
0.74° for the orthographic model placed at the truth. The depth stayed with its prior (9 % the
data's), the size was the data's (91 %): the camera is far enough that the two trade off.

#### 8.5.4 The eye population

*(2026-11-24: the core's entries and the setting are built, `human` and `le-grand`; a species' plugin is not, `SPECIES-SPEC.md`.)*

The PI: *"somewhere a database of eye models expressed this way, linked to the synthetic eyes
sources also. So maybe in the profile you just select the eye model. Not sure if we would further
allow to edit"*, and for the species: *"different eye model priors for different species"*. (Not
called an eye model: `oi/model/eye` is what a calibration fits.)

**An eye population** is a named distribution over eyes in the terms of 8.5.3: one scale, the
parts as fractions of it, kappa, and the eyes' distance; **`R` is the globe's radius and is typed; the cornea's center follows it, the cornea's radius and the iris's width** (below). One owner for what is now scattered: the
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
of a name winning: `population_folders()`, `EyePopulations`), the one owner of the numbers; Settings · Profile · **Eye model** chooses from it.
**What a profile keeps** (the PI: *"part of the profile … the eye model selector should pull from an eye model database file shipped with openiris"*):
the name (`subject.population`); and, when a person changed a number there, the whole edited copy (`subject.population_edited`, JSON, `based_on` naming its
source; `subject.population` is then `edited`), so the profile opens the same wherever it goes and whatever the database says later. A run records both, so a
fit again gives the same model. **What a person sees** there is millimeters, degrees and the reach ratio, never the fractions: the radius is the one size, and
changing it moves every part with it (the parts are kept as fractions of it); changing a part changes only its own fraction. A source that draws eyes lists the same
ones.

**An entry**, the adult human's, from the literature (the numbers, the studies, how far each can be trusted and what
is not known: [docs/eye-population.md](../eye-population.md), 2026-11-24):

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
  "eye_distance":   {"mean": 5.507, "sd": 0.320},
  "pupil_min":      {"mean": 0.1748, "sd": 0.0},
  "pupil_max":      {"mean": 0.6992, "sd": 0.0},
  "optics": {"lens_depth": {"mean": 0.3146, "sd": 0.0}, "lens_thickness": {"mean": 0.3146, "sd": 0.0},
             "lens_front_radius": {"mean": 0.8914, "sd": 0.0}, "lens_back_radius": {"mean": 0.5244, "sd": 0.0},
             "lens_index": {"mean": 1.42}, "cortex_index": {"mean": 1.386}}
}
```

**`optics`** (2026-11-24, `EyePopulation::Optics`; the species session's schema, for the P4 image of DPI, [SPECIES-SPEC](SPECIES-SPEC.md) 5): the lens, as
fractions of `R` like every part: how far its front is behind the apex (`lens_depth`), its `lens_thickness`, the radii of its
two surfaces, and the indices of the lens (`lens_index`) and its cortex (`cortex_index`, P4's brightness). It is **required**: an entry
without it is refused, and so is one whose radii don't clear half the largest pupil's diameter (the rays through the pupil must meet both
surfaces); one whose surfaces don't close into a lens is not (a stand-in of a species' may not). From the rest center `B`, with `D` the
apex's distance (`cornea_offset + cornea_radius`), the cornea's center of curvature is at `D − cornea_radius` and the posterior surface's at
`D − (lens_depth + lens_thickness − lens_back_radius)`, the two P4 needs. The human and Le Grand entries carry Gullstrand's and Le Grand's lens
(3.6 mm deep, 3.6 thick, radii 10.2 and 6.0, indices 1.42 and 1.386); the `le-grand` entry's lens is 4.0 mm thick, as the renderer draws it (its back
vertex 5.9 mm from B). **The DPI plugin reads it** (the PI, 2026-11-24: *"I think it should use the current eye model lenses"*), and the renderer's iris
plane (`lens_depth`); the renderer's lens surfaces are still Le Grand's, scaled with the eye, until it reads the radii, the thickness and the indices too.

**P1 and P4 from the cornea and the lens** (`EyePopulation::purkinje()`, `Purkinje`; the PI: *"explain again why the P1 − P4 has some coefficients?"*, then
*"DPI now"*): the two numbers DPI used to carry as constants, fitted on the rendered eyes (P4 − P1 turns on a sphere of 6.5 mm as the eye turns, and moves 1.73
times P1's offset from the cornea's center, the other way, as the light moves), follow from the eye's optics. A distant light's P1 is a convex mirror's
image, the anterior cornea's: half its radius behind the apex, and as the light's direction turns from the pupil's axis by α it moves across the axis by
(r₁/2) α. Its P4 is the lens's posterior surface as a concave mirror, seen back out through the lens and the cornea (a paraxial trace, 2 × 2 matrices through
the cornea, the chamber, the lens, the mirror and out again; the posterior cornea is Le Grand's, scaled with the anterior's radius, the indices 1.3771, 1.3374
and the lens's `lens_index`): a real image about 4.3 mm behind the apex in Le Grand's eye, inverted, so it moves the other way by g₄ α (g₄ = −3.0 mm). Then
**the eye turning by θ with the light fixed** moves P1 by c₁ θ and P4 by (z₄ − g₄) θ, so P4 − P1 moves (z₄ − g₄ − c₁) θ: that is *the sphere* (6.43 mm in Le
Grand's eye, 6.74 with a 3.6 mm lens), z₄ P4's distance from B; and **the light moving with the eye fixed** moves P4 − P1 by (g₄ − r₁/2) α, which is −k times P1's
offset from the cornea's center (r₁/2) α, with k = 1 − g₄ / (r₁/2) (1.76; 1.74 with the 3.6 mm lens). So they are not tuning constants: they are the geometry
of the cornea and the lens, and a different lens gives different numbers. They agree with what the rendered eyes gave to 1–2 % (6.5 and 1.73: the renderer is a
ray tracer, and the camera's own direction and the images' different depths are not in the paraxial picture). Scaled with the eye: the sphere with its
size (an eye model fitted larger or smaller than the population's typical, `Purkinje::turn_radius_for`), k not at all. For the other eyes of the database the lens
numbers give a sphere that falls from 5.8 mm (rhesus) and 2.6 (marmoset) to 2.1 (cat), 1.0 (rat), 0.2 (mouse) and −0.9 (ferret): where it is near zero, P4 − P1
hardly turns with the eye, and DPI cannot tell the eye's turn (nor the eye's center from P1 and P4); that is the lens's geometry, not a fault to correct,
though it rests on those entries' lens numbers, which are stand-ins until they are measured, and the renderer does not draw those lenses yet to check it
against a ray tracer.

`pupil_min` and `pupil_max` are the real pupil's smallest and largest diameter over `R` (shown in mm; the PI: *"max and min pupil size
should be a parameter here too"*, to the species' session): where the rendered pupil is bounded and the pupil step looks for it. Their
use there is **not built**; the entry carries them. **The sizes an eye has are shares of its radius, not millimeters:** the pupil's
distance from the center within 0.4 to 1.4 of the globe's radius (`EyeShape::kMinPupilShare`, `pupil_in_range`; the fit keeps the pupil within them, a
hand's shape and the by-hand slider are checked against the population's), and the cornea's center keeps a twentieth of the pupil's
distance from the pupil and from its sphere's edge (it was half a millimeter): a mouse's eye, a few mm across, is an eye.

**The globe, the limbus and the pupil (2026-11-24, the PI: *"R should be the radius of the globe, the sclera. Without cornea"*, *"limbus plane … contains the iris and the
pupil"*, *"you still also need the cornea center offset"*).** `R` is the radius of the **sclera's sphere about `B`**, the eye's rest center, without the cornea.
The cornea's sphere (center `C1` from `B`, radius `rc`) meets it in the **limbus**, a ring as wide as the iris (`W`, white to white); **the plane of that ring holds the iris,
and the pupil as the camera sees it (the cornea's image of the iris, the entrance pupil) is `δ` behind that plane.** The numbers of an entry are therefore
`C1`, `rc`, `W / 2` and `δ` (the *pupil's offset*), each a fraction of the scale; **what follows:** the limbus's plane `x_l = C1 + sqrt(rc² − (W/2)²)` from `B`, the
pupil's distance `s = x_l − δ`, the apex `C1 + rc`, and `R = hypot(x_l, W/2)`. Le Grand: `x_l` 10.86, `s` 10.40 (so `δ` 0.46), `R` 12.33 mm; the human: 9.80, 9.44
(`δ` 0.36), 11.44 mm (the ORNL model's sclera radius is 11.5, `docs/references.md`). **The scale is `R`** for the entries the program ships, to their digits; an
edit of `R` in the Eye model tab scales the whole eye (`R` is shown, not stored, so a part edited moves `R`). The pupil is one plane with the iris, not a number of
its own: **a cornea's radius moves the limbus's plane and the pupil with it.** What the model holds of a calibrated eye is still three numbers
(`pupil_distance_mm`, `cornea_offset_mm`, `cornea_radius_mm`), now made from these (`EyeShape::from_cornea`). The real iris is a flat disk about a millimeter behind the limbus's plane
(`docs/references.md`, ORNL); the pupil the camera sees is its image through the cornea, in front of it, about 0.4 mm behind the plane, hence `δ`.

Fractions' `mean` and `sd` are in units of the scale, **measured from the eye's rest center `B`**, the center the vertical
turns are about; the scale's width is a fraction of its mean, the reach ratio's absolute (it has no unit). The globe is the sclera's, not the
axial length's sphere, and not the 13.5 mm from the center of rotation to the apex. The vertical center of rotation is 12.5 mm behind the apex, so
the apex is `1.09 R` from `B`, the pupil `0.83 R` (the entrance pupil is 3.05 mm behind the apex), and the horizontal axis `s (1/ρ − 1)` further back,
about 2.1 mm: the numbers the single center had (10.4, 5.7, 7.8 mm from 13.5) are their average. The *iris radius*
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
lines (`GazePupil`, `calibration_regression.cpp`).

| Component | Inputs | Model | Targets |
|---|---|---|---|
| `gaze.pupil` (core) | `oi/pupil/center`; can use: the first glint of `oi/glints` | linear unless more terms are asked, λ chosen; with a glint, the shift rule over 3 mm | 9 at ±10° |
| `gaze.embedding` (`webcam`) | `oi/eyes/embedding` (both eyes) | SaccadeJS's: linear, λ 3, no intercept, raw numbers, frames weighted by the network's rating | 13 at ±10° |
| pupil and glints, free head (*not built*) | pupil, P1 (and more glints); can use: head pose | with the fixate-and-move block | |

`gaze.dpi` is the 3D eye model with a signal of its own
([8.8.2](#882-a-signal-the-eye-model-computes-gaze-from)).

**The fit:** ridge regression, one per output coordinate, on standardized inputs (so λ means the
same whatever their units), with an unpenalized intercept. Linear by default; `quadratic`, `cubic`
and `interactions` terms are options ([8.10](#810-what-a-calibration-reads), decision 8). λ
is the one that best predicts **targets left out** (leave-one-target-out) unless `lambda` fixes it,
and that error is the calibration's reported quality. Frames are weighted by their inputs' quality
(`weighting`); frames far from their target's median (a saccade, a blink) are dropped.

**Head and camera movement.** Raw inputs learn that a shift of the eye in the image isn't gaze only
if the calibration shows such shifts, and still targets don't. So, by default, **declared
invariance**: a common shift of all the points of an eye image (camera or goggle slip, a head
drifting in a chin rest) doesn't change gaze, a penalty in the fit (8.10, decision 12) over
`invariance` (3 mm at the rig's pixel size; two points or more), its range recorded. And **one
target after a grid** ([8.8](#88-one-target-and-a-model-from-the-start)) re-zeroes the map (an
offset, taking up small head turns and drift) and reports the drift, with no movement from the
subject. *Not built:* warning when the eye moved past the invariance's range; a **fixate-and-move**
block (a target looked at while the head turns or the goggles are nudged: more rows for free heads
and headsets), with its frames' left-out error reported; **head pose** as an optional input, only
when the calibration varied it, warning when the head moves away
([16.4](#164-calibration-by-regression-on-features)); a profile option adding a check's frames to a
full refit.

**Missing inputs.** A required input missing on a frame: no gaze (`not_measured`). An optional one
missing (a lost glint): a **fallback model without it**, fitted with the rest; the sample's quality
and `basis` (`fallback`, 8.8) say so. An optional input the profile doesn't produce is left out.

**Outputs:** gaze **angles**, per eye (`oi/gaze/angles`, with both eyes', 20), or for both eyes
(`oi/gaze/conjugate_angles`) for `gaze.embedding`; and the **screen point** in mm
(`oi/gaze/screen_point`, `oi/gaze/conjugate_screen_point`), where the angles' line of sight from the
eye's place meets the screen at `rig.screen.distance` (8.3, 8.12).

**The model** (`oi/model/gaze_pupil`, `oi/model/gaze_embedding`) records each input by name and
output ID with its definition's hash (and a network's SHA-256), the terms and λ, the errors, the
shift rule, the fallback models and the drift. A model whose inputs' definitions or network changed
isn't applied, and the log says so. A regression a reference tracker can teach (`gaze.embedding`)
also offers *Calibrate on the reference tracker* ([OMLAB-SPEC 5.1](OMLAB-SPEC.md#51-arkit-as-the-teacher)).
A run's result gives each eye's left-out error with the terms and λ.

### 8.7 The calibration record

The calibration in effect is one record (`calibration_file.hpp`): the models in effect, the runs
behind them, and the steps they work with (the pipeline and the calibration). The PI (2026-11-16):
save and load a calibration from a file, the same thing a recording keeps, matched to the pipeline
with a choice when it isn't. And (2026-11-21): "make sure there is only one type of calibration
recording including models and data". And (2026-11-24): with nothing changing while it records,
"the store becomes the calibration record. Save, load, attach to recording. All in a single format
and place".

- **The store holds models and runs.** A procedure's run is kept with the models it fitted
  (`ModelStore::runs`): the targets, the settings (the component's, the display's, the rig's, the
  subject's), the models in effect when it started, each input's definition, and **every collected
  frame** (number, time, target, views, each input's numbers, status and quality), as compact rows
  of only what its calibration declares it reads. A model points to its run (`run`, the run's id: the
  participant, the time, the component and the procedure). A run is kept while a model in effect
  points to it, or a run kept does (`from`); a model reset or replaced lets its run go, and a run
  that fitted nothing isn't kept (its message says why). Nothing is written to a file by a run.
- **Save and load** (`calibration.save {file}`, `calibration.load {file}`; *Save the calibration…* and
  *Load a calibration…*, each with the system's dialog or a path): the record, in
  [one format](../file-formats.md#the-calibration-record): the models, the runs with their frames, the
  steps, the build and the model files' fingerprints. A profile does not save one on its own. Loading
  puts the models back in effect, as `loaded`, and their runs with them, noted in the log; the same
  run twice is no other, a different run with an id in effect is refused.
- **A recording keeps it as one file** in its folder, `<name>_calibration.json`, written as it
  starts, named in the sidecar with its SHA-256 (`calibration_record`); the sidecar holds none of
  its content (the model files stay in it). Opening the session reads it and refuses one whose hash
  isn't the recorded one. Any recording's record loads as any other. No run starts during it
  (decision 2), so it is complete for every frame.
- **The steps must match** (the PI): the record says the steps it was made with, and
  `calibration.check {file}` says how they differ from those in use (the pipeline's two lists, the
  calibration of each model). Of the pipeline's lists, only the steps that feed what the
  calibration read count: a step that makes one of its models' components' inputs (or one a run lists
  as read), or feeds a step that does; a step whose component isn't here counts. A step it never read
  from, such as the lids for a gaze calibration, makes no difference (the PI, 2026-11-19). When they differ, loading needs a choice: `"pipeline": "use"`
  changes to its steps first (not while tracking), `"keep"` keeps the steps in use (its models do
  nothing where their component isn't there); the app asks *Use its steps*, *Load anyway* or *Cancel*.
  A record of another format version doesn't load.
- **A profile can name some** (`"calibration_files"`, records in order, SPEC 13.1: the eye
  models, then a 1 target that sets gaze's zero and the torsion reference), loaded after its steps, beside the profile's file (a
  built-in profile: beside its source's videos). Missing, or made with other steps: the profile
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

**Decisions**

1. **One kind of record: models, the runs behind them with their frames, and the steps** (the PI,
   2026-11-21 and 2026-11-24). The saved calibration of models alone and a recording loaded as a
   calibration went (2026-11-21); the run files (`<data folder>/calibrations/*.json`, one per run,
   a copy of each behind a recording's models in its `calibrations/`), the list of them
   (`calibration.files`) and the models' `file` went (2026-11-24) for the record: runs are a second
   collection in the store, a model's `run` names its own, and a record is saved when asked and
   kept with a recording as its one file. Format version 5; a file of version 4 (a run's) doesn't
   load, and a recording without a record doesn't open. A run's `from` is its run's id.
2. **Nothing that defines a recording's data changes while it records** (the PI, 2026-11-23: *"I lean
   towards locking"*). No procedure starts, no calibration loads, no model resets, no camera is
   calibrated and no `rig.*` setting changes while recording (`calibration.start`,
   `calibration.load`, `models.reset`, `cameras.by_iris` and `cameras.by_target` are refused; the
   settings' `live` level, [SPEC 13.4](SPEC.md#134-applying-and-logging-changes); and a recording
   doesn't start while a procedure runs). Its models are the ones in effect when it started, for
   every frame, so its calibration record says what its data was made with and nothing is
   replayed. Drift correction is open: it may become a per-frame output like the slip, not a change
   to a model. Recording a calibration (the targets shown, the fit after it stops) is a session of
   its own, open.

### 8.8 One target, and a model from the start

The PI (2026-11-11): every gaze calibration has a default model it can use from the start, and one
target shifts it; one target and the drift check are the same thing.

- **Gaze from one target,** before any grid, from a default model the target places: the 3D eye
  model's typical values (8.5); for `gaze.pupil` an average eye's linear map (decision 1); for
  `gaze.dpi` Le Grand's eye (decision 2, 8.8.2); for the webcam network none (decision 3).
  `gaze.iris` ([16.6](#166-a-segmentation-network-for-videos)) has no grid (*Straight ahead,
  now*, *Straight ahead, the middle of the file*): its gaze is always an average eye's.
- **The same two procedures in every gaze calibration on targets:** one target (`one_point`) shifts the
  model in effect, default or fitted, so the look at the center is straight ahead (the 3D eye model:
  where each eye is in the image, keeping what a grid fitted; a regression: an offset in gaze angles,
  per eye); *Start calibration* (`grid`) fits it. **One target has two names, by state** (2026-11-25, the
  PI): *Calibrate, 1 target* while the calibration has no model in effect, when it places a typical eye or
  an average map, and *Drift correction* once one is in effect, a grid's, a placement's or an earlier one
  target's. The procedure's `until_model` (`ProcedureInfo`) gives the model and the name and description
  until it is in effect; `calibration.list` chooses, so every interface shows the same. The webcam
  network, which has no average eye, keeps *Drift correction*, with `needs_model`. A regression a
  reference tracker can teach adds `reference` ([OMLAB-SPEC 5.1](OMLAB-SPEC.md#51-arkit-as-the-teacher)),
  the 3D eye model `by_hand` (8.8.1) and `movements` (8.8.4, refined as the frames come). On a file,
  *Start calibration* runs on the subject's fixations, the targets typed in (8.8.3).
- **A procedure that needs a model in effect says so** (`needs_model`, `needs`, `ready` in
  `calibration.list`); `calibration.start` refuses it, and Calibrate greys its *Run* with the
  reason. Only the webcam network's one target has one.
- **Drift is what one target finds with a model in effect:** each run appends `{time, group, error_deg, …}` to
  the model's `drift`, `quality.drift_deg` has the last per eye, and *Models in effect* shows it. That
  includes a model a one target placed (2026-11-25; it was after a grid or by hand only): the next one
  target says how far gaze at the center was off. One target with no model in effect is the calibration
  itself: nothing to compare with. For the 3D eye model the head model keeps `at_calibration`, the head
  a calibration found (a grid, by hand, from movements, or the first one target), and a correction keeps
  it: its message says how far the head moved since the calibration (left, up, roll), always from that
  head and never from the correction before (8.11, which has the rules).
- **An average eye's map** (`average_eye_map()`, `eye_model.hpp`): the slope at straight ahead of
  the eye model's projection of a point on a sphere (the pupil's 10.4 mm), at the pixel size at the
  eye, from the rig's camera, inverted to degrees per pixel; in the model, an ordinary linear fit
  centered on the input at the target, with `default: true`. DPI's sphere is the subject's
  eye's P4 − P1 sphere from its cornea and lens (`EyePopulation::purkinje()`, 8.5.4; 6.43 mm in
  Le Grand's eye): on the rendered eyes P4 − P1 moves 0.114 mm per degree, linear within 1 %
  over ±6°.
- **Against the truth,** one target and no grid: the pupil regression within 0.3° on synthetic
  eyes, DPI within 0.5° on rendered eyes; after a grid, the 3D eye model's one target finds under
  0.3° of drift when nothing moved.

**Decisions (2026-11-11)**

1. **The pupil regression's default is a linear map with an average eye's gain:** degrees per
   pixel from an average eye's size and the pixel size at the eye, the signs from the camera's
   direction, both the rig's ([8.9](#89-the-camera-calibration)); one target sets its offset.
2. **DPI's default is an average eye's gain too:** how far P4 − P1 moves per degree in the subject's
   eye (from its cornea and lens, 8.5.4; the rendered eyes' Le Grand's by default), at the pixel size at the eye; one target sets its zero.
3. **The webcam network has no default:** SaccadeJS ships its network, not a population map from
   its numbers to gaze. Its regression gives gaze only after a grid; until then its *Calibrate,
   1 target* is greyed and says why. A population default is research for later.

**How each sample's gaze was made: one label** (the PI: the data should say when a sample comes
from an average eye or beyond the fitted range; one label, not a label and a number). `basis`, a
field of `oi/gaze/angles` and `oi/gaze/conjugate_angles` (a column next to h and v), from best to
worst: `fitted` (a grid's model); `fitted, outside` (more than 1° beyond its targets: extrapolating);
`fallback`, `fallback, outside` (the reduced model, an optional input missing); `taught`,
`taught, outside` (fitted to another tracker's gaze, OMLAB-SPEC 5.1); `average` (an average eye
placed by one target); `by hand` (8.8.1). Both eyes together take the worse; empty without gaze.
Quality stays in every output's header; the label says why. A grid's model records its range
(`range_deg`, `{"h": [min, max], "v": [min, max]}`), each eye's on its own targets (lopsided with
parallax, 8.12), kept when one target moves it.


**The portrait** (`render_eye_portrait`, `eye_portrait.hpp`; the Eye model tab shows it under the drawing, the PI, 2026-11-24: *"render two eyes view from
the front with a light also on the front maybe below the camera. Eye looking at infinity"*): both eyes of the population from the front, drawn by the
renderer ([RENDERED-EYE-SPEC](RENDERED-EYE-SPEC.md)) from its globe (`EyeSurfaces::from_population`), kappa (the horizontal one), reach, eyes' distance,
orbit and the middle of its pupil's range. One camera on the midline 6 eye distances in front, one light 0.6 eye distances below it (5.7° off its axis, so
the pupil is dark and P1 shows under it), both lines of sight straight ahead, parallel: *at infinity*. The framing is the eyes' distance plus 3.2 globe
radii wide, so a mouse's eyes and a human's fill the picture alike. It is drawn again, on a thread, whenever a number changes. What it does not show: the
vertical kappa (the renderer has one, the horizontal), a slit pupil (the pupil is round), and the lens (P4 is too dim to see). A lateral-eyed animal's
(mouse, rat: kappa 64°, orbit 59°) is seen from the side of its cornea, which is what the numbers say.

#### 8.8.1 The eye model placed by hand

The PI (2026-11-15): "we could create a calibration by hand, which I think is something we should
create. A calibration step that is manual and allows to position the globe and the cornea and maybe
kappa". It's for videos with no calibration (a clinic's; gaze in degrees from the image alone, and
torsion with the model's correction, [8.5.1](#851-torsion-from-the-iris-pattern)) and eyes that
can't look at targets (infants, low vision, nystagmus, a deviating eye, animals). The globe's size
sets the gain about as well as the iris's width does; the zero is only as good as the globe's
center, never seen (1 px is about 0.25° at 0.045 mm per pixel). So by hand suits amplitudes,
velocities and torsion; where the eye points needs a zero: a reference frame, or one target after.

**The 3D eye model's third procedure** (decision 7): *Calibrate by hand* (`by_hand`, marked
`"by_hand": true` in `calibration.list`, no targets), in `gaze.eye_model` and `gaze.dpi` alike, an
alternative to the grid (decision 6). It holds one frame (decision 2: live, the one at *Run*; on a
file, the frame shown, [UI-SPEC 12](UI-SPEC.md#12-calibrate)), and the eye model is drawn on each
eye's image as the live overlay draws it (the PI, 2026-11-21: *"in the calibrate by hand, let's just
use the same display with maybe the addition of the corners for the eyelids"*,
[8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens)): placed in 3D as Apply would place it
and turned by the frame's pupil (`calibration.preview`), drawn as the component's eye mark draws
it: its globe's outline and grid, its cornea's cap, the iris on its own plane through the cornea;
and the handles: the globe's center, a cross (the live overlay has none), the cornea's o, the
corners. Nothing is clipped to the image there (the PI: *"in calibrate keep everything! we need to
see the corners"*).
(Until then it was drawn orthographically, `eye_drawing`, its globe sized by the pixel size at the
pupil: about 18 % bigger than the globe's outline through the camera, which made it look like the
lids' sphere; gone.) The person moves it until it matches (decisions 1, 3, 4):

- **The globe:** its center (`center`: where the pupil is when its axis points at the camera), a
  cross to drag, and its outline, the edge to drag: its size is the globe's **radius**, typed too
  (*Globe's width in the image*): the cornea's radius stays and its center follows
  (`EyeShape::with_globe_radius`), the iris's width in the image and the eye's distance as they are
  (the decision of 2026-11-25: with the iris's width set, the pixel size, which this edge used to
  set, changed nothing the hand could see). Drawn from it and the frame's
  pupil: the **iris** (the sharpest thing to match, though near the camera's axis it's barely oval,
  so the center is placed roughly there), and the **cornea**, its cap. The eye's shape (the pupil's
  distance, the cornea's center) and kappa aren't set by hand (the PI: *"I don't think
  there is any way to do that"*): the eye model in effect's, else the typical eye's; *Advanced*
  shows them to type in, not the normal use. Its globe is the sphere through the limbus, which the
  cornea's center carries, so the cornea's o, slid along the pupil's axis, also grew or shrank the
  globe drawn (12.34 to 12.78 mm in radius for 5.7 to 6.2 mm); the o went.
- **Kappa** (5° nasal, under *Advanced*); **the eye's corners**, for the lids
  ([24.10](#2410-the-eyelids-on-the-eye-model-each-lid-on-the-globe-through-the-corners): the model
  in effect's, else the typical ones, moving with the globe until dragged); the
  camera's direction, the rig's seen from the globe. Every number can be typed with − and +
  ([UI-SPEC 13.3](UI-SPEC.md#133-setting-controls)); the arrow keys nudge the globe; the image zooms.
- **It starts from** the placement in effect if it was by hand; else from the first glint
  (`globe_from_glint`: the eye in 3D placed as placing puts it, on the camera's ray at the depth the
  default or typed distance gives, moved across the image from right behind the pupil until its
  pupil's axis through the pupil found shows the nearest light's reflection, as everywhere in the
  eye model, where the first glint is; within 0.13 mm of the truth over ±20° × ±15° on the rendered
  goggles, the light at the camera or 40° aside, where a typical eye's ratio seen orthographically
  had been 0.79 mm off; none when the light is so far off the eye's axis that its reflection would
  be off the cornea); else typical values placed as if the subject looked straight ahead. The eye's shape is the model in effect's
  (a grid's measured cornea included), else the default's; nothing else from a grid's model.
- **The reference** (decision 8): *The subject looks at the zero position on this frame* sets the
  camera's azimuth and elevation seen from the eye so the frame reads straight ahead, the globe
  staying where placed: gaze is right at zero whatever the center. The calibration then keeps each
  camera's image as an 8-bit gray PNG in its run (`images`, base64), so the zero can be
  looked at without the video, which a clinic may not keep.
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

**The model** is `oi/model/eye` with the grid's fields, so whatever reads it works as it is.
`source` `by hand`, `fitted` empty, `placed` per eye (`center`, `scale`, `shape`,
`kappa`, `zero`, `corners`); a grid's correction is taken out of effect (`FitResult::cleared`); its
gaze's `basis` is `by hand`. Its file holds `placed`, and fitting again rebuilds the model from it.
One target afterwards (decision 5) moves the globe, keeps the rest, and records the drift: how good
the placement was. A grid afterwards starts from typical values.

**Against the truth** (rendered goggles, 0.045 mm per pixel): placed where the truth puts the globe,
gaze within 0.74° over ±20° (orthographic against a pinhole camera); with the zero, within 0.22°
over ±15°; the globe 5 px off, 0.66°; its size 10 % off, 1.70°.

*Not built:* the pupil-to-glint vector placed by hand; drawing with the camera's perspective; kept
images opened to place again; a second camera on the same eye; the eye center's ratio k
([UI-SPEC 5.6](UI-SPEC.md#56-the-roi-following-the-eye-draft)) from a placement; a person's
placement measured against the truth; the globe found from ellipses over many frames (8.10, decision
6); several frames placed together; kappa from a look into the camera; `gaze.iris`
([16.6](#166-a-segmentation-network-for-videos)) reading a placement.

**Decisions (2026-11-15, the PI)**

1. **What's placed:** the globe's center and size by dragging, the cornea slid along the pupil's
   axis, kappa typed in, the camera's direction the rig's.
2. **One frame per eye;** other frames only to look (*Follow the video*).
3. **With glints, start from them,** checked and moved by hand.
4. **Kappa typed in only,** 5° nasal by default.
5. **One target afterwards moves the globe,** keeping its size and the rest, as after a grid, and
   records how far off the placement was.
6. **An alternative to the 9-target calibration, not something that works with it** (the PI's
   words). A grid ignores a placement; a placement replaces a grid's model and its correction.
7. **A third procedure of the 3D eye model** (2026-11-16; the PI: "The calibrate by hand should just
   be an option of the npoint calibration. maybe"; asked how it shows, "Third procedure").
8. **A reference eye position, with its images:** the frame placed on can be marked as the subject
   looking at zero, and the calibration keeps every image of it; the globe stays where placed, and
   the zero sets the camera's direction from the eye. Without a reference, numbers only.

#### 8.8.2 A signal the eye model computes gaze from

The eye model computes gaze from the pupil, or the pupil-to-glint vector. A component can give it
another signal (`EyeModelSignal`, `eye_model_signal.hpp`; `make_eye_model_calibration`): its
inputs, its fit on top of the pupil's (the globe and kappa still from the pupil), gaze from it, and
where it puts the eye's center (`center_seen_px`). The eye model does the rest: placing by hand, one
target, the grid, the globe, the head and the slip. The calibration is the component's, with its
own name and settings, and gives `oi/model/eye` (the signal's values under each eye's `signal`).
The DPI plugin's `gaze.dpi` is the first ([DPI-SPEC 9](DPI-SPEC.md)): P4 = zero + R × (the eye's
turn as the camera sees it) + w × P1, R from the subject's eye's cornea and lens (8.5.4: 6.4 mm in Le Grand's), w from 1.

#### 8.8.3 N targets on a file's fixations

The PI (2026-11-19): "a second kind of manual calibration. This would use data that was recorded
during a calibration type of paradigm but we don't have the timeline of the targets. Instead the
calibration procedure would get all the data from that recording (max 1 min or so) then try to
cluster it into several fixation and then give some UI to enter the position in deg of those
fixations. Then it would fit it normally. It should allow to edit the time window and maybe discard
clusters." For recordings and videos of a calibration paradigm whose targets the file doesn't say:
a clinic's nine positions of gaze, a grid another program showed.

**On a file, *Start calibration* runs on the subject's fixations** (decision 1), in every gaze
calibration with a grid; live, nothing changes. (*N targets* on a file that gives its targets stays
SPEC 16.9's draft.)

1. **A stretch of the file** (`calibration.start {component, procedure, "window": [first, last]}`, the
   file's frames; by default from the frame shown, a minute's worth): run through as fast as
   possible, nothing recorded, as the reference tracker's run is (OMLAB-SPEC 5.1); a minute of the
   file at most, and 12,000 frames (every stride-th of more). Tracking or not; refused while
   recording. With its last frame in, the run through ends (the source stops: tracking says
   finished; the app stops it, plays the file again paused where the stretch starts, and opens
   Calibrate), and what was found waits for its targets, tracking or not (phase `typing`), until
   they're typed in, the procedure is stopped, or the file closes.
2. **The rough gaze** (decision 2): the calibration's own (`oi/gaze/conjugate_angles`, from its
   model in effect) when it's there wherever the pupil is; else each eye's pupil through an average
   eye (8.8: the degrees per pixel the rig's camera gives for a point 10.4 mm from the eye's
   center), about where it was most of the stretch (its median), the eyes averaged. Rough, its zero
   unknown: enough to find fixations and tell the targets apart. A calibration that gives no gaze
   in degrees can't run on fixations.
3. **Fixations** (`fixations.hpp`): from a frame, each next frame within 1° (`spread`) of the center
   so far joins; a frame beyond it is passed over, and the gaze staying beyond for 20 ms (two frames
   at least) ends the fixation, as do a frame without gaze and a gap of more than 0.1 s; 0.15 s at
   least. The 1° widens to 3.5 times the gaze's noise (from the median step between frames): 0.5°
   of noise makes it 1.75°. (A dispersion window, I-DT, broke long fixations apart at high rates:
   its range grows with the frames.)
4. **Clusters:** fixations whose centers are within 2° (`radius`) are on one target (the closest
   two merged while closer, centers weighted by how long each lasted), numbered in the order first
   looked at. One held less than 0.3 s altogether is offered discarded: a glance.
5. **Suggestions** (decision 3): the kept clusters matched to the grid's targets (the procedure's,
   its amplitude as set now), moved and scaled (0.5 to 2 times) together onto them, one cluster per
   target, none further than half the closest two targets' distance; the matching that places the
   most fixation time wins, then the closest, the scale nearest 1, the smallest shift. How far the
   clusters spread against the targets (`scale`) says when the grid isn't what was shown.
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

**Decisions (2026-11-19)**

1. ***N targets* on a file, not a procedure of its own** (the PI, asked how it shows, chose "N
   targets, on a file" over a fourth procedure, *Calibrate from fixations*): the fit is the grid's,
   so every gaze calibration with a grid has it, and fitting its run again works as it is.
2. **In the calibration's gaze, else the pupil through an average eye** (not asked): it runs on a
   file before anything is calibrated; the 3D eye model gives no gaze until something places it.
3. **Suggested from the grid** (not asked): what's typed in starts from the grid's targets, for the
   person to check.

#### 8.8.4 The eye model fitted from eye movements, by the iris

**Status:** a procedure since 2026-11-22, *From eye movements* (`movements`), the 3D eye model's
fourth, below; an experiment before (2026-11-21), which still measures it (`tests/test_iris_fit.cpp`,
hidden: `[.iris-fit]`; it also makes the demo videos' eye models, `[.sample-eye-models]`). The PI: *"can we use the
iris to fit the model just from random movements like in the demo video?"*, *"using the correlation
between iris as the loss, and then just do a gradient on the parameters of the model"*; and of what
it can't give, *"of course it cannot fit kappa or a reference position since it doesn't know about
targets"*.

- **The loss:** each frame's iris read through the eye model and its cornea (`IrisPattern`, 8.5.1),
  against one reference frame read through the same model; the mean peak correlation over the frames
  (a frame not read counts 0). If the globe is where it is and the size it is, the iris unwraps the
  same on every frame but for its torsion; wrong, each frame unwraps as if the eye were turned
  otherwise. The reference is re-read through every model tried, so it carries no model of its own.
- **The reference, from the frames alone** (2026-11-22; the PI, of the earlier choice: *"smells like
  cheating"*): no model and nothing known of the recording. Of the frames both eyes have, both pupils
  no faster than their medians (not in a saccade), the one whose less round pupil is roundest (the
  pupil ellipse's short axis over its long one: the eyes looking nearest the cameras). One moment for
  both eyes, so each eye's torsion is zero at the same moment: with each eye its own frame, the
  difference between the eyes' torsion at those two moments reads as a turn of the cameras. **One
  reference frame for the whole fit** (the PI: *"keep one ref frame for the entire process"*): chosen
  again for each globe tried, the winner switched among near-ties (six times between two globes 10 px
  apart) and the loss jumped with it, the fit settling where a switch scored high.
- **The parameters:** each eye's globe, where it shows in the image and its size (its pixel size at
  the pupil); kappa, the reference direction and the camera stay the model's (as Calibrate by hand
  places them, 8.8.1). The size kept within
  30 % of where it starts, a plain bound: the iris alone would let it grow until the eye barely
  turns, a weak optimum.
- **The fit:** from where Calibrate by hand starts (the first glint and the nearest light, the rig's
  size), a coarse look within ±45 px and ±15 % (the correlation falls off within 20 to 30 px), then
  Nelder–Mead. On every tenth frame of the demo videos (about 390 an eye), about a minute
  (`iris_fit.hpp`: the frames, the reference, the loss and the search, the procedure's and the
  experiment's).

**The procedure, *From eye movements*** (2026-11-22; the PI: *"let's do it"*; *"No! no target
presentations for this. This is mostly thought to analyze videos that don't include a calibration
sequence. So it works with what it has. No interaction with the subject."*; *"make it work with
frames coming as if it was live … Frames are coming in, you click to start the procedure, then you
deal with frames"*). A procedure that refines (`ProcedureInfo::refines`), the only one, its run
the eye model's own ([8.1.1](#811-calibration-runs)):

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
  far the eye turned, the spread); its gaze's basis **by the iris**, a label of its own after *by
  hand*: no target has checked it.
- **Measured** (2026-11-22, the hidden tests `[.iris-fit]` and the app): on the demo videos playing,
  done on its own in 49 s, the left globe at (172.7, 111.7) px, within 3.5 px and 2.4 % with other
  reference moments, the right at (120.4, 92.9) px, within 2.2 px and 3.2 %; another run in the app,
  its reference moment another frame, (171.9, 111.5) and (120.7, 98.4) px, within 2.7 and 5.1 px: the
  runs differ by what each says it's known to. On the rendered eyes as live cameras, done in 30 s,
  the globes (−2.2, −1.3) and (+3.2, −3.1) px off the truth, the spreads 6.7 and 2.0 px. Until
  2026-11-22 it asked for 20° across each way; the rendered eyes turn 15° vertically, and it never
  ended, the globes settled after about 30 s.

**What the earlier numbers had that a setup doesn't** (until 2026-11-22): on the rendered eyes, the
reference was a frame the test made looking straight ahead (in the two-eye test also far away and not
rolled), and each frame's pupil and glints were the renderer's truth, not what the steps find; on the
demo videos, the reference came from frames 190 to 240, where a person had seen the subject look at
the center. Now the rendered frames go through the app's own steps (`pupil.centroid` and
`glints.blob`, as the demo's), nothing in them is made special, and the reference is chosen as above.

**Against the truth** (the realistic rendered eyes, their cornea ray-traced, through the app's steps:
160 frames, the eyes moving as the renderer moves them, about ±21° × ±12°; kappa 7.5° nasal, the fit
given the typical 5°; from what a setup knows: the median pupil, 30 and 39 px off the globe, and the
rig's pixel size): the globe within (−1.7, −3.9) px and 5.8 % of its size, the reference the
roundest pupil (frame 365, 0.994); the loss scores the fit above the truth (0.967 against 0.960),
the model against the eye drawn (below). With the reference made for it and the truth's pupils,
(−1.3, −1.7) px and 0.4 %; read straight, without the cornea, (−3.8, −9.9) px.

**On the demo videos** (torsion over the recording from frame 250, the reference the fit's, frame 50
for both eyes):

| The eye models | mean correlation | both eyes measured | left − right | the two eyes' gaze, left − right |
|---|---|---|---|---|
| where Calibrate by hand starts | 0.55 | 91 % | 0.29° | +23.6° horizontally, −0.4° vertically |
| fitted by the iris | 0.63 | 97.3 % | 0.26° | +7.1° (+5.7 to +9.5), +2.0° |

The fit never sees the other eye or a target, yet the eyes' gaze comes together: what's left
horizontally is about the vergence of a look 50 cm away with the typical kappa, and vertically
about the cameras' relative pitch the joint fit finds (+2.2°, below). The globes as placed from the
glints (a typical eye's ratio) were 27° apart, with 63 % of the frames measured; fitted without the
cornea, 83 %. With the steady look's reference (a person's knowledge of the video), 0.65, 97.4 %,
0.27°, +6.5° and +3.4°; on the earlier rings, 0.64, 95.7 %, 0.27°, +5.9° and +3.1°.

**The demo's eye models** (`sample-videos/JorgeEyeModels.json`, the PI: *"refit the model and save it
with the demo images"*) are this fit's: the left globe at (172.3, 111.0) px, 0.0719 mm a pixel, the
right at (119.7, 93.3) px, 0.0738 mm a pixel. Torsion through them 95 % and 0.27° (8.5.1).

**How well the globe is known: to the reference frame.** The sandwich (below) says ±0.1 to 1 px; the
reference frame moves the globe far more. On the rendered eyes, the left globe lands (−1.7, −3.9) px
off with its own roundest frame, (−1.5, −3.2) px and 3.2 mm deep with another, and (−7.1, −9.8) px
and 9 mm deep with the frame both eyes share (below). On the demo videos the left globe lands at
(172.3, 111.0), (172.6, 115.2) and (170.9, 108.8) px with frames 50, 191 and 720 as references, and
the fit on the full-quality recordings (the same frames, lossless) 2 to 3 px from the compressed
ones' with the same rule, its reference frames another. A reference from several frames (8.5.1's
open question) is what this needs; until then the globe is known to some 5 to 10 px.

**Both eyes together** (2026-11-21, the PI: *"Use binocular data and assumption that most times gaze
vectors should converge at one point or close to one point to estimate kappa"*, *"with enough
torsion like here you should be able to get all the actual values … Due to the non-commutativity
of 3D rotations"*; and, of the first try, *"Are you fitting a true 3D rigid model?"*). One rigid
model of the two eyes: the head's frame the eyes' own (the point between them, y toward the left
eye), each camera placed against its eye where its globe shows and how far (the iris's fit, above),
and turned in the head; each line of sight from the pupil seen through the cornea, the eye turned as
Listing's law says and by its torsion as measured, kappa fixed in it. Two lines of sight that meet
lie in one plane with the line between the eyes' centers: their elevations about it are equal,
whatever the distance. The disparity between them on every frame both eyes have (soft L1), with the
eye model's priors (kappa 2°, the rig's turns 10°), by `fit_with_priors`.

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
  went to 15° and the cameras' shared yaw to 7° on the rendered eyes, and on the demo videos the
  globes moved to 20 mm from the camera, where the eyes barely turn and any lines of sight meet. So
  each globe is its own eye's, by its iris, and only the three determined numbers are fitted.
- **Each globe by its iris** carries an uncertainty from the frames' own spread (the M-estimator's
  sandwich over blocks of about a second): ±0.1 to 1 px and ±0.02 to 0.2 mm. It measures the noise,
  not the reference frame's part (above) nor the model's mismatch. **What moves it** (a diagnostic,
  the assumptions taken away one at a time; measured with the reference made straight ahead and the
  truth's pupils, until 2026-11-22, not yet again): not the search, kappa or the rig. With the truth's kappa
  and the cameras as they are the right globe is still (+1.6, −4.0) px and 2.4 mm off, and the loss
  is higher there than at the truth (0.9534 against 0.9519): the loss itself is biased. It follows
  the iris: the left eye drawn with the right's iris is (−1.8, −2.9) px and 2.2 mm off, and the
  right with a third iris (+1.4, −3.6) px and 2.0 mm; the same way in both eyes (deeper, lower,
  mirrored across). So it is the model against the eye drawn (one refracting surface against Le
  Grand's two, the iris's plane and root), by an amount the iris's texture sets: 0 to 5 px and 0 to
  4 mm on these eyes. The globes' uncertainty is that, not the sandwich's.

**Against the truth** (two rendered eyes through the app's steps, 160 frames, the eyes moving
together as the renderer moves them and rolled together up to ±10°; kappa 7.5° nasal, the 5° prior's
mean away; the fit given a rig with the cameras turned wrong, the relative roll −3°, pitch −1.5°;
each globe by its iris from its median pupil at the rig's distance, the reference frame 760 for both,
its torsion −5.2°): the globes (−7.1, −9.8) px and 9.0 mm deep, (+3.8, −4.4) px and 4.7 mm; torsion
within a median of 0.15° and 0.19°; the nasal kappa 8.7° ± 0.1, the relative roll −2.4° ± 0.2, the
relative pitch −4.2° ± 0.03, the vertical alignment taking the globes' errors. With the globes and
everything free, 8.1°, −2.2° and −2.6°, but that freedom isn't safe on real frames (the demo's 20 mm
globes). With each eye its own reference frame, 8.0°, −2.9° and −2.8°; with the reference made
straight ahead and the truth's pupils (until 2026-11-22), 8.1°, −3.0° and −0.5°.

**On the demo videos** (the rig's cameras 50 mm in front of each eye through a mirror, a guess for
these goggles; the lens's center taken at the image's, which a turn of the camera absorbs):

| | the vertical disparity, median (robust SD) | torsion left − right (robust SD) | both eyes measured |
|---|---|---|---|
| each globe by its iris, kappa typical, the rig's cameras | +2.2° (0.81°) | 0.67° | 97.3 % |
| the joint fit: nasal kappa 7.5° ± 0.1, relative roll −2.4° ± 0.1, relative pitch +2.2° | −0.02° (0.49°) | 0.60° | 97.3 % |

The two eyes then move together vertically through the whole recording; horizontally they converge
6° to 10.5° (5 to 95 %), a look 35 to 55 cm away with that kappa. The gaze spans about ±40° (1 to
99 %), wide, but the subject may have looked that far (the PI, the subject: *"i may have looked
that far out or close"*). The eyes' size is what the iris determines least (the fits put it
between 0.072 and 0.080 mm a pixel, its depth kept within 30 % of the rig's, a plain bound), and
it scales every angle by as much: about ±5 %, not the span. The relative pitch follows the reference frame
through the globes: +4.2° with the steady look's, +0.8° with each eye its own roundest frame (and
the torsion then agreeing worse after the fit than before, 0.74° against 0.60°: the eyes' zeros at
two moments); the nasal kappa 7.5° to 7.9° and the relative roll −1.7° to −2.4° throughout.

*Not built:* a reference from several frames; the binocular fit as part of the procedure; the iris
of eyes whose iris shows little texture; the pupil's own refraction for gaze (8.5.2).

#### 8.8.5 One fit, several kinds of evidence (draft)

**Status:** drafted 2026-11-21 from the PI's decisions; not built. The PI: *"I am thinking also how
this should be part of the normal calibration too, the n points. Do we gain anything from doing the
iris fit on top of just the targets? should we combine the two? with some weights depending on how
sure they are? … So there could be a separate procedure to calibrate with random movements."*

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
(the PI: *"1 point could override grid to do some drift correction after an experiment"*); no order
of authority:
- **From eye movements** (new; a stretch of a file, or live a few tens of seconds looking around,
  ideally with some head roll; no targets): the globes from the iris; with two eyes, the nasal kappa,
  the cameras' relative roll and the vertical alignment. When nothing in effect gives the direction
  both eyes share, **straight ahead is their median gaze, along the rig's forward axis** (the PI:
  *"the only fallback is the average, I think. Assume the average is along the axis expressed in
  the rig"*; as `gaze.iris`'s whole file), set as the cameras' shared turn; gaze then reads its own
  basis, *movements*, until a target gives the direction. It fails where the task biases the gaze
  (a screen below the eyes, a monitor aside): a target corrects it.
- **One target:** after a grid or movements, the drift: it **shifts the globes** for the head
  having moved against the cameras (the PI: *"one target will mostly shift the eye globes to account
  for a head movement I believe"*), keeping size and kappa, and records how far off the model was. At
  one gaze position a globe that moved and a camera that turned look alike; the head moving is far
  likelier, so the globes move (an assumption, said so). Before anything else, it places an average
  eye, as now.
- **A grid:** what targets determine (size, kappa with its shared part, the globes), with the iris
  and, for two eyes, the lines of sight meeting, from its own frames, as an option (on when the iris
  is read; off to compare).

**The pupil's size, later** (the PI: *"the pupil thing comes as a variable kappa angle or
equivalently a center of the pupil that moves in the model"*): each eye's kappa at a reference pupil
size plus a slope with size, fitted when the pupil's size varies enough in the frames a fit uses,
held at zero otherwise.

*Open:* the iris's floor measured per setup, or a typed setting; the movements' stretch live (how
long, what to ask the subject).

### 8.9 The camera calibration

**The rig is the setup's; the eye model is the subject's**
([8.10](#810-what-a-calibration-reads), decision 1). The **rig**: each camera's lens, whether
it sees the eye through a mirror, where it is relative to where an eye usually is, what it's fixed to
(the head or the world), and the lights; the same for every subject, typed in once or the source's.
The **eye model**, fitted each session: where this subject's eye is relative to the camera (so the
pixel size at the eye and the camera's direction seen from it), the globe, the cornea and kappa,
starting from where the rig says an eye usually is. The iris's true width is the subject's
(the typical width, [8.13](#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)).

**The settings** (`rig.hpp`), declared with the source's cameras: for each camera, `rig.camera<N>.*`,
`fixed_to` (`head` or `world`), `mirror`, `rotation` (0, 90, 180 or 270°: how the camera is mounted. The engine turns its frames clockwise by it before anything sees them: the views, the steps, the recordings (a recording plays back with 0: its frames are already turned). Every other number of the camera, the mirror, the pose, the roll, the lens and the sensor's size, describes the image as turned; `roll` is the small turn a calibration finds and never turns the image. While tracking it changes the data the steps run on (SPEC 7.3); not while recording. A rotated camera's hardware ROI stays in its sensor's axes, so it can't be moved from the Cameras view, and *Center eye* is off for it), its pose in the rig's frame (`x`, `y`, `z`: mm forward, to
the subject's left and up from the point between the eyes, the head at rest; through a mirror, the
camera's image in it; `yaw`, `pitch`: where its axis points, Fick angles with the subject's signs,
SPEC 9.3, yaw 180 facing the subject; `roll`, the image's turn,
[8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)), its lens (`focal_length`, `pixel_size`, `principal_x`,
`principal_y`, `k1`, `k2`, `k3`, `p1`, `p2`, as OpenCV's) and the sensor's whole size
(`sensor_width`, `sensor_height`, [8.12](#812-the-eyes-places-parallax-and-the-head)); shared, the
lights (8.9.1). Where the eyes are is the head model's
([8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)): a typical head's,
63 mm apart, until a calibration finds this subject's.

Each eye sees a camera from its own side and distance, worked out from the camera's pose and where
the eye is (a typical head's, else the head model's): nothing typed is from an eye. A source that
knows its geometry places its cameras facing the eye they see, aimed at its pupil looking straight
ahead (`camera_facing()`); with nothing kept or given, a camera faces the eye it sees (a typical
head's) at 50 mm through a mirror, an 8 mm lens on 3.45 µm pixels (`default_camera_rig()`). **The
pixel size at the eye** is a pinhole's at the pupil, `pixel_size × (distance − pupil distance) /
focal_length` (`CameraRig::mm_per_px(depth)`), `distance` from the camera to that eye's center
and the pupil's distance the eye's (the eye model's; the default eye's, 10.4 mm, where eyes usually
are), the rendered eyes' exactly. The globes placed
in 3D (8.12) use the pinhole (focal length, pixel size, principal point, sensor size); the eye model's
own gaze is orthographic about the globe. *Not used yet:* the distortion (8.10, decision 11).

**Steps read the rig from the settings' snapshot** (`SettingsSnapshot::rig()`, 2026-11-24;
[8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft), (c)): the `rig.*`
settings decoded when one changes, a part per camera with the lights copied in, the same object in
every snapshot until then. `calibration.list` lists, under `rig`, whether every camera is known
(`known`).

**Kept with the profile** (the PI, 2026-11-23, in place of 8.10's decision 4: *"lets put the rig
settings in the profile … it does not depend on the user so it is calibrate once and keep with the
profile. Maybe in the future we'll add ways to export just the rig and copy to other profiles"*): the
`rig.*` settings are the profile's like any other, saved with it, and a change to them (typed, or a
camera calibration) is an unsaved change; a built-in profile is kept by *Save as…*. Where the profile
gives none, the declared defaults: nothing is copied into the rig from a source when it is chosen, when a profile loads or
at Start ([8.15](#815-the-rig-is-settings-sources-deliver-frames-draft)). The built-in profiles carry the rig of their camera type,
written once into their files, and a rig is started from one by copying its profile. A profile that is loaded puts the rig back as
it has it (`reset_to_defaults` resets `rig.*` with the rest). `rig.reset {"camera": N}` puts a camera's back as the profile has it
(the declared default for a value it gives none), `rig.reset {}` what they share. Nothing is kept on the computer (`rigs.json`
went). **Recordings and
calibration records keep a copy:** a recording's rig is the cameras' while it plays (the profile's set
aside); a calibration record's runs have the `rig.*` settings and each view's camera (`frames.cameras`), and a
refit uses both.

**Who reads it:** the 3D eye model (each camera's place and lens; the lights, for the cornea's center
from the glints) and every reader of where the globe is (8.12); `head.sensor` and `head.slip`; the
regressions (an average eye's map, the shift rule's range: 8.10); `gaze.iris`; and every procedure
that shows targets, placed on the rig's screen (`rig.screen.*`).

**Settings · Rig** (8.10, decision 3; [UI-SPEC 4](UI-SPEC.md#4-setup)), a view of the profile before
Data pipeline, draws the rig in 3D and edits it, with what every camera would see (`rig.preview`,
drawn by a source that simulates eyes, `SourceInfo::preview`). In the Data pipeline a *Rig* box at
the start of the calibration band, with lines to what reads it, opens it.

**How it's calibrated** (8.10, decision 2): typed in, or the source's; or by the Cameras stage's
procedures, by the iris and with the printed dot grid (the old OpenIris's camera calibration tool,
2026-11-22: [8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft) (d)).
*Not built:*

- **From the device:** a headset's own calibration of its cameras ([VARJO-SPEC](VARJO-SPEC.md)
  question 6). **The mirror checked by a grid:** the pupil moving left or right as the eye turns to
  the subject's right says it. Neither asked for yet.

#### 8.9.1 The lights

The lights are the rig's, not each camera's (the PI, 2026-11-11): `rig.lights`, each in mm from
the point between the eyes (x forward, y left, z up), all fixed to what `rig.lights_fixed_to`
says, the head or the world. The 3D eye model reads them: to place the globe by hand from the
glints ([8.8.1](#881-the-eye-model-placed-by-hand)), for the cornea's center the slip
follows (8.12), and for where DPI looks for P1 (`eye_glint`, [DPI-SPEC 7](DPI-SPEC.md)).
To change: each camera will list the lights it sees
([8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft), decision 2).

**The lights change while tracking** (2026-11-25, the PI: *"lights can be added and changed live, they do not affect the data
pipeline much"*): `rig.lights` and `rig.lights_fixed_to` are live like the rest of the rig (not while recording or calibrating).
The steps read the lights from the rig in the snapshot, which is decoded again when a rig setting changes, so they follow at the
next frame. A fit on the glints (the eye model with `use_glints`, DPI's) was made with the other lights: it is forgotten when a
*person* changes them (the interface or a remote client; a source's own sync is not a person), and a fit on the pupil alone is
not. The glint steps' expected count does not follow the number of lights yet (their `Max count` is a setting).

### 8.10 What a calibration reads

**Each calibration reads its own list** (decision 5), fixed in its `declare()` (`require`,
`can_use`), and uses each one the pipeline gives. An optional input can be disconnected in its card
([18.3](#183-connections)); there are no other switches. **[open]** `gaze.eye_model` has one,
`use_glints` (off by default: the pupil-to-glint vector in place of the pupil). Should it go, so the
eye model uses a glint whenever the pipeline gives one?

**The eye model knows its signals, each with its role,** and its fit does what it can with those
there; nothing to configure. The roles are the plan (decision 6); the last column is what it reads:

| Signal | Its role | Read now |
|---|---|---|
| Pupil center (required) | the eye's rotation: the pupil turns on a sphere around the globe's center | yes |
| Pupil ellipse | the pupil's axis from its shape: the rotation without the globe's place; over many frames, the globe's center | no |
| Glints, with the lights (8.9) | the cornea's center in 3D: follows the camera moving against the eye | to place the globe by hand; the pupil-to-glint vector (`use_glints`); the eye's center for the slip (`head.slip`, 8.12) |
| Iris size or ellipse | the eye's distance (the pixel size at the eye); its shape, the axis | the size, for the pixel size (8.13) |
| Eye corners (webcam) | where the eye is in the head | no |
| Torsion | the third angle of the eye's orientation | yes |

A component can give the eye model a signal of its own
([8.8.2](#882-a-signal-the-eye-model-computes-gaze-from)): `gaze.dpi`'s P1 and P4.

**A regression stacks all its inputs** in one vector (each point's x and y, a vector's numbers) and
regresses gaze on it (decision 8). It learns their combination itself: given the pupil and a glint
it finds weights near 1 and −1, a little different where the system is a little nonlinear (decision
7). It also fits without each optional input; gaze from such a fit is labelled `fallback` (8.8).

**The eye image's points moving together** are mostly the head moving against the camera. No
calibration takes that out itself: the slip estimator (`head.slip`) finds the eye's center in the
image (from the pupil and a glint, or from `dpi.center`'s P1 and P4) and how far the head moved
against its cameras, which the eye model follows (8.12).

**Decisions (2026-11-11)**

1. **The camera calibration is the rig; the eye model is the subject** (8.9).
2. **Typed in first; a tool later,** copied from the old OpenIris's with the PI's permission.
3. **Settings · Rig** draws the rig in 3D and edits it; a button there opens the camera calibration
   tool (*not built*, with the tool).
4. **The rig is saved with the cameras,** on their computer (by serial number), for every profile
   that uses them; a source that knows its geometry gives the start. The screen is part of the rig
   (Calibrate's *Targets are shown on* shows the same numbers), its settings kept with the profile.
   Every recording and calibration record keeps a copy.
5. **Each calibration has its own list of the signals it can use,** fixed in its `declare()`; the
   thin regressions stay (8.6). No switches beyond disconnecting an optional input (the PI: "Let's
   not try to make the calibration so configurable").
6. **The eye model's roles are the plan, not the next step** (the PI: "too complicated for now").
7. **No common mode:** a regression's inputs go in as they are, their average not subtracted.
8. **A regression's terms:** linear by default; quadratic, cubic and interaction terms are options,
   off by default (`RegressionTerms`; `calibration.<component>.quadratic`, `.cubic`, `.interactions`,
   not in `gaze.embedding`), on the standardized inputs, linear only past 12 inputs; λ chosen by
   left-out targets. Cubic terms need more than 9 targets.
9. **Each part of the rig is fixed to the world or to the head** (the PI): every camera, with its
   lights, and every display. World-fixed: a desk camera, a webcam, a remote tracker, a screen (a
   chin rest keeps the head still, but they're the world's). Head-fixed: a headset's or goggles'
   cameras, a scene camera, a VR display. **The two most distinct cases** (the PI): a desktop screen
   and eye tracker, and a VR headset (8.11). *Not built:* a display's (the screen is the world's).
10. **A still head teaches a fit nothing about a shift:** with the head still through a grid, the eye
    never moves across the image, so any mix of the pupil and a glint (or P1 and P4) fits the
    targets equally well; the fit has to be told that the two go near 1 and −1, while still letting
    them differ a little. Decision 12 is how.
11. **The lens: room for the full model, with defaults** (the PI): OpenCV's focal length, principal
    point and distortion (k1, k2, p1, p2, k3), at their defaults (no distortion, the center, square
    pixels) until the tool or the device measures them; what uses them takes more as it needs.
12. **A common shift of an eye image's points isn't gaze: a rule in the fit** (the PI): a penalty
    on how much the fitted gaze changes when all the points move together, over a few mm per rig; a
    quadratic form in the coefficients, so no made-up frames, stated in the model.
    `RegressionOptions::invariant_shifts`: for every frame, each of the 8 shifts of ±r px (x, y,
    both), r the range over the rig's pixel size at the eye; the model's `invariance` and each eye's
    `invariance_px` say so. On the library's test a 15 px slip leaves gaze within 0.3° with it, over
    1° off without. **An option of each regression that reads points in an eye image** (the PI: "the
    embedding does not need to follow that rule"): `gaze.pupil` with a glint (`invariance`, 3 mm by
    default, 0 off). With the pupil alone it has nothing to act on.
13. **DPI's calibration reads P1 and P4 as two points** (the PI), not P4 − P1: the fit finds P1's
    weight, near 1, a little different where the system is slightly nonlinear, while P1 and P4
    moving together isn't gaze. In `gaze.dpi`, the 3D eye model with DPI's signal (8.8.2,
    [DPI-SPEC 9](DPI-SPEC.md)): P4 = zero + R × u(gaze) + w × P1, w held at 1 within ±0.02 on a
    grid; one target sets the zero (before a grid, with the subject's eye's R from its cornea and lens, 8.5.4, and w = 1).

### 8.11 Frames and references

Cameras can be fixed to the world or to the head, which, the PI said, "will matter for head movement
math and for how we decide what coordinate systems and references we use" (8.10, decision 9). It
answers [VARJO-SPEC](VARJO-SPEC.md) questions 9 and 10 and [21.9](#219-open-questions) question 8;
[8.12](#812-the-eyes-places-parallax-and-the-head) builds on it.

**The frames are those of [SPEC 9.2](SPEC.md#92-3d-frames-calibrated-data):** the camera's (OpenCV),
the head's (x forward, y left, z up, origin between the eyes), the world's (the head's axes at its
reference, origin midway between where the rig says the eyes usually are), and the screen's (mm from
its center, x right, y up; and pixels). The rig says which frame each camera and the lights live in.
**A head-fixed camera** sees the eye in the head's frame, no head pose needed. **A world-fixed
camera** sees it in the world's: eye in head = (head in world)⁻¹ × eye in world, the head's pose from
the setup's one head step (8.12): `head.fixed` with a chin rest or bite bar, `head.sensor` with a
free head (a head tracker, or a webcam's view of the face through the camera's place in the rig).

| | Desktop screen and eye tracker | VR headset |
|---|---|---|
| Cameras, displays | fixed to the world | fixed to the head |
| The world's frame | the rig's: the head's axes facing the screen squarely | the headset's tracking space, its heading zeroed at rest |
| Head pose | `head.fixed` (chin rest), or `head.sensor` (webcam, tracker) | `head.sensor`, from the headset |
| Eye in the head | the eye in the world, the head's pose undone | what the cameras see |
| A target's direction from each eye | from its place on the screen, the eye's place and the head's pose | from the display's geometry, in the head |
| Gaze on the display | where each line of sight meets the screen | where it meets the display, in the head |
| Gaze in the world | the eye in the world, before undoing the head | the head's pose times the eye in the head |

Other rigs mix the two: a head-mounted tracker in front of a screen has the headset's eye math and
the desktop's screen, which then needs the head's pose. *Not built:* a display fixed to the head
(the targets are on the rig's screen, the world's, in every rig).

**Relative to:** the head, `oi/gaze/angles`, `direction`, `eye_orientation` (decision 1); the world,
`oi/gaze/world` (decision 3), `oi/head/orientation` and `position`; the screen,
`oi/gaze/screen_point`; the tracker's own space, `oi/head/tracker_pose`; the camera that sees the
face, `oi/head/camera_pose`.

| Reference (zero) | What it zeroes | Set by | A correction (one target with a model in effect) |
|---|---|---|---|
| The eye's straight ahead | each eye's angles | one target (8.8): the eye model's place, a regression's offset, DPI's zero | re-takes it |
| The head, fixed (8.12 part 4) | the head's place in the rig: left, up, roll | every fit that places the eyes: the head model's `head` | re-takes it; keeps `at_calibration` |
| The slip's reference | the slip: where each eye's center was seen | the eye model's `center_seen_px`, with every fit that places the eyes | re-takes it |
| A head tracker's rest | the head's heading and position in the world | `head.reference`, with the one target (decision 4) | re-takes it |
| The world's | the head's pose, gaze in the world | a desk: the rig; a headset: its tracking space, the heading zeroed | none: it is the rig's |
| The torsion reference | torsion | the 3D eye model's procedures, with the model (8.5.1) | only when none is in effect, or its switch (`torsion_with_one_target`) says so |

**References and models (2026-11-25, the PI).** A calibration does two things: it **fits a model**, what the
subject is (the eye's shape, kappa, the eyes' distance), and it **takes a reference moment**, what straight ahead
and the head at rest are, the zero. One target at the center takes a reference moment alone: a correction
re-takes the references and keeps the model. The zero is a direction in the head's frame, set by the moment the
subject fixates the reference target with the head at rest: head fixed, the head's axes (yaw and pitch assumed 0,
the screen's center straight ahead); head free, the tracker's rest heading. Angles stay relative to the head, so
each eye reads its own parallax at the center target (about 3° each at 60 cm).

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
   3 mm forward with 2 mm left, 1.5 mm down and 2° of roll): the depth is found within 0.3 to 0.8 mm; pinned, the
   move goes into the height (0.84 mm for 3 mm) and the eyes' distance. *Not covered:* goggles with the
   pupil-to-glint vector get a depth move wrong (3.7° of gaze error before, 6.5° after, the eyes' distance beyond
   its spread); and the slip step knows nothing of the depth (its reading is off by 0.7 to 1.4 mm in the height
   when the head also moves forward), which the correction's message shows. The head's yaw and pitch stay pinned:
   a pitch looks like a vertical gaze offset in both eyes, and is folded into the height (0.18 mm per degree); a
   pitch about the chin's axis is not modeled.
4. **A correction keeps a sample of the head's displacement:** the head model's `corrections`, each `{time,
   since_calibration, since_last, slip}` (left, up, roll), the slip step's reading over the same frames in `slip`
   (null without the step). The slip predicts the move since the last reference (it re-takes its reference, the eye's center as seen then, `center_seen_px`, at
   each correction: the correction fits the whole displacement from the raw image, so it must start from zero
   slip, or the move is counted twice); what it missed is said in the message ("the slip step had predicted it to
   within 0.02 mm and 0.0°"). On the rendered eyes (`tests/test_drift_correction.cpp`) the correction finds the
   head within 0.01 mm and 0.06°, and the slip had it within 0.03 mm and 0.1°.

*Not built:* a tracker's `at_calibration` (how far its heading has drifted since the calibration); the head pose
as its own record of six dimensions; a correction's `error_deg` is the model's without the slip step's following
(a correction does not read the slip), so with the slip on it reads larger than the gaze people saw.

**Zeros by rotations, never by subtracting angles:** a tracker's head in the world is
Rz(−heading at rest) × its pose, its position less the one at rest turned the same way; exact for a
rest posture pitched or rolled (VARJO-SPEC question 9).

**Decisions (2026-11-11)**

1. **Each eye's angles are relative to the head, in every rig** (SPEC 9.2): a world-fixed camera's
   view has the head's pose undone, a head-fixed camera's is already in the head; gaze on the screen
   and in the world are their own outputs. Built in the 3D eye model (8.12 part 5). *Not built:* a
   regression's gaze in the head's frame (its targets are the rig's).
2. **A headset's world keeps gravity's up, and zeroes only the heading at rest:** pitch and roll
   relative to gravity (what counter-roll and the otoliths care about), yaw relative to where the
   subject faced at rest. Varjo's tracking space is taken to have gravity's up: to check on a real
   headset. A desktop's world is the rig's: nothing to zero.
3. **Gaze in the world is an output** whenever the head's pose is measured: the head's orientation
   times each eye's in the head; not with a chin rest, where it would equal gaze in the head.
   `oi/gaze/world` (per eye, a unit vector and its Fick angles), the 3D eye model's, when the eye's
   camera is on the head and the head is measured. *Not built:* with the cameras on the world (a
   webcam); both eyes together (20.2).
4. **The eye's one target also zeroes the head** (21.9, question 8): looking at the center with the
   head at rest, one run places the eyes (8.8) and, when a tracker measures the head, takes its
   heading (decision 2); on a desk there's nothing to take. A blended calibration (8.1):
   `head.reference` has no procedure of its own and joins any `one_point`
   (`Calibration::joins`), keeping the tracker's median heading and position, `oi/model/head_reference`,
   for `head.sensor`. The device's own pose is `oi/head/tracker_pose`, the zeroed one
   `oi/head/orientation` and `oi/head/position`.

### 8.12 The eyes' places, parallax and the head

Where each eye is in 3D, and what follows from it: each eye's own direction to a target (the
parallax), the head's pose, and the slip of the head against its cameras. For three kinds of setup:
head-fixed trackers (a chin rest, a bite bar; the most used), head-mounted trackers (goggles) and
VR headsets. It builds on [8.11](#811-frames-and-references), whose decisions stand; the sensors a
head-mounted tracker needs are [9.2](#92-sensors-are-sources-draft). Its parts carry the labels
the code cites (parts 1, 1b, 2a, 2b, 3, 4a to 4e, 5); the decisions are at the end.

**The setups**

| | Head fixed (chin rest, bite bar) | Head-mounted (goggles) | VR headset |
|---|---|---|---|
| Cameras, displays | fixed to the world | cameras on the head; a screen or a laser grid in the world | on the head |
| The head's pose: the setup's one head step (decision 17) | `head.fixed`: where the rig puts the head, as the calibration found it | `head.sensor` from a sensor (an IMU, 9.2: *not built*); none without one | `head.sensor` from the headset's tracking |
| What moves against the cameras: the slip | the head in the chin rest, a drift through a session | the goggles on the head | the headset on the head |
| Each eye's direction to a target | from the target's place on the screen and the eye's place | as on a desk, the head facing the screen while calibrating | from the display, the target's distance and the eye's place |

**The frames, and who gives each transform** (SPEC 9.2's frames: camera, head, world, screen):

| Transform | What it is | Who gives it |
|---|---|---|
| camera → world (a camera on the world) or camera → head (on the head) | the camera's pose and lens (`RigCameraPose`) | the rig (decision 10): `rig.camera<N>.*`, typed in or calibrated ([8.9](#89-the-camera-calibration)); a camera on the head moved by the slip (`CameraSlip`) |
| head → world | the head's pose, `oi/head/position` and `oi/head/orientation` (`HeadPose`) | the setup's one head step (decision 17), never fitted (decision 16); with cameras on the world, moved by the slip (`head_slipped`) |
| globe → head | each eye's center of rotation in the head's frame | the 3D eye model's calibration, every procedure: the head model's (`oi/model/head`) `place_mm` through its `head` |
| screen → world | the display | the rig |

The world is SPEC 9.2's: the head's axes at its reference (x forward, y left, z up), the origin
midway between where the rig says the eyes usually are. The eye's own frame (turning with it:
cornea, pupil, torsion) stays inside the eye model. The transforms are composed as rotations and
translations (`into_head`, `pose_in_head`, `head_slipped`, `cameras_slipped`), never as shifts in
the image (part 5).

**Part 1: the parallax** (decisions 1, 2 and 6)

- A procedure's targets are angles from the point between the eyes (h, v), each a point where
  that direction meets the screen at `rig.screen.distance`. **Each eye is fitted on its
  own direction to it.** `eye_target()`
  (`eye_places.hpp`) gives the Fick angles from an eye's place to a target; `eye_to_screen()` the
  way back. On a screen at 60 cm each eye turns about 3° inward to look at its center
  (atan(31.5 / 600)), and the vergence there is about 6° (3.6° at a headset's 1 m).
- Before every fit, live and when fitting again from a file (from the file's settings, with any
  changed), the core sets each collected frame's `TaggedSample::eyes` (`place_eye_targets()`): each
  eye's direction to its target from where the eye model last found the eyes, else where the rig
  says they usually are (`eye_places()`). The 3D eye model and every regression's per-eye fit (its
  targets, its range, one target's drift, an average eye's map) use them; a fit of both eyes
  together (the webcam network's) uses the target as shown. The calibration record's runs keep both
  (`eye_targets`, [file-formats.md](../file-formats.md#calibration-files-calibrationsjson)).
- **Each eye's range** (`GazeRange`, 8.8's `basis`) is the lowest and the highest h and v of its own
  targets, which are lopsided: the left eye's ±10° grid at 600 mm is −7° to +13°.
- **Two conventions** (decision 2). Gaze relative to the head (`oi/gaze/angles`, `direction`,
  `eye_orientation`, the conjugate angles, vergence) has zero looking parallel, straight ahead along
  the head's x axis, in every rig (8.11, decision 1). Gaze on the screen (`oi/gaze/screen_point`,
  `conjugate_screen_point`) is where each eye's line of sight from its place meets the screen (both
  eyes together: from the point between them), in mm from the screen's center (x right, y up) and
  pixels from its top-left, with no degrees (decision 6): the head's angles are the degrees, and
  the converters ([SPEC 9.4](SPEC.md#94-converters)) give a stimulus program's own units from mm.
  The app's gaze dots are drawn the same way.
- **Simulated eyes converge, as one subject.** A source that simulates eyes gives its
  `SimulatedSubject` (`FrameSource::subject()`, `simulated_subject.hpp`; a camera or a recording has
  none: its subject sees the targets on their own). A target is shown to it with its distance
  (`look_at`; `kFarAway`: both eyes along one line), and it turns each eye to the target from the
  places the source gives: the rendered eyes from their subject's eyes, the synthetic eyes and the
  simulated Varjo headset from a typical head's. The reaction (`kSimulatedReactionS`, 0.15 s of the
  frames' clock), holding still on the target and its tiny tremor are the subject's, once; what the
  eyes do while no target is held is the source's own. The subject knows nothing of cameras or
  images, and is where realistic eye movements (saccades and the rest: the PI's VisiomLab eye
  movement simulator) would come in, in place of the sources' own free movement. *Not built*, not
  now. The head's
  geometry it reads (`eye_target`, `usual_eye_places`, the screen's) is in `eye_places.hpp`, with no
  calibration in it.
- *Not built:* the presenters' messages carrying points (a place on a screen; a direction and a
  distance in a headset), so a program that leads with its own targets gives each eye's direction
  too (roadmap, Next 1); a headset's targets at 1 m
  ([VARJO-SPEC 11](VARJO-SPEC.md#11-targets-in-the-headset-draft), decision 2).

**Part 1b: where each eye is, from the eye models** (decisions 3, 5, 8 to 12)

- **The rig is known** (decision 10). Each camera points at the pupil of an eye where eyes usually
  are, looking straight ahead (a camera that sees both eyes: midway between them), and that pupil
  shows at the lens's center, placed in the image by the sensor's size
  (`rig.camera<N>.sensor_width`, `.sensor_height`; 0, not known, leaves the camera's pose unknown
  and the eyes where the rig says). `eye_center_from_image()` and `camera_seen_from()`
  (`eye_model.hpp`) are the pinhole of the rig's lens.
- **Each eye's place:** the 3D eye model's calibration (decision 8) puts the globe's center, where
  the fitted eye shows it in the image, on its camera's line of sight at the head's distance as the
  rig says (decision 11). A grid and one target then fit again from there, with the eye's own
  direction to each target and the camera seen from there, until the place moves less than 0.02 mm
  (up to 4 passes). Placing by hand lifts the placed globe the same way, and takes the camera's
  direction from there unless the zero aims it.
- **Kept in the head model, `oi/model/head`** (8.14), fitted beside the eye model: each eye's
  `place_mm` (in the rig's frame, as at calibration) and, from both, the head (`head`: `left_mm`,
  `up_mm`, `roll_deg`, `eye_distance_mm`), which the calibration's message states, and
  `at_calibration`, the same four numbers as the calibration found them: a correction (one target with
  a model in effect) keeps it and says how far `head` has moved from it. A fit that places no eye
  takes the head model in effect out.
- **The camera's direction isn't fitted** (decision 12): a grid fits the eye's place in the image,
  the pupil's distance and kappa; the camera's direction and roll are the rig's camera seen from the
  globe (`camera_from_globe`, part 5). So the rig must be right: on a bench, a rig 9° off in
  azimuth, 6° in elevation and 4° in roll left gaze about 3° off, even with a correction.
- **What matters most** (decision 9). *Sideways:* each eye's direction to a target (3 mm at 60 cm:
  0.3°). *Up and down:* the head's roll (5° moves the eyes 2.7 mm apart vertically: an apparent
  vertical vergence of about 0.5° if left out). *Depth:* little for the targets, the most for the
  pixel size at the eye (10 mm nearer a camera at 50 mm is 20 %): the calibration's, as far as the
  camera has come nearer or gone since, the pupil's depth the eye's own (part 5).
- **The Rig tab** draws a typical head's eyes, dashed (decision 5), and this subject's eyes solid,
  where the head model has them, moved with the head (part 4e). The rendered eyes' subject can sit
  off from where the rig expects it (RENDERED-EYE-SPEC 6).
- Where eyes usually are is a typical head's: 63 mm apart (`kTypicalEyeDistanceMm`, the head
  model's default), half to each side (`usual_eye_places()`); no setting (8.14, decision 4).
- *Not built:* the eye's depth fitted, and the head's distance, yaw and pitch typed in (decision 11);
  a source's own measure as the default (a headset's IPD: Varjo reports the one it's set to); the
  real sources' sensor sizes (the Varjo headset's, the webcam's, the Teledyne cameras'), typed in
  until then.

**Part 2: the slip** (2a, tracking it; 2b, following the head)

The PI: "first let's make sure we can track the slip"; then "the thing that moves is the head. Then
the calibration should take head into account to adjust the centers".

- **Each eye's center in the image** is worked out inside `head.slip` (2026-11-26: the core's
  `eye.center` step and its `oi/eye/center` are gone from the core; the PI found *Eye's center
  (slip)* a confusing name beside *Slip*, and wanted one box that takes the information it can and
  decides whether the head slipped). It is where the eye's center of rotation is in the image, which
  moves when the eye moves against the camera and not when it turns ([UI-SPEC
  5.6](UI-SPEC.md#56-the-roi-following-the-eye-draft)'s measure). q = (1 + k)·glint − k·pupil, with
  the first glint (the one the eye model's pupil-to-glint vector uses), mapped about the lens's
  center to the center's image by a 2 × 2 map (`SlipGeometry::to_center`; a single scale when the rig
  doesn't give its sensor's size), for each of the frames before. The steady center is the median over
  `pipeline.head.slip.window` (2000 ms, slow by design: the PI, "slip has to be slow, quite slow; we
  cannot expect to estimate fast head movements in the slip box", which a head sensor does) of at most
  200 of them, evenly spread: one frame's center wobbles a little as the eye turns. A step that gives
  `oi/eye/center` itself (the DPI plugin's `dpi.center`, from P1 and P4, which its calibration keeps
  as `center_seen_px`) is read in place of q when the profile has one.
- **k and the map from the rig** (`slip_geometry`, `slip.hpp`): the eye's shape (the eye
  model's, else the default's) where the head model has this eye (else a typical head's), moved
  through its camera's pinhole, with the nearest light's reflection. The 3D eye model's grid fits
  each eye's k, the one that keeps the center still across its targets, and keeps it as the
  cornea's center it measures (8.5); k comes back from the shape, the same, and later one-target
  runs keep the shape.
- **Which glint is the cornea's** (the PI: P1 is much brighter): `glints.blob`'s first glint is the
  nearest to the pupil of the spots with at least a quarter of the brightest's light; the others
  follow, nearest first. Telling the glints apart is open (the roadmap's *Which glint is which*).
- **Where the head was:** each fit, a grid or one target, keeps per eye where the slip estimator puts the
  eye's center while it collected (`center_seen_px`, the median, with the shape the model will have
  where the fit found the eye).
- **`head.slip`** (part 4c), a frame-set step before the eyes, gives `oi/head/slip` for this frame,
  predicted from the frames before (decision 14), read from the past (`reads_from_past`: the
  pupil's center and the first glint, so the step needs no output of a step that runs after it).
  From each eye's steady center, each eye's place moved along its camera's line of sight at its
  depth, against where `center_seen_px` puts it: how far that eye moved, left and up. The two make one move (`head_move_from_eyes`, `eye_places.hpp`): of the
  point midway between the eyes, and the line between them turning (right ear down +). One eye
  seen: its move, with the roll held from when both were; none in the window: the last slip, held;
  a new calibration starts from no slip. Fields: `left`, `up`, `roll`, `moved` (how far the eye
  that moved most has moved), `what` and `range` (beyond `pipeline.head.slip.range`, 3 mm: the
  warning). Not measured without the head model's `place_mm` and the eye model's `center_seen_px`.
- **What moved, from the rig** (`what`, from the eyes' cameras' `fixed_to`): cameras on the world (a
  desk, a chin rest), the head moved, and the eyes with it against a screen; cameras on the head
  (goggles, a headset), the cameras slipped on it.
- **Gaze follows it** (`calibration.gaze.eye_model.follow_head`, on): the eye model moves with the
  globe (part 5). Off: the model as calibrated, the slip still measured and warned about.
- **The app's status bar** says *Head moved N mm* (*Cameras slipped N mm* with the cameras on the
  head), amber beyond the range.
- DPI's center from P1 and P4 is `dpi.center` (DPI-SPEC), kept as `center_seen_px` by `gaze.dpi`; the
  slip estimator reads it when the profile has that step. A DPI variant of the estimator, so a DPI
  rig has one box too, waits for the DPI plugin's glint work to land.
- *Not built:* a center seen for a model placed by hand, so the slip follows a placement by hand;
  a regression's angles following the slip (its screen points do, part 4e); the ROI following
  (UI-SPEC 5.6); `head.slip` in the built-in profiles.

**Part 3: the head in the world** (the head pose box of 8.11)

The PI: "let's build the head pose and head calibration. Even if simple, we need something to work
around."

- **Who measures the head keeps their own pose:** a head tracker's in its tracking space,
  `oi/head/tracker_pose` (the Varjo source's; later an IMU's), and a camera's view of the face,
  `oi/head/camera_pose` (`face.mediapipe`'s, with the camera's index). The head in the world is
  `oi/head/orientation` and `oi/head/position` (8.11, decision 4).
- **`head.sensor`**, a head-free setup's head step, gives the head in the world every frame, from
  the first there is:
  - a tracker: Rz(−heading at rest) times its pose, its position less the one at rest turned the
    same way; pitch and roll stay relative to gravity (8.11, decision 2). Until a reference is set,
    the world is the tracker's space;
  - a camera's view of the face: the face's pose turned and moved by the camera's place in the rig
    (`rig_camera_pose`: x from the head toward the camera, z the image's up). The position is the
    point between the eyes: the face step's generic face has it at its origin, midway between its
    outer eye corners (2026-11-21; it was the nose tip, 43 mm off);
  - neither: not measured.
- **`head.reference`** sets a tracker's reference (decision 16): a calibration with no
  procedure of its own that joins any `one_point` (`Calibration::joins`, a blended
  calibration, 8.1). When the gaze calibration's one target ends well, the core runs its fit on the
  same frames: the median heading and position over the run, `oi/model/head_reference` (`yaw_deg`,
  `position_mm`; the heading's spread as its quality), said in the run's message. No tracker:
  nothing set.
- **Gaze in the world, `oi/gaze/world`** (per eye: a unit vector and its Fick angles; 8.11,
  decision 3), from `gaze.eye_model`: the head's orientation times the eye's line of sight in the
  head, when the eye's camera is on the head and the head is measured this frame.
- **Profiles:** both Varjo profiles have `head.sensor` and `head.reference`; the webcam's (MediaPipe)
  and the face video's (SAM) `head.sensor` after the face step; the DPI rigs' `head.fixed`. The
  Monitor's head panel shows the head in the world (UI-SPEC 6.2).
- *Not built:* gaze in the world
  with cameras on the world (a webcam with a measured head: the eye in the head is the head's pose
  undone from the eye in the world, 8.11); both eyes' gaze in the world; an IMU (sensors as
  sources, 9.2); a tracker's reference without a gaze calibration; fitting a calibration run again
  doesn't run the joined fits.

**Part 4: the globes in 3D, rigid with the head** (decisions 13 to 17)

The PI: "we have two eye centers. One from the rig that is approximate based on an average person.
And then the one you actually get during calibration. Do not confuse those. We should never use in
the pipeline the eye center from the rig." And: "we do need to be able to map the eye globe in
image coordinates to a 3D position of the globe."

- **Two eye centers, never mixed.** A typical head's eye (`usual_eye_places()`), an average
  person's, places the cameras and lights and draws the rig; in the pipeline it is only the
  **default eye model** (decision 13), in effect until a calibration finds the eye and marked so
  (`calibrated` false): a starting point (where DPI looks for P1 and P4, the slip estimator's geometry),
  never a measure; torsion and the eyelids don't use it. The **globe** is this subject's eye, as a
  calibration found it.
- **The globes, set in the image and lifted to 3D** by every procedure (by hand, one target, a
  grid; part 1b). What's kept is what the calibration measured, in the head model: each globe in
  the rig's frame as it was then (`place_mm`), and the head those give when both eyes are placed
  (`head`). The globe in
  the head's frame is `head`⁻¹ × `place_mm`; the distance between the eyes is the distance between
  the globes. **Rigid with the head:** a globe in the world is the head's pose times its place, in a
  camera through that camera's pose; when cameras on the head slip, the globes move in their images.
- **The head, fixed or measured, never calibrated** (decisions 16 and 17). Head fixed:
  `head.fixed`, where the eye model's calibration found the head (sideways, up, roll; decision 12),
  forward, yaw and pitch 0 (decision 11), level at the origin before a calibration. Head free:
  `head.sensor`, this frame, before the eyes. Everything reads `oi/head/position` and
  `oi/head/orientation`; no step means no head.
- **The slip, predicted** (decisions 14 and 15): the one thing the eyes measure about where the head
  is against its cameras, from the past frames' eyes (`head.slip`, part 2), for the search aids and
  the calibrated data alike. With cameras on the world it moves the head against them
  (`head_slipped`: the head's pose, then the slip); with cameras on the head it moves what's on the
  head against the head the calibration found (`cameras_slipped`, a `CameraSlip`: a rotation about
  the point between the eyes, then a translation), the head's pose untouched.
- **Frame-set steps with the past** (parts 4b and 4c): they get the past window and the models, as
  eye steps do (`FrameSetContext`, `pipeline.hpp`: the frame set, the settings, the sample, the
  models in effect, and the past as far as the step declared, `reads_past`). An input read only
  from the past (`reads_from_past`, `"past": true` in the catalog) may come from a step that runs
  after it in a frame, and doesn't order the steps: `head.slip` reads the eyes' centers so.
- *Later:* a head-free setup may calibrate how the headset sits on the head (the PI: "for example
  to know how the headset sits in the head"): camera → head, not the head's pose. With cameras on
  the head, the head the eye model's calibration finds is already how the goggles sit.
- *Not built:* the slip as six numbers (`head.slip` measures left, up and roll; `CameraSlip` holds
  six), and how it's measured redone on these structures (decision 15).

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

- DPI's prediction of P1 (DPI-SPEC 7) takes the eye in 3D (`GlobeOf::eye_now`, 8.5.3), the
  default eye's before a calibration; its P4 rule takes the globe's center in the image;
- torsion and the eyelids take the eye in 3D (`GlobeOf::eye_now`), only when it's the calibration's
  in that camera (otherwise torsion samples the image and the eyelids work without the model);
  `gaze.eye_model` moves its own eye's camera the same way, and gives a component's signal the eye
  seen orthographically where the globe is (`GlobeOf::geometry`, part 5);
- `head.slip` builds each eye's geometry about the eye where the calibration found it;
- the eyes against the screen (the regressions' screen points, the Rig tab's solid eyes,
  Calibrate's and the screen's gaze dots): where the eye model found them, moved with the head's
  pose this frame when their camera is on the world (`eyes_with_head_pose`: the head now ∘ the head
  found⁻¹), then by the slip (`eyes_in_world`). An eye whose camera is on the head stays where it
  was found with either. *Not covered:* the screen doesn't say what it's fixed to, so a monitor in
  front of head-mounted cameras while the head moves, and a headset's display while the headset
  slips, are placed wrong.

**Part 5: the eye model in one chain of poses**

The PI: "It should just be a pose and position of a camera, head, or eye, all related by matrices";
and, of what had grown since, *"wouldn't it be better to just use intrinsic and extrinsic
matrices?"*, *"do we have a consistent representation of poses?"*

- **One representation** (`geometry.hpp`, 2026-11-20): every rigid transform is a `Pose`, a
  rotation (a unit quaternion) and a translation, named by the frames it joins (`a_from_b`), composed
  by product and inverted, nothing else turning or moving a point; each camera is a `Camera`, its
  pose and its `Intrinsics` (a pinhole with square pixels: the focal length in px, the lens's center,
  and whether the image is mirrored); one vector type, `Vec3`, with its arithmetic. The head's pose,
  the slip of what's on the head, the rig's cameras (`rig_camera`, `rig_from_camera`) and the head
  from a face's pose are all of them; the private vector and axes types went. Angles are only where
  a person types them (the rig's yaw, pitch and roll) or reads them (Fick gaze, torsion, the slip's
  left, up and roll). The rendered eyes keep their own vector math: the truth the tests measure against
  doesn't compute with what it tests (it reads the rig's cameras, as the rig gives them). *Next:* the eye model's camera seen from the eye
  (`EyeCamera`'s azimuth, elevation and roll) as a pose, then the eye projected through the lens.
- **The frames** are the table's at the top of this section: world ← head from the head step each
  frame (at calibration, the head the two eyes' places say); world ← camera or head ← camera from
  the rig, moved by the slip; head ← globe where the calibration put it.
- **The camera seen from the globe** (its direction, roll and distance) is one function,
  `camera_from_globe`, from the camera's pose in the head's frame, for the fits and for the globe
  each frame. Its roll comes from the pose's own image axes, a mirror's included.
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
  (`camera_turned`; adding the angles' differences, as until 2026-11-20, put the camera 4.7° off
  for the head turned 25°, 15° and 20° before a camera 30° below), and its size in the image: the pixel size at the pupil goes with the pupil's depth,
  (d − p) / (d₀ − p), d the camera's distance from the globe now, d₀ at the calibration, p the eye's
  pupil distance. Nothing moved: the model exactly. In another camera of the same eye, on the
  pupil: the model's eye where the globe shows there. `gaze.eye_model` (`place_eyes`), torsion and
  the eyelids take it.
- *Not built:* a regression's gaze in the head's frame (its targets are the rig's). (The pupil
  through the camera's lens is built, 8.5.3.)

**Tested against the truth** (`test_parallax.cpp`, `test_slip.cpp`, `test_calibration.cpp`,
`test_rendered_eye.cpp`, `test_dpi_rendered.cpp`) on rendered and synthetic eyes and the simulated
headset: each eye within 0.27° at 600 and 400 mm, the vergence within 0.02°; a subject off where
the rig expects (2 mm, 1.5 mm, 3° of roll, eyes 3 mm closer) placed within 0.15 mm, gaze within
0.3°; the head moved after a grid, the slip within 0.02 mm and 0.06°, gaze still within 0.3° (3° to
14° off without following), torsion within 0.17°; P1 and P4 placed within 0.07 mm as the head
drifts; the headset's gaze in the world within 0.2° with the head turned ±30°.

*Later:* the fixate-and-move block
([8.6](#86-one-regression-for-gaze)), for goggles with a sensor and a free head. Left to do, last:
how the slip is measured (decision 15).

**Open questions**

5. **The head's roll and the head's frame.** The line between the eyes gives the head's roll
   against the rig. The 3D eye model's gaze is the eye's in the head (part 5): its fits are turned
   into the axes of the head the calibration found. A regression's gaze stays in the rig's upright
   frame: whether it takes the roll out too (the eye in the head = the roll undone from the eye in
   the rig, torsion still relative to its own reference). Truer, but a place fitted to within 1 mm
   gives the roll only to within about 1°.

**Decisions (2026-11-14, the PI)**

1. **Parallax is taken into account:** targets are defined from the point between the eyes, and
   each eye is calibrated on its exact angles.
2. **Gaze relative to the head: zero is looking parallel,** straight ahead, in every rig; gaze on
   the screen is a convention of its own (decision 6). A zero at the screen's center was weighed
   and set aside, for one convention for the head's gaze.
3. **The eyes' places: a strong default from the rig;** some calibration models may change them
   (decision 8).
4. **A head-fixed setup's head is the rig's,** where the chin rest or bite bar puts it, facing the
   screen, as the calibration found it: `head.fixed`, its one head step (decision 17).
5. **The rig's eyes are approximate:** the rig shows where eyes usually are; their exact place is
   calibrated. The PI: "the rig should indicate that the position of the eyes is approximately,
   eyes will never sit exactly there and exact position needs to be calibrated."

**Decisions (2026-11-15, the PI)**

6. **Gaze on the screen is in the screen's units:** mm from its center and pixels, no degrees.
   SPEC 9.2's screen frame says so.
7. **One tolerance per rig or separate numbers: separate, for now** (the regression's invariance
   range and the slip's warning, `pipeline.head.slip.range`), until they've been tried.
8. **Only the 3D eye model's calibration places the eyes,** by every procedure (part 4); the
   regressions read the places and don't change them.
9. **Every eye's place is three numbers, in every rig:** sideways, up and down, and depth all
   matter, some more than others (part 1b), and the head's roll, which moves one eye up and the
   other down, is not forgotten.

**Decisions (2026-11-17, the PI)**

10. **The rig is known:** the cameras' places, how they're turned and their lenses, calibrated or
    typed in. What's not known is the head's pose in it.
11. **The head's distance, yaw and pitch are typed in, or assumed:** the distance is the screen's
    (`rig.screen.distance`, and the rig's distance from each camera); yaw and pitch are 0
    for now (typed in later, when a setup needs them).
12. **Its other two translations (sideways, up) and its roll come from the eye models,** each eye's
    model calibrated relative to its camera: where each eye is in the rig, so the head's place, its
    roll and the eyes' distance (no typed-in eye distance). The eye model takes the camera's
    direction from the rig, seen from where the eye is, rather than fitting it (fewer unknowns, and
    no trade-off with kappa).
13. **A default eye model:** typical globes at a typical distance apart, at the head's distance from
    the cameras, in effect until a calibration. It doesn't hurt, and it's never the gaze estimate:
    gaze comes from a calibration, which may use no eye model at all (SaccadeJS).
14. **Only the slip is predicted.** "It's only the slippage that needs to have the weird
    prediction/past frame thing. In a head fixed system the head is fixed (head slippage will be
    added); in a head free system with head cameras head is measured in the current frame and a
    predictive slippage is added to get calibrated data." The head's pose belongs to its frame
    (fixed, or a sensor's, decision 16); the slip, slow, is estimated from the past frames' eyes and
    given to this frame as a prediction, for the search aids and the calibrated data alike.
15. **The slip: the data structures now, the algorithms later.** With cameras on the world, the slip
    is the head's pose changing (the eyes' features say the head moved). With cameras on the head
    (the head usually tracked in the world), it's a shift added to the rig's values. Not trivial.
    **To come back to at the end:** how the slip is measured; part 2's measure is likely to be
    redone on these structures.
16. **The head is fixed or measured, never calibrated:** "the head data needs to be outside of the
    calibration. Most cases do sense head directly in world coordinates so no need for much
    calibration … at most it needs to set a reference." Fixed (the rig's) in a head-fixed setup,
    a sensor's in a head-free one; what the eyes see moving is the slip; never fitted.
17. **One head step per setup:** "in a head fixed system the head pose is a step that is unique for
    head fixed systems." Every profile has the one step that gives its head (`head.fixed`, a
    sensor's, the face's), and everything reads its outputs; no step means no head, not an implicit
    rig's head.

### 8.13 The iris as it looks: found at calibration, set by hand

The PI (2026-11-16): "it should be set by hand separate from the model. Because there will be cases
where we do iris by hand but rest of the model by fitting". And (2026-11-22): *"what it is set by
hand is in pixels, not mm, the full translation to mms will depend on the optics of the cornea. But
the user, by eye can only tells us the pixels. However, if a model is not set, this will use normal
assumptions to set the size of the globe and cornea proportional to what the user set. If a model is
already set the iris size just changes the iris size"*; *"It will be a source of truth as to how does
the iris look in the image. That has to remain true as long as we don't implement something that
actually fits the edge of the iris"*; then, finding it automatically: *"lets do this only during
calibration. Leave an option in the set by hand to also adjust the iris size there … Otherwise all
the calibrations will try to find the iris size automatically"*; and on how hard that is: *"that's
why i didn't do automatic limbus detection, it's hard!"*

**What it's for: a ruler.** From the image alone, a bigger eye and a closer camera look the same,
so one length has to be given. What a person can see is **how wide the iris looks in the image**, in
pixels; the millimeters follow through the eye's optics. So the truth is the pixels:
`Eye3D::iris_px`, per eye, the iris's width **white to white** (the limbus, where the cornea meets the
sclera: on the cornea's outer surface, so seen straight, with no refraction), the eye looking straight
ahead (`iris_width_px`: the limbus's ellipse's major axis through the camera, `limbus_in_image`). Its
true width, `iris_mm`, is what shows it so through the eye model (`iris_mm_showing`, `keep_iris`):
never typed in, never the other way round. The eye model draws the limbus as the iris's edge too
(8.5.3).

**Found at calibration** (`find_limbus`, `iris_limbus.hpp`; not a step: nothing per frame). Calibrate
by hand looks for the limbus on its frame, and From eye movements on its first (1 target and the grid
don't since 2026-11-23: they don't read the iris, below): on rays
from the pupil's center in two fans of ±35° about horizontal, where the lids leave it clearest, from
just past the pupil to six pupil radii (or past the limbus the eye model expects, whichever is
farther: what's expected can be 2× off with an unknown rig), the strongest few steps from dark to
light (glints masked). The limbus is the ellipse of the shape the eye model expects (turned by this
frame's pupil; else round) that most rays agree on, each counting its step's height, found among
circles through three rays' steps (a step within the iris, on a lash or a lid agrees with no circle
the others make) and refined by least squares; the round shape tried only when the expected one isn't
kept (fans about horizontal can't tell a shape's axes apart). Kept on a frame when two thirds of the
rays agree, the step is at least 12 gray levels and the pupil lies within 0.12 of the radius of its
center, both among the circles tried and once refined: pupils sit a few tenths of a millimeter off
their limbus's center, nasal and up (Wildenmann & Schaeffel 2013), rarely past 0.6 mm, about 0.1 of a
5.9 mm radius, and seen from the side through the cornea move little more (within 0.013 on the
rendered eyes looking 20° off); a circle through one side's limbus and a lid's or a corner's step on
the other sits further off (0.12 to 0.19 on the demo videos' right eye, whose limbus nearer the nose
barely shows: half its radius allowed, it was found 207 px wide on all six frames of its 1 target,
168 px the true). A calibration takes the median over its frames, and only when the limbus showed on at least
half of them and two thirds of those agree within 3 %: otherwise its result says so ("found on 3 of
8 frames, 2 of them agreeing: not used") and the width in effect stays (a step's measure,
`oi/iris/size` from SAM, comes first; then found; then the eye model in effect's).

**Its width straight ahead:** what a frame shows is turned into `iris_px` (the eye straight ahead)
through the eye that gave the shape: the major axis found, over the expected's on that frame, times
the expected's straight ahead. Found only round where that eye expects an ellipse (across the iris,
not along its longest axis), a frame's width doesn't count. With no eye model in effect Calibrate by
hand finds it round on its frame and says so ("found on this frame, round"): across the iris, which
a turned eye foreshortens (the demo's right eye about 15° to the side: 161 px, 169 straight ahead).
Found again through the eye its start places, it came out 177 px: fans about horizontal see the iris
across, its longest axis only the shape expected's, and that eye's turn is a guess; not done.
The synthetic eyes draw their iris the typical width at their rig's pixel size (169 px; it was 2.3
pupil radii, 129 px, which nothing read until the calibrations found it, and which moved their
globes, the rig's distance and the iris both weighed).

**Calibrate by hand** shows it as a circle about the pupil's center (the PI: *"iris size adjustment
should be based only pupil center I think. No distortion"*), as wide as found on its frame (the
steps found drawn as dots) or as the eye model in effect has it; not known, faint, as wide as the iris
the eye model draws, a hint. Its edge drags it (it stays on the pupil, the PI: *"keep it fixed"*: on
a frame where the eye looks away, the pupil isn't the iris's center and the circle sits off it); its
width is typed in too (*Iris width in the image, px*). Sent with the placement (`iris_px`) when known
or set; the eye placed then takes the true width that shows it through the globe as sized.

**Every procedure keeps it:** how the iris looks is a step's measure on the frames when one gives it
(SAM's `oi/iris/size`, its median), else what it found on its frames, else the eye model in effect's
`iris_px`. **The fits (1 target, the grid) don't read the iris** (the PI, 2026-11-23: *"the
calibration should not use the iris at all"*): the camera's calibration and the rig (the head's pose)
give the scale, and when they're off, the eye fitted is bigger or farther than it is, its gaze the same
after a grid (1 target keeps the gain the rig gives). The eye fitted keeps the width it had (the
typical one, or the model in effect's for 1 target), `iris_px` unset; nor do they look for the
limbus. The iris is for torsion, and for what's placed by it. Calibrate by hand starts the globe sized by the iris when it's known. From eye movements tries
every globe with its iris kept, so torsion's rings stay on the tissue the image shows.

**No setting** (the PI, 2026-11-22: *"no, I don't think we need it anywhere"*, *"nobody will know
their iris size ever"*): the width expected is a constant of the typical eye, 11.7 mm
(`kTypicalIrisMm`): what By the iris assumes to make a camera's scale (8.14 (d)), a fit's prior for
the eye model's iris, and the scale before any eye model (the iris finder's band, the largest pupil,
the lids). A subject's true width is only ever measured: the eye model's `iris_mm`, when the cameras'
scale comes from elsewhere (typed in, a board; the PI: *"the only other option is to adjust it when
we have known distance from the rig. Then it will get a size in mm"*); calibrated by the iris, it
gives the width assumed back. `subject.iris_mm` (per eye, typed, never locked since 2026-11-22, a row
in Models in effect) went. Other calibrations (`gaze.iris`, an average eye's map) use the eye model's
width in effect, so the models share one ruler, else the typical width.

**The largest pupil is the iris** (the PI, 2026-11-17: "lets not make the max pupil size editable.
It should just be iris size"): `pupil.centroid`'s rays look as far as `iris_radius_px`: half the eye
model's `iris_px` when a calibration found the eye in that camera and it knows how the iris looks,
else the width a calibration uses over the pixel size at the pupil (the eye model's, else the rig's;
the whole eye region when neither is known). The eyelid step scales by the same radius (24.3).
Torsion's rings run from the pupil's edge toward the limbus brought onto the iris's plane (8.5.1).

**Measured** (2026-11-22). The finder (`test_iris_limbus.cpp`) on the ray-traced eyes, gazes ±20° ×
±15°: found on 25 and 24 of 25, within 0.17 and 0.20 % of the truth's limbus (median size), one
misfit 11 % too wide (the left eye 20° to the side, a circle through the lids' steps). On real
infrared it's harder: on the demo videos (320 × 240) the left iris on all of 12 frames sampled, 170 to
173 px; the right on 8 of 12, 3 of them a wrong circle (216 to 222 px against about 168); on a Varjo
XR-4 recording (640 × 480, from below through the eyepiece, many glints) the left on 3 of 12 frames
(about 180 px), the right on none. Hence the agreement a calibration asks for. On those frames the
demo's right eye model expected the iris 208 px wide, the Varjo's 360: the eye models' scale, not the
iris, was off. A typical eye on the bench's rig, 11.7 mm, looks 168.9 px white to white against
169.1 px from the limbus's depth straight (how the fits had it until then). On the rendered eyes with
their limbus's true width in the image as a step's measure, a grid with the true width expected gives
the iris 11.54 and 11.55 mm (truth 11.7) with the pupil distance 10.54 and 10.57 mm (truth 10.4): off
by as much the other way, the image fixing their product (within 1 %), gaze within 0.18°.

**Decisions** (the PI, 2026-11-16; amended 2026-11-22):

1. **Set in Calibrate,** not in the Eyes tab: the typical width in *Models in effect* (not a card of
   its own; the PI: "That screen is going to get crowded!"); how the iris looks found by the
   calibrations and set in Calibrate by hand.
2. ~~Locked while calibrated~~ (gone 2026-11-22): the width set is the pixels, each eye model holds
   the millimeters that show them; the typical width only says what to expect.
3. **Torsion has no iris radius of its own:** its rings run toward the limbus brought onto the iris's
   plane through the eye model (8.5.1). The iris's outline, where no step measures it on a frame,
   comes from the eye model (the PI, 2026-11-21): `iris.sam` gives its ellipse only on frames it
   measured; the eyelid step scales by `IrisRadiusOf`, the pupil step's largest pupil too, its
   search's constants re-expressed in iris radii (24.3).
4. **No iris size in the Eyes tab:** found by the calibrations; the circle to match by hand is in
   Calibrate by hand, about the pupil's center.
5. **An Iris size procedure** (2026-11-22, built and replaced the same day): first the iris's own
   procedure with its own model, then folded into the calibrations (found) and Calibrate by hand (set),
   which is simpler.

*Not built:* **the scale frame by frame** (a tracked iris giving the pixel size on every frame,
where the camera's distance changes; the eye model takes it once); **measuring the width** (the
iris's width in the image times the rig's pixel size); **the scale from the glints** (the cornea's
size against their spacing); the outline from the eye model (8.13.1).

#### 8.13.1 The iris's outline from the eye model (draft)

**Status:** drafted 2026-11-16; question 1 open; not built. The PI: "the torsion needs the outline
though. So maybe we need a basic iris module that just puts the iris around the pupil using the
iris size from the calibration and that is what the torsion uses. So potentially the iris would not
need to be centered on the pupil".

**What's there.** Torsion samples the iris on rings around the pupil's center
([8.5.1](#851-torsion-from-the-iris-pattern)), out to a limbus it works out by itself (8.13,
decision 3), assuming the iris is centered on the pupil; the eyelids take their scale the same way.
The plan was always that torsion reads `oi/iris/ellipse`, whatever step gives it
([3.4](#34-ids-and-names)).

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
   pupil's edge to the outline, around the outline's center (decision 2;
   [8.5.2](#852-raw-torsion-and-torsion-in-3d)), on the eye through the eye model.
5. **The eyelids get their scale from it,** and the app draws it as the step's overlay.
6. **Profiles:** each with torsion gets the step; the demo's torsion reference is remade.

Cost: a few square roots per frame and eye. **Tested against the truth** (the rendered eyes): the
outline within a pixel or two of the rendered limbus at 0°, 15° and 30°, its center off the pupil's
by the model's amount; torsion as good as 8.5.1's numbers; on eyes whose pupil is off the iris's
center and changes size, no torsion from the pupil moving.

**Questions**

1. **Name and place:** `iris.eye_model`, a core step, "Iris from the eye model" (recommended)?
2. *Answered (decision 2).*

**Decisions** (the PI, 2026-11-16):

2. **Torsion's rings go around the iris's center,** the outline's, not the pupil's: "I think iris
   center makes the most sense for the image computation." With it, torsion splits into the raw
   rotation and the torsion in 3D from the eye model ([8.5.2](#852-raw-torsion-and-torsion-in-3d);
   since 2026-11-21 the raw rotation is read on the eye through the model too).

### 8.14 The cameras' models and the head model, in place of the rig (draft)

**Status:** discussed with the PI 2026-11-18 and 19 (decisions 1 to 8, below); (a) built 2026-11-18,
(b) and (c) 2026-11-19; decision 7 dropped, 8 not built. Revises 8.12's rig's usual eye.

**Why.** The rig mixes the setup with the subject. Each camera is placed from the eye it sees, so
putting the two eyes, and their cameras, in one frame takes `rig.eye_distance`: a person's, 63 mm,
not the hardware's. 8.12 already measures the eyes (decision 12: "no typed-in eye distance";
the distance between the eyes is the distance between the globes), so the setting is left only to
place the cameras. The PI: *"what we are really doing is putting the point between the eyes and
its location in the rig. That's the distance that we want to parametrize. Then the distance to
the actual eyes will depend on the head model that includes the distance between the eyes."*

**Three things, each with its owner** (frames as SPEC 9.2):

| What | It places | From | Whose | Kept in |
|---|---|---|---|---|
| **The cameras' model** | each camera: its lens (focal length, pixel size, principal point, sensor size, distortion), its pose, whether it sees through a mirror, what it's fixed to, and the rig's lights (copied in) | the point between the eyes with the head at rest: the rig's frame | the setup: typed in (`rig.camera<N>.*`), or the source's own (a rendered rig) | a model with a part per camera (as `oi/model/eye` has one per eye), given by the cameras' source |
| **The head model** | each eye's center of rotation, and where the head was when the calibration found the eyes | the point between the eyes: the head's frame | the subject: a typical head (eyes 63 mm apart, level) until a calibration finds this one | a model fitted by the 3D eye model's calibration |
| **The head's pose** | the head's frame in the rig's, each frame | — | the setup's head step | `head.fixed` or `head.sensor`, and the slip (8.12) |

Each camera's distance to its eye is then worked out (the camera's pose, the head's, and the eye's
place in the head), never typed.

**The calibration** measures the head model. Before one: the cameras from the rig, the typical
head, the head where the head step puts it, give each eye's usual place (the default eye model, the
targets' directions from each eye, where to search). The 3D eye model's calibration finds where
each eye's center is in the rig's frame through its camera (`place_mm`, 8.12 part 1b); the two
places give where the head was (the midpoint and the roll of the line between them: today
`oi/model/eye`'s `head`) and this subject's eyes in the head (the head model). After it,
`head.fixed` gives the head found, and every reader takes each eye from the head's pose and the
head model. Where nothing measures it (the webcam's regressions, one eye only), the typical head
stays; a webcam's eye distance could later be measured in its image, with the iris's width as the
ruler (8.13).

**Decisions (2026-11-18, the PI)**

1. **No rig-wide settings:** each camera's part holds all the rig says about it (*"So we don't
   need the rig at all"*). The screen is the target display's, later.
2. **The lights stay typed once, copied into each camera's part:** `rig.lights` and
   `rig.lights_fixed_to` as now (8.9.1: the lights are the rig's), each light already from the
   point between the eyes; the cameras' source puts them all in each camera's part of the model, so
   a step reads its camera's lights from there (*"the lights are still defined in the rig the same
   way they are now, they will just be copied into the sources in the pipeline"*, revising the same
   day's *"maybe it is ok to replicate each light in each camera"*). Which lights make glints in
   which camera isn't said: every camera has every light.
3. **Each camera's full pose, from the point between the eyes, the shift included:** *"it's ok to
   include the shift in the camera coordinates"*: a goggle's camera has its 31.5 mm or so to the
   side in its place. 2026-11-19, the PI chose a full pose over a camera placed around an aim point
   (*"Full pose instead"*), its direction by angles rather than a point it aims at (*"Angles"*):
   `x`, `y`, `z` (mm, the rig's frame) and its orientation, Fick angles with the subject's signs
   as the camera's own (SPEC 9.3): `yaw` and `pitch` of its axis (yaw + to the subject's right,
   pitch + up; 180 faces the subject), then `roll` about it, + clockwise as the camera sees. Roll is
   part of the orientation like the other two (*"I don't understand why roll is so special. Roll is
   just part of the 3D orientation of the camera"*); through a mirror the image is then mirrored.
   `distance`, `azimuth` and `elevation` go, without converting kept rigs (*"ok to reset rigs"*): an
   eye's distance, direction and image turn from its camera are worked out from the pose.
4. **No eye distance setting:** *"rig should definitely not have that in there"*. `rig.eye_distance`
   goes: before a calibration the typical head's, after it the head model's. The rendered eyes'
   subject keeps its own (a setting of that source: the simulated truth).
5. **The head model is a model of its own,** fitted by the 3D eye model's calibration (one step
   fits both, 3.3): each eye in the head's frame and the head found, today inside `oi/model/eye`.
   `head.fixed`, `head.slip`, the regressions and the globe's accessor read it.
6. **The cameras' model is the cameras' source's output,** of the model kind, made from the
   settings `rig.camera<N>.*` (still where the rig is typed, Settings · Rig): a step that needs a
   camera's geometry reads it as an input (3.3), not the settings. The rig's box in the Data
   pipeline becomes the cameras' output. **Revised 2026-11-24** (the PI, on the rig and the settings:
   *"cameras should always be accessed from rig and rig be passed around built from settings"*): no
   model and no output; steps read the rig from the settings' snapshot (`SettingsSnapshot::rig()`,
   below).
7. ~~**Settings · Rig draws the head,** a sphere as the Monitor's head view draws it.~~ Dropped
   2026-11-19: the rig's frame drawn at the point between the eyes does it (the PI: *"no need for
   head, coordinate system does that role well now"*).
8. **An eye-distance slider in Settings · Rig, for display only:** to see where the cameras and the
   lights fall against eyes further apart or closer (*"may become handy. It just needs to be clear
   that is for display only"*). Said so beside it; never kept, never read by a step.

9. **The head model is fitted as the head's pose and the eyes' distance** (2026-11-24, draft; the PI:
   *"IPD (which is really the distance between center of eyeballs) and the deviation of the head
   with respect to the expected position in the rig"*, then *"to be generic maybe the head should have
   all the dimensions, we should just use the width to control which ones are pinned"*): the head's six
   dimensions, each a deviation from where the head step puts it with a prior mean 0 and a width (the
   rig's, `rig.head_tolerance.*`), and the eyes' distance (the eye population's), are what the 3D eye
   model's fit solves for, both eyes together (8.5.3), in place of each eye's center fitted alone and
   `left_mm`, `up_mm`, `roll_deg` and `eye_distance_mm` worked out from them. A width of 0 holds a
   dimension: by default the depth, yaw and pitch, which the images can't tell. `place_mm` per eye is
   the head's pose applied to the eyes' distance, as the model reports it.

**Built in this order:** (a) the head model (decisions 4 and 5); (b) the cameras placed from the
point between the eyes (decision 3), the settings changed without aliases and the sources giving
theirs so; (c) the cameras' model, the lights copied into each camera's part (decisions 1, 2 and 6):
about 60 reads of the rig's settings move to the model, each decoded once when it changes; (d) Settings · Rig
(decision 8; 7 dropped).

**Later:** the screen as the target display's model; the eye's regions (the PI: *"Eye regions is a
mess"*, without copies), 3.2.

**As built (2026-11-18): (a), the head model.** `oi/model/head` is the head model: per eye its
`place_mm` and the head found (`head`: `left_mm`, `up_mm`, `roll_deg`, `eye_distance_mm`), moved out
of `oi/model/eye`. `gaze.eye_model` (and `gaze.dpi`) fits it beside the eye model: each procedure's
fit gives the eye model, then the head model from where it found each eye; a fit that places no eye
takes the head model in effect out. A typical head (`kTypicalEyeDistanceMm`, 63 mm) stands in until then:
`usual_eye_places()`, `eye_view()`. Readers: `head.fixed` (the head found), `head.slip` (each eye's
place, with the eye model's `center_seen_px`), the regressions (which no longer read
the eye model), the globe's accessor (`GlobeInputs`, `globe_setup`), the core aiming each fit's
targets (`place_eye_targets`), the app's gaze dots. `head.reference`'s model, the tracker's zero, is
`oi/model/head_reference`. `rig.eye_distance` is gone (the Rig tab's card is *Lights*); the rendered
eyes keep their own `ipd`, which their rig's cameras are placed from until (b): changed from 63 mm,
it disagrees with the typical head the core places those cameras' eyes at.

**As built (2026-11-19): (b), each camera's pose.** `CameraRig` holds `x`, `y`, `z`, `yaw`, `pitch`
and `roll` (`rig.camera<N>.*`, kept so in `rigs.json`: `position`, `yaw`, `pitch`, `roll`).
`camera_body_axes()` turns the angles into the camera body's axes (its axis, its image's right and
down before any mirror) and `set_camera_orientation()` back; `rig_camera_pose()` adds the mirror.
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
eyes (+x forward, +y left, +z up, as arrows), each camera at its pose with a line where it points
and a tick for its image's up, and says what the angles' signs mean; its preview renders the camera
where its pose puts it, aimed where it points (*"the rig preview should not assume camera aims at the
pupil"*: the eye may not be centered; `RenderedCameraParams::posed`). The rendered eyes draw every
camera from its pose (`RenderedRig`'s `position`, `forward`, `right`, `down`), made once from their
setup's place (or given, a preview's), and give the same pose as their rig. Rigs kept on this computer in
the old form go back to the defaults, with no conversion (*"ok to reset rigs"*).

**As built (2026-11-19): (c), the cameras' model.** `oi/model/camera` is the source's step's output
(every source's: the core declares it beside the source's own outputs), given, not fitted: the core
makes it from the settings (`camera_model()`: `{"cameras": [each camera's own settings, with
"lights" and "lights_fixed_to"]}`) when the source is installed and whenever a `rig.` setting or the
settings' schema changes, with where the rig came from as its `source`. The model store keeps it
apart from the fitted models (`ModelStore::give`, `given()`): readers find it as any model, but
`all()`, clearing and the calibration record leave it out; a run's refit gives its own
settings' (`"the file's"`). Steps declare it (`require<out::ModelCamera>`) and read it decoded
(`rig_of()`: a `Rig`, `camera(c)` that camera's `CameraRig` with its `lights`), decoded once per
change and shared by every reader; no step reads `rig.*` any more. The helpers take it in place of
the settings (`eye_view_of()`, `eye_view_in()`, `globe_setup()`, `globe_in_view()`,
`iris_radius_px()`); `GlobeInputs` declares it, so every step that places the globe reads it
(`torsion.iris`, `eyelids.edges`, DPI's P1 and P4). Its readers: `gaze.eye_model`, the regressions,
`gaze.iris`, `pupil.centroid` (the largest pupil before a calibration), `head.sensor`,
`head.slip`. The procedures list it as an input for the cameras, not for the screen, which stays
`rig.screen.*` (the target display's, later). In the
Data pipeline the source's box gives it, with a line to each reader; the Rig box goes, and the
source's card opens Settings · Rig. `rig_json()` goes. The settings, `rigs.json` and Settings · Rig
are as they were.

**Revised (2026-11-24): the rig on the settings' snapshot, no cameras' model.** The model was the
rig's settings decoded and given to the model store, kept in step with them by a callback
(`update_camera_model()`), found through an input every reader declared, a cache (`rig_of()`) and
the store's `given` models: one fact kept in two places. Now `SettingsSnapshot::rig()` is the rig,
decoded by the settings when a `rig.*` value changes and the same object in every snapshot until then
(a step compares the pointer); `make_rig()`, `Rig::known(n)`. Gone: the output `oi/model/camera`,
`camera_model()`, `rig_from_values()`, `rig_of()` and its cache, `update_camera_model()`,
`ModelStore::give`/`withdraw`/`given`, the input every reader declared (`d.reads_rig(note,
needs_known)` says what a step reads the rig for), the source's output of it, the lines in the Data
pipeline, and `calibration.list`'s `given`. Where the rig came from and whether the cameras are known
are listed under `rig`. What each camera sees is a rig setting too, `rig.camera<N>.sees` (it was
`cameras.<N>.sees`), declared with the cameras. A step that reads the rig reads what the settings
say, whether or not the camera is known (before, an unknown camera made an empty rig, the defaults).

**(d) The Cameras stage (2026-11-22).** The PI: *"I feel it should be its own stage, and it should be
what outputs camera calibrations instead of the sources"*; *"The goal is that nothing can be done if
there is no calibration for the cameras"*; *"camara calibration stays only in the settings. Then the
log logs that procedures were run"*. Why: with an unknown camera the eye model fitted the camera's
focal length and the lens's center as its own (when the rig gave no sensor's size), and Calibrate by
hand made a lens of its own; the scale at the eye, mm per pixel, was weighed between the rig's
distance and the iris in every fit. What a picture of an eye can't give is that scale, the camera's
calibration: the PI, *"maybe the main role of the iris size was camera calibration after all"*.

- **The settings are the one store.** `rig.camera<N>.*`, kept per camera in `rigs.json` (the
  setup's, as before), say each camera's lens, pose and lights and **how they're known**:
  `rig.camera<N>.calibration` = `typed` (typed in, or a source's exact numbers), `iris` (by the
  iris, below), `board` (the printed dot grid, below), or `none`. No file of its own: the log says
  what each procedure set, from what; recordings keep the settings.
- **The cameras are known when no camera is `none`** (`Rig::known`; first built as the Cameras
  stage relaying `oi/model/camera`, until 2026-11-24). Until then every calibration that declares it
  needs the cameras (`needs_known`) isn't ready ("the cameras aren't calibrated") and can't start. The
  steps in pixels (the pupil, the glints, the lids) don't need it, so a camera is calibrated on them.
- **The lens in pixels:** `focal_px`, its axis at the sensor's center (`sensor_width`,
  `sensor_height`) moved by `principal_x`, `principal_y`; the focal length in mm and the pixel's
  pitch in µm, of which the model only ever used the ratio, go (a calibration measures pixels).
- **By the iris** (the setup's, ballpark: the PI, *"The calibration by iris is a property of the
  setup, not the subject. The iris size is a property of the subject but we are using that to map
  pix to mm thats the camera. This is something we are doing only to get things ballpark and for
  the next subject it would work"*). The subject looks into the camera, so each iris shows round;
  on that frame each eye's iris is marked as a circle about its pupil (the finder proposes it,
  8.13). **Only the focal length changes** (the PI, 2026-11-23: *"The iris calibration should not
  change the position and orientations of cameras, just the focal length. and/or the sensor
  size"*): the camera stays where the rig has it and points where it points, its lens center and
  distortion as they were; its focal length is what shows the default eye's iris (the subject's
  typical 11.7 mm, a camera that sees both eyes the irises' mean), at its usual place and looking
  into the camera, that many pixels wide; its sensor is the frame's size. The distance is the
  rig's, said, not typed (a typed one that disagreed with the rig made a camera in front of the eye,
  level, wiping a placement: the XR-4, 2026-11-23). Until then it made the whole camera from the
  iris and a typed distance, in front of the eye and turned to show the pupil where it was found.
- **Typed in** opens Settings · Rig, where the numbers are: one of a camera's measured numbers typed
  makes it typed in.
- **With the printed dot grid** (2026-11-22): the old OpenIris's *Tools > Camera calibration*
  (`CameraCalibrator.cs`, `CameraCalibrationTarget.cs`, its form and manual page) ported, the PI's
  code. The card first offered a ChArUco board shown at several angles; the PI chose the old tool's
  grid, and *"it should have the instructions and the link to the pdf to be printed. Just use the
  same"*. Eye cameras see 3 to 4 cm with a few mm in focus, too little for a board tilted about: a
  page of flat dot grids faces the cameras where the eyes go and moves in known steps along the
  head's forward axis. **The page,** unchanged: the old OpenIris's
  `OpenIris-calibration-targets.pdf` on its website (`kTargetPdfUrl`, `dot_grid.hpp`), three sizes
  of grid (A 1 mm pitch, B 1.5 mm, C 0.75 mm), each a pair for the two eyes 63 mm apart, missing
  dots at each grid's center (where the pupil goes) saying which grid and whose, so swapped cameras
  and a mirror the rig doesn't say are caught, and two 150 mm rulers for the printer's scale.
  **Its view** takes the gaze field's place, in three steps. *What's needed*: the old manual's
  page, the PDF's link, the rulers as measured, the eye's center behind the page (10 mm), and the
  distance from the camera to the page, assumed only when every view is at one position (the rig's
  to start). *Views of the page*: each camera live, its dots and the grid's center drawn, and each
  capture the frames averaged (20) at the position typed (`cameras.target`). *Results*
  (`cameras.by_target`): per camera, its views one 3D object in the rig's frame (the eye's center
  where the head model has it), fitted at once (`camera_by_target`, `fit_with_priors`): the focal
  length (held at what the dots' size gives at the distance assumed with one position), k1, the
  camera's distance and direction from the eye's center, and its turn; kept, the lens's center and
  the pixels' shape (square), which a view this narrow can't measure, the mirror, what it's fixed
  to and the sensor's size. Shown with their error: the fit's RMS (px, and µm at the page), each
  view's, and each number's standard error from the residuals (each dot's error independent: a lower
  bound). *Apply* sets every camera, `board`, all or none, in the profile's rig and logged, and
  the rig is drawn as Settings · Rig draws it. No OpenCV: finding the dots (a local threshold,
  round blobs, each center weighted by its darkness, numbered by walking the lattice) and the fit
  are the core's. k1 is kept in the rig; nothing reads the distortion yet. On grids ray-traced
  through a known camera, blurred and noisy (`test_camera_target.cpp`): the focal length within
  0.01 %, the distance within 0.01 mm, the direction within 0.002°, through a mirror or not. Not yet
  tried on a printed page.
- **How it's known is read, not typed:** Settings · Rig says it in words ("Calibration typed in",
  "approximated by the iris's size", "with the printed dot grid", "Not calibrated"), for the whole
  rig, in its *Camera calibration* card, with the two ways to measure every camera at once (*By the
  iris*, *With the printed dot grid*: each opens its steps in Calibrate, while tracking) and *Forget*,
  which makes every camera's `none` (the PI, 2026-11-23: *"not per camera, it should be the entire
  rig"*). A person typing one of a camera's measured numbers (its pose,
  its lens, its distortion; not the mirror or what it's fixed to, stated, never measured) types it
  in: the change brings `rig.camera<N>.calibration` = `typed` with it, as one change (the settings'
  `set_brings`, for changes from the interface or a remote client, never code's).
- **The screen is the rig's too** (the PI: *"the options in the calibration about the monitor.
  Should really come from the rig, no?"*): `rig.screen.monitor`, `.distance` and `.width`, kept with
  the lights (the profile's rig, what the cameras share), in place of `calibration.display.*`. Start
  calibration's *Options* shows it as the rig has it, and opens Settings · Rig to change it.
- **Sources fill a camera's settings only when nothing is kept for it,** as before: the synthetic,
  rendered and Varjo sources their exact cameras (`typed`); a video file its frame's size, `none`;
  the demo videos their own calibration by the iris.
- **The eye model never fits or makes a camera:** the focal length and the lens's center left its
  fits, and Calibrate by hand's own lens went.
- **In Calibrate** ([UI-SPEC 12](UI-SPEC.md#12-calibrate)): while a camera isn't calibrated, a card
  on top, its three procedures; then one line, how they're known, and *Recalibrate*: most people
  never do this, and it doesn't crowd the calibrations they do (as Calibrate by hand, under *Other
  ways*).

### 8.15 The rig is settings, sources deliver frames (draft)

**Status:** rewritten 2026-11-26 after the PI's direction; **steps 0, 1 and 2 are built** (below: the sync is cut and the rendered eyes draw the rig), step 3 is not. A larger design written the same day (the rig
primary, a factory building the source from it, each camera's device settings moved into its rig entry) was read against
the code by an independent reviewer: sound, but it reached Settings, the tracker, playback and every source type at once. It is
**not taken** (last paragraph). This is the smaller one.

**The PI's direction (2026-11-26).** *"I think rig does not need to exist in the live object class. But it does in the
settings. The factory or similar does construct all the elements the rig declares, but it is ok to keep source as the source
of frames. let's not do rig pose or anything like that. Cameras do have a pose in 3D which they already do. So slip correction
could apply to each camera, that's even more flexible because each camera could move independently at some point. Not that I
am planning to do that case now."* And: *"make sure it minimizes duplication"*. Asked who says how many cameras there are: *"it is the rig. the source selection in the
rig is just for the type of cameras. Currently restricted to be of the same type."*

**Why.** A camera's facts were in two places and a rule picked between them. A source *offered* its geometry
(`camera_rig()`, `rig_shared()`), and `Tracker::sync_rig` copied it into `rig.*` at Start, on load and on reset: shared values
(the lights) followed the source's key, per-camera values kept what was typed, and "given or typed" was inferred by comparing
with `rig_given_`. A rendered source also held its own cameras and lights beside the rig's, truth and belief never said apart.

**One owner per fact**

| Fact | Owner | Kept in |
|---|---|---|
| Where the cameras and lights are, how each one sees: pose, lens, mirror, `fixed_to`, `rotation`, `sees`; the lights; the screen | the rig | `rig.*`, the profile's settings |
| How many cameras there are, and their type (one type for all) | the rig | `rig.cameras`; the profile's `source.type`, shown as the camera type |
| Which device each one is, how it runs: serial, ROI, exposure, gain, frame rate, trigger | the source | `source.<type>.*`, as now |
| What a camera did | the frame, and the source's report | `FrameInfo`, `CameraReport`; no source writes a setting for it |
| A simulator's world: the subject's eye, how it moves and looks, the camera's noise and blur | the simulator | `source.<type>.*` (`ParamDesc::simulation`) |

A camera has two branches on purpose: `source.<type>.camera<N>.*` is the device, `rig.camera<N>.*` is where it is and how it
sees. Nothing is copied between them.

**What goes**

- **The source's offers:** `camera_rig()`, `rig_shared()`, `camera_key()`, `rig_key()`, and `eye_population()`. The engine no longer
  copies them into `rig.*` when a source is installed, a profile is loaded or tracking starts: `Tracker::sync_rig` with `rig_given_`,
  `rig_given_by_source_`, `rig_keys_`, `rig_shared_key_`, `rig_origin()` and `rig.origin` in `calibration.list` are gone, and a
  profile's `subject.population` says the kind of eye. They are still read **once, explicitly**, by *New* (`profile.new`) and by a
  camera added in the Rig tab (`Tracker::give_rig_from_offers`), and by the tool that wrote the built-in profiles' rig values and
  the test helper (`tests/rig_support.hpp`); step 3 removes them with those readers.
- **The rig outliving a profile load** (`kept_through_reset`) is gone: the rig is the profile's and resets with it
  (`reset_to_defaults` keeps only the machine's settings). `rig.camera<N>.sees` is the profile's value, else its declared default (the
  left eye for camera 0, the right for camera 1, nothing for the others: all eight are declared with the constructor); the tracker no
  longer follows the source's idea of what a camera sees (`camera_view_defaults_` and `sync_camera_views` are gone, and
  `Tracker::default_camera_view`). `eye_mapping()` stays for the regions an object has of its own.
- **The source's own count:** `source.spinnaker.cameras` and the rendered `rig` preset's count are gone, and the synthetic eyes'
  fixed two is their limit, not their choice. The rig says how many (next).

**What does not change:** a source's device settings and its live handling of them (Spinnaker applies ROI, exposure and gain
between frames, and still writes the serial and the centered ROI back: `Tracker::views()` cuts regions from the requested ROI
and depends on that); `eye_mapping()` for the regions an object has of its
own (the latency test's half images, a recording's); `use_source(object)`; **the registry that makes the source from the
profile** (`SourceRegistry`, and `core_source_types()` for the five core types): that is the factory, and no other is
added; recordings, calibration records, and the steps, which read `SettingsSnapshot::rig()`.

**The rig's values** are the profile's, else the declared defaults. Nothing is copied from a source at install, load, Start or
reset. `rig.reset` puts back the profile's values, as now.

**How many cameras: the rig.** `rig.cameras` is the count (1 to `kMaxCameras`, 8, and the type's own limit, below), changed while idle,
the profile's: a profile that gives none has its type's own count, and `kept_through_reset` keeps the rest of `rig.*` through a
profile load but not this. A camera is a position in that list, `rig.camera<N>`, N from 0; the Rig tab adds
one (it appends, with the type's default placement) and removes the last; a camera in the middle is re-pointed at another device
or set to see nothing, never removed, so the indices of the samples, the per-view settings, the eye regions, the calibration
records and the recordings never shift. **All eight entries are always declared** (`declare_rig_cameras`) and `rig.cameras` says how
many count: `make_rig` counts it, and nothing depends on the order a profile's keys are read in (`rig.camera0.*` sorts before
`rig.cameras`). Code that finds a camera's settings by the prefix `rig.camera` tests for the digit that follows (`is_camera_rig_path`):
`rig.cameras` starts with it too. **The factory** is `SourceInfo::create(spec, cameras)`, reached by `Tracker::make_source`: it is given the
count as a value, from the profile's `rig.cameras` (else 0: the type's own; never the live settings), and builds the source with that
many cameras. `load_profile` makes the source first, so a bad profile leaves the setup untouched. A type's own limits are its
`min_cameras` and `max_cameras`, checked by `make_source` before anything changes with a refusal that says them (`Settings` keeps the
first declaration of a path, so they cannot be the range of the shared `rig.cameras`): the synthetic eyes 1 to 2 (camera 0 draws the
left eye, camera 1 the right), a headset exactly 2, a webcam exactly 1, Spinnaker 1 to 8 (`source.spinnaker.cameras` is gone: its
leader choice and `planned_cameras()` read the given count), the rendered eyes 1 to 8. Hardware refuses to start with fewer
cameras found (*"need N cameras, M connected"*). A source whose cameras are files' (the demo videos, videos, a recording) refuses a count
that is not the files'. **A running setup changes its count through one function,** `Tracker::set_camera_count`, which `settings.set`
of `rig.cameras` and the Rig tab's *Add camera* and *Remove camera* come to: it makes the profile's source again with the
new count (refused, with the reason, before anything changes; idle only, not while a file plays), the cameras there were keep their
rig and what they see (the rig is not given again from the source's offers), and a camera added takes the type's default placement.
**A file playing brings its own cameras:** `rig.cameras` follows an installed source (a file, or an object a test gives with
`use_source`), the profile's comes back with its cameras when the file closes (it is among the settings set aside, `describes_source`),
and videos in place of the cameras keep the profile's count (loading a profile with another is refused while they are open). **Start
refuses a rig whose count is not the source's.** **The rendered eyes are given the rig's count** like every source, and draw the rig's cameras (below). **The Rig tab's *Cameras* card**
has the *Camera type* (the profile's type's title, read only: one type for all the cameras, chosen with the profile and never changed
in the Data pipeline), the count with *Add camera* and *Remove camera* (idle only, not while a file plays, within the type's
limits, `source.describe`'s `camera_type`).

**A profile is a rig.** What a source type knows of its geometry is in the
built-in profiles' rig values: written once from the offers' code (`rendered_camera_rig()`, `rig_shared()`, the other offers) and
checked in, so they hold the rig's values as a user's profiles do (`rig.cameras` where it is not 2, each camera's `rig.camera<N>.*`
that differs from the declared default, `rig.lights`, `rig.lights_fixed_to`, `subject.population` of the synthetic eyes). The tool is
a hidden test, `[.write_rig_values]` (`tests/test_rig_values_writer.cpp`), which loads each profile, takes what its source type offers
with the profile's own values over them, and writes into the file's `settings` what differs from the declared defaults, changing
nothing else; with `OPENIRIS_WRITE_RIG_FOLDER` set to a folder of user profiles it does the same there (on a copy, to compare). The
other eyes' profiles are made by `plugins/other_eyes/make_profiles.py`, which writes their rig the same way (from the species' globe). A person who wants a rig like one copies its profile (*Copy*); a
recording's rig is its sidecar's. `rendered_camera_rig()` and `rig_shared()` build a rig from a rendered setup and stay, since the tools
that draw without a tracker (`eye_model/eye_portrait.cpp`, `tools/render.cpp`) use them.

**New profile.** `profile.new {name, type}` makes a profile from scratch (*New* on the start screen; *Copy* is the copy of the profile in
use): the camera type, no steps and every other setting at its default, and the rig the type gives when it is chosen (today the source's
offers; once they go, the declared defaults). A type that names files (the videos, a recording) is not one to start a profile from.
`engine.describe` lists the camera types a profile can start from (`camera_types`). The five core types (synthetic eyes, the demo videos,
videos, recordings, webcam) are in a table, `core_source_types()`, with a title, a summary, their limits and how they make their source,
rather than in the registry: the registry adds a command and an entry in the source list for each of its types, and the core's are
built by name; `source_type(name)` finds a type in either. `source.describe` gives the profile's `camera_type` (its title and limits).

**What a simulator is** (the PI, 2026-11-26: *"simulators should just be things that can get an type of eye model from the
settings, a camera pose with the lights and render images. Nothing else."*). Its eye comes from the settings: the eye population
(`subject.population`) and the subject's own (how it moves, blinks, looks at the targets, how it looks). Its cameras' poses and the
lights come from the rig, **as of Start**, handed to it once as a value. It renders through the camera's own settings (frame rate,
noise, blur, exposure, gain, ROI), as any camera source does. **It keeps no arrangement of its own:** no count, no placements, no
LEDs, since the rig says how many cameras there are and where the lights are, and a simulator that kept its own would have a
second copy to disagree. Changing the rig while tracking then moves what the engine believes and never what the camera sees
(a test that wants truth and belief apart sets the rig, starts, then changes it). The basic synthetic eyes are the
exception: they draw in 2D from constants, for speed (two cameras at most), use no pose and no lights, and the rig their profiles
have is their belief.

**How the rendered eyes draw the rig** (built). The way of handing it over is the source's `open()`, which Start already calls: the
source reads the rig from the settings (`hand_rig`: `SettingsSnapshot::rig()` for each camera's pose, lens, mirror and sensor, the lights,
and `rig.camera<N>.sees`) into its parameters, once, and draws from those until the next Start. A source that has not been opened and is asked
for a picture (an idle *Center eye*) takes the rig the first time it is asked. The count is the factory's, as for every source (a profile's
`rig.cameras`, else 2). Each camera is drawn at its pose (the preview's posed camera, `rendered_rig_preview`, is the same path now: it
hands one camera and the rig's lights), with its focal length in pixels on the renderer's pixels, **its own sensor**
(`rig.camera<N>.sensor_width|height`, else `source.rendered.width|height`, which are what a camera that gives none draws), **the eyes
it draws** (its `sees`: one eye on the whole sensor, both eyes the left on the right half, anything else the sensor's noise on black), and
**every light of the rig** (each camera used to draw its own, at most four): up to 8 lights, 8 cameras (the renderer's limit was 6),
and a rig with more lights is refused at Start with the number. The subject's eyes stay the world's (`ipd`, `eyes_wider`, the head's place
and roll), so `ipd` no longer places the cameras: a wider subject sits differently in the rig. What the rig says a camera is fixed to
is the engine's belief and moves nothing in the simulation; the principal point and the distortion are not drawn. The rendered eyes'
setups, camera rigs and light presets are no longer settings (`source.rendered.setup`, `rig`, `eye`, `lights` and the custom cameras'
and LEDs' about 120 settings are gone), and the world's stay: `led_radius` (the profiles whose presets had other discs than 1.5 mm
carry it: the five-camera bar's 5 mm, the camera for both eyes' 6 mm, the DPI bench's 5 mm) and `led_power`, the subject, each camera's
`roi.*`, `exposure` and `gain`. The presets stay in code for what draws without a tracker (`rendered_camera_rig()`, `rig_shared()`, the
portraits and the render tool, and the tests), and the profiles' rig values were made from them.

**Lights: one list.** `rig.lights` and `rig.lights_fixed_to` are the only list of where the lights are: typed, a profile's, or
calibrated. A light is a position; a simulator's light also has a radius and a power, which are the world's
(`source.rendered.led_radius`, `led_power`).

**A camera's own pose; slip per camera (the PI).** No rig pose and no rig-fixed step. A camera already has its pose in 3D, and
`fixed_to` stays per camera. The slip correction could later apply to each camera, each moving on its own: a direction, not
planned.

**Requested and actual** (the PI, 2026-11-24, agreed then: *"the one weird thing is the ROI that can change over time.
Specially when the hardware sets the ROI."*; *"if the spinnaker cameras are using autoexposure they should record that"*, a
duality of auto and manual that depends on the camera). A setting is what was *requested* and stays so; the frame carries what the
camera *actually* used, and never the request in its place. The frame has its ROI already (`FrameInfo::roi`, recorded); step 0
adds `exposure_ms` and `gain_db` (NaN: the camera can't say; a column each in `_frames.tsv`, 16 bytes, no allocation). The core
never models auto: in auto the delivered value varies. A source says what it applied in its **report** (`CameraReport`, asked
for, not per frame: the device, the sensor's size, the ROI, exposure and gain applied, a note when they differ), shown beside
the request in the Cameras tab. Before step 0 the Spinnaker source clamped a request and said nothing, and what it kept as
`applied_` was the request.

**Order of work** (one worktree of its own, `rig-settings`, from `main` once the source-layout move has landed, merged by a
merge commit; each step builds, passes the tests, updates the docs and this section, is checked in the app, and is committed)

0. **Per-frame facts and the camera report:** `FrameInfo::exposure_ms` and `gain_db`; the two columns in `_frames.tsv`
   (`recording/recording.cpp` writes, `read_frames_tsv` in `sources/camera_video.cpp` reads by name), `docs/file-formats.md`; the synthetic and rendered eyes fill them
   with what they simulate, Spinnaker with what the camera applied (read back after setting it, or chunk data: to check on the
   cameras), the others NaN; `CameraReport` in `source.describe`; the Cameras tab shows the actual beside the request. Tests: a
   recording keeps each frame's values and plays them back; a source that can't say records NaN; a limited request reports the
   value applied.
1. **The count (built):** `rig.cameras` as a setting (the eight entries, `make_rig`, the digit test), the factory given it, each type's
   limits, add and remove camera in the Rig tab, *Camera type* in the Rig tab; `source.spinnaker.cameras` is gone. *New profile* from
   scratch (`profile.new`) and *Copy* for a copy of the profile in use. The offers stay for now.
2. **Cut the sync, and the rendered eyes draw the rig (built):** the built-in profiles' rig values written once from the offers' code (every built-in profile, not only the
   rendered ones); the tests that relied on a source's offers get their rig from a profile or set it by hand through `tests/rig_support.hpp`;
   `sync_rig` and the rig's part of `kept_through_reset` are gone; `sees` follows the profile; a file reader gives its file's rig in its
   session's settings, as a recording's sidecar does. **The rendered eyes draw the rig's cameras and lights** (the largest piece; the
   synthetic eyes have no geometry and draw in 2D).
3. **Delete the offers** and their overrides (about 26, in 10 source classes, and 5 test sources), `rig.origin`.

**Step 0, as built (2026-11-26).** Everything the step names, and nothing of steps 1 to 3; no setting was renamed.

- **The frame:** `FrameInfo::exposure_ms` and `gain_db`, default NaN (the pool resets a frame's info, so a source that
  doesn't fill them gives NaN); two doubles, no allocation. Filled by the synthetic and rendered eyes (with `grab_full_frame`
  too) from each camera's `exposure` and `gain` settings, the values they draw with; by the Spinnaker source from the camera
  (below); NaN from Varjo, the webcam and the file sources (video, samples, recording, OMLab).
- **`_frames.tsv`:** `exposure_ms` and `gain_db` after `lines`. A value the camera can't say is written **`NaN`**, as the samples file
  writes a missing value, never blank, never 0; `read_frames_tsv` reads by name and takes a blank cell, `NaN` and an absent
  column alike as NaN (no code for old files: that is how it already read). **An `.oivid` holds a frame's number, times,
  region and size, not `lines`, exposure or gain**: a recording's `OividReader` takes those three from the session's
  `_frames.tsv` the first time a frame is read (row i of the camera, when its frame number is the record's, else the frame
  plays without them). `lines` therefore plays back from an `.oivid` recording now; before, only from an `.avi` or a standard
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
  with no warning from the changed files; no FLIR camera was at hand. **What it sends per frame:** the source now enables the
  chunks `ExposureTime` and `Gain` (as it does `OffsetX/Y` and the line status) and reads them with each frame; the SDK defines both
  chunk selectors, but **whether the BFS-U3-04S2M and BFS-U3-16S2M-CS firmware sends them is not known**: if a model refuses, it
  logs once (*doesn't send its exposure or gain with each frame*) and the frame carries what was **read back from the camera** after it
  was set (`ExposureTime.GetValue()`, `Gain.GetValue()`, after `SetValue` and the frame rate, at open and on each live change; the
  camera's automatic exposure and gain are off, so that holds until the source changes it), never the request. The request was
  and still is clamped to the camera's range, and the exposure to the frame period less 0.1 ms (`exposure_us_asked`, now in
  `spinnaker_plan.hpp` with the note it gives, `applied_note`, tested on every computer: "exposure limited by the frame rate",
  "…to the camera's range", "gain limited…", "window position set to the camera's steps and range"). `applied_` is now `asked_`:
  it was the request, as its name now says. To check on the cameras: that `chunk.GetExposureTime()` and `GetGain()` don't throw, and
  that the read-back exposure follows the frame rate.
- **The Cameras tab:** under the exposure and gain rows of a camera whose report differs from the request, a dim line,
  *applied 1.9 ms* or *applied 48 dB*, with the note on hover; the note under the controls; the device and serial on hover
  over *Camera N* (UI-SPEC 5.2). The ROI was already shown as the camera sent it (the frame's size beside the sensor's), so
  its row is unchanged. The rule for "differs" is one pair of functions (`exposure_differs`, `gain_differs`, `source.hpp`) the
  app and the Spinnaker note share.
- **Tests** (`tests/test_camera_report.cpp`, and the plan test): a synthetic recording keeps each camera's exposure and gain on
  every row and plays them back (through `OividReader` and through the playing source, paused at three positions); a source that
  can't say records `NaN` and plays `NaN`; `_frames.tsv` is read by name (a blank cell, `NaN`, a short row); the report in
  `source.describe` (none for a source that gives none; the applied value and the note for a camera that limits; the synthetic
  window and frame-rate limits; the rendered eyes'); the two simulators' frames carry what they simulate.

**What it costs.** Mostly deletion, and one piece of work: the rendered eyes take their cameras from the rig. The deletion: the sync (about 70 lines of `tracker.cpp` and four members), four virtuals and their
overrides, `rig.origin`. Added: the rig values in the built-in profiles (written once from the offer code). No setting is renamed (so no coordination with ROI following), no plugin interface change beyond fewer virtuals (plugins
are rebuilt per version, as always). Nothing per frame. Concepts: one removed (*the source offers a rig*, with its keys and its
given-or-typed inference), none added (a profile already is a rig).

**The duplication that remains, and why**

- A camera's two branches, device and placement: different facts, nothing copied.
- A camera's sensor size, in three places with three meanings: the device's (`CameraInfo`, the report), the rig's
  `sensor_width|height` (what the lens model believes), a simulator's `width|height` (what it draws).
- `sees` and `eye_mapping()`: `sees` says which eyes a camera sees; `eye_mapping()` is the regions an object has of its own.

**Considered, not taken** (the larger design of 2026-11-26): the rig primary and a factory building the source from it;
`rig.camera<N>.device.*` (id, ROI, exposure, gain moved into the rig); a feed for live requests; device states with *Add to
rig*; Settings able to replace a type's defaults and ranges; simulators drawing the rig. An independent review found it sound
with eleven problems, among them: Settings keeps the first declaration of a path and refuses a value outside its range, so a
type's limits cannot live in shared paths; code that treats every `rig.*` path as geometry would count each ROI move as a change
of the rig; `Tracker::views()` cuts regions from the requested ROI; the synthetic eyes have no geometry; file readers have no
registration. The findings are in the notes of the session that wrote it; they are the checklist if it comes back, which it
could if the duplication this leaves starts to cost more than the work it would take.

**Questions for the PI:** none open (2026-11-26).

## 9. Frame sources

Frame sources are as [SPEC 12](SPEC.md#12-plugins) describes them, here in terms of outputs:
frames, the **views** (which camera and region shows each eye, [4.1](#41-views)), capabilities,
and for seekable sources pause, seek and step. A source may also **output measures directly** (a
smart camera, an FPGA, a headset's head pose, [SPEC 22.1](SPEC.md#221-fpgas-and-smart-cameras)):
it declares them like a step, and steps read them from the step `source` (9.1). A sensor at a rate
of its own (an IMU, a head tracker) is to be a source of its own (9.2, draft).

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
- **The source is producer 0, step ID `source`** (`kSourceStep`), whatever its type, so connections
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
  aren't kept (VARJO-SPEC 10.8, decision 2).
- **Replayed:** the recording source declares the outputs of those columns
  (`Declarations::provide(const OutputDef&)`, the definition from the sidecar when this build lacks
  it), reads them when it opens, and writes each frame's row, found by camera 0's recorded frame
  number, through `SampleTable::write` (the opposite of `numbers()`): statuses, qualities and values
  as recorded; a frame with no row, *not measured*. The steps connected to `source` run as live.
- **Per frame set only** (VARJO-SPEC 10.8, decision 3). A stream at its own rate (Varjo's gaze)
  waits for sensors as sources ([9.2](#92-sensors-are-sources-draft)) and the streams of
  [23](#23-time-streams-and-steps-that-read-over-time-draft).

### 9.2 Sensors are sources (draft)

**Status:** drafted 2026-11-14, decisions 2026-11-15; question 1 open; not built. The PI:
"sensors are sources. And the varjo plugin is a good example of that. I think right now those may
come with the frame but maybe we should put them as a separate source." It takes the place of
[SPEC 12.1](SPEC.md#121-types)'s auxiliary sensors (none built) and of
[15](#15-open-questions)'s question 4. Head-mounted trackers need it for the head
([8.12](#812-the-eyes-places-parallax-and-the-head)).

**What's there.** A profile has one source, the cameras tracked together
([SPEC 7.3](SPEC.md#73-paths-and-threads)), one frame set per sample. The Varjo headset gives, with
each frame set (9.1), the head's pose that came with the frame (`oi/head/tracker_pose`, which
`head.sensor` reads) and Varjo's gaze and pupil nearest the frame (`varjo/gaze`, `varjo/pupil`,
off with `source.varjo.gaze`). Nothing reads a sensor at its own rate.

**Devices and sources** (proposed, question 1; the PI: "it could be that the rig or rig controller
or something is running and splits the data into frames for the camera source and sensor stuff"):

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
measured*. Reprocessing uses the same rule (decision 1); interpolating waits for
[23](#23-time-streams-and-steps-that-read-over-time-draft). A step that needs a sensor's whole
stream (a VOR gain from a 1 kHz gyroscope) is an analysis component (question 5).

**Recorded at its own rate:** a file per sensor in the session folder (`<session>_<source>.tsv`,
[SPEC 15.1](SPEC.md#151-session-folder)): its time, then its outputs' columns, named as the samples
file's, listed in the sidecar; the value each frame set read is in the samples file too (question
3). Playing a recording replays each sensor's file as that source, by its times.

**Varjo's head pose is a source of its own,** *Varjo head* (decision 2): the device gives the pose
that came with each eye-camera frame as the source's value at that frame's time, so the frame
set's read finds exactly it (or the SDK's pose at its own rate, if it has one), recorded whole.
Varjo's gaze likewise (*Varjo gaze*), at its own rate. 9.1 stays for what truly comes with a frame
(a smart camera's measures). **In the app** the Data pipeline starts with a box per source, and
*Add* offers sources ([UI-SPEC 13.4](UI-SPEC.md#134-adding-to-the-data-pipeline)). **Cost:** one
lookup per sensor read per frame set; per sensor, a thread or callback filling a buffer.

**To build, in this order:** devices and several sources in a profile; a sensor's buffer and the
read at the frame set's time; recording and replay; the Varjo device's three sources, on the
simulated headset (its truth tests the rest), then the headset (decision 3), `head.sensor` reading
*Varjo head*; an IMU for goggles, later.

**Questions**

1. **Devices and sources** (proposed above): whether that's the form, and whether a profile may
   have a sensor and no cameras.
2. *Answered (decision 1).*
3. *Answered ([23.7](#237-questions-all-decided), question 5):* both files.
4. *Answered (decision 2).*
5. *Streams at a sensor's own rate,* for analysis components and remote clients: taken up in
   [23](#23-time-streams-and-steps-that-read-over-time-draft), decided in 23.7 (a remote client
   subscribes to a stream by name, at its own rate).
6. *Answered (decision 3).*

**Decisions (2026-11-15, the PI)**

1. **Reprocessing reads a sensor as live does,** for now. The PI: most of the pipeline is a
   calculation per frame, but there's value in steps that depend on time, past and future
   (non-causal filtering); interpolating sensors at different rates is a small version of that
   (drafted in [23](#23-time-streams-and-steps-that-read-over-time-draft)).
2. **Varjo's head pose is a source of its own,** even if rather artificially.
3. **The first real sensor is the Varjo headset.**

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
    (`oi/pupil/center`) or the image's center. It's data the component catalog carries, so the Help and
    remote clients see it, and a new stage brings its previews with no change to the interface;
  - a **typed** number (a port, a camera's index: a box, never a slider), **named values** shown
    as words ("All cores" for 0 threads), a **path** to a folder or file (an interface offers its
    dialog), and a **list of points** (`ParamDesc::points`: a row of number boxes per point)
    ([UI-SPEC 13.3](UI-SPEC.md#133-setting-controls));
  - **groups** (`Settings::declare_group`, after the parts): settings that are one thing (a
    rectangle, a range, a place), drawn as one row and changed as one, checked as a whole; the parts
    stay settings with their own paths, and per-eye parts make a group per eye.
- **Settings are in physical units, never pixels** (mm, mm², deg/s): a pixel count breaks whenever
  the camera, lens, distance or a view's resampling changes. To convert, **every view carries its
  scale** (mm per pixel at the eye), frame by frame, like its corners ([4.1](#41-views)), given by
  whoever defines the view: per camera from the source or measured once; per frame by a face stage
  (from the face's size, or better the iris); derived for a resampled view. A starting value per
  camera, `cameras.N.mm_per_px`, defaults by role. Stages convert their settings with it every
  frame; approximate is enough. Measures stay in image coordinates (px). *Not built:* many
  settings are still in pixels (the pupil's smallest radius and smoothing, the glints' areas, DPI's
  margins); views carry no scale and there's no `cameras.N.mm_per_px`. The pixel size at the eye
  comes from the rig ([8.9](#89-the-camera-calibration)) or how wide the iris looks
  ([8.13](#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)), read by the calibrations and the pupil
  step's reach. **[open]** How a stage that keeps state in pixels across frames handles a scale
  that changes.
- **An overlay** (the PI: "we need a way to declare overlays about the tracking itself"): what a
  step draws on the eye's image **all the time**, a list of **marks** made from its outputs' fields
  (`d.overlay(OverlayMark)`): data, not code, so any interface draws them from the sample, a remote
  one too. Marks are drawn in the order the steps run, in image coordinates, so they go wherever
  the image is drawn (a crop, the whole sensor, an image resampled from a tilted square). Kinds:
  **spot** (a point, optionally a ring its diameter field gives; each item of a list, or each point
  of a polygon with its diameter from a vector field), **cross** (a center), **contour** (a radial
  field, gaps and faint dots where unseen), **ellipse** (full axes, angle in degrees), **outline**
  (a closed polygon), **square** (a center, its
  side and turn from number fields: where a step searched), and **eye**, the 3D eye model with its
  pose (the PI: *"a special new type of overlay that is a 3D model with pose or something like
  that. It is important enough"*; *"then it does not need new data. We just need a new type of
  thing to draw"*): its field a quaternion, the eye's orientation (`oi/gaze/eye_orientation`'s),
  `model` the eye model it draws (`oi/model/eye`), `follow` the step's setting that says whether
  it follows the head and the slip (`…follow_head`), `step` its grid's spacing; the interface works
  out the rest where it draws, nothing of it in the sample (`EyeModelOnImage` for any interface in
  C++: the models in effect from `calibration.list` and the rig from the settings, the head and the slip
  read by name), and draws it in the kind's own look, fine lines with no shadow
  ([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens)). **Lights** (2026-11-26) is the other
  one worked out where it draws: a cross where the eye model puts the reflection of each of the rig's lights and, when the
  search is by the model, a circle of the search radius round it (`radius`: the per-eye setting in mm, `mode`: the choice
  setting, `model`: the eye model), from the rough pupil's center, the models and the head and slip by name
  (`GlintPlacesOnImage`), whether or not a glint was found; the glint stage's, as P4's predicted place and search circle
  are drawn from `dpi/p4_predicted`, the same marks in the same alphas in the stage's own color. Each has an output, a field by
  name and a color (`#RRGGBBAA`); optionally a **label** and a number field after it (`value`:
  "Face 0.93"), the words said when the output isn't measured (`missing`: "Pupil not found"), and
  for a frame's output the field naming its camera (`camera`). In the eye views the marks are
  clipped to the image. `components.describe` gives each component's
  `overlay`; the interface reads fields by name (`read_output_of_view`, `find_field`) and draws
  nothing of its own about what was found. The pupil, glint, P1 and P4, eye-center, eyelid, face
  and iris steps declare theirs; `torsion.iris` none (its spoke went once the eye model's grids
  turned with the torsion), the ring and wedges it fits kept in its output for debug images. A calibration's every-frame step declares one the same way: the
  3D eye model (`gaze.eye_model`, `gaze.dpi`) its eye mark. A setting's **preview** is the other drawing: from settings,
  while they change.
- **Debug images** (2026-11-21, the PI: *"a debug image to see the undistorted iris over time"*,
  *"Those images should not take any cpu and only be active in debug mode, a main system setting.
  And they are only available locally"*): pictures a step makes of its own workings, for people
  (`d.debug_image(DebugImageDef)`: an id, a title, help, the values drawn black and white, or
  `stretch` from the image's own darkest to its brightest), data the catalog carries
  (`debug_images`), so an interface lists them with no code about the step. In `process()`,
  `v.debug(handle)` gives this frame's buffer (`DebugImage`: width × height numbers, NaN where
  nothing was seen, how tall a row is drawn against a column's width) **only while debug mode is
  on (`debug.mode`, [SPEC 13.2](SPEC.md#132-layers)) and an interface on this computer looked at
  that image within the last second**; otherwise null, for one atomic read and no clock. The step
  fills it and marks it made; the core publishes it once the step ran (`DebugImages`,
  `debug_image.hpp`), and a buffer the interface still holds isn't written over. Asking for the
  newest (`Tracker::debug_image`, `Client::debug_image`) is what says it's looked at: there's no
  start or stop, so a closed image or a gone interface stops it within a second, and debug mode
  turned off stops them all from the next frame. **Local only:** never in the sample, a
  recording, a stream or the remote API; a remote client has none. Eye steps on the live path
  only, for now. `torsion.iris` declares three ([8.5.1](#851-torsion-from-the-iris-pattern)).
  The Debug tab shows them ([UI-SPEC 14](UI-SPEC.md#14-debug)).
- **Traces** (which measures make Monitor panels, with units and a suggested scale,
  [UI-SPEC 6.1](UI-SPEC.md#61-trace-panels)), **commands** for the remote API
  ([SPEC 14](SPEC.md#14-commands-and-remote-control)), and **one optional panel** with its own draw
  function, in the Debug or Monitor tab, for what the declarations can't show (a torsion polar
  plot). Everything else in the interface is drawn from the declarations. *Not built:* all three.
  The Monitor offers any output by its ID, a line per number field; only a source kind adds
  commands (`source.<name>`, and `<name>.list` for one that lists its devices).

`declare()` also gives its descriptions (`describe`, 11.2), the events it emits (`emits`), its
procedures (`procedure`), and how far back or ahead it reads the samples (`reads_past`,
`reads_ahead`, [23](#23-time-streams-and-steps-that-read-over-time-draft)). A source declares its
settings in `declare_settings()`.

## 11. Defining and documenting

### 11.1 Output definitions

- **Each output is defined once, in its own small JSON file,** independent of any component
  (`docs/outputs/oi/pupil/center.json`): ID, display name, kind, status, descriptions, what its
  quality means, fields with units, array sizes. Producers and consumers both refer to it, as with
  ROS's message files ([12](#12-prior-art)). The core's library is `docs/outputs/`; a plugin's own
  is its `outputs/` folder ([18.10](#1810-output-definitions-load-with-their-module)). JSON, like
  profiles and sidecars, read by C++, Python and MATLAB.
- **The build generates the C++ types** from them (`openiris_outputs_gen`, run by CMake), measures
  and models alike (`oi::out::PupilCenter`, `oi::out::ModelEye`), so a component can't write a field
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
  "fields": [{"id": "center", "name": "Pupil center", "type": "point", "units": "px"}]
}
```

### 11.2 Two levels of description

Every component and output (models included) has two descriptions; a setting has one, its `help`:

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
app's Plugins help reads the same, and its Add card says what a step needs that nothing gives yet.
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

The PI's decisions, in order. A later row can revise an earlier one; the earlier row says where.
Decisions taken while a section was drafted are listed in that section too, with their numbers:
[8.5.2](#852-raw-torsion-and-torsion-in-3d),
[8.8](#88-one-target-and-a-model-from-the-start), [8.8.1](#881-the-eye-model-placed-by-hand),
[8.8.3](#883-n-targets-on-a-files-fixations), [8.10](#810-what-a-calibration-reads), [8.11](#811-frames-and-references),
[8.12](#812-the-eyes-places-parallax-and-the-head), [8.13](#813-the-iris-as-it-looks-found-at-calibration-set-by-hand),
[8.13.1](#8131-the-iriss-outline-from-the-eye-model-draft),
[8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft),
[9.2](#92-sensors-are-sources-draft), [20.6](#206-decisions-2026-11-10),
[21.10](#2110-decisions-2026-11-11), [22.9](#229-decisions-2026-11-14-the-pi),
[23.7](#237-questions-all-decided), [24.8](#248-decisions-and-questions) and
[24.10](#2410-the-eyelids-on-the-eye-model-each-lid-on-the-globe-through-the-corners).

| Date | Decision |
|---|---|
| 2026-11-08 | Any plugin can publish outputs that later plugins require. Every plugin, sources and calibration included, declares its inputs and outputs. Per-frame outputs flow forward only; feedback goes through models fitted from past frames, applied from the next frame on. |
| 2026-11-08 | Outputs are measures (numbers, kept) or images (one frame, passed to later stages); a stage can provide any number of outputs. Image outputs are produced every frame or not at all; they can be recorded and viewed live in a Debug tab, and debug-only images are computed only when watched or recorded. |
| 2026-11-08 | Events are a fourth kind of output: sparse, with the time it happened and the time it was decided, recorded in the log. They go only to consumers (recording, remote clients, streams, the interface), never to plugins; how a plugin decides to emit one is up to it. |
| 2026-11-08 | Outputs are named by what they are, not by the plugin. Outputs, their fields, settings and plugins have a unique ID (stable, used by code, profiles, recordings) and a display name (for people). Output IDs are namespaced by type library (`oi/pupil`, `dpi/p4`), not by producer; an ID means one fixed list of fields and carries a hash of them. |
| 2026-11-08 | Outputs are small facets with their own IDs (`oi/pupil/center`, `/size`, `/contour`, `/ellipse`), not one output per thing. Different stages may provide different facets of the same thing; each facet has one producer and its own status. Derived facets (an ellipse from a contour) come only from explicit stages. |
| 2026-11-08 | Core outputs, defined by OpenIris 2 with standard columns and built-in support: pupil, glints, eyelids, iris, torsion, head, gaze. |
| 2026-11-08 | Geometry types for fields (point, ellipse, radial, profile, polygon), each with a fixed recorded form and a built-in drawing. |
| 2026-11-08 | Orientations are a quaternion plus an `euler` field: three angles named by the axis they rotate about (z, y, x), in a sequence written in the standard notation (Fick `ZYX` by default, Helmholtz `YZX`…), chosen by the profile and stated in the sidecar. |
| 2026-11-08 | Outputs are defined once in their own JSON files, independent of plugins (as in ROS). A small C++ tool run by CMake generates the C++ types and column descriptions from them; libraries of definitions outside OpenIris 2 do the same. |
| 2026-11-08 | Each plugin declares everything (settings, inputs, outputs, models, events) in one `declare()`; that is its contract, with no separate registration. Plugins are declarative, with one optional panel of their own. |
| 2026-11-08 | Each plugin provides an overlay as drawing commands, made only when the interface draws. (Revised 2026-11-14: marks declared from its outputs, [10](#10-what-every-component-can-declare).) |
| 2026-11-08 | Two levels of description, for users and for developers, shown by a describe command, generated reference pages and the app. |
| 2026-11-08 | Follow the dataflow-graph pattern and borrow its vocabulary, but keep OpenIris 2's own small engine, for latency and simplicity. |
| 2026-11-08 | Analysis plugins run in profile order, checked when the profile loads. (Revised 2026-11-10: in the order of their connections, [18.4](#184-the-order-steps-run-in).) |
| 2026-11-08 | Stage rates are internal to the stage; every measure is available every frame, marked `held` when repeated. |
| 2026-11-08 | The unit of eye processing is a view (one eye in one camera); several cameras per eye give several views. A stage declares its scope: one view (the default), all views of an eye, or the frame set. Frame-set stages (face detection, the webcam case) come first and can define the views. |
| 2026-11-08 | A view's region is four corners in the camera image (outer pixel edges, ordered from the image's top-left, clockwise); an upright rectangle needs no copy, any other quadrilateral is resampled by the stage that reads it, at its own resolution and with its own flip. Measures are mapped back to camera coordinates and the corners are recorded. |
| 2026-11-08 | A measure's definition states where it lives: per view, per eye or per frame set. |
| 2026-11-08 | Stages declare which pixels they read: luminance (works on any camera) or color ([SPEC 8.1](SPEC.md#81-pixels-and-color)). |
| 2026-11-08 | Settings are in physical units (mm, mm², deg/s), never pixels. The scale belongs to the view, frame by frame, given by whoever defines the view (a source for eye cameras, a face stage for a webcam, from the distance or the iris); a per-camera value (from the source, or a default by role, corrected or measured by the user) is only the starting value until something measures it. Stages convert their settings with it; measures stay in image pixels. |
| 2026-11-08 | Calibration: collect tagged samples, fit models in one or more steps, apply on every frame. References (zero) are one-target fits; blended calibrations are several steps on one collection. |
| 2026-11-08 | Models are small and separate (eye, kappa, gaze, reference, display), each with a version and a source (default, fitted, typed in, loaded). |
| 2026-11-08 | Calibration targets go through a presenter, local or remote (either side may lead), separate from the protocol that picks them. |
| 2026-11-08 | Recording, streams and remote clients are consumers: each chooses outputs from the same catalog by ID (wildcards allowed). Timing, events, settings changes, models and calibration samples are always kept; recording an image turns it on; recording chooses what is kept, not what is computed. Core outputs are always recorded. (Revised the same day: only outputs a step makes are recorded, [3.8](#38-consumers-recording-streams-remote-clients); whether core columns are always there is **[open]**.) |
| 2026-11-08 | Outputs are held at run time in a sample laid out when the profile loads: one slot per output instance, written and read through typed handles, so a plugin can write only what it declared. Samples are pooled and shared by reference. Consumers (recording, remote, shared memory, LSL) work from the layout's field table. |
| 2026-11-08 | A sample is ready twice: published (stages and calibration, on the live thread) and complete (analysis outputs added, on the analysis thread). Each consumer gets it at the earliest moment its chosen outputs are there; the recording writes complete samples. |
| 2026-11-09 | Column names come from the output IDs: eye, ID without `oi/`, field path; a field named like its facet or family left out; list items numbered from 1 (`left_pupil_center_x`, `left_glints_2_position_x`, `head_orientation_euler_z`). |
| 2026-11-09 | Every recorded output has a status column (`held`, `not_tracked` included); a quality column only when its definition says what its quality means (`"quality"` in the definition). |
| 2026-11-09 | Remote samples (TCP and UDP) are flat JSON objects keyed like the samples file's columns, timing included (`frame_number`, `hw_timestamp`, `host_time`, `latency`). |
| 2026-11-09 | A stream that names no outputs gets a core set: `oi/pupil/center`, `oi/pupil/size`, `oi/gaze/angles`, `oi/head/orientation`. |
| 2026-11-09 | Shared memory is self-describing (version 2): field names in the header, records of float64, a generation counter that tells readers when the fields change. |
| 2026-11-09 | Two basic sets, infrared head fixed and webcam (MediaPipe), sharing everything from the eye model on ([8.5](#85-the-basic-sets)). |
| 2026-11-09 | A third basic set, head-mounted and VR: the infrared set's eye stages, no head pose needed, gaze onto a head-fixed display or a scene camera (or none), targets from the application or the world, and an eye model that follows the headset's slippage. |
| 2026-11-09 | Head pose comes from one box (a head pose step, or `head.fixed`) in the world frame, tied to the screen when there is one, with an optional zero. (Revised 2026-11-17: the head is fixed or measured, below.) |
| 2026-11-09 | Gaze comes from an eye model (globe and cornea spheres plus kappa, per eye): population defaults with a one-point zero by default; an N-point fit of the model, then a polynomial correction on its residuals in gaze angles. |
| 2026-11-09 | Calibration works in gaze angles in the head frame; what the subject looks at (none, screen, head-fixed display, scene camera) is a model of its own (`oi/model/viewing`), and the projection onto a screen is a separate step, present only when there is a screen. |
| 2026-11-09 | The eye model is the default calibration; the webcam profile keeps a pupil regression for now. (The default per path: [21.10](#2110-decisions-2026-11-11), decision 11.) |
| 2026-11-09 | Torsion stages read the eye model, to undo the iris image's distortion. |
| 2026-11-09 | The iris's width in the image (`oi/iris/size`) gives the pixel size at the eye (the iris is about 11.7 mm in adults), and the one-target calibration uses it for the eye's size in the image. (The true width set by hand per eye: 2026-11-16, [8.13](#813-the-iris-as-it-looks-found-at-calibration-set-by-hand).) |
| 2026-11-09 | A setting's preview is declared as data (a tint, a circle or a range; values from settings by path; circles centered on a point output), not drawn by code that knows the setting; a few kind names are shorthands for common ones. |
| 2026-11-09 | Calibration targets are shown in one of three places: on the tracking computer, on a remote interface's computer (in the OpenIris app), or by a separate program that talks to the calibration over the remote API ([8.3](#83-targets-and-presenters), [ENGINE-SPEC 5.11](ENGINE-SPEC.md#511-calibration-targets-three-places)). |
| 2026-11-09 | Learned models run with ONNX Runtime, the same on every platform (prebuilt per platform, hash-pinned), on the CPU by default for repeatable numbers; accelerators (CoreML) are a choice that's recorded ([16](#16-learned-models)). |
| 2026-11-09 | Every learned model file is recorded with its SHA-256, the published release it matches and what ran it (`model_files` in the sidecar, and the log). |
| 2026-11-09 | Feature vectors (a network's embedding) are outputs of a new field type, `vector`; their meaning comes only from the network that made them, and a calibration fitted on one network's numbers refuses another's. |
| 2026-11-09 | Webcam gaze from SaccadeJS (de Leeuw et al.): `eyes.saccadejs` (the network) and a ridge map to the screen, no eye model (`gaze.embedding`, in the `webcam` plugin): gaze on the screen for both eyes together (`oi/gaze/conjugate_screen_point`), the simplest version; an eye model may be backtracked from the fit later. |
| 2026-11-09 | A learned model's preprocessing is reproduced exactly, in the arithmetic it was trained with (OpenCV's x86 resize, CLAHE and gray conversion, written out), and checked byte for byte against its authors' reference data. |
| 2026-11-09 | A slow stage runs inline like any other; if the pipeline is slower than the camera, tracking skips frames (counted) and the recording keeps them all. No background stages for now. |
| 2026-11-10 | Plugins are modules loaded when a program starts (from `OPENIRIS_PLUGINS`, next to the program, then the user's plugins folder), or built in for tests and packages; one `OI_PLUGIN` registration either way. The core is a shared library ([17](#17-loading-plugins)). (What stays in the core: 2026-11-11, [21.2](#212-what-stays-in-the-core).) |
| 2026-11-10 | A module is refused unless it was built for the same plugin API, the same core headers (a fingerprint) and the same compiler; the reason goes to the log and `plugins.describe`. |
| 2026-11-10 | Installed copies load plugins at run time: the package carries its modules (`Contents/PlugIns` in the app), and a plugin can be added to the user's plugins folder without rebuilding ([17.5](#175-where-plugins-are-looked-for)). |
| 2026-11-10 | A plugin's settings are named after where it fits and what it is, under the prefix `declare()` is given, so plugins written apart can't collide. (Revised the same day: after the step, [18.7](#187-settings).) |
| 2026-11-10 | A profile that names something no loaded plugin provides fails to load, naming what's missing; nothing is left out quietly. Recordings list the modules that were loaded. (Revised 2026-11-17: it loads, the step kept and not run, below.) |
| 2026-11-10 | One calibration plugin for gaze by regression, with N inputs named in its settings. (Revised the same day: thin plugins, below.) |
| 2026-11-10 | The regression model: ridge per output coordinate on standardized inputs, unpenalized intercept, λ chosen by how well it predicts left-out targets (and left-out moving frames). (The terms: [8.10](#810-what-a-calibration-reads), decision 8.) |
| 2026-11-10 | Head and camera movement: a declared invariance by default (a common shift of an eye image's points doesn't change gaze; shifted copies of the calibration frames, over a range in mm per rig), refined by data when there is any (an optional fixate-and-move block for free heads and headsets); head pose an input only when the calibration varied it. |
| 2026-11-10 | Drift checks (one target between blocks) re-zero the map and report how far gaze was off, by default; adding their frames to a refit is a profile option. |
| 2026-11-10 | A missing optional input uses a fallback model fitted without it, and the sample says so; a missing required one gives no gaze on that frame. |
| 2026-11-10 | The regression outputs gaze angles (per eye, or one for both eyes when an input covers both), and the screen point when the viewing geometry is a screen. |
| 2026-11-10 | **Thin regression plugins** (the user: one plugin with inputs named in settings was too complicated): `gaze.pupil` in the core, `gaze.embedding` in `webcam`, `gaze.dpi` in `dpi`, each with fixed, typed inputs in `declare()`, over a shared base (`gaze_regression.hpp`) and the regression library, each with its own model. A new combination of inputs is a new thin plugin ([8.6](#86-one-regression-for-gaze)). The regressions they replace are deleted without aliases (the user): a profile naming them fails as for any missing plugin; a recording made with them reprocesses at its own commit. |
| 2026-11-10 | Calibrations are saved (the user): every procedure run writes a file, recording or not, failed or not, with its settings, models and every collected frame's inputs; a file can be loaded, fitted again with other settings (a new file naming the first), and a drift check of a loaded calibration names its file ([8.7](#87-the-calibration-record)). |
| 2026-11-10 | **Steps and connections, no slots** ([18](#18-steps-and-connections)): a profile's pipeline is lists of steps (frame set, eye, calibration, analysis), any number, a frame-set or eye plugin usable twice (`glints.blob-2`). Several steps may produce the same output. Each input is connected to a step that produces an output with its ID (by default the first in the profile), saved in the profile; the order follows from the connections, loops refused. A step's own settings are named after it (`pipeline.<step>.`); shared ones (the pupil and glint thresholds) keep theirs. |
| 2026-11-10 | **Output definitions load with their module** ([18.10](#1810-output-definitions-load-with-their-module)): a plugin's own outputs are generated with it and registered when it loads; an ID defined differently refuses the module; recordings, calibration files and remote clients carry the definitions they use. |
| 2026-11-10 | **No backward compatibility** (OpenIris 2 is still being built): a profile with slots doesn't load, and renamed settings have no old names. |
| 2026-11-15 | **Torsion reworked after its first run on real irises** ([8.5.1](#851-torsion-from-the-iris-pattern)): each ring the mean of circles across its band; each ring's pattern in units of its spread, clipped; the torsion from 12 wedges' own shifts, fitted robustly with a distortion once and twice around the iris (the PI's idea: wedges, and something like a lasso to drop those that disagree; dropping them outright was tried and was worse off the camera's axis); a peak at the end of the range searched is `failed`; glints masked with their halos from `oi/glints`. The demo videos' left–right agreement and the ray-traced eyes with the lids over the iris are tests. |
| 2026-11-16 | **The iris's true width is set by hand** ([8.13](#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)): the PI: "it should be set by hand separate from the model. Because there will be cases where we do iris by hand but rest of the model by fitting". One subject setting per eye, `subject.iris_mm`, that every procedure reads and none fits, locked while a model made with it is in effect. |
| 2026-11-17 | **A profile with a step whose plugin isn't here loads** ([21.4](#214-where-an-off-plugin-goes)), the step kept in place with its settings and connections, not run; tracking doesn't start until it's removed or replaced (the PI: a profile using a step since removed couldn't even be opened to fix it). |
| 2026-11-17 | **Torsion draws only its spoke**, without the number (the PI: "just the horizontal line is fine", "I don't want the torsion number"), and says nothing on the eye when it isn't measured (the PI: "I don't need the torsion not measured pill in the eye view"); the ring of iris and the wedges with their weights stay in its output, not drawn, for debug images ([10](#10-what-every-component-can-declare)). |
| 2026-11-17 | **The globes in 3D, rigid with the head** ([8.12](#812-the-eyes-places-parallax-and-the-head) part 4, decisions 13 to 15): one owner per transform (the rig, the head step, the eye model's calibration); the rig's usual eye never read while tracking, only as a default eye model, which is never the gaze estimate; placing by hand lifts its globes to 3D as the fits do; one accessor for where an eye's globe is and shows; the slip's data structures (the head's pose with cameras on the world, a shift of the camera's pose with cameras on the head). |
| 2026-11-17 | **The head is fixed or measured, never calibrated; only the slip is predicted** ([8.12](#812-the-eyes-places-parallax-and-the-head) part 4, decisions 16 and 17): the head's pose belongs to its frame, from the setup's one head step (`head.fixed` for a head-fixed setup, the rig's where the calibration found the head; a sensor's in a head-free one), at most with a reference (`head.reference`), never a fit; what the eyes see moving (a head in a chin rest, goggles on the head) is the slip, slow, estimated from the past frames' eyes by a step before the eyes and given to each frame as a prediction, for the search aids and the calibrated data alike. Frame-set steps get the past and the models. |
| 2026-11-18 | **A model is an output and an input, as a measure is** ([3.3](#33-models)): the step that fits it provides it, readers require it or can use it with the same calls, connected to it as any input (from a step that runs later too); one step in a profile fits each model, and a required one nothing fits is refused at load. Steps reach models only through their handles (`Models`), not by ID; models get generated types (`out::ModelEye`). The PI: "why is model special? model should be an output of another step too", "that find by name seems wrong. It should be only inputs and outputs!" |
| 2026-11-18 | **The cameras' models and the head model, in place of the rig** ([8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft), draft): each camera's lens, pose and lights in a model the cameras' source gives, placed from the point between the eyes (the shift included); the eyes' places in a head model the 3D eye model's calibration fits (a typical head before); no eye distance setting; Settings · Rig draws the head and has an eye-distance slider for display only. Revises [8.9](#89-the-camera-calibration)'s lights. |
| 2026-11-18 | **Images between steps** ([3.2](#32-images), draft): an image is an input and output like any other; the cameras' source gives the cameras'; no copies; `uses` and `samples` go; the eye's regions stay as they are. The torsion reference from one pattern, not an average, and other ways to get it: later (the PI). |
| 2026-11-19 | **Each camera's full pose** ([8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft) decision 3): `x`, `y`, `z` from the point between the eyes and its orientation, `yaw`, `pitch` and `roll`, Fick with the subject's signs as the camera's own, roll part of it like the others, in place of its distance and direction from an eye (the PI: "Full pose instead", "Angles", "Roll is just part of the 3D orientation of the camera"). The rig's preview from the pose; the rig's frame drawn in Settings · Rig. Built (b). |
| 2026-11-19 | **Eyelids in the realistic goggles' profile; two unused definitions and a field type go** (the PI chose which steps no profile used to keep): `eyelids.edges` joins *Realistic synthetic eyes, one camera per eye* (not *Demo video*, whose calibration file names its steps, 8.7); the slip chain stays out of the profiles; `gaze.smooth` stays, the one step that reads ahead (23.3); `oi/eyelids/profile` and `oi/iris/contour`, which no step made or read, go, and with them the `profile` field type, which nothing else used. |
| 2026-11-19 | **A calibration file's steps: only those that feed what it read count** ([8.7](#87-the-calibration-record)): a step it never read from makes no difference, so *Demo video* runs `eyelids.edges` with its calibration file. |
| 2026-11-19 | **The iris steps always give the pupil's center, the iris's; `iris_as_pupil` and the pupil size they gave go** (the PI: "it can be internal to the step and just have both outputs, don't care how it is calculated inside"): `iris.mediapipe` and `iris.sam` give `oi/pupil/center` as their own, how they work it out being theirs; the iris's diameter given as a pupil size, which nothing read, goes. |
| 2026-11-21 | **The demo videos' torsion reference, the best of frames 190 to 240** ([8.5.1](#851-torsion-from-the-iris-pattern); the PI's choice): one target over a stretch of a file ([SPEC 16.9](SPEC.md#169-reprocessing-what-plays-from-the-playback-bar)), every frame of the steadiest look collected and the fit's rule (the most iris seen, the least distorted) choosing among them, in place of the one frame after a pause. Both eyes measured in 81 % of frames 0 to 190 (one frame: 79 %). |
| 2026-11-21 | **One kind of calibration file, a run's: its models and the data they were fitted on** ([8.7](#87-the-calibration-record), decision 1; the PI: "make sure there is only one type of calibration recording including models and data. Then there can be things added to the log. But not other types of files."): saving the models in effect alone and loading a recording as a calibration went; a recording copies in the runs behind the models in effect as it starts. Format version 3, without `kind`. |
| 2026-11-19 | **N targets on a file's fixations** ([8.8.3](#883-n-targets-on-a-files-fixations); the PI: "a second kind of manual calibration … cluster it into several fixation and then give some UI to enter the position in deg"): on a file, *Calibrate, N targets* runs a stretch of it (a minute at most), finds the subject's fixations in the calibration's gaze (else the pupil through an average eye), groups them by target, suggests each target from the grid; the person types in or corrects the targets, discards clusters, changes the stretch, and the grid's fit runs as live. Built. |
| 2026-11-19 | **Sinks connect as steps do; the Data pipeline still draws them apart, with no lines** ([3.8](#38-consumers-recording-streams-remote-clients), draft). |
| 2026-11-19 | **Kappa a turn fixed in the eye; Listing's law** ([8.5](#85-the-basic-sets), [8.5.1](#851-torsion-from-the-iris-pattern)): the eye turned as Listing's law says for its line of sight, then its torsion about it, kappa from the line of sight to the pupil's axis in every position; back from the pupil's axis exactly; torsion the deviation from Listing's law; gaze and torsion read from one orientation, the measured torsion in it (the PI: "Yes, start with kappa", "Listing's law"). It was an offset of the Fick angles: gaze up to 0.8° off at 30° up. Built. |
| 2026-11-19 | **Torsion is the camera's; the calibration gives the head's** ([8.5.1](#851-torsion-from-the-iris-pattern)): the torsion step uses the eye model to undo the distortion and reads the Fick angles in the camera's frame; `gaze.eye_model` turns the eye's orientation into the head's in 3D, exactly (the PI: "for distortion purposes, not for 3d pose determination", "Yes, make it exact"). No eye-model-in-the-image step: the steps that place the eye keep their inputs (the PI: "it just trades between more steps or more inputs moving around"). Built. |
| 2026-11-19 | **An image a step gives; the torsion reference one frame's** ([3.2](#32-images) (b), [8.5.1](#851-torsion-from-the-iris-pattern)): `torsion.iris` gives its iris pattern (`oi/torsion/iris_pattern`); a procedure that reads an image holds each collected frame's, pooled, not copied (the PI: "Pooled, held"); *Set torsion reference* keeps the frame with the most iris seen and the roundest pupil (the PI: "most seen and least distorted … looking as close as possible to the camera"). `Models::complete` goes. Built. |
| 2026-11-19 | **Images and regions are inputs and outputs** ([3.2](#32-images) (a)): the cameras' images the source's step's outputs, the eye regions and the eye images a face step's; steps require or can use them; `uses`, `gives`, `samples` and `targets` go. The Rig view's head (8.14 decision 7) dropped (the PI: "no need for head, coordinate system does that role well now"). Built. |
| 2026-11-19 | **The cameras' model, the source's output** ([8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft) (c), decisions 1, 2 and 6): `oi/model/camera` made by the core from the rig's settings, the lights copied into each camera's part, given (not fitted); every step that read the rig's settings reads it as an input. The Data pipeline's Rig box goes: the source's box gives it, its card opens the rig. Built. |
| 2026-11-19 | **The lights stay the rig's** ([8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft) decision 2, revised): typed once as now, copied into each camera's part of the cameras' model (the PI: "the lights are still defined in the rig the same way they are now, they will just be copied into the sources in the pipeline"). |
| 2026-11-20 | **The eye model owns its shape; the glints measure the cornea; the pixel size follows the depth** ([8.5](#85-the-basic-sets), [8.8.1](#881-the-eye-model-placed-by-hand), [8.12](#812-the-eyes-places-parallax-and-the-head)): the PI: *"everything should come from the eye model. And it is the model itself that should have default values"*. `EyeShape` (the pupil's distance, the cornea's center and radius) is each eye's, its defaults the model's, Le Grand's, defined once; what isn't measured follows the eye's size; every reader (the eye model's fits and apply, eye.center, head.slip, torsion, the eyelids' sphere from the cornea's apex, DPI's P4 and center, the glints' and the drawing's helpers) takes it from the model. eye.center's k, fitted on the glints, measures the cornea's center (on the pupil-to-glint vector, the pupil's distance too), so `center_k` goes; by hand the cornea slider sets the cornea's center and the typed pupil's distance scales the shape. The pixel size where the globe is goes with the pupil's depth as the camera comes nearer or goes; `CameraRig::mm_per_px` takes a depth, the eye's pupil distance the caller's. A typical head's 63 mm is the head model's (`kTypicalEyeDistanceMm`). |
| 2026-11-20 | **The model's camera follows the head as one rotation** ([8.12](#812-the-eyes-places-parallax-and-the-head) part 5): `camera_turned` turns the model's camera seen from the globe by the rotation the poses gave it, in place of adding the angles' differences, which went 4.7° wrong for a 25°, 15° and 20° head turn before a camera 30° below. Next (the PI: *"wouldn't it be better to just use intrinsic and extrinsic matrices?"*): one pose type and one camera intrinsics for every frame, angles only where a person types or reads them, then the eye model's camera as a pose and the eye projected through the camera's lens, each parameter with a prior from flat to fixed. |
| 2026-11-20 | **One pose type, one camera, one vector** ([8.12](#812-the-eyes-places-parallax-and-the-head) part 5): `geometry.hpp`'s `Pose`, `Camera` (pose and `Intrinsics`) and `Vec3` arithmetic in place of `HeadPose`, `CameraSlip`, `RigCameraPose`, the axes triples and the private vector types; the mirror is the lens's. Same numbers. |
| 2026-11-20 | **The eye model in 3D, through the camera's lens** ([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens), steps 1 to 3): `oi/model/eye` holds the eye's center, shape and kappa and the camera as the model has it (pose and lens) in the head's frame, the lights and, on the vector, the glints' offset; the center in the image, the pixel size and the camera's angles from the eye go. One fit with priors (`fit_with_priors`; settings `prior.*`) for the grid, one target and by hand; `fitted` lists what the data gave more than half of, `priors` each parameter's report. Gaze from the pupil's ray against its sphere, or the vector solved each frame; the camera moves around the eye as the head and the slip say. `center_k` and the k-based cornea measurement go: the glints' reflections measure the cornea directly. Readers not yet through the lens see the eye orthographically about where it is. |
| 2026-11-20 | **The readers through the eye in 3D** ([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens), step 4): `GlobeOf::eye_now` gives every eye step the eye in 3D in its camera this frame, the eye model's or before a calibration the default eye's (`GlobeSetup::eye`; `ModelEye` and `GlobeSetup` lose their separate shape). Torsion samples the iris through the lens; the eyelids project the lids through it and read models on the vector too, and corners placed by hand become directions through it (`eye_sphere_point`, `eye_ray_distance`), drawn back where placed; DPI's predicted P1 is the light's reflection (`eye_glint`), and `glints_of_lights` goes. With corners found, the lids' elevation is 5 to 6° low on the rendered eyes (the lid sphere at its bound, as before). |
| 2026-11-20 | **The eye's corners are typical until moved** ([24.10](#2410-the-eyelids-on-the-eye-model-each-lid-on-the-globe-through-the-corners), decision 9): every eye model has its corners (`lids`; `typical_corners`: 55° either side, the inner 2° below, the outer 3° above, on the sphere through the cornea's apex), kept by every fit; *Calibrate by hand* offers them where they show and moves them with the globe. The eyelid step's search for the corners and the sphere goes; `corners_px` goes. |
| 2026-11-20 | **A calibration's targets in the samples' own time** ([8](#8-calibration)): settle and collect count `sample_time` (a camera's clock), not the host's arrival, and the synthetic and rendered eyes turn to a target 0.15 s after it shows in their frames' time; live it's the same, and tests on the rendered eyes run as fast as their frames render (`tests/rendered_support.hpp`). |
| 2026-11-21 | **The realistic profile's window shows both lids; the skin's level from skin** ([24.3](#243-how-per-frame-and-view)): 320 × 300 from y 90 (was 240 tall from y 150, which left the upper lid out: the step put it on the iris in 110 to 120 of 120 frames); the skin's level learned only from a band that shows skin; both lids found in 100 % of open eyes, 2 to 5 px off. A lid out of the picture can still be put on what's there (24.10's Open). |
| 2026-11-21 | **Calibrate by hand starts from the first glint and the nearest light** ([8.8.1](#881-the-eye-model-placed-by-hand)): `globe_from_glint`, as everywhere in the eye model, not every spot found matched to every light of the rig (the realistic profile's rig lists both goggles' LEDs, each eye sees its own, and a second spot made two of each: 3 to 7 mm off, now 0.4 mm). |
| 2026-11-21 | **Gaze errors are angles; one display distance**: how far two lines of sight are apart is the angle between them (`fick_angle_between`), not the hypotenuse of their Fick angles' differences (1 / cos v too much horizontally above or below the horizon): the calibrations' errors and drift, the fixations' clusters and targets, the saccades' speed and amplitude. `calibration.display.distance` is declared once (`declare_display_distance`), its default `kDefaultDisplayDistanceMm`. 8.5.3 is built: placing stays in the image (the PI's decision), the 3D from the typed or default distance. |
| 2026-11-21 | **One glint model; one set of constants** ([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens), [8.8.1](#881-the-eye-model-placed-by-hand)): Calibrate by hand's start solves the eye in 3D through the lens (`globe_from_glint` on `eye_glint`, `center_for` Newton's method on where the globe shows), the orthographic `CorneaCamera` with its typical ratio gone (0.79 mm off over ±20° × ±15° on the rendered goggles, now 0.13 mm). The cornea's extent comes from the eye's shape and its iris (`cornea_cap_rad`; `Eye3D::iris_mm`, the subject's), not a fixed 50° in two places. π and degrees once (`kPi`, `kRadPerDeg`, `kDegPerRad`, measures.hpp), in place of each file's own; the simulated subjects' 0.15 s reaction once (`kSimulatedReactionS`, source.hpp). |
| 2026-11-21 | **A grid's correction only when chosen** ([8.5](#85-the-basic-sets), [8.8](#88-one-target-and-a-model-from-the-start)): the PI, on finding the polynomial on the eye model's residuals on by default: *"Just you hiding errors and limitations"*, *"it is not a crazy idea. But it should be explicit"*. `correction` is `none` by default (`linear`, `quadratic`); the eye model's quality is its own error at the targets (`error_deg`, `max_error_deg`, shown on its row), the correction's beside it when chosen; gaze with it reads `corrected` (two new basis values); a grid without it clears one in effect; the DPI profiles no longer choose `linear`. On the rendered eyes it made gaze worse everywhere but at the targets (0.21° → 0.31° between them, 0.23° → 0.44° beyond, quadratic); on the DPI eyes, linear, 0.21° → 0.23° just beyond. |
| 2026-11-21 | **Torsion only with an eye model** ([8.5.1](#851-torsion-from-the-iris-pattern), [8.5.2](#852-raw-torsion-and-torsion-in-3d), [8.7](#87-the-calibration-record)): the PI, after finding a reference read in the image counted Listing's law's torsion twice in the eye's orientation: *"how about just not allowing to get a torsion reference if there is no eye model?"*. `torsion.iris` reads the iris only through the eye model (the image's circles, `oi/iris/ellipse` as their radius, the reference's `frame` and the pattern's `flags` gone); *Set torsion reference* needs `oi/model/eye` in effect. A profile names its calibration files in order (`calibration_files`): the *Demo video* profile loads the videos' eye models, then the reference read through them (`JorgeEyeModels.json`, `JorgeTorsionReference.json`). On the demo videos the eyes agree better (0.29° against 0.59°) but both are measured less (62 % against 87 %), the globes placed roughly. |
| 2026-11-21 | **Torsion through the cornea; the eye model fitted by the iris, as an experiment** ([8.5.1](#851-torsion-from-the-iris-pattern), [8.8.4](#884-the-eye-model-fitted-from-eye-movements-by-the-iris-an-experiment)): the iris is read through the model's cornea (one refracting surface, the keratometric index; the real iris's plane and the magnification from the shape, no new number), by `IrisPattern`, the torsion step's reading moved out so a fit can share it; on the rendered eyes torsion is as good or better (with the lids 0.05° against 0.09°). The PI's loss, the iris matching itself across frames, fits each globe's place and size from free eye movements: within 0.15 mm and 3 % on the rendered eyes; on the demo videos both eyes' torsion in 96 % of the frames (88 % from where placing starts), the two eyes' gaze 6° apart instead of 23°. The demo videos' eye models are made that way; the glint-ratio placement and its generator go. |
| 2026-11-21 | **The eye model on the image** ([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens), [10](#10-what-every-component-can-declare)): the PI asked for an overlay of the model on the eye, then for "the cornea spheres, the iris plane, and the globe sphere … not too crowded, but with some 3D feeling", "thinner lines without outlines and maybe more lines", the cornea's part outside the globe, its lines continuing the globe's, and "the iris ring" in place of one where the spheres meet. `gaze.eye_model` (and `gaze.dpi`) gives `oi/gaze/eye_model` each frame with gaze, on the view its gaze is from: the center of rotation; the globe's outline (`sphere_in_image`, exact); the iris's edge on its own plane as the cornea shows it, refracted point by point and the ellipse through them (`ellipse_through`, within 0.1 px), only the arc the limbus doesn't hide; and the globe's and the cornea's poses in the camera's frame with the lens, from which the interface draws grids fixed in the eye (`sphere_grid`, a new **sphere** mark): the globe's every 15° from the limbus back in lines, the cornea's cap every 30° in dots. About 250 bytes a view: a first try with the grid as points in the sample cost about 26 MB for 64 points a view, every sample of the pool having room for it. Not recorded (a definition's new `recorded: false`): playing a file makes it again. Marks may now have a `width` and drop their shadow; an ellipse may be an arc (`from`, `to`). Tested: a circle's points land on its ellipse and the camera's rays through the ellipse meet the circle (1e-9); on a typical eye placed by one target, the globe's outline rays graze its sphere, the poses reproject, the iris's refracted points lie on its ellipse and arc, the cornea's meridians end on the limbus where every other globe meridian starts; the grid straight with the eye facing the camera, turned 20° by 20° of torsion, bent when the eye turns. Checked in the app on the *Demo video* profile, lines and dots side by side, live. |
| 2026-11-21 | **Both eyes together need every eye calibrated** ([20.3](#203-who-gives-what), decision 4 revised): conjugate gaze is the mean of the eyes the calibration gives gaze for, on a frame that has them all; none when one of two is lost (the other alone jumped by half the vergence, a spurious saccade for `saccades.velocity`); with one eye calibrated, that eye's. |
| 2026-11-21 | **Plugins and their components** ([18.1](#181-the-words), [21.1](#211-what-a-plugin-is)): the PI: "A plugin contains a set of … not all are steps. there are also profiles". A **plugin** (`dpi`, `webcam`) is what's turned on or off; it gives **components** (sources, file readers, stages, calibrations, analysis, profiles), each with a kind; a **step** is a component in use in a profile; the core isn't a plugin but is listed first. Lists of components (docs/plugins.md, Plugins help) are grouped by plugin, the core first. The code, its commands and its files say the same (18.1): `components.describe`, `component` in profiles and calibration files (version 4, so version 3 doesn't load), `calibration.set {"steps"}`, the notice `steps`. |
| 2026-11-21 | **Torsion's rings on the iris's tissue** ([8.5.1](#851-torsion-from-the-iris-pattern); the PI: the whole iris and its stretch with the pupil, "yes, you should do both"): from 15 % to 70 % of the way from the pupil's edge (`oi/pupil/ellipse`'s longest half-axis, now needed) to the iris's root, Daugman's sheet, in place of 1.25 pupil radii to 85 % of the iris's radius; the distortion terms kept and reported (`IrisPattern::distortion()`), what the eye model leaves (the left demo eye's steady once-around term, the reference frame's own pupil center). Ray-traced eyes: 0.020° against 0.029°, and 0.020 to 0.026° against 0.046° with the pupil more than 1 mm off the reference's; demo: 0.29° against 0.27°, its pupil barely changing. The demo's eye models fitted again on these rings (the PI: *"refit the model and save it with the demo images"*, 8.8.4), the iris fit's reference one frame for the whole fit (the PI: *"keep one ref frame for the entire process"*; chosen again for each globe tried, the loss jumped between frames), and from the frames alone (2026-11-22, the PI: *"smells like cheating"*: the rendered tests had handed the fit a frame made straight ahead and the truth's pupils, the demo a stretch a person read off the video; now the rendered frames go through the app's steps and the reference is the roundest pupil, one moment for both eyes): torsion 0.27°, both eyes measured in 97 %. Honestly measured, the globe follows the reference frame: on the rendered eyes 2 to 12 px and up to 9 mm deep off depending on it (it was 1.3 to 1.7 px and 0.4 %), so a reference from several frames is what the fit needs. |
| 2026-11-21 | **Debug images and debug mode** ([10](#10-what-every-component-can-declare), [UI-SPEC 14](UI-SPEC.md#14-debug); the PI: *"a debug image to see the undistorted iris over time"*, *"Those images should not take any cpu and only be active in debug mode, a main system setting. And they are only available locally I think."*): a step declares debug images as data (`d.debug_image`), and in `process()` gets a buffer only while debug mode (`debug.mode`, this computer's) is on and an interface on this computer looked at that image within the last second; otherwise one atomic read. Never in the sample, a recording, a stream or the remote API. The first, `torsion.iris`'s iris now (gray, as compared) and its reference ([8.5.1](#851-torsion-from-the-iris-pattern)). |
| 2026-11-21 | **The eye model's overlay is the model, not data** ([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens), [10](#10-what-every-component-can-declare); the PI: *"why is the overlay data at all? the overlay should just be whatever the gaze eye model stage draws, it is never data"*, *"a special new type of overlay that is a 3D model with pose … It is important enough"*, *"then it does not need new data. We just need a new type of thing to draw"*): `oi/gaze/eye_model`, the definitions' `recorded` key, the **sphere** mark and the marks' arcs, `width` and `shadow` are gone; a new **eye** mark names the eye's orientation, the eye model and the step's `follow_head`, and the interface works out the drawing where it draws (`EyeModelOnImage`: the model and the cameras' model from `calibration.list`, which now gives the cameras' model's values and changes with the rig, and the head and slip read by name, `head_now`, placed as the step places it). It draws the gaze given (a grid's correction included), no center (*"not useful"*), clipped to the image in the eye views; Calibrate by hand draws it from `calibration.preview`'s placed eye and turn, unclipped. **The iris ring's coming and going was a bug** (the PI: *"some portions of the iris ring, appear and disappear depending on the gaze direction, it's weird. why?"*): the search for where the cornea shows a point stopped when a step went past the cap's edge, so points near the limbus looked hidden; it now runs on the whole sphere, checks the cap where it settles, and halves a step that would miss the sphere (torsion's iris grid reads through it too). What's hidden is dotted, not dropped, and the arcs seen may be two (the far side past the cornea's outline, 40° off the camera). Glints and P1 drawn violet (*"that yellow does not pop enough"*). The pupil's axis drawn from the pupil to the cornea's apex (*"the center of the pupil is always aligned with the tip of the cornea right? I wonder if it would look good to connect them"*: in 3D, on the image only when the eye faces the camera); torsion's spoke, its output's `spoke` and the **line** mark, its only use, gone (*"the red torsion line can go. The cornea and sclera already shows the torsion quite well"*). |
| 2026-11-21 | **A grid's correction deleted** ([8.5](#85-the-basic-sets), revising the row above): the PI, after the measurement that it improved only the targets it was fitted on. No `correction` setting, no `oi/model/gaze_correction`, no `corrected` basis; a grid's error is the model's own. |
| 2026-11-22 | **The eyelids' scale from the iris's true size, and which corners** ([24.3](#243-how-per-frame-and-view), [24.10](#2410-the-eyelids-on-the-eye-model-each-lid-on-the-globe-through-the-corners); the PI: "yes to all six as long as they don't add much code"): without an iris step the eyelid step scales by the iris's width (the subject's, or the eye model's) over the pixel size at the pupil, the pupil step's own (`IrisRadiusOf`), not 2.4 pupil radii; its sizes re-expressed in true iris radii (×0.9, the ratio they were tuned at). The corners carry `placed`, and `oi/eyelids/opening` says whether its degrees rest on typical or placed ones. The webcam's field of view left as a setting of its own: the rig's lens can't describe a webcam that scales its sensor. |
| 2026-11-22 | **From eye movements, a procedure** ([8.8.4](#884-the-eye-model-fitted-from-eye-movements-by-the-iris); the PI: *"let's do it"*, *"No! no target presentations for this … No interaction with the subject"*, *"make it work with frames coming as if it was live"*, *"show the globe similar to the manual, but then maybe have a plot of the objective function for each eye over steps"*): the 3D eye model's fourth procedure (`movements`), the first that refines as the frames come (`ProcedureInfo::refines`, `Calibration::refiner`, `Refiner`; the core takes the latest frame about 25 times a second on one thread and has it refine on another; `calibration.refining`, `calibration.finish`). The iris fit moved into the core (`iris_fit.hpp`), the experiment using it. The placement goes to Calibrate by hand's fit; its gaze's basis a label of its own, **by the iris**; the model's quality says how well each globe is known, the fit redone from two other reference moments. |
| 2026-11-22 | **Calibration runs** ([8.1.1](#811-calibration-runs); the PI: *"calibrations in general, are parallel threads that run temporarily. They should be very similar to a tracking pipeline … just in parallel"*, *"this has to be a complexity reducing change"*, *"dont call it procedure call it calibration or calibration procedure"*): a procedure that starts makes a run (`CalibrationRun`, `Calibration::run`), fed the samples on the analysis thread and the cameras' images when it asks (a ring of four frames held on the live thread, copied off it); it asks the core for targets and file playback (`RunControl`), answers its status and commands, and hands the core its tagged samples, which the core fits as before. The core's seven modes (targets, the held frame, teaching, fixations, one target over a stretch, the next frame, refining) and `Refiner`, `TaggedImage` and the procedures' step images went; the library's runs in `calibration_runs.cpp`, the eye model's by hand and From eye movements its own. A procedure's switch (`ProcedureInfo::option`). |
| 2026-11-22 | **The torsion reference from the 3D eye model** ([8.5.1](#851-torsion-from-the-iris-pattern); the PI: *"the torsion reference image should be part of the eye model"*, *"keep both, the raw frame and the iris pattern"*, *"all of them should set the torsion reference"*, *"add a checkbox to also set torsion reference in the calibrate 1 point. Checked by default when there is no torsion reference. Unchecked when there is one already"*, *"ok for all this to be just part of this one component"*): `oi/model/torsion_reference` is fitted by `gaze.eye_model`, every procedure setting it with the eye model from its own frame (by hand, the frame held; From eye movements, its reference moment; at targets, the center target's steadiest, roundest frame; 1 target only with none in effect or its switch on); it keeps the raw crop and the pattern read through that model; the torsion step reads the crop again through another eye model. *Set torsion reference* (`torsion.reference`) went. The demo's files: `JorgeEyeModels.json`, then `JorgeOneTarget.json` (1 target over frames 190 to 240) in place of `JorgeTorsionReference.json`. A limit found: kappa fitted at a grid's mean torsion, torsion zero at the reference's moment. |
| 2026-11-22 | **The iris as it looks, in pixels** ([8.13](#813-the-iris-as-it-looks-found-at-calibration-set-by-hand); the PI: *"what it is set by hand is in pixels, not mm, the full translation to mms will depend on the optics of the cornea"*, *"if a model is not set, this will use normal assumptions to set the size of the globe and cornea proportional to what the user set. If a model is already set the iris size just changes the iris size"*, *"a source of truth as to how does the iris look in the image"*, *"no shortcuts!"*): `Eye3D::iris_px`, how wide the iris looks white to white (the limbus straight, the eye looking straight ahead: `iris_width_px`, `limbus_in_image`), kept in the eye model; its `iris_mm` what shows it through the eye (`iris_mm_showing`, `keep_iris`). Found at calibration on the frames each procedure keeps (`find_limbus`: rays about horizontal, the circle most agree on, the pupil within 0.12 of its radius of its center; a calibration's median only when its frames agree; with half the radius allowed the demo's right eye was found 207 px wide on all six frames of its 1 target, 168 px the true, and its torsion fell from 95.4 to 94.2 % of frames measured), set by hand in Calibrate by hand's circle about the pupil (the PI: *"lets do this only during calibration. Leave an option in the set by hand"*); an *Iris size* procedure with its own model, built first, replaced the same day. Every fit keeps it (a step's measure wins), the width expected fixed across a fit's passes; Calibrate by hand starts sized by it; From eye movements tries each globe with it. `subject.iris_mm` is the typical width expected, never locked (`IrisLock`, `iris_locks`, `follow_iris_locks` and the refusal in `settings.set` went); the largest pupil half the eye model's `iris_px`. The eye model draws the limbus as the iris's edge (the PI: *"The root is not visible ... Should just use limbus?"*): it drew the edge torsion reads toward, 0.93 of the limbus, which no image shows; torsion's rings stay on the same tissue (*"limbus, same tissue"*), Le Grand's root, tried, having moved them where the lids cover more. |
| 2026-11-22 | **The simulated subject, once** ([8.12](#812-the-eyes-places-parallax-and-the-head)): the PI, on how far calibration and the simulated eyes sit from each other: "Probably not a clean interface"; and that this is where their VisiomLab eye movement simulator (realistic saccades and such) could come in later, not now. Who looks at a calibration's target was written three times (the rendered, synthetic and Varjo sources, each with its own reaction, tremor and "since when"), reached through a no-op `show_target` on every `FrameSource`. Now `SimulatedSubject` (`simulated_subject.hpp`) holds the target, the 0.15 s, the tremor and the frames' clock once; a source says where its eyes are and draws what it answers; `FrameSource::subject()` replaces `show_target`. The head's geometry (`eye_target`, `usual_eye_places`, `HeadMove`, the screen) leaves `calibration.hpp` for `eye_places.hpp`, so a source no longer includes calibration; `saccade_offset` and `mix` once. One tremor (0.01°) for all three: the synthetic eyes' was 0.15 px (0.06°), Varjo's 0.02°. *Not done:* the eye still jumps to a target in one frame, 0.15 s after it shows, not in a saccade: that needs each source's free gaze in the target's units, and changes what a calibration settles on. |
| 2026-11-22 | **The Cameras stage** ([8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft) (d); the PI: *"it should be its own stage, and it should be what outputs camera calibrations instead of the sources"*, *"nothing can be done if there is no calibration for the cameras"*, *"camara calibration stays only in the settings. Then the log logs that procedures were run"*): `rig.camera<N>.calibration` says how each camera is known (typed, iris, board, none); `oi/model/camera` only when none is none, every calibration that reads it waiting until then; the lens in pixels (`focal_px`); By the iris (the setup's, ballpark) makes the camera from the iris's width in pixels and the distance typed; the eye model never fits or makes a camera. |
| 2026-11-22 | **No typical iris setting; the screen the rig's; how a camera is known read-only** ([8.13](#813-the-iris-as-it-looks-found-at-calibration-set-by-hand), [8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft) (d); the PI: *"nobody will know their iris size ever"*, *"the options in the calibration about the monitor. Should really come from the rig"*): `subject.iris_mm` went, the 11.7 mm a constant (`kTypicalIrisMm`; `iris_width()` takes no settings); `rig.screen.*` in place of `calibration.display.*`, kept with the rig; a camera's measured number typed brings `typed` (`Settings::set_brings`); a run's result names its models and the status says when they're replaced; a result with targets carries each target's frames as its fit puts them. |
| 2026-11-22 | **With the printed dot grid** ([8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft) (d), [8.9](#89-the-camera-calibration); the PI chose the old OpenIris's dot grid over a ChArUco board, and *"it should have the instructions and the link to the pdf to be printed. Just use the same"*): the Cameras stage's third procedure is the old OpenIris's camera calibration ported, its page and manual unchanged: the page faces the cameras where the eyes go and moves in known steps forward; `cameras.target` holds the frames (averaged) and finds each camera's grid, `cameras.by_target` fits each camera's focal length, k1 and pose from all its views at once in the rig's frame, with the fit's RMS and each number's standard error, and with `apply` sets them (`board`), kept and logged. The core's own dots and fit, no OpenCV; the lens's center and square pixels kept, as the old tool did. |
| 2026-11-24 | **The calibration record** ([8.7](#87-the-calibration-record) decisions 1 and 2; the PI: *"if we lock then really the store becomes the calibration record. Save, load, attach to recording. All in a single format and place"*, *"I like the second collection of runs in the store"*): the models in effect, the runs behind them (compact rows of only the inputs each declares; a model's `run` names its own) and the steps are one record, the one form for saving, loading and keeping with a recording. A run is kept in memory while a model points to it; nothing writes a file when idle; *Save the calibration…* and `calibration.save` write the record; a recording keeps `<name>_calibration.json`, named in its sidecar with its hash, and no embedded copy. Gone: the run files, `calibrations/` in the data folder and in a recording, `calibration.files`, the models' `file`, the sidecar's `models`, `pipeline` and `calibration`, playback's reading of them. `calibration.refit` takes a run's id (or a record and a run) and answers the fit. Format version 5; version 4 files don't load, and a recording made before it doesn't open. |
| 2026-11-24 | **The rig on the settings' snapshot; what each camera sees is a rig setting** ([8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft) decision 6, revised; the PI: *"cameras should always be accessed from rig and rig be passed around built from settings"*): `SettingsSnapshot::rig()` is the rig, decoded when a `rig.*` value changes (`make_rig()`, `Rig::known(n)`); steps read it there and declare it with `reads_rig(note, needs_known)`. Gone: the output `oi/model/camera`, `camera_model()`, `rig_of()` and its cache, `update_camera_model()`, `ModelStore::give`/`withdraw`/`given`, the readers' input, its lines in the Data pipeline, `calibration.list`'s `given` (now `rig`: `known`, `origin`). `cameras.<N>.sees` is `rig.camera<N>.sees` (`Live::Tracking`; the profiles' are renamed, no alias). A step that reads the rig reads what the settings say, known or not (an unknown camera was an empty rig, the defaults). |
| 2026-11-24 | **R is the globe's radius; the pupil is in the limbus's plane** ([8.5.4](#854-the-eye-population); the PI: *"R should be the radius of the globe, the sclera. Without cornea. Otherwise is too confusing. I know that will change a lot of things"*, *"the pupil and the limbus are decoupled in depth, they shouldn't"*, *"limbus plane for now. Contains the iris and the pupil"*, *"you still also need the cornea center offset"*): the population's numbers are the cornea's center and radius, the iris's width and the pupil's **offset** behind the limbus's plane (0.46 mm Le Grand, 0.36 human: the pupil the camera sees is the cornea's image of the iris, a little in front of the real one, which is about a millimeter behind the plane, ORNL); the limbus's plane, the pupil's distance and `R` (the sclera's sphere through the limbus's ring: 12.33 and 11.44 mm; the ORNL model has 11.5) follow. **Built:** `EyeShape::from_cornea`, the population's fields and database version 2 (version 1 files are refused, saying why), the fit's shape parameters (the globe's radius, the cornea's center and radius, the offset), the Eye model tab (typed: iris, cornea's center and radius, offset; shown: `R`, editable as the size; the pupil, the limbus's plane and the apex follow). A truth outside the family, a pupil in front of its limbus's plane, is pulled toward the population's offset: one test's gaze tolerance went from 0.02 to 0.05 deg for that. The renderer's constants are unchanged (Le Grand's numbers are the entry's). |
| 2026-11-24 | **The eye's priors as ratios; the head-level fit; the eye population** ([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens), [8.5.4](#854-the-eye-population), [8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft) decision 9; the PI: *"the ratios is the way to go. That captures the covariance cleanly"*, *"eyeball radius is the scale"*, *"pin the depth, pitch and yaw … fit the 2 positions and 1 head roll"*, *"a database of eye models expressed this way"*; draft, not built): the six `prior.*` widths (mm, independent) give way to a scale (the eyeball's radius, 11.8 mm for the human, half the axial length) and the eye's parts as fractions of it, each with a mean and a width from an **eye population** the profile selects (`subject.population`), which the synthetic sources draw from too; the eyes' places become the eyes' distance (a multiple of `R`) and the head's pose in all six dimensions, each a deviation from where the head step puts it with a prior mean 0 and a width (the rig's, `rig.head_tolerance.*`; the PI: *"we should just use the width to control which ones are pinned"*): by default [0, a, b] for position and [0, 0, c] for orientation, so the depth, yaw and pitch are held and the left, up and roll fitted. Said where reported: while held, a head turned against the rig is in kappa and the rig's depth error in `R`; `R` per eye until depth and yaw are fitted. By hand takes the depth's width. The iris isn't fitted. The eye gets two centers, the parameter the **vertical-to-horizontal reach ratio `ρ`** (1 today; the PI: *"we need that parameter"*, *"it should be a ratio as well"*), fitted with the depth held. The whole body moves with the gaze (`Eye3D::rest_center`, `center_at(axis)`), by one coordinate-free law, the center following the horizontal part of the gaze, `s (1/ρ − 1) P_h (g − e_x)` (the pupil on an ellipsoid; no Fick or Helmholtz chain, no second parameter), the rendered and synthetic sources by the same law, no pupil-only first version. **Built (2026-11-24):** the kinematics about the visual axis with ρ and Listing's primary pitch (locked 0), the rendered eye's, the fit's scale, fractions and ρ with the head's tolerance (`rig.head_tolerance.*`) and the population (`subject.population`: `human`, `le-grand`), the six `prior.*` settings gone, the head fit of both eyes together with the eyes' distance a multiple of the radius; not the readers' default eye, the renderer drawn from a population, the Eye model tab. |
| 2026-11-24 | **The portrait: the Eye model tab renders the kind of eye** ([8.5.4](#854-the-eye-population); the PI: *"render two eyes view from the front with a light also on the front maybe below the camera. Eye looking at infinity"*): `render_eye_portrait` (the renderer's ray tracer, the population's globe by `EyeSurfaces::from_population`), both eyes, a camera on the midline and a light below it, the lines of sight parallel; drawn again on a thread when a number changes, the old picture staying until the new one is ready; `openiris2-render --portrait FILE [--population NAME]`. Tests: the pupils dark and mirrored about the middle, the same eye at twice the size the same picture, a wider pupil range bigger pupils. Not shown: vertical kappa, a slit pupil. |
| 2026-11-24 | **DPI reads the population's lens: P1 and P4 from the optics** ([8.5.4](#854-the-eye-population); the PI: *"explain again why the P1 − P4 has some coefficients?"*, *"I think it should use the current eye model lenses"*, then *"DPI now"*): the sphere P4 − P1 turns on (6.5 mm) and how P4 follows the light against P1's offset (1.73), constants fitted on the rendered Le Grand eye, are the cornea's and the lens's geometry: `EyePopulation::purkinje()` traces P1 (the cornea as a convex mirror) and P4 (the lens's back as a concave mirror, back out through the lens and the cornea) paraxially and gives 6.43 mm and 1.76 for Le Grand's eye, 1–2 % from the fitted numbers. DPI's P4 prediction, its eye center from P1 and P4 and `gaze.dpi`'s average eye take them from the subject's population (`Purkinje`, scaled with the eye model's size); the `EyeModelSignal` interface gives its `fit` and `center` the population. A lens that gives no P4 (or P4 − P1 that does not turn with the eye) gives no prediction and no center, and says so. **Le Grand's lens is 4.0 mm thick, as the renderer draws it** (the entry said 3.6). For the other kinds of eye the sphere comes out 5.8 (rhesus), 2.6 (marmoset), 2.1 (cat), 1.0 (rat), 0.2 (mouse), −0.9 (ferret), on lens numbers that are stand-ins and that the renderer does not draw yet. Not done: the renderer's lens surfaces and indices from `optics`; the pupil regression's average eye is still Le Grand's 10.4 mm. |
| 2026-11-24 | **R changes only when R is typed; the cornea's center follows** ([8.5.4](#854-the-eye-population); the PI, relayed by the species session: *"i don't mind either. Just R should not change"*, then *"Yes, C1 follows R"*): `R`, the sclera's sphere about B, was derived from the cornea's center and radius and the iris's width, so editing any of them moved it. Four numbers (`R`, `C1`, `rc`, the iris's width) have three degrees of freedom; now the **cornea's center is the one that follows**: `C1 = sqrt(R² − (iris/2)²) − sqrt(rc² − (iris/2)²)`, so the ring of the iris's width is on the globe and the cornea's sphere goes through it. `EyePopulation::radius_mm` is `R`; `cornea_offset.mean` is derived (`derive_cornea_center()`, done by `set_mm` of the cornea's radius or the iris, never set), its `sd` is the entry's (how far a calibration may move it) and an entry's `mean` is optional and checked (within 0.0001). Editing the cornea's radius moves `C1` and the apex and leaves `R`, the limbus's plane and the pupil's distance where they are; editing the iris's width moves `C1`, the limbus's plane and the pupil's distance (the ring moves on the globe) and leaves `R`; typing `R` scales every part, `C1` too. The fit is as it was (its priors are the population's: `C1`'s mean is the derived one, its width the entry's, and the fit may still move `C1` apart from `R`, which the eye model keeps as shape, not as `R`). The Eye model tab types `R`, the iris's width, the cornea's radius and the pupil's offset; the cornea's center shows dim, its spread typed. `populations/eye-models.json` has no `cornea_offset` mean; the species file's means agree to 0.00001 and are checked. |
| 2026-11-25 | **The cornea's cap is for tracking, not for the fit** ([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens); the PI: *"the criteria about cap limit should be used during tracking only, no fit. But of course, if there is no glint and we are fitting pupil-CR then that sample cannot be used. The fit uses other tools to remove outliers like robust fitting or outlier detection"*): `eye_glint` returns false when the reflection falls beyond the cornea's cap (the limbus, 48.6° for Le Grand's eye: there it is the sclera's, not the cornea's). In the grid's joint fit the first residual with the start eye had a corner target 0.66° beyond the cap, so `nearest_glint` found no light, the residual could not be built, and the whole fit gave up (`the targets are out of the model's reach`, test 63). **The fit now predicts the reflection on the cornea's sphere without the cap** (`eye_glint(…, cap = false)`, `nearest_glint(…, false)` in the fit's residual); a glint it can't explain is left to the clip-and-refit outlier rules, and an observation without a measured glint is not used for the glint terms, as before. Tracking (gaze from the vector, the glint and P1 predictions) keeps the cap. **Decided, not built:** the core glint stage and DPI's `glints.p1` share one search with the same options: the model's prediction (the cap deciding whether there is one) and a search size S around it, no prediction falling back to a search around the pupil; S in mm, from the scale the globe in view gives (`GlobeInView::mm_per_px`: the head pose, the calibration's and the slip's), not in pixels or pupil radii; and more settings to follow in mm. |
| 2026-11-25 | **One glint search, in millimeters** ([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens); the PI: *"the criteria about cap limit should be used during tracking only"*, *"Glint stage and DPI P1 should do exactly the same and have the same options"*, *"how about mm? I think we should move most settings to be mm, now that we have a scale. px is so arbitrary … Then settings are more shareable across profiles"*, *"doesn't it use the head pose that may be adjusted?"*): the core's `glints.blob` and DPI's `glints.p1` look for a glint by the same code (`glint_search.hpp`): the eye model predicts the reflection of the rig's nearest light on the cornea (`eye_glint`, the cap deciding whether there is one) and the step looks within `search_radius` of it; no prediction (beyond the cap, no light, no camera pose) looks around the pupil within the same size; `search` = `pupil` or `anywhere` say so; a size with no pupil is the whole region. **The size is in millimeters at the eye** (`pipeline.glints.<stage>.search_radius`, 3 mm by default, about what the core stage's 1.5 pupil radii were: DPI's 100 px around the prediction and 200 px around the pupil), turned into pixels by `GlobeInView::mm_per_px`, the scale the head's pose, the calibration's and the slip's give (the rig's pixel size at the eye where the camera's place is expected where nothing places the globe). Both stages declare `search` (model, pupil, anywhere) and `search_radius` the same; the default is each step's own for now: the core's glint stage `pupil`, DPI's P1 `model`. **The prediction is a first try** (the PI: *"glints should use prediction too. why not?"*): a step that finds no glint around the prediction looks around the pupil within the same size, as it does when the model makes none. That is not enough for the core stage: with the search forced to `model` (or `anywhere`) the slip test *following the head* and the torsion test with the goggles rolled far (the eyes far off the cameras' axis) fail, with `pupil` they pass, because the prediction is off by more than the search is wide (a head that moved since, 3.7 mm after a 2 mm move and a 2° roll, against 3 mm) and another bright blob is in its window, so nothing triggers the retry and it is taken for P1; the core stage, which the slip and the eye's center are found from, takes `model` once the lights' glints are found together (below), which does not take that blob for P1; DPI's `pick` (nearest, largest, all) is what `rough` also said about which region is P1; `pipeline.dpi.search_radius` and `...p1.rough` are gone. `dpi/p1_predicted` carries the search's diameter (`search`, px) and the app draws it as a ring. The DPI profiles' sizes are in mm (the realistic one 3 mm; the basic synthetic one, whose rig's pixel is 0.0693 mm, 5.5). More settings to follow in mm (P4's search, the glint areas, the pupil's sizes). **Decided, not built** (the PI: *"there should be a generic function that searches for glintX corresponding to lightX, never search for more glints than lights"*, then *"search for all of them at once as we can have a prior for their arrangement not only their location"*): (1) one function per light: the model's prediction for light k (the cap deciding whether there is one) and a search around it within the search size, the nearest bright blob no other light has taken, glint k labeled with its light's index (`source`); the glints are never more than the lights (one at the camera when the rig has none), `max_count` goes, the lens's reflections (P2 to P4) are no light's glint, and a light whose reflection is not found has none; the fit then uses the label in place of guessing the light by the nearest prediction (`nearest_glint`). (2) Then the lights' glints are found together: the model predicts their arrangement, and the search lays it on the bright blobs of a window around the pupil (the assignment and a common shift, the shift penalized by the search size), so a head that moved or an eye unlike the model shifts them all together and a blob that does not fit the arrangement is left out; the shift is the model's observed offset (the fit's glint offset) and can feed the slip; DPI's P4, placed from P1 by the optics (8.5.4), is the arrangement's second member. **Later** (the PI: *"add the same feature to P4 later"*): `dpi.p4` gets the same search: its size in mm (`pipeline.dpi.p4.search_radius` is in pixels today, 40 px) and the same options, the prediction from P1, the pupil and the globe a first try with the pupil's neighborhood after it, and its place as the arrangement's second member. |
| 2026-11-25 | **The luminance behind the calibration's targets is a setting, and can vary** ([8.4](#84-component-roles); the PI, relayed by the species session, then here: *"let's go for it"*, *"Luminance first"*): `calibration.background` (0.5, the desktop's old mid-gray), `calibration.background_variation` (off, sweep, steps; off by default), `…_min`, `…_max`, `…_period` (8 s), `…_steps` (`CalibrationBackground`, `calibration_background.hpp`); the targets' run (`TargetsRun`) tells the displays the level as it changes (`RunControl::show_background` → `FrameSource::show_background`), says it in its status (the desktop's target window draws it, the bullseye in the contrasting color) and collects each target for at least a cycle; the calibration record keeps `background` and the pupil sizes covered per eye (`pupil_sizes_covered`), and a varied background that moved a pupil under 1 mm is said in the result. The Varjo display's field takes the level (code written, **not compiled here: Windows**; its target is a white disc, so over about 0.8 it is hard to see) and its profiles set 0, as before. The simulated sources ignore it: their pupil does not follow the luminance yet. The next pieces: the pupil term in the eye model (the pupil's decentration as a subject constant, [8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens)), then the second stage on the gaze. |
| 2026-11-25 | **The pupil's size is a term of the eye model** ([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens); the PI: *"I think the one decision is if the pupil term should become part of the eye model as it can be considered a subject constant from that paper. no?"*, then *"is a linear term enough according to the paper?"*, *"Yes, build it"*): `PupilSizeTerm` in the eye model, per eye: the pupil's center shifted in the iris's plane, in the eye's frame, by `(shift + slope · g)(d − reference)`, linear in the pupil's apparent diameter, with the gaze's angle off the camera's axis as the slope's interaction (six numbers, a ridge toward none, zero at the calibration's median size). Linear because the paper (Hooge et al. 2021, Fig. 11, about 3 to 4.5 mm of pupil) fits lines and tests no more; a quadratic only if held-out pupil sizes on real recordings earn it (the luminance sweep, 8.4, gives them a wider range). Fitted when the run covered at least 1 mm of pupil size (`kMinPupilRangeMm`), each target then three observations by pupil size sharing its weight; otherwise absent from the model. Gaze from the pupil (and the pupil of the pupil-to-glint vector) takes it off; DPI's P1/P4 gaze does not have it. The second stage (a visible regression on what the model leaves, both gazes kept) is the next piece and not built. |
| 2026-11-25 | **P4 looks the way P1 and the glint stage do; the search shows in the Eyes tab; "window" is "measuring"** ([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens); the PI, with the Eyes tab's list in front of them: *"the settings here are very inconsistent and unclear, window and search radius for P4 but not for P1"*): the Eyes tab lists the settings that have an image preview (UI-SPEC 5.3), and the glint search's radius (mm) had none, so P4 showed a *search radius* (40 px, its own, no mode) and a *window radius* and P1 only a *window radius*. Now `glints.blob`, `glints.p1` and `dpi.p4` declare the same two settings through `declare_glint_search` (`search`: model, pupil, anywhere; `search_radius`, mm, per eye), each **labeled for what it looks for** (*Glint*, *P1*, *P4* search radius) and **drawn as a circle** round where the model puts it (the Eyes tab draws a size in mm at the rig's scale for the camera; the step's own ring, from what it found, is exact); P4's default is 1.5 mm (40 px was about 1.2 mm at the DPI camera), its old 0 (anywhere in the pupil) is `search = anywhere`, and its prediction from P1 and the pupil is the `model`. The measuring squares (`roi_radius`, px) are labeled *P1 measuring radius* and *P4 measuring radius*, with help saying they are where the spot is measured, not where it is looked for. **Not done:** the measuring radii are still in pixels (the PI's rule is mm at the eye: [settings in mm](#853-the-eye-model-in-3d-through-the-cameras-lens)), and the other DPI sizes (P1 size, P4 sizes, edge margin, P1 exclusion). The glint stage now sees a glint **whole** when it reaches into the search circle (a window that ended at the circle cut a glint there and gave the piece inside it: on the demo videos every frame the stage and DPI's P1 differed by more than 3 px had the glint 44 px or more from the pupil, the window's size), and the by-hand globe's size is its radius (the next row). |
| 2026-11-25 | **Calibrate by hand: the globe's size is its radius, the cornea's center following** ([8.8.1](#881-the-eye-model-placed-by-hand); the PI: *"in the calibrate by hand option something is pinning the globe size, I don't know why I can't change it"*): the globe's width field and its edge drag set the *pixel size* at the eye, and with the iris's width in the image set (the circle about the pupil, 163 px in the PI's frame) that did nothing: the placement keeps the iris looking that wide (`keep_iris`: its true width is what shows that many pixels through the eye placed), so an eye moved nearer or farther is drawn with the same iris and the globe round it with the same width, the cornea's shape tying the two (a pixel size 15 % nearer or farther drew the globe 297.113 px both times; a globe radius 6 % bigger or smaller, 7 % wider or narrower, the iris still 158 px). The width field and the edge now set **the globe's radius** (`EyeShape::with_globe_radius`: the cornea's radius stays, its center follows, `sqrt(R² - (iris/2)²) - sqrt(rc² - (iris/2)²)` as for a kind of eye, and the pupil stays as far behind the limbus's plane as it was), the iris's width in the image and the eye's distance as they are; the tooltip says so. What it gives up: the edge no longer moves the eye in depth (the pixel size is where the iris's width and the rig's distances put it). |
| 2026-11-25 | **The lights' glints found together; the pattern's center is the mean of their glints** ([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens); the PI: *"for gaze tracking for now, the center of the pattern is what matters"*, *"nothing special about P1, DPI uses the same center of the pattern of glints"*, *"if there is only one light, that is the center of the one reflection"*, then *"is center really the right thing to measure? … center is where the reflection would be of a light located at the center of all the other lights, average pose. Is that kinda what's happening? just worried otherwise there will be distortion and nonlinearities"*, *"probably don't need to change the structure"*): `glints.blob` with `search = model` lays the model's arrangement (the reflection of each of the rig's lights, `GlintSearch::pattern`) on the bright spots found (`match_pattern`, `glint_pattern.hpp`): which spot is which light's, and one shift for the whole pattern (a head that moved since moves every glint the same); a spot that fits is labeled with its light (`source`) and as P1 and comes first, in the lights' order; a light with none has no glint; the other spots follow, unlabeled, as before. One light alone: the spot nearest where the model puts it within the search radius (a strong one: a quarter of the brightest's light, as before). Several: a spot is strong with a tenth of the brightest's light; a shift of more than a quarter of the search radius needs two strong spots on its word; the match with most strong spots wins, a long shift or a loose fit costing against it, and a spot that is a fraction of the widest matched in size is not a light's (a speck at a decoy light's place). **The center is the mean of the labeled glints' positions** (`glints_center`; the first glint when none is labeled; with one light, that glint), derived from the labels, **not a new output field**: the structure of `oi/glints` is as it was. It is **not** the reflection of a light at the lights' mean position: a glint is a nonlinear function of the light's place, and by the model's own reflection law the two differ by 0 at straight gaze, 0.2 to 1 px at 10° to 30° for lights 10 to 20 mm apart (0.4 to 1.2 px for four lights on a ring of 20 mm) and up to 4 px for two lights 60 mm apart, at 0.07 mm a pixel. That costs nothing to a step that predicts the same quantity (the eye model, averaging the same labeled lights' glints, exact), and matters to a step that treats the center as one light's glint (`eye.center`'s slip geometry, DPI's paraxial P4 − P1): with one light, the usual DPI, there is no difference. **Built:** the matcher and the stage's labels (tested on rendered eyes: every label is a real glint of one light, always the same light's, and a light with none, the other eye's LED on the profile's goggles, has none); DPI's `dpi.p4`, `dpi.center` and `gaze.dpi` read the center instead of `dpi/p1`. **Not built:** the eye model's fit and its vector, and `eye.center`, still read the first glint (equal with one light; with several, a model that predicts the mean of the labeled lights' glints is what they need), the core stage still defaults to `search = pupil` (one light alone cannot tell a shifted pattern from a nearby spot), and `glints.p1`, with its lit-skin rejection the glint stage lacks, stays. |
| 2026-11-26 | **One glint detector: P1 is the core's `glints.blob`** ([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens); the PI: *"I wanted to merge p1 and glints … I want DPI to just use the same glint detector. There is no reason for them to be different"*, *"we do want to keep all the features in the merged one. No need for prediction output but we need overlays that are useful"*): `glints.p1`, `dpi/p1` and `dpi/p1_predicted` are removed from the DPI plugin. `glints.blob` is now Ryan Ressmeyer's P1 method kept whole, generalized to every light's glint (`glint_find.hpp`): the image smoothed (`blur`), its bright blocks grouped into regions a lash apart, regions reaching into the search no wider than the widest glint kept (so lit skin and the sclera are set aside: the thing the old blob lacked), each glint measured on its own region's pixels by centroid and second moments; every P1 option is a glint option (`roi_radius`, `min_diameter`/`max_diameter`, `pick` nearest/largest/all, `search` model/pupil/anywhere with the pupil as the fallback, `search_radius` in mm, `max_count` 1 for P1 alone); the old blob's px² area range is gone (no alias: the size range is P1's, in px). The first glint is labeled P1; with several lights placed by the model the pattern matcher labels each glint with its light as well. `dpi.p4`, `dpi.center` and `gaze.dpi` read `oi/glints` through `glints_center`. DPI's profiles use `glints.blob` with `search = model` and `max_count = 1`, P1's old settings under `pipeline.glints.blob.*`; the smoothing is `pipeline.glints.blob.blur` (P4 keeps `pipeline.dpi.blur`). The glint stage's overlay draws each glint as a ring its size, labeled P1 when it is the first or the model's arrangement fits it (`OverlayMark::item_label`). **What it gives up:** the prediction outputs: there is no prediction output. Their overlays are kept, worked out in the interface (the next row). The scene tests of the P1 method (`find_p1`) run through a test shim on the core finder (`plugins/dpi/tests/glint_as_p1.hpp`). |
| 2026-11-26 | **The glint stage draws where the model expects each glint, as P4 does, from no output** ([10](#10-what-every-component-can-declare); the PI: *"I do need that overlay. Make sure the overlays for glints and P4 follow a similar structure, naming and format, just different colors"*): the new **lights** mark (`OverlayMark::Kind::Lights`) draws a cross where the eye model puts the reflection of each of the rig's lights and, when `search` is `model`, a circle of the search radius round it, worked out where it is drawn (`GlintPlacesOnImage`, sharing `predict_light_glints` with the stage's own search, so the two cannot differ), whether or not a glint was found on the frame: the frame with none is when it is most wanted, to move a light in Rig and see the cross follow it live. The same three marks as `dpi.p4`'s (the found spot, a ring its size labeled P1 or P4; a cross; a circle, the same alphas 0x99 and 0x66), in the glint stage's violet and P4's pink; the steps are named alike (*Glints (P1, the cornea's reflection)*, *P4 (the lens's reflection)*) and their settings *Glint search*, *P4 search* and so on. The search radius's preview on the Eyes tab (`kGlintSearchCenter`) draws round the same places (round the rough pupil when the search is not by the model), in the globe's scale. P4's predicted place stays an output, `dpi/p4_predicted`. Checked on the rendered eyes: each labeled glint within 1 px of its light's place. |
| 2026-11-26 | **No measuring radii: a glint and P4 are measured on their own pixels** ([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens); the PI: *"what are the measuring radius supposed to do? I wonder if we really need them on top of the search"*): `pipeline.glints.blob.roi_radius` (*Glint measuring radius*) and `pipeline.dpi.p4.roi_radius` (*P4 measuring radius*) are removed, with their previews and profile entries (no alias). They were Ryan's way to isolate a spot (everything bright in a square counts, so the square had to hold the glint and leave the rest out). A glint is now read from its own region's blocks and the rim touching them, where they are (`GlintRegion::box`; `GlintFinder::measure` takes the regions, no window, and no longer re-smooths: it reads what `find` smoothed); P4 from its own connected spot, the pixels above the pupil threshold joined to its brightest pixel inside the searched part of the pupil, so a P3 or stray pixel nearby that is not joined to it no longer counts, and one that is joined makes a spot wider than `max_diameter` and is set aside as before. One radius per spot remains, the search. On the rendered eyes P4 is within 0.06 px of the truth and P1 within 0.15. |
| 2026-11-26 | **One box for the slip: the slip estimator** ([8.12](#812-the-eyes-places-parallax-and-the-head), part 2; the PI: "that center name is very confusing. I kinda want one box that gets whatever info it can and determines if the head has slipped", and *Slip estimator* for its name). `head.slip` works each eye's center out itself from the pupil and the first glint of the frames before, and takes its median over its own `window` (2 s): the core's `eye.center` step and `oi/eye/center` as the core's output are gone, three boxes with the head step become two. A step that gives `oi/eye/center` (the DPI plugin's `dpi.center`) is read in its place; a DPI variant of the estimator waits for the DPI plugin's glint work to land. The slip is slow by design (the PI: "slip has to be slow, quite slow"); depth in it only as far as the eyes' distance can tell, as in a drift correction, is not built. Agreed, not built: the slip is booked by the camera's mounting, in the head's pose for cameras on the world (`head.fixed` adds it) and as an offset of the head-fixed rig for cameras on the head (the globe applies it), and a third mounting, fixed to nothing (a handheld phone), with the head's pose in the camera's frame measured every frame and no slip. |
| 2026-11-26 | **P4 has its own level, relative to the pupil's brightness** ([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens); [DPI-SPEC 7](DPI-SPEC.md); the PI: *"I think it should be some threshold over the average pixel value of the p4 search area (only pixels within the pupil)"*): P4 no longer reads `pipeline.pupil.threshold` as its background level (Ryan's way: one number for the pupil's edge and for P4, so P4's level broke whenever the pupil's brightness moved with the room's light, the exposure or the gain). `dpi.p4` declares a setting of its own, `pipeline.dpi.p4.threshold` (*P4 threshold*, per eye, gray levels, 0 to 255, default 20): P4's level for a frame is the mean of the smoothed image over the pixels it is searched in (the pupil shrunk by the edge margin, P1's disk left out), worked out every frame, plus the setting. An offset, not a ratio, and the mean, not the median (the PI's words, the design agreed in conversation). The level replaces the background everywhere in P4 (no P4 when the brightest searched pixel is not above it; the spot is the pixels above it joined to the brightest; the centroid and second-moment weights are the brightness above it); `P4Params::background` and the pupil threshold's declaration in `dpi.p4` are gone, no alias, and the pupil threshold is the pupil's alone. **The default is for the rendered DPI eyes** (the realistic profile's pupil averages about 10 gray, so the level is about 30, what the pupil threshold's 30 was for P4; the rendered goggles' pupil is about 29 gray, so about 49 where 60 was), **and real DPI images have not been checked**: none exist yet. The three DPI profiles leave it at the default (the basic synthetic profile's pupil is 25 gray: P4 within 0.08 px at 20, where its old level was the pupil threshold's default 60, 35 above). The Eyes tab shows it as a subject slider with a new **zoom** preview ([UI-SPEC 8.2](UI-SPEC.md#82-subject-parameters); the PI: *"the overlay for this is a zoomed in version of the box that contains p4 drawn in a corner of the eye image"*, then *"it shows that the threshold works pretty well"*): a window 1.5 mm across around P4, or around where it should be when none is found, magnified in the corner of the image farthest from it, the pixels above the level tinted and the level printed. A plain tint couldn't: its level is a setting, and P4's moves with the frame's mean. So the stage gives the level it used as a new field of its output, `dpi/p4`'s `level` (also on a frame with no P4; NaN without a pupil or P1; a recording column), and the interface draws that number, not one worked out of its own (`Preview::Kind::Zoom`, `Preview::zoom`; the catalog JSON `{"zoom": …}`). **And why no P4 was found** (the PI: *"not sure why most of the time it did not find p4 there. Not sure what other criteria it has"*; asked: *"Yes, add it"*): `dpi/p4` has a label field `why` (*No pupil*, *No P1*, *No search area*, *Nothing above the level*, *Spot reaches the pupil's edge*, *Spot too wide (P3)*, *Spot too narrow*; when spots were set aside, the last one's), set when no P4 is found, and the zoom prints its text above the level (`Preview::note_field`). `find_p4` gives it in `Workspace::miss` as `P4Miss`. On the realistic and basic profiles P4 was found on every frame of runs of 12 to 90 s, so the PI's sighting was not reproduced there; the reason will say what it was. The test with the pupil at 5 to 100 gray levels finds the same P4 within 0.1 px at each. |
| 2026-11-26 | **P4: a resampled centroid, three tries, the excluded pixels shaded in the zoom; the P3 limit stays** ([DPI-SPEC 7](DPI-SPEC.md); the PI, on the zoom: *"Is this step on the original resolution or is the image resampled at all? I think we can get more precision from a resampled image. But I could be wrong."*, *"it would be nice if it highlighted the excluded pixels within the square"*, *"I don't think we need the p3 criteria"*, *"Probably 8 is too many, no? most often there will be 2 or 3 patches"*). **Resampled:** the step ran on the pixel grid; measured at 64 sub-pixel phases of a Gaussian P4 (σ 1.5 px) its centroid was off by 0.026 px (0.058 worst) with no noise, the grid's pull toward pixel centers; on the smoothed image resampled four times finer (bicubic: `Smoothed::sample`, `measure_spot`'s `up`) 0.003 px (0.006), and with 3 gray levels of noise 0.043 (0.107) to 0.031 (0.064). The PI was right. On the rendered goggles the worst error went from 0.080 to 0.077 px: other things set the floor there. The spot is still found and judged on the pixels (a single hot pixel stays too narrow); only its position is measured finer. P1 is left on the grid (the same pull; `measure_spot` takes `up` for it too). **Tries:** 3, not 8 (`kMaxP4Tries`). **Shading:** the zoom veils blue the pixels the search leaves out, beyond the pupil shrunk by the edge margin and P1's disk, from `Preview::leaving_out` (an ellipse output and a setting to shrink it by, a point output and a setting for the radius) and the interface's own reading of the sample. **The P3 limit** (`max_diameter`) was removed to try and **breaks the realistic profile**, so it stays: P3 is as bright as P4 there and the brightest spot in the search circle on some frames, and `gaze.dpi`'s calibration goes from 0.12° (max 0.24°) to 1.6–1.95° at the targets (max 4.7–5.7°), the eye model against the regression from 0.24° to 1.96°. What could replace it (the spot nearest where P4 should be, a narrower search circle) is for the PI to say. |
| 2026-11-26 | **Step 0 of 8.15 built: what a camera used is on its frame, and it reports what it applied** ([8.15](#815-the-rig-is-settings-sources-deliver-frames-draft), step 0; the PI, 2026-11-24: *"if the spinnaker cameras are using autoexposure they should record that"*): `FrameInfo::exposure_ms` and `gain_db` (NaN where the camera can't say, never the setting in its place), two columns in `_frames.tsv` (`NaN` written, as the samples file writes it), played back from an `.oivid` recording through `OividReader` (which also gives `lines` back now), and `CameraReport` in `source.describe`; the Cameras tab shows the applied value under the request where they differ. The simulators limit the window and the frame rate, not exposure or gain; the Teledyne source is unrun on a camera. |

## 15. Open questions

Numbered as other documents cite them; a settled one says where.

1. **Calibration details** ([8](#8-calibration)): the remote presenter's messages, how a
   target is accepted (a stable fixation, not a fixed time), and how fits report quality to a
   presenter (the error per target).
2. **Combining an eye's views** when no joint step does it (two cameras per eye, each with a
   one-view pupil step): the calibration's job (eye model, triangulation), or an eye step reading
   its views ([19.2](#192-one-rule-a-step-is-about-one-thing-and-runs-once-for-each), not built)?
3. *Settled* ([19.4](#194-cameras-and-views)): an eye's second view is numbered after the eye
   (`left_2_pupil_center_x`), the sidecar giving each view's camera.
4. **Auxiliary sensors** (IMU, DAQ): streams at their own rates, and how steps and analysis
   components use them. Drafted in [9.2](#92-sensors-are-sources-draft) (sensors are sources) and
   [23](#23-time-streams-and-steps-that-read-over-time-draft) (streams).
5. **The core facets** in [docs/outputs/oi/](../outputs/README.md): a review of each, and whether
   the face's box and landmarks become core.
6. **Variable counts:** glints are a variable number of items per frame, recorded as numbered
   columns up to a declared maximum. Is that enough for every case (a list of blobs from an ML
   detector)?
7. **The Debug tab** in [UI-SPEC](UI-SPEC.md): image outputs, debug images and plugin panels.
   Debug images settled ([10](#10-what-every-component-can-declare), [UI-SPEC 14](UI-SPEC.md#14-debug));
   image outputs and plugin panels in it still open.
8. **Both eyes' point on the screen** near the screen: the mean of the two eyes' (now) or where
   their lines of sight cross ([20.6](#206-decisions-2026-11-10), decision 3).
9. **An eye model from a regression's fit:** whether an eye model can be backtracked from a
   regression's map ([16.4](#164-calibration-by-regression-on-features)); and which calibrations the
   fixate-and-move block is on for by default ([8.6](#86-one-regression-for-gaze)).

## 16. Learned models

A pure machine-learning method looks different from a geometric one: a network, trained once,
turns a picture into numbers that mean nothing by themselves, and a fit on each subject turns those
numbers into something measured. Two plugins run networks: `webcam` (MediaPipe's, and with ONNX
Runtime SaccadeJS's eye network: `eyes.saccadejs`, `gaze.embedding`) and `sam` (SAM 2.1, 16.6).

### 16.1 Running networks

- **ONNX Runtime** runs them, the same on Windows, macOS and Linux: Microsoft's prebuilt library,
  pinned by hash in `cmake/deps.txt`, shipped with the program. OpenCV's DNN module runs the
  MediaPipe networks; it can't run every network (SaccadeJS's uses an operation it lacks).
- **What computes is part of the method.** The CPU is the default: the same numbers everywhere,
  offline and live. An accelerator computes in lower precision, so its numbers differ slightly: the
  stage's `runtime` setting (`CPU`, or `CoreML` on macOS), recorded (16.2). *Not built:* DirectML,
  CUDA. Each network has a bounded thread budget (`threads`, 4 by default), so it leaves cores to
  the cameras and the live thread.
- **Speed:** a stage runs inline like any other ([6.3](#63-rates-are-internal)): SaccadeJS's takes
  about 30 ms per frame on an M2 Pro with 4 threads, about a webcam's 30 Hz. On a slower machine
  tracking skips frames (counted); offline processing computes every one.

### 16.2 Model files are data

The weights decide the numbers as much as the code does. Every component that loads a model file
notes it (`openiris/model_files.hpp`): what it is, its **SHA-256**, the published release it
matches (from a list shipped with it, as SaccadeJS's `releases.json`), its path and what runs it
("ONNX Runtime 1.31.1, CPU, 4 threads"). The log gets a line; recordings and calibration records
write the list (`model_files`), next to the program's build ([SPEC 5.1](SPEC.md#51-version-numbers)).
Model files are in `models/`, each folder with its license and a README saying where they came from.

### 16.3 Feature outputs

- A network's **embedding** is an output like any other, of the field type `vector` (up to a
  declared length, with a count; recorded in the shapes file): `oi/eyes/embedding`, 128 numbers
  per frame for SaccadeJS, with the network's own rating of the frame as its **quality** (0 to 1,
  low in a blink).
- **Its meaning depends only on the network.** The same ID from another network is a different
  space: a calibration model fitted on it records the network's SHA-256 and isn't applied to
  another's numbers. Its length can differ between networks, not within a session.
- **Binocular outputs:** a picture spanning both eyes gives one output per frame set (scope
  `frame`); so does whatever is fitted on it (`oi/gaze/conjugate_screen_point`).

### 16.4 Calibration by regression on features

`gaze.embedding` ([8.6](#86-one-regression-for-gaze)) maps the feature vector to gaze in degrees
from straight ahead (and on the screen, their projection at the display's distance), with no model
of the eye: SaccadeJS's ridge regression, no intercept, every frame weighted by its quality,
penalty 3, 13 targets. Its quality is reported on the frames fitted and **for each target predicted
by a fit without it**, the honest number. It's valid for the network, the screen distance and the
head position of the calibration. A reference tracker can teach it in place of targets
([OMLAB-SPEC 5.1](OMLAB-SPEC.md#51-arkit-as-the-teacher)), leaving out frames with the head turned
away; that's the only use of head pose ([8.12](#812-the-eyes-places-parallax-and-the-head)).
*Not built:* head pose as an input when the calibration varied it, and a warning when the head
moves away otherwise. Later: backtrack an eye model from the fit ([15](#15-open-questions), 9).

### 16.5 Preparing the input exactly

A network gives numbers that look fine and mean nothing when its input isn't prepared exactly as
in training. So a learned stage reproduces its authors' preprocessing **in their arithmetic**:
OpenCV on ARM resizes, equalizes (CLAHE) and converts to gray with different rounding than the x86
OpenCV SaccadeJS trained with (tens of gray levels apart after CLAHE), so `eyes.saccadejs` writes
the x86 arithmetic out (ported from SaccadeJS's `crop.ts`), and the sources convert color to gray
in OpenCV's x86 BT.601 arithmetic on every platform. Tests check it byte for byte against the
authors' reference images (`plugins/webcam/tests/data`). The face mesh that finds the eyes is a
port too; its crop can differ slightly from SaccadeJS's in a browser, which only a comparison on
the same video can measure.

### 16.6 A segmentation network for videos

The `sam` plugin (off at first): `iris.sam` and `head.skin` (eye stages), `gaze.iris`
(calibration), and two profiles, *Video of the face (SAM)* and *Video close-up (SAM)*. Videos of
eyes in visible light (phones, clinical videos such as NOVEL's) have far more detail than
MediaPipe's iris network uses (each eye at 64 × 64), and a close-up has no whole face for its face
detector. Meta's SAM 2.1, a general segmentation network, needs neither training nor a face:

- **Image mode, frame by frame:** SAM 2.1 small's image path in ONNX (encoder 138 MB, decoder
  17 MB) at 1024 × 1024, prompted from the last frame where the iris was found (a box around its
  circle, clicks on the lids above and below it that aren't it, that frame's mask), and again for
  the sclera: about 8 times faster than SAM 2's video mode, and as good on color frames.
- **The iris is a circle on its edge next to the sclera.** Lids cut the iris's mask (its center
  was 8–13 px off on a NOVEL clip) but never with sclera beyond, so the circle is fitted to the
  mask's edge where the sclera's mask lies just outside.
- **The iris doesn't change size.** Its usual radius (the median of recent good frames) sizes the
  prompts and refuses circles more than 15% off it; when a frame's circle fails, the center alone
  is fitted at that radius. A circle must be darker inside than beside it; after a loss, the iris
  is looked for again as the darkest disc of its usual size.
- **Color.** `iris.sam` gives SAM the eye's colors when the camera has them (SPEC 8.1). In gray a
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
- **Rough angles without targets** (`gaze.iris`): the iris width a calibration uses (the eye
  model's, else the typical width, [8.13](#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)) gives the scale and a reference gives
  straight ahead (one target, or the median over the whole file), on the core's eye model with
  kappa zero. The head's shift, roll and distance are taken out through the eye's corners on a
  face, or on a close-up through `head.skin`, which follows the skin around each eye as a shift,
  roll and scale (`sam/skin`; no network, 20 to 40 ms per eye and frame). With neither, the angles
  are in the camera's frame. Trials so far: `plugins/sam/README.md`.

## 17. Loading plugins

A plugin is code the core doesn't need: a step with a heavy or optional dependency, a camera with
its maker's SDK, a calibration or an analysis beyond the basic ones. Each is a library (a
**module**: `.dylib`, `.dll`, `.so`) that every OpenIris 2 program loads when it starts, or is built
into the core (17.2). Someone without a camera's SDK or ONNX Runtime builds and runs the rest; a
lab can add a plugin to an installed copy without rebuilding it. Plugins are turned on and off per
computer ([21](#21-turning-plugins-on-and-off)).

### 17.1 What stays in the core

The core (`src/core`, `openiris_core`) keeps what every setup needs, and nothing that brings a
dependency beyond OpenCV's basic modules ([21.2](#212-what-stays-in-the-core)). The rest are
plugins, each in its folder of `plugins/` with a README:

| Plugin | Gives | Needs |
|---|---|---|
| `webcam` | `face.mediapipe`, `eyes.mediapipe`, `iris.mediapipe`; `eyes.saccadejs`, `gaze.embedding` | OpenCV's dnn and calib3d; ONNX Runtime for SaccadeJS |
| `events` | `saccades.velocity`, `blinks.status` | |
| `dpi` | `dpi.p4`, `dpi.center`, `gaze.dpi` | |
| `sam` | `iris.sam`, `head.skin`, `gaze.iris` | ONNX Runtime |
| `smoothing` | `gaze.smooth` | |
| `spinnaker` | the `spinnaker` source (Teledyne cameras), `openiris2-spinnaker` | Spinnaker SDK |
| `varjo` | the `varjo` source (headsets, and a simulated one) | Varjo's SDK for a headset (Windows) |
| `omlab` | the `omlab` file reader (OMLab Mobile's recordings) | |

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
2. **The core fingerprint** (`OI_CORE_ABI`): a hash of the core's headers and generated output
   types, made at every build. Changes to `.cpp` files don't change it. In practice: **build
   plugins with the same version of OpenIris 2 as the program that loads them**.
3. **The compiler** (`OI_COMPILER_ID`: compiler and major version, standard library, runtime):
   *"built with GCC 13, libstdc++; this core with AppleClang 17, libc++ ABI 1: build it with the
   same compiler"*.
4. **The name:** a module whose plugin is already loaded from an earlier folder is skipped.

A module the system can't load (a missing dependency such as the Spinnaker SDK, the wrong
architecture) is reported with the system's message. Nothing a refused or failed module would
provide is registered; the program runs without it.

### 17.5 Where plugins are looked for

In this order; the first copy of a plugin wins:

1. **`$OPENIRIS_PLUGINS`:** folders separated by `:` (`;` on Windows), for development and tests.
2. **With the program:** `plugins` next to it (the build's `bin/plugins`); on macOS also
   `OpenIris2.app/Contents/PlugIns` and `plugins` next to the app; on Linux `../lib/openiris2/plugins`.
3. **The user's plugins folder,** for plugins added to an installed copy:
   `~/Library/Application Support/OpenIris2/plugins`, `%LOCALAPPDATA%\OpenIris2\plugins`,
   `~/.local/share/openiris2/plugins`; not the data folder, which a cloud service may sync. The
   tests leave it out (`$OPENIRIS_NO_USER_PLUGINS`).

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
  ([21.4](#214-where-an-off-plugin-goes)): *"eyes.saccadejs isn't available (plugins that didn't
  load: webcam, …): remove it, or replace it with another plugin"*. Nothing is left out quietly.
- **Settings** belong to the plugin's step ([18.7](#187-settings)): without it they aren't
  declared, and the profile's values are kept as they are. No setting has an old name: nothing is
  kept for backward compatibility while OpenIris 2 is being built (decided 2026-11-10).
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
  plugin kit and the package ([building](../building.md)).
- **Linux:** designed (`dlopen` with `RTLD_NOW | RTLD_LOCAL`, `$ORIGIN` search paths), not tested.
- **Packages:** the macOS app carries its modules in `Contents/PlugIns`, with search paths that
  find the core and their dependencies there.

## 18. Steps and connections

The components a profile uses are **steps**, each with its own ID, and every input of every step
is **connected** to one step that produces it (`openiris/steps.hpp`).

### 18.1 The words

| Word | Means | Example |
|---|---|---|
| **Plugin** | What's turned on or off on a computer, as a whole ([21](#21-turning-plugins-on-and-off)): a set of components, shipped with OpenIris 2 or added by a lab | `dpi`, `webcam`, `sam` |
| **The core** | What's always there: the engine and the components every build has ([21.2](#212-what-stays-in-the-core)). Not a plugin, but listed first beside them | `pupil.centroid`, `gaze.eye_model` |
| **Component** | One thing a plugin or the core gives, with an ID and a kind: what it reads, what it produces, its settings | `glints.blob`, `gaze.dpi`, the profile *DPI binocular rig* |
| **Kind** | What sort of component: a **source** (makes frames), a **file reader** (plays a recording made elsewhere), a **stage** (every frame: one view, an eye, or the frame set, [4.2](#42-scopes)), a **calibration** (fits models), an **analysis** (works on samples), a **profile** (steps, their connections and settings); a **consumer** (records or sends data) *isn't a kind yet* | `glints.p1` is a stage |
| **Step** | A component in use in a profile (its source, stages, calibrations, analysis): one block in the Data pipeline, with its own ID | `glints.blob`; a second copy is `glints.blob-2` |
| **Connection** | Which step feeds one input: always an output with the input's own ID | P4's "P1" input ← `glints.blob` |
| **Module** | The file a plugin is built as ([17](#17-loading-plugins)), unless it's built in | `openiris-dpi.dylib` |

A plugin also brings the definitions of its own outputs ([18.10](#1810-output-definitions-load-with-their-module));
they aren't components. Lists of components (the app's Plugins help, [docs/plugins.md](../plugins.md))
are grouped by plugin, the core first. There's no limit on the number of steps, nor on how many
produce the same output (a model excepted: one step fits each, [3.3](#33-models)). **"Stage"** is
the developer's word, and the code's (`Stage`, `FrameSetStage`, `StageRegistry`); people see
plugins, components, steps and connections.

The code and its files use the same words (decision 2026-11-21): `components.describe` lists the
components and `plugins.list` the plugins; a profile's step, a calibration record (version 5), a
calibration's result and the learned model files name a component `component`; a declaration and
the samples file's producers name the step that made them `step`; the interfaces are `Stage`,
`FrameSetStage`, `Calibration` and `Analysis`; the change notice for the steps in use is `steps`.

### 18.2 Why steps and connections

Every component declares its inputs and outputs ([2](#2-one-rule-inputs-and-outputs)), so where a step
runs follows from what it reads, and nothing else places it. So a component is placed by what it
produces (P1 and the blob finder both give glints), any number of measures can be added, a component
that does several things is one step (the webcam iris stage: the iris, the pupil, the eyelids), and
a new kind of image needs no list of its own ([SPEC 22.4](SPEC.md#224-retinal-images)). Several
producers of one output allow the blob finder's glints for the eye model next to P1 for DPI, or two
pupil finders compared. [SPEC 2](SPEC.md#2-principles) principle 7 ("simple over general") holds
at run time: the live path runs a fixed list, worked out when the pipeline changes.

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
(`glints.blob-2`); a filtered eye image next to the camera's (*not built:* images aren't step
outputs yet, [3.2](#32-images)). A frame-set or eye component can be used any number of times, a
calibration or analysis component once in its list, and one step fits each model.

### 18.7 Settings

- **A step's own settings are named after the step:** `pipeline.<step ID>.` for frame-set and eye
  steps (`pipeline.glints.blob.max_area`, `pipeline.glints.blob-2.max_area`), `calibration.<step
  ID>.` and `analysis.<step ID>.` for the others (`calibration.gaze.eye_model.targets`).
- **Shared settings keep the name of what they describe:** `pipeline.pupil.*` (threshold,
  min_radius, blur, angles, glint_level), `pipeline.glints.threshold`,
  `pipeline.dpi.blur`: the subject's parameters, per eye, set once in
  the Eyes tab and kept when the pupil component changes, declared through a shared declaration
  (`declare_pupil_threshold`).

### 18.8 Files, names and commands

- **Profiles:**

  ```json
  "pipeline": {
    "eye": [
      {"step": "pupil.centroid.approx"},
      {"step": "glints.blob"},
      {"step": "pupil.centroid"},
      {"step": "dpi.p4", "inputs": {"oi/glints": "glints.blob", "oi/pupil/center": "pupil.centroid"}}
    ]
  },
  "calibration": [{"step": "gaze.dpi", "inputs": {"oi/glints": "glints.blob", "dpi/p4": "dpi.p4"}}]
  ```

  `component` is added when it differs from `step` (`{"step": "glints.blob-2", "component":
  "glints.blob"}`); a step can be just its component's ID, as the built-in profiles are written;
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
reads ahead ([23.4](#234-what-follows)): *"dpi.p4 needs oi/glints: no component in the profile provides
it"*, *"dpi.p4 reads oi/glints from pupil.centroid, which doesn't produce it"*, *"these steps read each
other's outputs in a loop: …"*. Problems are listed ([3.10](#310-at-run-time-the-sample)) and
tracking doesn't start until they're fixed; `pipeline.connect` refuses a connection that makes one.

### 18.10 Output definitions load with their module

A module can produce IDs the core wasn't built with: a lab adding a plugin with a new output
needn't rebuild the core.

- **A module carries the definitions it uses** that aren't the core's (a lab's plugin reading
  `dpi/p4_p1` carries that one too). Its build (`oi_add_plugin`, or `openiris2_add_plugin` in the
  plugin kit) makes their C++ types (`<plugin>/outputs.hpp`) from its `outputs/` folder, with the
  core's generator; the core keeps the `oi/` library ([`docs/outputs`](../outputs/README.md)).
- **`OI_PLUGIN` registers them when the module loads,** before its plugins, all or none, complete
  (ID, name, fields with types and units, size and place of each field, the fields' hash,
  [3.4](#34-ids-and-names)).
- **Clashes are caught then.** The same ID with the same hash is one output (two labs' plugins can
  both produce `dpi/p4`); with another, the module is refused, naming both: *"dpi/p4 is defined
  differently by dpi (fields x, y, diameter) and dpi_lab (fields x, y)"*. The core's come first,
  then the modules in the order found; the first stays. A module can't define an ID in `oi/`.
- **Files carry the definitions they need,** so they read without the modules: a recording's
  sidecar (`outputs`, with their layout), a calibration record (each run's inputs' `definition`, which a
  refit registers if this build lacks it). A remote client gets them in `samples.layout`.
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
calibration's, [20.6](#206-decisions-2026-11-10), decision 6); **combining an eye's cameras,** an
eye step reading its views (*not built*). Models carry one frame to the next ([3.3](#33-models));
analysis runs on samples, on its own thread ([7](#7-analysis-components)).

### 19.3 The two kinds of "both"

Both are frame-set outputs; what they read tells them apart:

- **Joint:** from one image of both eyes, never split into eyes: SaccadeJS's strip, a view of both
  eyes (`EyeRegion::both`) → `oi/eyes/embedding` → `gaze.embedding`'s gaze.
- **Combined:** from each eye's results, after them: vergence, one gaze from the two eyes'.

A calibration gives what its inputs allow (20.3).

### 19.4 Cameras and views

- **What each camera sees makes the views** (`rig.camera<N>.sees`: `left eye`, `right eye`,
  `both eyes`, `face`, `scene`, `retina`, `nothing`): a view of the eye it sees, or of each eye in
  its region; a face, the views its steps give. **Any number of cameras may see an eye,**
  each giving it a view, up to 8 (`kMaxViews`).
- **A step can define views** on a camera that sees the face: it says
  (`ViewsGiven`) whether it gives **each eye's** (`eyes.mediapipe`) or **one of both eyes**
  (`eyes.saccadejs`), so the sample's layout is known when the profile loads, and sets their
  regions every frame. A view of both eyes comes after the eyes'; no eye step runs on it.
- **The eyes are those some view sees:** a camera on the left eye only tracks, and the app shows,
  the left eye. A profile whose steps define no views has no eyes.
- **Views are named by eye and camera** ("left · camera 0"), the left eye's first, each eye's in
  camera order; the sidecar records each one's eye, camera and region (*not built:* a both-eyes
  view's region on each frame). In columns an eye's first view keeps the plain names
  (`left_pupil_center_x`), its others are numbered (`left_2_pupil_center_x`), settling question 3
  of [15](#15-open-questions).
- **An eye's subject parameters** (its pupil threshold) are each view's own, `<setting>.left_2`…
  (UI-SPEC 8.1), starting at the first view's value; a profile loads them last.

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
sees and the views steps declare, and profiles let several cameras see an eye (built). *Not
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

1. *Settled:* subject parameters per view (19.4).
2. **More than two threads,** for rigs with many cameras at high rates.
3. **The rig's geometry** (where each camera is) as a model, and the procedure that fits it, for a
   3D pupil from two cameras.
4. **A joint step on two views' images,** once images are step outputs ([3.2](#32-images)).
5. **The eye regions step's settings:** the margin around the eye's corners (2.3 eye widths) and
   the image size (the iris step's) are fixed; its smoothing is `eyes.mediapipe`'s.
6. **Batching:** a step per view that takes all its views in one call, so a network runs once per
   frame, as DeepStream batches cameras ([12.1](#121-splitting-into-views-and-joining-them)).

## 20. Gaze: each eye, both together, and vergence

What a calibration gives for each eye, for both eyes together, and how far apart the eyes point
(19.3's two kinds of "both").

### 20.1 What's there and what's missing

Every calibration that gives each eye's gaze (`gaze.eye_model`, `gaze.pupil`, `gaze.dpi`,
`gaze.iris`) gives both together and the vergence too (20.3); `gaze.embedding`, on a joint input,
both together only. Which eye saw each target is built (20.4). Missing: both together from where the
lines of sight cross (20.6, decision 3), a profile's choice of angles (decision 5).

### 20.2 The outputs

| Output | Scope | Fields | What it is |
|---|---|---|---|
| `oi/gaze/angles` | eye | h, v, basis | **Each eye's** line of sight. |
| `oi/gaze/conjugate_angles` | frame | h, v, basis | **Both eyes together:** where the subject looks, as well as what's measured allows; basis the worse eye's. |
| `oi/gaze/vergence` | frame | h, v, t | **How the eyes differ:** left minus right of their Fick angles (H, V, T: SPEC 9.3); t from each eye's torsion (`oi/gaze/eye_orientation`), NaN unless torsion is measured in both eyes. |
| `oi/gaze/screen_point` | eye | point, point_px | **Each eye's** point on the screen. |
| `oi/gaze/conjugate_screen_point` | frame | point | **Both eyes'** point on the screen. No vergence on the screen. |

The eye model also gives each eye's `oi/gaze/direction` and `oi/gaze/eye_orientation`. With h
positive to the subject's right, converging makes left minus right positive without a sign flip.

### 20.3 Who gives what

**Both together is a sense of where the subject is looking:** almost always there, in angles or
on the screen, the best that what's measured allows.

| Calibration | Each eye | Both together | Vergence |
|---|---|---|---|
| Per eye, both eyes calibrated | yes | from the two eyes | yes |
| Per eye, one eye only (a monocular rig, or one eye not calibrated) | that eye | that eye's | no |
| Per eye, both calibrated, one lost this frame (a blink, its pupil not found) | the other | none | no |
| Joint (`gaze.embedding`) | no | fitted directly | no |

The core's `BothEyesGaze` (`calibration.hpp`) does it for every calibration, declared with its
outputs and filled from its per-eye gaze at the end of `apply()`: both together is the mean of the
eyes the calibration gives gaze for (a model of the eye, a view of it: `EyeGaze::calibrated`), on a
frame that has them all (angles and screen points); with one, that eye's. With two, none on a frame
that lost one: the other alone would jump by half the vergence (about 3° at 60 cm, and a saccade
detector reading it would see a saccade), and anything standing in for the lost eye would be a
guess. The vergence is left minus right, none when an eye isn't measured; the quality is the lower
eye's. *Not built:* a model that knows better (the eye model, from where the lines of sight cross)
giving its own; later (the PI, 2026-11-21), a filter giving a running prediction of binocular gaze
in 3D, as its own step and output.

### 20.4 Which eye saw the target

Built; decided with the PI 2026-11-20. One setting for the whole run, `calibration.eyes`, under
*Start calibration*'s *Options* in the Calibrate tab ([UI-SPEC 12](UI-SPEC.md#12-calibrate)), for a
setup that can show a target to one eye (an occluder, a headset, a haploscope):

| Value | Shown as | Targets |
|---|---|---|
| `binocular` (default) | Binocular | each to both eyes, as before |
| `monocular` | Monocular, both eyes | each place twice in a row, to the left eye then the right: (t1, L), (t1, R), (t2, L), … (2N targets) |
| `left`, `right` | Monocular, left (right) eye only | each to that eye |

With more than one target, in every mode, the center is shown again last, to the same eyes (the PI,
2026-11-23: *"fixation number 1 was not collected very good … Add always a repeat of the center
fixation at the end"*): a target of its own (N + 1 shown, 2N + 2 monocular), both looks fitted
(`shown_to_eyes`). And the first target stays longer (*"the first target is too quick"*):
`calibration.first_settle` (1 s by default) is added to its settle, under *Start calibration*'s
*Options*.

**The luminance behind the targets** (the PI, 2026-11-25: *"the luminance of the background should have been a setting of the calibration to begin with"*, and *"maybe add an
option to the calibration to vary the luminance of the background"*) is a setting of the calibration, `calibration.background` (0 black to 1 white, a fraction of the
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
set 0 (black), as the headset's field has been.

- **Each target says which eyes see it** (`TargetEyes`: both, left, right): the library's targets
  run ([8.1.1](#811-calibration-runs), `calibration_runs.cpp`) expands the procedure's targets when
  it starts, shows each to its eyes (`RunControl::show_target(..., eyes)`, which tells the source:
  a headset draws it for those eyes only), and tags each frame collected (`TaggedSample::seen_by`);
  what it hands back says the mode and each target's eyes (`RunCollected::eyes`, `target_eyes`).
  Settle and collect are per target, as before; progress counts the expanded list. On a file, the
  next frame is one target seen by the eyes the setting says; a stretch of a file, its fixations
  and the reference tracker are binocular.
- **A per-eye fit uses only the targets its eye saw** (the eye model's and the regressions' per-eye
  fits read only those frames). A joint fit (the regressions' both-eyes group, `gaze.embedding`)
  uses only targets both saw: none in a monocular run, so it doesn't fit.
- **One eye only keeps the other eye's model:** after every fit, live or a refit, the core puts
  back the other eye's part of each model the fit gives (`values.left` / `values.right`, a
  regression's `values.groups.*`) as it was in the model in effect, none when there was none
  (`keep_unseen_eye`). The eye model holds the head where the head model in effect has it: one
  eye's place doesn't find it, and the other eye's model is in its frame.
- **The order, monocular:** the same place to the left eye, then the right, so what slips or
  drifts over the run falls on both eyes alike, and each switch uncovers an eye as an alternate
  cover test does. A random order, or all of one eye then the other, were considered.
- The covered eye is still measured and recorded: where it points while the other fixates is the
  deviation behind the cover (a phoria), worth a measure of its own later.
- **Said everywhere:** the events (`target 3 at (−10.0, 10.0) deg (left eye)`),
  `calibration.status` (the targets run's `eyes`: its mode; `seen_by`: this target's), the result
  (`eyes`), `calibration.list` (`eyes`: the next run's), and the run (`eyes`, `target_eyes`,
  [file-formats.md](../file-formats.md#calibration-files-calibrationsjson)); a refit reads them, a
  file without them is binocular. On a file, one frame is taken: monocular with both eyes is
  refused. Simulated subjects look at every target with both eyes.

### 20.5 Shown

- **Monitor:** the *Gaze* panels show left, right and both together (white); vergence is a panel
  added by its output (*Add panel*, `oi/gaze/vergence`).
- **Calibrate:** the plot shows each eye and both together (white); the overlay on the screen is
  one dot per eye, both together only when no eye has its own (a webcam network).
- **Recordings:** `gaze_conjugate_angles_h`, `_v`, `_basis` and `gaze_vergence_h`, `_v`, `_t`.

### 20.6 Decisions (2026-11-10)

1. **Names:** *conjugate*, for both eyes together.
2. **Signs:** left minus right: h > 0 converging, v > 0 left eye higher.
3. **Both together from two eyes:** what the calibration's model gives; without one, the mean of
   the two eyes'. **[open]** Whether the mean or the crossing point is the better default for
   near targets (now, the mean).
4. **One eye calibrated, or one lost this frame:** both together is that eye's gaze. It should
   almost always be there, in angles or on the screen. *Revised 2026-11-21 (the PI, after the
   audit):* with one eye calibrated, that eye's; with both, none on a frame that lost one, not the
   other alone (it jumps by half the vergence, which reads as a saccade).
5. **Torsional vergence:** inside `vergence` (t), in the same angles as h and v: Fick by default,
   as eye orientation (*now,* Fick only: no profile chooses the angles).
6. **All outputs of the same calibration,** not a separate step.

## 21. Turning plugins on and off

Each plugin is turned on or off on a computer; an off plugin isn't loaded, so nothing of it is
offered anywhere. Decided with the PI 2026-11-11 (21.10). What stays in the core is 21.2; the
switches are a Plugins tab in Settings ([UI-SPEC 4](UI-SPEC.md)).

**Why.** With every plugin offered, every list of choices shows a lab with two infrared cameras
webcam networks, simulators and a headset it doesn't have; and what a lab may never use (saccades
and blinks, where it may want its own) doesn't belong in the core, where it can't be removed.

### 21.1 What a plugin is

- **Everything that's a choice comes from a plugin,** as its components ([18.1](#181-the-words)):
  sources, file readers, stages, calibrations, analysis and profiles. The core is the engine, the
  files it plays, the synthetic eyes and one infrared path (21.2).
- **Shipped or added:** *shipped* plugins are built from `plugins/` and installed with the program
  ([17.2](#172-built-as-modules-or-built-in)); *added* ones are a lab's own, in the user's plugins
  folder ([17.5](#175-where-plugins-are-looked-for)).
- **A plugin is turned on and off as a whole,** with all it gives (`webcam`: the face, the eye
  regions, the iris, SaccadeJS's network and calibration).

### 21.2 What stays in the core

| Stays in the core | Why |
|---|---|
| The engine, the registries, the loader and the catalog, settings, profiles, recording and replay, the log, the remote API | Everything else plugs into them |
| The sources that play files and test: video files and the sample videos, recordings, the basic synthetic eyes and the rendered eyes; webcams | Playing a file is the engine's ([SPEC 16](SPEC.md#16-offline-processing)); every test runs on synthetic eyes; webcams need only OpenCV's video module |
| One infrared path: `pupil.centroid.approx` (the first pass), `pupil.centroid`, `glints.blob`, `eyelids.edges`, `torsion.iris`; the calibration `gaze.eye_model` (with torsion's reference) | A plain build tracks, calibrates and measures torsion; the live path's reference speed |
| `gaze.pupil` (the regression on the pupil, and a glint) | The usual method, and the webcam path's (21.10, decision 11) |
| The head: `head.fixed`, `head.sensor`, `head.slip`, `head.reference` | One head step per setup ([8.12](#812-the-eyes-places-parallax-and-the-head), decisions 16 and 17) |
| The shared math: the regression ([8.6](#86-one-regression-for-gaze)), the eye model's geometry, both eyes' gaze ([20](#20-gaze-each-eye-both-together-and-vergence)) | Plugins use it (`gaze.dpi` and `gaze.embedding` the regression) |

The rendered eyes are in the core beside the basic ones, so the two can become one source with a
model to choose (`source.rendered.model`: `ray traced` or `simple`); the PI (2026-11-16): "have all
the rendered sources code in the core … then it is just the profiles themselves that are separated
into core and advanced". *Not built:* the basic eyes' tests moved to the rendered source and the
basic eyes removed; the profiles split into core and advanced.

Everything else is a shipped plugin (21.10, decisions 6 and 10): on at first, `events` (saccades
and blinks), `webcam` (MediaPipe's face, eye regions and iris; with ONNX Runtime, SaccadeJS and
`gaze.embedding`), `spinnaker` (Teledyne cameras, built only with the SDK) and `omlab` (OMLab
Mobile's recordings); off, `dpi`, `varjo`, `sam` (SAM 2.1's iris, `gaze.iris`) and `smoothing`.

- **The default analysis** is every analysis that says it runs by default
  (`AnalysisInfo::by_default`, `default_analysis()`): `events`' two, none when it's off. A profile
  that names no analysis, and a new tracker, run it; the core registers none.
- **The app names no plugin.** Each describes itself: a step's card is titled as its plugin says,
  a plugin source is listed under its title and line (`SourceInfo::title`, `summary`), with *Look
  for devices* when it lists them (`SourceInfo::list`, `<name>.list`), and *Fit to the screen*
  changes the setting a procedure names (`ProcedureInfo::amplitude_setting`). An off plugin leaves
  no trace, and the app works with plugins it has never heard of.

### 21.3 On and off

- **Per computer,** the one the engine runs on: `plugins.json` in the preferences folder
  (`preferences_folder()`), read by the loader so the app and `openiris2-serve` agree. It holds
  only what someone chose (`{"dpi": true, "varjo": false}`); any other plugin is as it is at first.
- **At first,** a shipped plugin is on or off as its build says (21.2): its title, line, what it
  gives and `ON_AT_FIRST` are in its `oi_add_plugin(…)`, written into the core
  (`shipped_plugins()`), and its module is named after it (`openiris-dpi.dylib`), so an off one is
  listed without opening it (and loading its SDK). An added plugin is on: someone put it there to
  use it. *Not designed:* installing asking what the computer is for.
- **Off means not loaded at start:** no SDK, nothing registered, no settings, nothing in any list.
- **Turning one on loads it at once,** or puts its pieces back; **turning one off takes its pieces
  out of every registry at once** (`Registry<Info>`: sources, frame-set and eye steps,
  calibrations, analysis, file readers, profiles), and it isn't loaded at the next start; a module
  can't be unloaded ([17.3](#173-the-entry-points)). Only while not tracking, and never the core
  or a plugin the profile uses (the switch names its steps). Who gave a piece stays known, for
  messages: *"dpi.p4 (it comes from DPI, which is off: turn it on in Settings, Plugins)"*.
  Built in (`OPENIRIS_BUILTIN_PLUGINS`), off only takes a plugin's pieces out.
- **Commands:** `plugins.set {"name", "on"}`; `plugins.list` (`on`, `shipped`, `title`,
  `provides`, `in_use`); the notice `plugins.on` ([ENGINE-SPEC 5.2](ENGINE-SPEC.md#52-change-notices));
  `profile.list`'s `needs`, each profile's plugins that are off.
- *Not built:* a plugin that replaced a core piece (same ID; none does) leaves that ID empty when
  turned off, until the next start. An off plugin's source command (`source.varjo`) stays,
  refusing.

### 21.4 Where an off plugin goes

- **Lists:** none of its pieces is offered; it's in the Plugins tab only (*not built:* under *Off*
  in Plugins help).
- **Profiles:** a built-in one that needs it isn't listed (`events` off hides Webcam (SaccadeJS),
  SAM's two and the Teledyne cameras' four); the user's own are listed, marked ("(needs DPI)"),
  and choosing one offers to turn it on.
- **A step whose plugin isn't here** (off, or not in this build): the profile loads, the step stays
  in its place with its settings and connections, saved unchanged, marked *Not available*, and
  isn't run. The PI (2026-11-17): "loading the profile is ok, running it is of course not until
  the issues are solved in the pipeline". Tracking doesn't start (`plugin_problems`: "… isn't
  available (…): remove it, or replace it with another plugin") until it's removed or replaced, or
  its plugin is on; `pipeline.list` gives it under `missing`. A step a command adds must have its
  plugin. No step is renamed for a plugin that changed: the person decides.
- **Recordings** made with it still play: their samples carry their output definitions
  ([18.10](#1810-output-definitions-load-with-their-module)). *As recorded* needs it, and offers
  to turn it on from the profile list (*not built:* from the reprocessing window).
- **Calibration files** whose models came from it load with a message naming it, its models not
  put in effect (*not built:* the message).

### 21.5 The Plugins tab

Settings' *Plugins* tab, between *Profile* and *System* ([UI-SPEC 13.1](UI-SPEC.md#131-the-tabs)):
the plugins *Shipped with OpenIris 2* and *Added on this computer*, each with a switch, its title
and its line, or why it can't load ([17.4](#174-built-for-this-core-or-refused),
[17.7](#177-when-a-plugin-is-missing)); a row opens to what it gives, the steps that use it, its
version and where it came from. The switches grey while tracking and for a plugin the profile
uses; one that can't load can be turned off, which stops its message.

### 21.6 What it costs

Nothing per frame: an off plugin is simply not there. Fewer modules loaded starts faster and uses
less memory.

### 21.7 What's left

The *not built* notes of 21.3 and 21.4, and decision 10's open question.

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

All answered, by 21.10's decisions but one:

1. Per computer (decision 1).
2. Built-in profiles hidden, the user's marked (decision 3).
3. Only a few on at first (decision 4).
4. One infrared path in the core; one infrared and one webcam path on at first (decisions 5, 6).
5. A plugin is a set (decision 2).
6. At once (decision 7).
7. Torsion in the core, saccades and blinks a plugin, the rest of what's on (decisions 8 to 10).
8. *Answered* ([8.11](#811-frames-and-references), decision 4;
   [8.12](#812-the-eyes-places-parallax-and-the-head), decisions 16 and 17): the head is
   fixed or measured, never calibrated, by one head step per setup in the core (`head.fixed`,
   `head.sensor`); `head.reference` takes a tracker's zero with the eye's one target.
9. The default calibration is per path (decision 11).

### 21.10 Decisions (2026-11-11)

1. **Per computer** (21.3): the lists of choices are about what a lab has and uses, which is the
   computer's; a profile already says which plugins it uses.
2. **A plugin is a set,** turned on and off as a whole (21.1), never one step on its own.
3. **A profile that uses an off plugin** (21.4): a built-in one isn't listed; the user's own is
   listed, marked with what it needs, and choosing it offers to turn that on.
4. **Only a few shipped plugins are on at first** (21.3); the others are turned on when needed.
   Installing could later ask what the computer is mostly for and turn on what that needs.
5. **The core keeps one infrared path** that tracks and calibrates (21.2): `pupil.centroid` and
   its first pass, `glints.blob`, `gaze.eye_model`, with the engine and the sources that play
   files, synthetic eyes and webcams.
6. **On at first: one infrared path and one webcam path.** The infrared path is the core's; the
   webcam path is `webcam` (the face, the eye regions, the iris) with `gaze.pupil` and
   `head.sensor` from the core; and `events`. **Off at first: no headsets, no DPI** (`varjo`,
   `dpi`). The Profiles list starts with 16 of the 23 built-in profiles (the core's ten, the
   webcam plugin's two, the Teledyne cameras' four).
7. **A change takes effect at once,** while not tracking (21.3); a module turned off stays in
   memory until the program ends.
8. **Torsion stays in the core** (`torsion.iris`; its reference from `gaze.eye_model`).
9. **Saccades and blinks are an analysis plugin,** shipped and on at first (`events`).
10. **The rest of what's on at first:** `spinnaker` (the infrared path's real cameras; *Can't load*
    where its SDK isn't installed) and `omlab`; off, `sam` and `smoothing`. The rendered eyes,
    decided off, are in the core since 2026-11-16 (21.2). SaccadeJS, decided off, is in `webcam`
    since 2026-11-15 (the PI: "saccade js and mediapipe should all be under openiris webcam
    plugin"; 22.4), so it's on wherever ONNX Runtime is built in. **[open]** Is that wanted, or
    should SaccadeJS's steps be off until asked for (a plugin is a set, 21.1)?
11. **The default calibration is per path:** the 3D eye model for infrared cameras (it gives the
    eye's 3D orientation, which torsion needs, and holds beyond the targets), the regression on the
    pupil for webcams (the eye model can't read a webcam's eye yet). Both start from an average eye
    with one target (8.8), so the default only picks the method.

## 22. Plugins built outside OpenIris 2

A lab's own plugin, an *added* plugin in the user's plugins folder ([21.1](#211-what-a-plugin-is)), is
built in its own repository against a build of OpenIris 2, with the **plugin kit** that build
writes: a plugin compiles against the core's headers and links the core. The shipped plugins are
built with the same recipe, and any plugin can bring its own profiles.

### 22.1 In short

- **OpenIris 2's build makes a plugin kit** (22.2).
- **A plugin can bring its own profiles,** as it brings its output definitions
  ([18.10](#1810-output-definitions-load-with-their-module)) (22.4).
- **A profile's check names no source,** so a profile from any plugin loads (22.12).

### 22.2 The plugin kit

- **Every build of OpenIris 2 writes `OpenIris2Config.cmake`** in its build folder. An outside
  project finds it with `find_package(OpenIris2)` and `-DOpenIris2_DIR=~/Developer/OpenIris2/build`.
  A build with the plugins compiled into the core (`OPENIRIS_BUILTIN_PLUGINS`) writes none: a
  static core can't share itself with a module.
- **It gives** `OpenIris2::core`, the core and its headers (the generated ones and the JSON
  library's included; the rendered eyes, `openiris/rendered_eye.hpp`, so a plugin's tests read
  their exact truth); `OpenIris2::outputs_gen`, for the plugin's `outputs/` folder;
  `OpenIris2_PLUGINS_DIR` and `OpenIris2_BIN_DIR`, that build's modules and programs, for the
  plugin's tests; and `openiris2_add_plugin(<name> ENTRY <file> SOURCES <files…> [DESCRIPTION …]
  [VERSION …] [LIBRARIES …] [INCLUDE_DIRECTORIES …])`: the module `openiris-<name>` with its
  `outputs/` and `profiles/` folders, and its code as a library of its own, `oi_plugin_<name>`, for
  its tests.
- **The core's compiler:** configuring with another (its name or major version) stops with a
  message, rather than building a module [17.4](#174-built-for-this-core-or-refused) would refuse.
- **One recipe for every plugin:** `oi_add_plugin` is built on the same parts, plus what only a
  shipped plugin has: its TITLE, DESCRIPTION, GIVES and ON_AT_FIRST ([21.3](#213-on-and-off)), being
  built into the core, and its TESTS in `openiris_tests`.
- **Against a build folder:** a module built with the kit loads into that build of OpenIris 2, or
  any copy with the same fingerprint and compiler (17.4). A test builds an example plugin outside
  the main build with the kit, loads it and tracks with it, so the kit can't break unnoticed.

### 22.3 Where the module goes

- **Installed:** `cmake --install` copies the module (and its `models/` folder,
  [17.6](#176-models-next-to-the-program-or-the-plugin)) as it is into the user's plugins folder
  ([17.5](#175-where-plugins-are-looked-for)): `~/Library/Application Support/OpenIris2/plugins` on
  macOS, `%LOCALAPPDATA%\OpenIris2\plugins` on Windows, `$XDG_DATA_HOME/openiris2/plugins` on Linux
  (its search path, `@loader_path` or `$ORIGIN`, is set when it's built: rewriting it at install
  can break its signature on macOS). There it's an added plugin, on at first, under *Added on this
  computer* in the Plugins tab ([21.5](#215-the-plugins-tab)). While developing it,
  `OPENIRIS_PLUGINS` points at its build folder.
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
- **The core keeps only the profiles that use only the core** (`src/core/profiles/`): the basic,
  realistic and simple synthetic eyes, the *Demo video* (torsion on) and the *Latency test*. A
  profile that uses a plugin comes with it (the PI, 2026-11-15): `webcam`'s two, `sam`'s two,
  `varjo`'s two, `dpi`'s three, `spinnaker`'s four (the PI: "we are missing a bunch of profiles for
  IR cameras"); one that uses two plugins comes with the one it's for. A test checks it. Each
  folder's README says why their settings are what they are (`plugins/dpi/profiles` has none yet).
- **`profile.list` names the plugin that brings each** (`plugin`), and the start screen groups them
  by it, under the plugin's title ([UI-SPEC 4](UI-SPEC.md#4-setup)).

### 22.5 DPI, a shipped plugin

`plugins/dpi` ships with OpenIris 2, off at first (22.9, decision 1): Ryan Ressmeyer's dual Purkinje
method, re-implemented from a reading of his GPL-3.0 plugin for OpenIris, credited in its README
and [DPI-SPEC](DPI-SPEC.md), with its profiles and tests in its folder. What it builds on is the
core's, for any plugin: the pupil and glint thresholds (`declare_pupil_threshold()`,
`declare_glint_threshold()`), the 3D eye model `gaze.dpi` computes gaze with
([8.8.2](#882-a-signal-the-eye-model-computes-gaze-from)), the synthetic eyes' P4
(`source.synthetic.p4`) and the rendered eyes' DPI camera (the DPI plugin's rendered profile: its rig is the DPI bench's).

### 22.6 Building a plugin outside OpenIris 2

With the compiler OpenIris 2 was built with: `cmake -S <plugin> -B <plugin>/build
-DOpenIris2_DIR=~/Developer/OpenIris2/build`, then `cmake --build`, `ctest` and `cmake --install`
(into the user's plugins folder). On Windows the same with Visual Studio: not yet run (22.10).

### 22.7 What it costs

Nothing per frame: a module is a module. Building: an outside project builds only its own plugin
and tests, in seconds.

### 22.8 Open questions

1. *Decided (the PI, 2026-11-15):* the shipped plugins' profiles are in their plugins (22.4).
2. **An installed OpenIris 2 carrying the kit,** so a lab can build a plugin without OpenIris 2's
   source: with the packages, when OpenIris 2 is published.
3. **Licences [open]:** OpenIris 2's core has no licence yet; a plugin under the GPL that links it
   needs one compatible with the GPL (the old OpenIris's AGPL-3.0 is). DPI's code is written from a
   reading of Ryan's GPL-3.0 plugin. Which licence covers it, and OpenIris 2, is SPEC 19's licence
   question ([SPEC 23.1](SPEC.md#231-in-this-specification) 4).
4. **Who can build a plugin outside OpenIris 2:** the kit comes from a build, so while OpenIris 2's
   repository is private only people who can get it can use the kit (question 2 would change that).
5. **The latency test, and tools as plugins** (the PI, 2026-11-15: "latency test should move to a
   plugin that is disabled by default"; then "I don't think we need both, maybe tools are types of
   plugins too. not sure"). There are two: the *Latency test* profile and the *Latency test* window
   (Tools: a simulated loop with known delays, `latency.cpp` in the core, and `openiris2-latency`).
   Open: whether one goes; whether a plugin can be a **tool** (a window or command of its own, off
   at first), the latency test the first, its code out of the core. Until then both stay.

### 22.9 Decisions (2026-11-14, the PI)

After talking with Ryan:

1. **DPI ships with OpenIris 2,** as Ryan would like: `plugins/dpi`, off at first (21.10, decision
   6), the one copy of its code; its profiles in its own `profiles/` folder (22.4).
2. **Credit only:** the README and DPI-SPEC credit Ryan, his paper and his repository.
3. **The plugin interface favors performance** (still being thought about): a plugin uses the
   core's C++ classes directly and is rebuilt for each version of OpenIris 2's headers (17.4),
   rather than going through a stable binary interface that would cost on every call. With AI,
   updating a plugin to a new version of OpenIris 2 is a small job.

### 22.10 What's left to build

- **The kit on Windows:** the core's import library (`openiris_core.lib`) is in it, not yet run;
  OpenIris 2 itself builds on Windows ([17.9](#179-untested)).
- **An installed OpenIris 2 carrying the kit** (22.8, question 2).

### 22.11 Where it is in the code

The recipe, `openiris2_add_plugin` and its parts (`openiris2_plugin_code`, `_outputs`, `_profiles`,
which the tests' own modules use too), is `cmake/OpenIris2Plugin.cmake`; `oi_add_plugin` is in
`plugins/CMakeLists.txt`. `cmake/PluginKit.cmake` writes the kit (`OpenIris2Config.cmake` from
`cmake/OpenIris2Config.cmake.in`, `OpenIris2ConfigVersion.cmake`, `OpenIris2Targets*.cmake`).
`ProfileRegistry` and `built_in_profiles()` (the core's, then the plugins') are in
`openiris/profiles.hpp`. The kit's test is `tests/kit/` ("plugin kit: …", `run.cmake`).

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
- **Whether the source exists** is said where it is for steps: from a plugin that's off, the user's
  profile is marked "Needs …", a built-in or a plugin's isn't listed (21.4); from no plugin here,
  choosing it fails naming the type and the plugins that didn't load (17.7), e.g. *unknown source
  type "lab_camera" (plugins that didn't load: …)*.

**Open question for the PI [open].** A user's profile whose source or steps come from a plugin that
isn't on this computer, or from an added plugin that's off (the core doesn't open it, so it can't
know what it gives, [21.3](#213-on-and-off)), is listed *unmarked*; only choosing it says what's
missing. Should the list mark it too, for example *"Needs lab_camera, which no plugin here gives"*?

## 23. Time: streams, and steps that read over time (draft)

**Status:** the windows are built (23.8 steps 2 and 3): a step reads the samples before its own and
after it. Streams are not built (steps 1 and 5). Every question is decided (23.7).

It takes up [9.2](#92-sensors-are-sources-draft)'s question 5, streams at a sensor's own rate, and
the PI's note with 9.2's decision 1: "Right now most is thought of as a per frame independent
calculation but there is value in implementing things that depend over time. then they may depend
on past and future depending on the circumstances. Interpolating sensors with different rates is a
mini version of that."

### 23.1 What's there

- **One timeline: the frame sets.** One sample per frame set ([3.10](#310-at-run-time-the-sample));
  each step computes from that frame set's images, the outputs before it, and the window of samples
  it declared (23.3). State that isn't a window stays inside steps
  ([SPEC 11.3](SPEC.md#113-rates-and-state)): torsion's last 3 s of patterns (8.5.1), the eyelids'
  corners (24.4).
- **Analysis components** ([7](#7-analysis-components)) see every sample in order on their own thread;
  one that needs future samples (`causal()` false) is refused (none needs them yet). Their events
  have two times, when it happened and when it was decided ([3.9](#39-events)).
- **Data at other rates has no place yet:** sensors (9.2), Varjo's gaze (one value per frame,
  [VARJO-SPEC 10.8](VARJO-SPEC.md#108-decisions-2026-11-11), decision 3), cameras that run free
  ([SPEC 7.3](SPEC.md#73-paths-and-threads)), a retinal tracker's strips, several per frame set
  ([SPEC 22.4](SPEC.md#224-retinal-images)).

### 23.2 What's wanted

Sensors at their own rate, interpolated at a frame set's time; filters and smoothing, zero phase
too; filling a blink's gap; detection over a window; several values per frame set; the same numbers
live and reprocessed (the PI's reason for 9.2's decision 1); the live path's latency unchanged.

### 23.3 The direction

Agreed with the PI (2026-11-15): **one pipeline clock, streams beside it, and steps that say how
much time they read.**

1. **The frame sets are the pipeline's clock.** One sample per frame set; the steps of one frame
   keep their latency.
2. **Streams** (*not built*): a timeline of its own, values each with its time on the engine's
   clock, from a sensor source (9.2), a camera that runs free, or a step that gives several values
   per frame set. Its outputs are declared and defined as any outputs (3.4, 11.1); it's recorded in
   a file of its own (`<session>_<stream>.tsv`); consumers subscribe by name (the recording, remote
   clients, LSL, shared memory, the Monitor at the stream's rate).
3. **Steps declare a window:** how far back they read (the past) and how far ahead (a lookahead),
   in ms; a step of one frame has both at zero. The step's declaration sets it (23.7, decision 4):
   `Declarations::reads_past(ms, note)` and `reads_ahead(ms, note)`, or `reads_past_setting(path,
   note)` and `reads_ahead_setting(path, note)` for one of its own settings, read at Start.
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
     none that uses `image` or `color` (the frames are gone by then).
   - **The sample is ready in stages** (3.10): published, then each step that reads ahead adds its
     outputs to the same block. A consumer that chose those outputs gets the sample once they're
     there (a listener, `Tracker::on_sample(callback, outputs)`; the recording; the analysis; the
     Monitor's traces); the others don't wait. *Not built:* shared memory, remote clients and LSL
     get each sample at publish, so those outputs reach them as not measured.
   - **The same live and reprocessed:** a lookahead is a delay, not a mode, so the numbers are the
     same but where a recording's samples stop. A step may also declare a longer lookahead used only
     when reprocessing, `reads_ahead_when_reprocessing(ms)` or
     `reads_ahead_when_reprocessing_setting(path)` (23.7, decision 3).
   - *Not built:* **steps that read a whole recording** (a two-pass filter, a refit over the
     session): only when reprocessing, refused live.

| Step | Past | Lookahead |
|---|---|---|
| The pupil, glints, gaze: one frame | 0 | 0 |
| The infrared eyelids ([24](#24-infrared-eyelids-the-first-step-that-reads-over-time)) | 2 s | 0 (24.8, decision 5) |
| The slip estimator (`head.slip`): each eye's steady center and the slip | 2 s (`window`) | 0 |
| Smoothing gaze, zero phase (`gaze.smooth`) | 20 ms (`window`) | the same |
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

**Everything brought to the frame sets:** rates are lost, retinal strips can't be held. **Every
stream equal, no clock that paces** (as LSL or ROS): the frame sets' latency and one row per frame
set would go. **The future only when reprocessing:** live and reprocessed would differ.

### 23.7 Questions (all decided)

1. **Analysis components:** a kind of their own, not steps with windows (the PI, 2026-11-16: "Keep
   them apart"): apart, a slow one never delays a frame, drops samples rather than stalling
   tracking, and they run again from a recording's samples alone.
2. **Lookaheads live:** as a declared delay (the PI, 2026-11-16: "Yes, as a delay").
3. **A window that depends on the circumstances** (the PI: "past and future depending on the
   circumstances"): if declared (the PI, 2026-11-16: "Yes, if declared"). A step may declare a
   longer lookahead used only when reprocessing (filling a blink's gap whole, which live would wait
   the longest blink for); the sidecar says which window each output was made with.
4. **Who sets a window:** the step's declaration, which may take the length from one of its own
   settings, read at Start (the PI, 2026-11-15: "The step declares it").
5. **The samples file and streams:** both (the PI, 2026-11-16: "Yes, both files"): a stream the
   pipeline reads is recorded whole in its own file, and the value each frame set read is in the
   samples file too. It answers 9.2's question 3.
6. **Streams for remote clients:** at their own rate, subscribed by name (the PI, 2026-11-16: "Yes,
   own rate"), in messages of their own ([ENGINE-SPEC 5](ENGINE-SPEC.md#5-the-interface-protocol));
   LSL gets an outlet per stream.

### 23.8 Built in this order

1. *Not built:* streams from sensor sources (9.2): their buffers, the recording, replay, the read at
   the frame set's time, with the Varjo headset's head and gaze.
2. **Built:** the window of the past, the infrared eyelids the first step on it (24.8, decision 4).
   Tests: `test_past.cpp`.
3. **Built:** lookaheads: the sample ready in stages, the delay along connections, the delay shown,
   and the first step that reads ahead, `gaze.smooth` in the `smoothing` plugin (off at first):
   each eye's gaze averaged over ±`window` ms (20), zero phase, as `smoothing/gaze`; cut short,
   both sides to the shorter one. *Not built:* interpolating sensors (it waits for step 1). Tests:
   `test_lookahead.cpp`, `plugins/smoothing/tests/test_smoothing.cpp`.
4. Analysis components as steps: not done; they stay a kind of their own (23.7, question 1).
5. *Not built:* steps that write streams, with the first retinal step.

## 24. Infrared eyelids: the first step that reads over time

`eyelids.edges`, a core eye step (`src/core/stages/stages_eyelids.cpp`, no settings), finds both lids
and the eye's corners on infrared cameras in every frame, through lashes and blinks. The PI: "any
way to do eyelids tracking in sub-ms timing?"; "but eyelashes complicate that a lot"; "it is also a
test of the [steps] that use a window of time."

### 24.1 Why

Blink kinematics and the eye's opening at 500 to 1000 Hz need a step well under 1 ms a frame and
view, on the lid through lashes and mascara: the webcam's (`iris.mediapipe`) takes milliseconds on
color faces, SAM (`iris.sam`) about 0.2 s a frame. And it's the first step to read its past through
the core's window (23.3).

### 24.2 What it gives

Per view:

- `oi/eyelids/opening` ([SPEC 10.5](SPEC.md#105-eyelids)): each lid's y at the pupil's column and
  the opening, px (closed, the gap the lashes leave); on an eye model, in degrees too (24.10).
- `oi/eyelids/landmarks`: **the lids' shape as three points each** (24.8, decision 1): the eye's two
  corners, shared (which is inner follows the eye and the rig's mirror), and the upper lid's highest
  point and the lower lid's lowest. The corners are where the lids' parabolas meet, held as their
  median over 2 s, since they're fixed on the head while one frame's estimate wanders; outside the
  image, they're extrapolated.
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
Only rows the camera sends count. The sizes were tuned on the sample videos with the iris's radius
taken as 2.4 pupil radii (72 px), 0.9 of its true radius there (80 px), and re-expressed in true
radii when the step took the iris's true size (2026-11-22, the PI: "yes"): the sample videos'
lids found as before (upper 100 and 98.2 %, lower 99.9 and 99.7 %); the rendered eyes' within
their run-to-run spread (upper 97.5 to 100 %, lower 92.5 to 100 %, against 100 % and 97.5 to
100 %). In true radii without re-expressing them, the rendered eyes' upper lid fell to 85 %.

1. **Lashes out first.** Lashes run roughly up and down, the margin side to side: a closing along
   each row (a maximum, then a minimum, 9 px, wider than a lash) keeps the margin; then the band is
   smoothed sideways (7 px).
2. **Candidates in each column,** up to six, none on the pupil's own circle: a **rise** past the
   iris's level plus 0.3 of the way to the skin's (a **fall** where the skin is darker than the
   iris); and a **dark valley** darker than the iris, since in infrared the upper margin is a thin
   dark line along the top of the iris, the lashes above it (the rise to the skin lands on the
   lashes' top, 24.6). The iris's and skin's levels are running means over about a second; the
   skin's is learned only from a band that shows skin: its brightest standing out beyond the iris's
   own brightest (the 95th percentile beside the pupil) at least as far as that stands above the
   iris, or its outer part (beyond 1.08 iris radii) darker than the iris. A band with little skin (a
   lid near the window's edge) otherwise lowered it toward the iris's texture (2026-11-21, the
   realistic profile's window: the upper lid found in 87.5 % of open eyes, 8 px off, against 100 %
   and 2.3 px). The lids must be in the picture (24.10's Open); the realistic profile's window shows
   both (320 × 300 from y 90; at 240 tall from y 150 it left the upper lid out, and the step
   reported one in 110 to 120 of 120 frames).
3. **What most columns agree on.** Triplets of candidates across the columns (enumerated, at most
   6000, so live and reprocessed agree) each propose a parabola, kept if it's an arch no tighter
   than a circle of 1.26 iris radii (the iris's edge is tighter). The count of columns with a
   candidate within 3 px decides, at least 6 of 16. Among the curves with 75 % of the best count,
   the **innermost** wins, since what lies outward of the margin is lid and lashes; last frame's lid
   breaks near-ties (4 px). Then least squares on the agreeing columns.
4. **Leaving last frame's lid needs support:** a move of more than 6 px needs at least as many
   agreeing columns as the best curve near last frame's lid.
5. **Through the corners:** once held, each lid is the parabola through them and its extreme.

Nothing is matched between frames: matching drifted about 10 px over a few seconds (24.6). Cost:
0.13 ms of CPU a frame and eye in the median, 0.22 ms at the 99th percentile, mostly the filtering.
**The lids must be in the picture:** a window cropped tight around the pupil leaves them out; a
camera turned 90° puts them along the rows, which cost little.

### 24.4 What it reads over time

- **Past:** `reads_past` 2 s (23.3): the last reliable pupil's center, the pupil's usual size (one
  much smaller is a lid over it), last frame's lids. Where the lids met isn't a measure, so the step
  keeps it itself, in a ring sized once; the levels are state of its own (SPEC 11.3).
- **Lookahead: none** (24.8, decision 5).
- **A seek** empties the window and resets the step: the corners are held again after 2 s.

### 24.5 Testing

The sample videos (24.6) as a regression test (`test_eyelids.cpp`: how often each lid is found, its
jitter and jumps; 24.9, 24.10); the rendered eyes' truth (`test_rendered_eyelids.cpp`, with lashes
and with `source.rendered.mascara`, 24.8 decision 6); the speed (hidden `[.timing]` tests). *Not
built:* rendered eyes at 1000 Hz through saccades and blinks, with the lid's speed; real recordings
against frames marked by hand; this step live against reprocessed, and after a seek.

### 24.6 Tried on the sample videos (2026-11-15)

A Python prototype of 24.3 on the old OpenIris's sample videos (`JorgeLeft.mp4`, `JorgeRight.mp4`:
40 s, 100 Hz, 320 × 240, infrared, eye movements in every direction and one blink), whose numbers
are the regression test's bar:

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

### 24.8 Decisions and questions

**Decisions** (the PI, 2026-11-15, and the test):

1. **The lids' shape:** the parabola's parameters as three useful points (the PI: "if you are
   fitting a parabola it should just be the parameters of the parabola. Maybe parameterized in a
   useful way as the 3 points … two canthi and highest point"): the two corners, shared, and each
   lid's highest or lowest point.
2. **What tracking matches:** nothing; the lid is found in every frame (the test answered, 24.3).
3. **How often it anchors again:** every frame (the same).
4. **The order:** the core's window of the past first, then this step on it (the PI: "Memory
   first").
5. **A lookahead when reprocessing:** not yet.
6. **Mascara:** thick, dark lashes as an option of the rendered eyes.

### 24.9 The free arches' numbers

Without an eye model, on the sample videos (3960 frames each): the upper lid found in 100 and
97.9 % of frames, the lower in 97.7 and 96.9 %; median frame-to-frame change 0.36 and 0.43 px; 17
and 10 moves over 10 px, the blink's included. Where it differs from the prototype by more than
5 px, the step is more often the one on the margin. On the rendered eyes (an iris 256 px across):
the upper lid 1.4 to 2.2 px from the truth, the lower 3 to 4 px, the upper 5 to 6 px with mascara;
the corners, extrapolated, wander 70 to 110 px from the truth (24.10).

### 24.10 The eyelids on the eye model: each lid on the globe, through the corners

The PI: "the eyelid tracking is not very good … I think it should be better locked to the eye
model"; "maybe instead of fitting a parabola we should fit whatever a projection of a circle on a
sphere makes". On an eye model each lid is held to a sphere around the eye and to the corners, one
number a frame, so a lash line or the iris's edge can win only if it fits them.

**When** (decision 3): only with an eye model a calibration fitted or a person placed
([8.8.1](#881-the-eye-model-placed-by-hand)), on the pupil or on the pupil-to-glint vector (in 3D
its center is the eye's either way); else the free arches. The step reads the model where the
globe is this frame, moved with the head and the slip
([8.12](#812-the-eyes-places-parallax-and-the-head) part 4), through the camera's lens
([8.5.3](#853-the-eye-model-in-3d-through-the-cameras-lens), `GlobeOf::eye_now`):
a point on the lid sphere shows where the camera's pinhole puts it, and a point in the image is
where the camera's ray through it meets the sphere first (`eye_sphere_point`).

**The geometry.** The lids' margins lie on a **lid sphere** around the center of rotation, a little
bigger than the globe (decision 2): through the cornea's apex (the eye model's shape, 13.5 mm
typical), or as far out as placed corners.
The eye's **corners** are two points on it, fixed on the head. Along a lid (decision 8) the azimuth
goes evenly from corner to corner, and the elevation rises from the corners' line toward its
**peak's**, m, as a quarter sine to a power, the lid's **fullness** (1 a sine, below 1 fuller near
the corners). The peak sits over where the eye points, by a fraction and an offset. m, seen from the
eye's center, is the lid's one number a frame: `upper_deg` and `lower_deg` (and `opening_deg`) of
`oi/eyelids/opening` (decision 4), unmeasured without an eye model; the other outputs as in 24.2.

**Per frame:** 24.3's steps 1, 2 and 4. Each candidate gives the lid through it at once; agreement
within 3 px, the innermost, the support rule; then the mean of the agreeing columns' m, each
weighted by how far a degree moves it. When too few agree, the free arch's point at the pupil's
column gives the lid. **0.10 ms** a frame and eye in the median, 0.16 ms at the 99th percentile.

**Each lid's form,** found over the first seconds: its fullness (0.3 to 1.2), how far its peak
follows the eye (0 to 1) and the peak's offset (within 15°), from 40 frames' free arches 50 ms
apart, by Nelder and Mead's simplex, one step a frame; 0.7, half-following, until then. Kept
through a seek; a new eye model starts again.

**The corners** (decisions 7 and 9): part of the eye model (`oi/model/eye`'s `lids`: each
corner's Fick angles, the sphere's radius, and `placed`, whether a person put them; every fit keeps
it with them). The degrees rest on them, so `oi/eyelids/opening` says which they are, *typical* or
*placed* (2026-11-22, the PI: "yes"). Every eye has the **typical corners** until a person
moves them (`typical_corners`): 55° either side of straight ahead, the inner one 2° below and the
outer one 3° above, on the sphere through the cornea's apex; the rendered eyes' directions, which are
typical (real eyes vary, more than the step can tell). Every fit keeps the model in effect's (their
sphere outside the eye's cornea). Moved in *Calibrate by hand* ([UI-SPEC 12](UI-SPEC.md#12-calibrate)):
two squares per eye that move with the globe, to drag where the lids meet, beyond the image too
(`calibration.placing` offers them where the model in effect, else the typical eye placed as the start
says, shows them; `calibration.place` takes them); each corner's direction where the camera's ray
through it meets the sphere, as the lids are drawn back. The step doesn't look for them.

**On the rendered eyes** (the model placed where the truth puts the globe, an iris 260 px across,
medians; their lids aren't exactly this shape):

| | Free arches | On the model, the typical corners | Corners placed at the truth |
|---|---|---|---|
| Inner corner, from the truth | 112 px, wandering | 6 px, fixed | 0 |
| Outer corner | 83 px, wandering | 6 px, fixed | 0 |
| Upper lid at the pupil's column | 1.6 px | 2.1 px | 2.4 px |
| Lower lid | 4.6 px | 3.8 px | 3.5 px |
| Each lid's elevation (upper, lower) | | +1.2°, −1.0° | +1.1°, −0.7° |

Through the camera's lens (2026-11-20). The typical corners are the rendered eyes' own directions,
so on them they're off only by the sphere (13.5 mm, the rendered lids' 13.8): this says the lids are
right through the corners, not how far a real eye's corners are from the typical ones. The corners
the step used to find itself were 0.1 to 0.3 iris diameters off, and with them the lid sphere went to
its bound (16 mm) and each lid's elevation 5 to 6° low.

**On the sample videos,** with eye models placed by Claude (decision 5: then the globe from the
glints, as *Calibrate by hand* starts, since 2026-11-21 fitted by the iris, 8.8.4; the corners by
eye), in `sample-videos/JorgeEyeModels.json` (made again by the hidden test `[.sample-eye-models]`;
measured with the globes from the glints): the upper lid found in 100 and 98.6 % of
frames, the lower in 100 and 99.8 %; median frame-to-frame change 0.21 and 0.30 px; 20 and 13 moves
over 10 px (the free arches: 24.9). The lower lids are straighter than they are when the eye looks
far aside (about 10 px off).

**Open:** a lid out of the picture (a window cut inside the iris) can be put on the iris's texture or
the pupil's edge: until skin has shown it isn't looked for, but once it has (the lid seen before,
or a reflection passing for skin), its level stands; telling a band that shows no skin from one
that does, frame by frame, wasn't robust (2026-11-21: three tries each lost real lids or let a
reflection through); the lower lid hugs the cornea's bulge under the pupil, which one arch between far corners
can't follow; how far real eyes' corners are from the typical ones (moved by hand); the lookahead
(24.8, decision 5).

**Decisions** (the PI, 2026-11-16):

1. **The corners:** both: found by the step, moved by hand if wrong (the PI: "Yes, both"); the
   search went with decision 9.
2. **The lid's surface:** one sphere a little bigger than the globe (the PI: "Yes, one sphere"), not
   the globe and the cornea's bulge (about 5 px on the sample videos, over the iris only).
3. **When:** only with an eye model that was fitted or placed, the free arches otherwise (the PI:
   "Yes, only then").
4. **Each lid's elevation in degrees,** and the opening, as new fields of `oi/eyelids/opening` (the
   PI: "Yes, add it").
5. **The sample videos' eye models:** placed by Claude from their frames, for the PI to check (the
   PI: "you place them").
6. **What looked worst:** the corners, guessed outside the picture (the PI: "The corners"); tested
   first.

Then, from building it (2026-11-16):

7. **Corners a video doesn't show:** placed by hand, beyond the image's edge (the PI: "Corners by
   hand"): the step's own search puts them where nobody can check them, differently from run to run.
8. **The lid's shape:** a fuller arch, its fullness fitted (the PI: "Fuller arch, fitted"): a real
   upper lid rises steeply from its corner and then flattens, and a circle through the corners
   couldn't follow it (the iris's top edge won for stretches of frames). Then, from the PI's look at
   the app ("something is wrong with the curvature" on the right eye): each lid's peak over where
   the eye points, as a lid drapes over the cornea, by an amount found once.

Then (the PI, 2026-11-20):

9. **The corners, typical until moved:** "Automatic placement of the corners was terrible the last
   time I tried. I think they should just go to a fixed place in the sphere for everyone. Then they
   can be adjusted. Part of the default eye model." The step's search for them goes (decision 1's
   "found by the step" with it); every eye model has them, the typical ones until a person moves
   them.
