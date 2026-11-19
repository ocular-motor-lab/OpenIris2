# OpenIris 2: plugin contracts

**Status:** draft, decisions from 2026-11-08. Items marked **[open]** still need a decision.
Reviewed against the code on 2026-11-15: where the code differs from the design, the section says
so (*as built*, *not built*); [SPEC 23](SPEC.md#23-open-questions) indexes the open questions.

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
7. [Analysis plugins](#7-analysis-plugins)
8. [Calibration (draft)](#8-calibration-draft)
9. [Frame sources](#9-frame-sources)
10. [What every plugin can declare](#10-what-every-plugin-can-declare)
11. [Defining and documenting](#11-defining-and-documenting)
12. [Prior art](#12-prior-art)
13. [Changes to the main specification](#13-changes-to-the-main-specification)
14. [Decisions](#14-decisions)
15. [Open questions](#15-open-questions)
16. [Learned models](#16-learned-models)
17. [Loading plugins](#17-loading-plugins)
18. [Steps and connections, not slots](#18-steps-and-connections-not-slots)
19. [Eyes, views and where steps run (draft)](#19-eyes-views-and-where-steps-run-draft)
20. [Gaze: each eye, both together, and vergence (draft)](#20-gaze-each-eye-both-together-and-vergence-draft)
21. [Turning plugins on and off](#21-turning-plugins-on-and-off)
22. [Plugins built outside OpenIris 2 (draft)](#22-plugins-built-outside-openiris-2-draft)
23. [Time: streams, and steps that read over time (draft)](#23-time-streams-and-steps-that-read-over-time-draft)
24. [Infrared eyelids: the first step that reads over time (draft)](#24-infrared-eyelids-the-first-step-that-reads-over-time-draft)

---

## 1. Goals

- **Simple cases stay simple.** One camera per eye and a pupil tracker must look and feel like
  that, to users and to plugin authors. Complex setups (a webcam that finds the face first,
  several cameras per eye) add pieces; they don't make the simple pieces harder.
- **Extending OpenIris 2 shouldn't mean editing the core.** A new stage (iris, torsion, DPI, an ML
  pupil detector, face detection) brings its own outputs, settings, overlay and traces.
- **Plugins depend on what, not on who.** Torsion needs an iris, from whichever stage provides it.
- **No work done twice, and nothing paid for that isn't used.** Images computed once are shared;
  debug images and overlays cost nothing unless someone looks at them.
- **Mistakes show up when a profile loads,** with a clear message, never in the middle of a
  recording.

## 2. One rule: inputs and outputs

**Every plugin declares its inputs and its outputs.** That is the whole contract between plugins;
the types below differ only in what they typically take and give.

| Type | Typical inputs | Typical outputs |
|---|---|---|
| **Frame source** | cameras, files | frames, **views** ([4](#4-views-and-scopes)), capabilities; measures for smart cameras |
| **Stage** | a view, all views of an eye, or the frame set ([4](#4-views-and-scopes)) | measures, images, views |
| **Analysis** | samples (both eyes) | measures, events |
| **Calibration** | measures, over a calibration period | **models** (calibration, eye model), and from them calibrated measures (gaze) |
| **Auxiliary sensor** | its own device | timestamped streams (head orientation, triggers): drafted as sources ([9.2](#92-sensors-are-sources-draft)), not built |

**As implemented:** a source's outputs follow from its cameras and what each sees
(`cameras.N.sees`): an eye camera gives `image`, a face camera `frame/face` (likewise
`frame/scene`, `frame/retina`), every camera `samples`, and a camera that gives color `color`,
kept only when a step uses it ([SPEC 8.1](SPEC.md#81-pixels-and-color)); the command
`source.describe` returns them.
A face stage gives `views` and, through the core, each eye's `image`. Their definitions are in
[docs/outputs/](../outputs/README.md).

**Fixed values are plugins too.** What a setup doesn't measure is given by a plugin from its
settings, declaring the same outputs: `iris.manual` (the iris's width typed in), and the view's
camera settings for an average eye's start ([8.8](#88-one-target-and-a-model-from-the-start)).

Every plugin registers itself with one `OI_PLUGIN` registration: built as a module that every
program loads when it starts, or compiled into the core with `OPENIRIS_BUILTIN_PLUGINS`
([17](#17-loading-plugins), [SPEC 12.4](SPEC.md#124-building-and-loading)).

**No loops.** Per-frame outputs flow **forward only** within a frame: whatever needs an output
comes after what produces it. Feedback (a 3D eye model that helps find the pupil, a torsion
reference image, a calibration) goes through **models**, which are fitted from past frames and
apply from the next frame on ([3.3](#33-models)). The pupil of frame 1000 can use an eye model
fitted from frames before it; it never waits for itself.

## 3. Outputs: measures, images, models, events

Everything a plugin produces is an **output**, declared once with a name. There are four kinds:
measures, images and models, which other plugins can read, and events, which only consumers
(recording, remote clients) receive ([3.9](#39-events)).

### 3.1 Measures

- **Numbers that are kept:** recorded, sent to remote clients, plotted, required by other plugins.
- A measure is a **named list of fields**, each a number with a name and units (for example `p4`:
  `x` px, `y` px, `intensity`), plus **fixed-length arrays** (for example the pupil's 32 radii).
  Each field becomes a column in the recording ([SPEC 15.3](SPEC.md#153-data-files)).
- Every measure has a **status** (`good`, `no_pupil`, `blink`, `held`… see
  [SPEC 10.7](SPEC.md#107-status-and-quality)) and, when the plugin can tell, a **quality** (0–1).
- **Every measure is available on every frame.** A stage that doesn't update a measure on some
  frames (because it runs at a lower rate, see [6.3](#63-rates-are-internal)) repeats its last
  value with the status **`held`** and the frame number it came from, so analysis can tell a
  repeated value from a new one. **As built:** `held` is a flag beside the status, written as the
  status `held` in the files; the frame it came from is kept in the sample but not recorded. *Not
  built:* no stage holds a value yet (a stage has no earlier sample to hold from); a stage that
  doesn't run on a frame leaves its outputs `not_measured`.

### 3.2 Images

- **Images produced by a stage for later stages in the same frame:** a blurred image, a mask,
  thresholded pixels, edges, an eye image cut out of a face. The first stage computes it, every
  later one reads the same image, so nothing is computed twice.
- They live **for one frame**, then they're dropped.
- An image output is produced **on every frame or not at all**. A stage that skips frames can
  publish measures but not images, so no stage ever reads an image that doesn't match the frame.
- **Recordable:** a profile can ask to record an image output (for example the mask) as its own
  video, next to the camera videos, for debugging.
- **Visible live** in a Debug tab of the interface ([UI-SPEC](UI-SPEC.md)).
- **Debug-only images:** a stage can declare an image as debug-only. It is computed only while
  someone is watching it in the Debug tab or recording it; the stage asks whether it's wanted and
  skips the work otherwise. **No cost when nobody looks.**
- *Not built:* stages don't publish images yet. The only images are the source's (`image`,
  `frame/face`…, `color`), which steps read; nothing records an image output, and there's no
  Debug tab ([15](#15-open-questions), question 7).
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

### 3.3 Models

- **Slow state, fitted from many frames:** a calibration, a 3D eye model, the torsion reference
  image, a subject's face model.
- Fitted **now and then**: during an explicit step (a calibration) or in the background while
  tracking.
- A new model **applies from the next frame on**, the same way as a settings change
  ([SPEC 13.4](SPEC.md#134-applying-and-logging-changes)): each frame reads the models in effect
  when it started. Models are versioned, every sample says which versions produced it, and a
  change is logged.
- **Any plugin can read the current model,** including plugins that come before its producer in
  the frame. This is how feedback works without loops.
- **A model is an output and an input, as a measure is** (the PI, 2026-11-18: *"it should be only
  inputs and outputs"*). The step that fits it provides it, and the steps that read it require it
  or can use it, with the same calls as for a measure (`provide`, `require`, `can_use`); the
  definition's `kind` says where it lives, not the step. A reader is connected to the step that
  fits it as any input is ([18.3](#183-connections)), from a step that runs later too: a model is
  fitted on frames before, as an input from earlier frames is. **One step in a profile fits each
  model**: two would replace each other's, so the load refuses it. A step reads and writes models
  only through its handles (`Models`); what it fits isn't also an input of its own. The one
  exception: `torsion.iris` completes the reference `torsion.reference` fits, adding the iris
  pattern, since only the stage sees the images ([8.5.1](#851-torsion-from-the-iris-pattern)).
- Models are **saved with the session** (and can be saved in a profile), so a session can be
  re-processed or re-calibrated offline with the same or a new model.
- **As built:** models have no versions, and samples don't say which models they used. A session
  keeps the models in effect when it started (the sidecar's `models`), each change as a `model`
  event, and every calibration run in its `calibrations/` ([8.7](#87-calibration-files)). Profiles
  hold no models (loading one starts uncalibrated). A step reads the live store's latest, not a
  snapshot taken at the frame's start; analysis plugins get none. A model isn't in the sample (no
  slot, no column). The core keeps the store by ID, so a model nothing in the profile fits still
  reaches a step that reads it while it's in effect (one fitted before the step was removed); the
  subject's iris width in effect is the core's, from every model made with one ([8.13](#813-the-iriss-true-width-set-by-hand-draft)).

### 3.4 IDs and names

- **Every output has a unique ID and a display name.** The **ID** is what code, profiles,
  recordings and the remote API use; it never changes. The **display name** is what people see in
  the app and the documentation; it can be reworded freely. The same holds for an output's fields,
  for settings and for plugins.
- **IDs are namespaced by type library,** as in ROS (`geometry_msgs/msg/Pose`): `oi/pupil/center`,
  `oi/glints`, `oi/iris/ellipse`, `oi/head/orientation` ship with OpenIris 2; `dpi/p4` belongs to a DPI library
  of definitions. The prefix names **where the definition lives, not who produces it**: any
  plugin may produce `dpi/p4`.
- **IDs describe the output, not the plugin.** Two stages that provide `oi/pupil/center` are
  interchangeable; torsion requires `oi/iris/ellipse`, not a particular iris stage.
- **An ID means one fixed list of fields.** Changing the fields of a published output means giving
  it a new ID, so a consumer never gets fields it doesn't expect. Each definition also has a
  **hash** of its fields, recorded with every session and compared when plugins load, which
  catches a definition changed without a new ID (as ROS 2 does). **As implemented:** the core's
  definitions register first, then each module's when it loads; the same ID with another hash
  refuses the module, naming both ([18.10](#1810-output-definitions-load-with-their-module)).
- **Any plugin can publish** a new output, and later plugins can require it. The core outputs
  ([3.6](#36-core-outputs)) follow the same rules.
- **Several steps may provide the same output** (two glint finders, two pupil finders compared);
  each input is connected to one of them ([18](#18-steps-and-connections-not-slots)).
- Recordings name, in the sidecar, the plugin and version that produced each output.

### 3.5 Small outputs: facets

**Outputs are small and specific.** The pupil isn't one output with many fields but several:
`oi/pupil/center`, `oi/pupil/size`, `oi/pupil/contour`, `oi/pupil/ellipse`. Each is a **facet** of
the pupil, with its own ID.

- **Consumers require exactly what they use.** Calibration requires `oi/pupil/center`; a legacy
  analysis requires `oi/pupil/ellipse`; nothing depends on parts it doesn't read.
- **Producers provide what they compute.** A fast centroid stage provides center, size and
  contour; an ML segmenter might provide only contour; an ellipse fitter provides ellipse. No
  stage fills fields it doesn't compute with NaNs.
- **Small outputs rarely change,** so "a changed definition gets a new ID" costs little: a center
  is a point, forever. Something new is a new facet (`oi/pupil/center_3d`), and nothing else
  changes.
- **Different stages may provide different facets of the same thing,** on the same frame (center
  from a centroid stage, contour from an ML segmenter). Each input reads a facet from one step
  ([18.3](#183-connections)), and the recording and the overlay say which stage produced each facet.
- **Each facet has its own status** (and quality): a frame can have a good center and a missing
  contour.
- **Derived facets come from explicit stages.** If a consumer requires a facet nobody produces
  (an ellipse, when only a contour exists), the profile must include a stage that makes it (an
  "ellipse fit" step, with its own settings); the load check suggests one (*not built:* it says
  that nothing provides the output, and suggests nothing). Turning
  one facet into another always involves choices (which points, which fit), so nothing is
  derived behind the user's back.

### 3.6 Core outputs

Some outputs are **core**: defined and maintained by OpenIris 2 itself, in the `oi/` library,
with stronger promises than other published outputs.

| | Core outputs (`oi/…`) | Other published outputs (`dpi/p4`…) |
|---|---|---|
| Defined by | OpenIris 2; changed only with a new version and a migration | their library's authors |
| Recording | standard columns, always present (NaN when not measured), the same in every session | extension columns, present when produced |
| Interface | built in: overlays, the Eyes tab, Monitor panels | from the plugin's declarations |
| Calibration and analysis | can rely on them | only plugins that require them |
| Old OpenIris data | converters map to them | — |

**As built:** the recording has no fixed core columns: an output has columns only when a step makes
it and the record list names it, core or not (decided 2026-11-08, [3.8](#38-consumers-recording-streams-remote-clients));
whether core columns should always be there is **[open]** ([SPEC 23.1](SPEC.md#231-in-this-specification),
question 9). The interface draws no output by itself: every overlay is the marks a step declares
([10](#10-what-every-plugin-can-declare)). No converter from the old OpenIris's data is built yet.

The core families and their facets (the field types are the geometry types of
[3.7](#37-geometry-types)):

| Family | Facets |
|---|---|
| `oi/pupil` | `center` (point), `size` (area, equivalent diameter), `contour` (radial), `ellipse` (ellipse) |
| `oi/glints` | `points` (a list of points, each with a size and optional labels: illuminator, Purkinje image) |
| `oi/eyelids` | `opening` (upper and lower lid at the pupil's column, opening), `profile` (profile), `landmarks` (points: eye corners, lid extremes) |
| `oi/iris` | `center` (point), `size` (diameter), `ellipse` (ellipse), `contour` (radial) |
| `oi/torsion` | `angle` (raw, image coordinates) |
| `oi/head` | `orientation`, `position` |
| `oi/gaze` | `eye_orientation` (quaternion, Fick angles), `direction` (vector), `screen_point` (point) |

The proposed definition of every core facet is in [docs/outputs/oi/](../outputs/README.md), one file per
facet; the gaze facets are drafts until calibration is designed.

**As built (2026-11-15),** the definitions there differ from this table: `oi/glints` is one output,
a list of glints (each with a position, a size, its light and its Purkinje image), not a `points`
facet; `oi/eyelids` has `outline` too; `oi/head` has `relative` (from a reference); `oi/gaze` has
`angles` (per eye), `conjugate_angles`, `vergence`, `conjugate_screen_point` and `reference`
([20](#20-gaze-each-eye-both-together-and-vergence-draft)); and there are `oi/pupil_approx`,
`oi/face`, `oi/eyes/embedding`, `oi/target` and the models (`oi/model/…`). No step yet gives the
eyelids' `profile` or `landmarks`, or the iris's `contour`.

### 3.7 Geometry types

Fields can have a **geometry type** instead of being plain numbers. Each type comes with a fixed
recorded form and a built-in drawing, so the interface can draw any output made of them, and the
recorder can store it, without code from the stage.

| Type | Examples | Recorded as | Drawn as |
|---|---|---|---|
| `point` | pupil center, a glint, an eye corner | `_x`, `_y` columns | a cross or a dot |
| `ellipse` | iris, a pupil ellipse | center, full axes, angle (5 columns) | an ellipse |
| `radial` (N angles) | pupil or iris contour | N radii around a center, NaN where unseen, in the shapes file | a contour with gaps |
| `profile` (N columns) | eyelid shape | N heights at fixed columns, NaN where unseen, in the shapes file | a curve with gaps |
| `polygon` (up to N points) | a contour from an ML segmenter | points and a count, in the shapes file | a closed line |

Plain field types complete the list: `number`, `label`, `vector3`, `quaternion`, `euler` (three
angles named by their axes, in a declared sequence such as Fick `ZYX`), `list` (up to
a maximum number of items, such as glints) and `vector` (up to N numbers: a network's embedding,
[16.3](#163-feature-outputs)). The full table is in [outputs/README.md](../outputs/README.md).

Small, fixed things go in the samples file as columns; shapes (and vectors) go in the shapes file
([SPEC 15.1](SPEC.md#151-session-folder)), so the samples file stays readable. A plugin's own
overlay ([10](#10-what-every-plugin-can-declare)) is then needed only for anything beyond its
outputs. **As built (2026-11-14):** nothing is drawn by its type alone; every overlay, the core
outputs' included, is the marks a step declares, which the types' drawings serve.

### 3.8 Consumers: recording, streams, remote clients

Anything that takes outputs without producing outputs for other plugins is a **consumer**: the
recording, a Lab Streaming Layer (LSL) outlet, a remote client's sample stream, the interface's
Monitor panels. **Consumers choose what they take from the same catalog of outputs, by the same
IDs**, the way a plugin declares its inputs ([2](#2-one-rule-inputs-and-outputs)). There is one
list of things that exist, and each consumer picks from it.

**The recording is a consumer.** The profile's `record` section lists output IDs, with wildcards:

```json
"record": {
  "outputs": ["oi/pupil/*", "oi/glints/*", "oi/head/*", "oi/eyelids/opening"],
  "images":  ["oi/pupil/mask"],
  "cameras": true
}
```

- **Where each kind goes:** small measure fields become columns of the samples file; geometry
  (contours, outlines) goes to the shapes file ([3.7](#37-geometry-types)); events go to the
  events file; image outputs go to their own video files, next to the camera videos; models go to
  the session's models file, with their versions ([3.3](#33-models)).
- **Default:** every measure the profile's plugins produce, and every camera. Images only when
  listed.
- **Core outputs are always columns** ([3.6](#36-core-outputs)), `NaN` when nothing produces them,
  so files from different setups have the same core columns. Listing a non-core output that no
  plugin in the profile produces is an error when the profile loads, as for a plugin's input
  ([5](#5-requirements-and-checks)). *Not as built* (the note below): no output has columns
  unless a step makes it, **[open]** ([SPEC 23.1](SPEC.md#231-in-this-specification), question 9);
  and a listed output nothing produces is left out without a message.
- **Recording an image turns it on.** A debug-only image ([3.2](#32-images)) is computed while it's
  recorded, as while someone watches it.
- **Always kept,** whatever the list: frame timing, events and commands, settings changes, the
  models in effect and the tagged samples of any calibration ([8.1](#81-collect-fit-apply)). Camera
  videos can be turned off (long sessions, high rates), with a warning that the session then can't
  be re-tracked offline.
- **As implemented (2026-11-08):** `record.outputs` in the profile (default `["*"]`), the command
  `recording.outputs`; each samples-file column belongs to an output (the sidecar says which), and
  only the columns of outputs on the list **and produced by the profile's plugins** are written
  (decided 2026-11-08: "only what's produced", rather than every core column as NaN). Columns of
  outputs left out are absent, not NaN: the sidecar lists the columns there are, and readers find
  them by name. Events, models and timing are always kept; the
  pupil outline follows `recording.shapes`; `images` and per-sink lists aren't there yet, and the
  camera videos are the setting `recording.raw_video`, not `record.cameras`. There's no models
  file: the sidecar keeps the models in effect at the start, the events file each change
  ([3.3](#33-models)).
  **Since 2026-11-09** the columns come from the layout's field table ([3.10](#310-at-run-time-the-sample)),
  named from the output IDs (`left_pupil_center_x`, `head_orientation_euler_z`, see
  [file-formats.md](../file-formats.md#samples-_samplestsv)); every recorded output has a status
  column, and a quality column when its definition says what its quality means; lists have as
  many items as their size setting; all geometry (contours, outlines) goes to the shapes file
  (version 2), which `recording.shapes` turns on.
- **Recording chooses what is kept, not what is computed.** The profile's plugins run whether or
  not their outputs are recorded; an output nobody consumes is computed and dropped. (Only
  debug-only images are skipped when nobody wants them.)

**Streams and remote clients** choose the same way: an LSL outlet or a remote subscription names
the output IDs it sends, each with its own list. The interface can show the catalog as a
checklist for each consumer. **Each consumer gets each sample as soon as every output it chose is
there:** when the sample is published, or when analysis has completed it if it chose an analysis
output ([3.10](#310-at-run-time-the-sample)).

### 3.9 Events

**Events record that something happened:** a saccade started, a blink ended, a calibration target
appeared. They differ from measures:

- **Sparse:** only when something happens, not once per frame.
- **Two times:** when it happened (a saccade's onset, dated back) and when it was decided (a few
  milliseconds later, once the detector was sure). The difference is the detection latency, which
  matters for gaze-contingent experiments. Both are recorded, with the frame numbers.
- **Defined like other outputs,** with an ID and fields in [docs/outputs](../outputs/README.md)
  (`oi/events/saccade_start`: eye, amplitude, peak speed). Spans are a start and an end event
  sharing an ID.

**Events are not inputs.** Plugins read measures, images and models; events go only to
consumers. When and why a plugin emits an event is up to the plugin. Anything another plugin
needs on every sample (for example "in a saccade") is an ordinary measure, published like any
other ([3.1](#31-measures)).

**Events go only to consumers** ([3.8](#38-consumers-recording-streams-remote-clients)): the events
file, remote clients (pushed live, for saccade-contingent stimuli), streams, and the interface
(marks on the Monitor traces). Events from the core (commands, settings changes, state changes),
from calibration procedures and from remote clients go to the same places.

**Every start gets an end.** A span cut short (the pupil lost during a saccade, a "blink" longer
than its maximum, tracking stopped or the samples jumped) still ends, with `ended` saying why
(`lost`, `too_long`, `interrupted`); an analysis plugin's `close_spans()` ends what's going on.

**As implemented (2026-11-09):** an event keeps its type and fields (`data`) all the way: the
events file (`happened_time`, `type`, `data` columns), remote clients (`happened`, `type`, `data`),
LSL markers (stamped when it happened) and the Monitor. Both times are on the host clock: a
saccade's start is dated back from the sample that decided it, by how long before it its onset
was on the camera's clock. *Not built:* event definitions in docs/outputs and an ID shared by a
span's start and end; a plugin declares its events by name (`emits`), their fields are free JSON
(`saccade_start`: `eye`, `onset_t`, `speed_deg_s`), and each has one frame number, the sample that
decided it.

### 3.10 At run time: the sample

While tracking, outputs are held in the **sample**: one frame's record of every output, laid out
when the profile loads from the definitions and the plugins' declarations. It replaces milestone 1's fixed
C++ structure (`Sample`, `EyeResult`), in which any plugin could write any field and every consumer
read fields by hand, so a declared contract and what the code did could drift apart unnoticed.

**One declaration.** Each plugin has one `declare()` that lists everything: its settings
([10](#10-what-every-plugin-can-declare)), the outputs it provides, the ones it requires or can
use, the models it reads or fits, the events it emits. That list **is** its contract: the load
check, the help and `plugins.describe` read it from the plugin itself, and nothing is registered
separately. Stages, analysis, calibration and sources declare the same way; they differ only in
when they run.

**Generated types.** The build turns each definition file ([11.1](#111-output-definitions)) into a
C++ struct, with a small C++ tool that CMake builds and runs (no other language needed), as ROS
does with its message files. A library of definitions outside OpenIris 2 (`dpi/…`) adds its folder
of JSON files to the build and gets its headers the same way. The JSON files stay the one source.

```cpp
// generated from docs/outputs/oi/pupil/center.json
struct PupilCenter {
  static constexpr const char* id = "oi/pupil/center";
  Point center;  // px
};

// a one-view stage
void declare(Declarations& d) override {
  threshold_ = d.setting(...);                 // settings, as before
  approx_ = d.require<PupilApproxCenter>();    // inputs
  glints_ = d.can_use<Glints>();
  center_ = d.provide<PupilCenter>();          // outputs
  size_ = d.provide<PupilSize>();
}
void process(ViewContext& v) override {
  const auto& a = v.get(approx_);              // a handle: no names, no lookups
  ...
  v.set(center_, {.center = {x, y}}, Status::Good, quality);
}
```

**The layout is fixed when the profile loads.** The core checks the declarations of the
profile's plugins ([5](#5-requirements-and-checks)) and lays out one block of memory per frame,
with a **slot** for each output instance:

- **How many instances** follows from where the output lives, which its definition states
  (`"scope"`): per **view** (raw measures in a camera's image coordinates: pupil, glints, iris,
  eyelids, raw torsion), per **eye** (gaze), or per **frame** set (head). A plugin writes the
  instances it's responsible for, whatever its own scope ([4.2](#42-scopes)): a face stage (frame
  set) writes the region of both views; a one-view pupil stage writes its view's pupil.
- **Each slot** holds a status, a quality, which plugin produced it and, for a `held` value, the
  frame it came from ([3.1](#31-measures)); then the output's fields.
- **Lists and shapes take the room their definition gives.** A size set by a setting (the
  glints' `max_count`, the contour's `angles`) also has a `capacity` in the definition: the most a
  sample has room for, and the size of the generated C++ type. The count says how many are in
  use. Such a setting can't change while recording, so a file's columns stay the same (*as
  built,* it can, `pipeline.glints.blob.max_count` is live; the recording fixes its columns when it
  starts).
- **Each frame starts empty:** every slot `not_measured`, its fields NaN.

**Handles.** At load, each declared input and output becomes a typed **handle**, a position in the
block. Plugins read and write only through handles: per frame there are no names to look up, no
locks and no allocation. **A plugin can write only the outputs it provides** (no handle, no
write), so the contract is enforced rather than documented. A "can use" input reads as absent
when nothing provides it.

**The load check** ([5](#5-requirements-and-checks)), from the declarations:

- every required input is connected to a step that produces it and runs before it, with no loop
  ([18.9](#189-the-check)); several steps may produce one output, and each input reads the one
  it's connected to;
- a definition whose ID means something else was refused already, when its module loaded
  ([3.4](#34-ids-and-names), [18.10](#1810-output-definitions-load-with-their-module)).

A profile that fails doesn't load, and the message names the output. **As built:** it loads with
its problems listed (each one an event), and tracking doesn't start until they're fixed.

**Pooled and shared.** Blocks come from a preallocated pool, like frames
([SPEC 7.2](SPEC.md#72-frame-pool)). Once published, a sample is read-only and **shared by
reference**: shared memory, the recorder, the interface and remote clients hold the same block,
and it goes back to the pool when the last one lets go (milestone 1 copied a 4 KB structure four or five
times per frame). When a stage says it held a value, the core copies it from the previous sample
(*not built:* only tests hold a value, [3.1](#31-measures)).

**Two moments.** A sample is ready twice:

1. **Published,** on the live thread, once the stages and calibration have filled it. The live
   path's latency is measured to this moment.
2. **Complete,** on the analysis thread, once the analysis plugins ([7](#7-analysis-plugins)) have
   added their outputs to the same block, in slots of their own that nothing reads before.

**Each consumer gets each sample at the earliest moment when every output it chose is there**
([3.8](#38-consumers-recording-streams-remote-clients)). A remote stream of pupil and gaze gets
frame 1000 when it's published; a stream that includes a velocity from an analysis plugin gets
frame 1000 when it's complete, everything in one piece. The recording writes complete samples.
Nobody waits for something it didn't ask for, and nobody has to join two streams. In real time, a
sample the analysis thread couldn't take (its queue was full) is completed at once with its
analysis outputs `skipped`, so no consumer waits for it forever.

*Not built:* the second moment. An analysis plugin gets the sample read-only and gives only events,
so every consumer gets the sample when it's published (the recorder too, before analysis runs), and
a sample the full queue can't take is dropped from analysis and counted. The layout has the room
for analysis outputs, unused.

*As built (2026-11-17), the stages of steps that read ahead* ([23.8](#238-built-in-this-order),
step 3): between the two moments, each step that reads ahead adds its outputs to the same block, in
slots of its own, and marks the sample (`SampleBlock::ahead_done`, a bit per step). A consumer that
reads those outputs gets the sample once their bits are set (the recording when it records them,
the analysis when a plugin reads them, the Monitor's traces, a listener that names them); the
others get it when it's published. A reader that gets it earlier sees them as not there
(`read_number`, `read<T>`, the samples table: not measured), never half written. A sample the full
queue of those steps can't take (real time) is dropped and counted (`ahead_dropped`): it never gets
their outputs, nor reaches what waits for them.

**Consumers read through the layout.** The layout carries a **field table**: every output
instance's fields with name, type, units and position. Every consumer works from it: one column
writer for the samples file (column names and the sidecar's descriptions from the definitions),
one JSON encoder for remote clients, the LSL channels, and shared memory, whose header carries the
table so a reader in Python or MATLAB finds fields by name. **A new output reaches every consumer
without code in any of them.** The interface reads the core outputs through typed handles
(overlays, Monitor panels) and anything else through the field table and the geometry types
([3.7](#37-geometry-types)).

**Outside the block:** models stay in the model store ([3.3](#33-models)), read through handles,
with each sample recording the versions it used; events go through their own channel
([3.9](#39-events)), with their fields and both times, declared like outputs and emitted through
handles; image outputs ([3.2](#32-images)), when they come, are frames from the frame pool that
the sample refers to. (*As built,* models are read by ID and unversioned, [3.3](#33-models);
events are declared by name, [3.9](#39-events).)

**Moving from milestone 1.** One step at a time, each checked by a test that processing a fixed recording
of synthetic eyes gives the same samples file and analysis events (`tests/test_golden.cpp`,
expected files in `tests/data/golden/`):

1. **Done (2026-11-08):** the generator (`src/core/gen/outputs_gen.cpp`, run by CMake into
   `openiris/outputs.hpp`), the geometry types (`openiris/output_types.hpp`), and the store
   (`openiris/output_store.hpp`): catalog, declarations and handles, layout with the load check,
   blocks, pool and field table; and the golden test. Nothing in the engine uses them yet.
2. **Done (2026-11-08):** every plugin declares itself in `declare()` (descriptions, settings,
   outputs, inputs, models, events, procedures) and works through handles: stages on a
   `ViewContext`, frame-set stages and calibration's `apply()` on the frame's block, analysis
   plugins and calibration fits on blocks too (the analysis queue shares the live path's blocks;
   a procedure keeps copies). The tracker declares every plugin in the order they run (one
   declaration for a stage's two per-view instances) and builds the layout whenever the plugins
   change; problems are listed (`plugin_problems()`, an event each) rather than refused, so the
   interface can change one step at a time, and **tracking doesn't start until they're fixed**.
   The registered contracts are gone: `plugins.describe` and the help read the declarations, and
   the recorder's "produced" list comes from them. `v1_bridge.cpp` fills milestone 1's `Sample` from the
   block for the consumers. Ported in one change rather than one plugin at a time (the
   interfaces change together; one at a time needed a bridge both ways), checked by the golden
   test. New definitions for what milestone 1 had and the files didn't: `oi/pupil_approx/size`,
   `oi/eyelids/outline`, `oi/face/detection` (draft). A frame-set stage no longer writes the eyes'
   statuses: without a face, the iris stage says so itself (it can use `oi/face/detection`).
3. The consumers, ported to the field table:
   - **done (2026-11-09): the recorder.** `SampleTable` makes the samples file's columns and the
     shapes from the layout, the record list and the settings; the recorder holds the live path's
     samples (shared; the pool has room for its queue) instead of copies, and offline it waits
     for room instead of dropping rows. The golden test was checked column by column through a
     map of old to new names (no value differed) before its expected file was rewritten. It
     still gets each sample when it's published: no analysis plugin provides outputs yet, so
     "complete" changes nothing until one does;
   - **done (2026-11-09): remote clients, shared memory and LSL.** A sample is one flat JSON
     object keyed like the samples file's columns (`SampleTable::json`); `remote.subscribe` and
     `remote.udp` take `outputs`; without it, the default stream outputs (`oi/pupil/center`,
     `oi/pupil/size`, `oi/gaze/angles`, `oi/head/orientation`). UDP datagrams are written on the
     live thread into a reused buffer (no allocation after a run's first sample); TCP clients'
     JSON is written on the io thread from the shared sample. Shared memory is version 2,
     self-describing (field names in the header, records of float64, a `generation` that changes
     with the fields); the C header, the Python client and the LSL bridge (a channel per field)
     follow (the shared memory's outputs are the default set: choosing them isn't a setting yet).
     The legacy text protocol reads the shared samples too. The tracker's `on_sample_block()`
     gives listeners the sample itself;
   - **done (2026-11-09): the interface and the traces.** The interface reads the latest
     sample block through the core outputs' types (pupil, contour, glints, iris, eyelid outline,
     face, each eye's view) for its overlays, eye images and readouts; the Monitor's trace points
     are made from the blocks. Checked on the sample videos (Eyes, Cameras, Monitor); the webcam
     drawing (face outline, resampled eye images) not yet, without a camera here.
4. **Done (2026-11-09): milestone 1's structure and the bridge removed.** `Sample`, `EyeResult`,
   `EyeView`, `GazeMeasure`, `FaceMeasure` and `v1_bridge` are gone; `Tracker::latest_sample()`
   and `on_sample()` give the shared sample (`SampleRef`); the latency test, the bench and webcam
   tools and the tests read it through the outputs' types (`read<out::PupilCenter>(Eye::Left)`).
   What stays in `measures.hpp` are the statuses and what the built-in algorithms return inside
   their plugins (`PupilMeasure`, `GlintsMeasure`, the face engine's `IrisMeasure`,
   `EyelidsMeasure`, `HeadMeasure`), not how plugins share data. **The move is complete**: every
   plugin and every consumer works through the output store.

## 4. Views and scopes

### 4.1 Views

What the eye pipeline processes is a **view: one eye as seen by one camera.**

| Setup | Views |
|---|---|
| One camera per eye (the usual) | 2: left eye in camera 0, right eye in camera 1 |
| One camera seeing both eyes (webcam, wide camera) | 2, both from camera 0 |
| Two cameras per eye (3D) | 4: each eye in each camera |
| Latency test | 2 "pupils" on a screen, one camera |

- A view's region (ROI) is **four corners in the camera image**, in a fixed order: the top-left,
  top-right, bottom-right and bottom-left of the view's image. Corners are on the outer pixel
  edges, so an n x n image maps exactly onto them. The order gives the orientation; any
  quadrilateral is allowed (rotated, scaled, skewed or in perspective). Recorded per frame as a
  `polygon` ([3.7](#37-geometry-types)) (*as built,* as eight columns, `left_view_x0` …
  `left_view_y3`, when a step gives the views).
- When the corners are an upright rectangle, the view's image is **that rectangle of the camera
  frame** (no copy).
- Otherwise a stage that needs pixels **resamples** the quadrilateral at the resolution it wants
  (64 x 64 for MediaPipe's iris network), and may flip it if its model needs that (the iris
  network sees right eyes mirrored). The resolution and the flip belong to that stage, not to
  whoever defined the corners. Measures are mapped back to camera coordinates through the same
  transform.
- Example, the webcam: a face stage (frame set) outputs only the four corners of each eye's ROI,
  level with the eye corners; an eye stage (per view) finds the iris and eyelids inside it.
  Either can be replaced on its own. (*As built,* the corners come from a frame-set step of their
  own, `eyes.mediapipe`, after the face, `face.mediapipe`; the eye stage is `iris.mediapipe`.)
- **Who defines the views:** the frame source (its fixed eye mapping), the profile's settings
  (`eyes.layout`), or a **frame-set stage** that finds the eyes on every frame (face detection).
  The last one wins. (*As built,* there's no `eyes.layout`: what each camera sees,
  `cameras.N.sees`, and each eye's region, `eyes.left.x` …, set the views a step doesn't give.)
- Raw measures exist **per view**, in that camera's image coordinates. With one camera per eye
  there is one view per eye, and the columns are simply the eye's columns
  ([SPEC 15.3](SPEC.md#153-data-files)). **[open]** column names with several views per eye (as
  built, numbered after the eye: `left_2_pupil_center_x`; [15](#15-open-questions), question 3).

### 4.2 Scopes

**Proposed (draft):** each step is about one thing (the frame set, a camera, an eye or a view)
and runs once for each; any number of cameras per eye; the order from the connections, with no
fixed places ([19](#19-eyes-views-and-where-steps-run-draft)).

**One kind of stage, which says how much it wants to see:** its scope is its input.

| Scope | Called | Examples |
|---|---|---|
| **One view** (default) | once per view, by the core | pupil, glints, iris, torsion: every simple stage |
| **All views of an eye** | once per eye, with all its views | finding the pupil jointly in several cameras using their known 3D geometry |
| **Frame set** | once per frame set, before the views | face detection and landmarks, finding the eyes in a wide image, head pose, scene camera, retinal registration |

```
frame set ──► frame-set steps ──► views ──► eye steps, for example pupil approx → glints → pupil
              (may define views)             (each a one-view or an all-views stage)
                                                          │
                                                          ▼
                                             calibration (models → gaze), analysis (both eyes)
```

Within each list a step runs after the steps it reads, otherwise in the profile's order
([18.4](#184-the-order-steps-run-in)).

- **One-view stages are written once and work everywhere.** In a four-camera rig a one-view pupil
  stage simply runs four times; its author never thinks about cameras.
- **Joint processing is opt-in, per step.** A desktop profile's pupil step is `pupil.centroid`
  (one view); a 3D rig profile's can be a joint `pupil.multiview` (all views of an eye). What
  comes after reads the same `oi/pupil/…` outputs either way. A joint stage writes the per-view
  outputs, plus any combined ones (a 3D pupil center).
- **Frame-set steps** run first, each requirement checked against the steps before it.
- **Both eyes together** (vergence, binocular filters) is analysis ([7](#7-analysis-plugins)) or
  calibration, not a stage.

**As built:** two scopes, one view (`Stage`) and the frame set (`FrameSetStage`). The scope *all
views of an eye*, and so a joint step such as `pupil.multiview`, isn't built
([19.7](#197-not-in-this-draft-open)).

## 5. Requirements and checks

- Each plugin declares the outputs it **requires** (and optionally the ones it **can use** if
  present), the models it reads, and the source **capabilities** it needs
  ([SPEC 12.2](SPEC.md#122-capabilities)).
- A model is read as any input ([3.3](#33-models)): required, or used when there when the step
  works without it (`pupil.centroid` takes the largest pupil from the eye model's pixel size, else
  from the settings'; torsion without its reference says it isn't measured). What makes a model
  different is how the core keeps it (fitted rarely, saved with when and how, the last one read),
  not how a step reads it.
- Requirements name outputs, models and capabilities, **never another plugin**.
- When a profile loads or the pipeline changes, OpenIris 2 checks that every required input is
  connected to a step that produces it and runs **earlier** (a frame-set step before an eye step,
  a step the order puts before it), and that no connections make a loop
  ([18.9](#189-the-check)), with a clear message, for example: *"torsion.iris_pattern needs
  oi/iris/ellipse: no plugin in the profile provides it"*. A model requirement is met if a step in
  the profile fits that model; two steps fitting one model are refused.
- The interface offers only the plugins whose requirements are met, and shows why the others
  aren't. The remote API applies the same check.
- **As built:** the outputs and the models are checked, with the messages above. *Not built:* a
  plugin can't require a source capability.

## 6. Stages

### 6.1 What a stage is

- A stage has a **scope** ([4.2](#42-scopes)): one view (default), all views of an eye, or the
  frame set. Each stage in use is a **step** of the profile ([SPEC 11.1](SPEC.md#111-steps)):
  frame-set steps run before the eye steps, and a step after the steps it reads
  ([18.4](#184-the-order-steps-run-in)).
- One instance per view (or per eye, or one for the frame set), so it may keep state across
  frames: on the live path, frames arrive in order.
- Per frame it receives its input (the view's image, the eye's views, or the frame set), the
  settings snapshot and models for that frame, and the outputs of earlier stages; it writes its
  own outputs.
- **`reset()`** forgets any state: called when tracking starts, after a seek, and when a recording
  is re-processed. **As implemented (2026-11-09):** the live path notices jumps (a seek or a step
  anywhere but the next frame, a position or frame number going back: a file looping, a camera
  numbering again; not frames it skipped) and resets the frame-set and eye stages before the
  sample; the sample says so (`SampleInfo::discontinuity`), and the analysis plugins end their
  spans and reset when it reaches them.

### 6.2 A stage declares

| Item | Example: pupil stage | Example: webcam face stage |
|---|---|---|
| Name, scope | `pupil.centroid`, one view | `face.mediapipe`, frame set |
| Pixels | luminance (any camera) | color, or luminance on a monochrome camera ([SPEC 8.1](SPEC.md#81-pixels-and-color)): `uses("color", …, false)`; `true` when it can't work without |
| Requires / can use | requires `oi/pupil_approx/center`; can use `oi/glints`, `mask` | requires a frame with role `eye` or `face` |
| Outputs | `oi/pupil/center`, `oi/pupil/size`, `oi/pupil/contour` (32 angles); debug image `pupil.threshold` | `oi/face/landmarks`, `oi/head/orientation`; the two **views** (each eye's region as four corners, [4.1](#41-views)) |
| Settings | threshold, softness, min area, max radius (subject, per eye) | detection confidence, eye image size |
| Overlay | the pupil contour, unseen angles, the center | the face box, landmarks |
| Traces | horizontal, vertical, pupil size | head yaw, pitch, roll |

**As built (2026-11-15),** the example has moved on: `pupil.centroid` *can use*
`oi/pupil_approx/center` (without it, it makes its own first pass), reads no glints or mask, and
has no debug image (3.2). The webcam's face step gives the face's detection and landmarks and the
head's orientation and position (settings: the minimum score and the field of view); the views
come from a step of their own, `eyes.mediapipe`, and the eye image's size is `iris.mediapipe`'s.
Overlays are declared marks ([10](#10-what-every-plugin-can-declare)); a step declares no traces.

### 6.3 Rates are internal

The core doesn't schedule stages at different rates. A stage that is too slow for every frame (a
torsion or ML stage, face detection on a large frame) decides by itself when to work, and on the
other frames repeats its measures with the status `held` ([3.1](#31-measures)). Offline, a stage
can choose to work on every frame. Every measure is therefore available on every frame, and the
core stays simple. (*As built,* every stage runs on every frame; none holds, 3.1. A slow step makes
the live path skip frame sets, counted, [16.1](#161-running-networks).)

## 7. Analysis plugins

- Work on **samples** (both eyes, all measures), never on images.
- Produce **measures** (velocity, filtered position…) and **events** (saccade start and end,
  blinks…), published by name like stage outputs. Later plugins read measures, not events
  ([3.9](#39-events)).
- Run on their own thread, after the sample is published, so a slow one never delays a frame.
  Their measures join **the same sample** a moment later, which is then **complete**; consumers
  that chose them get the sample then, the others don't wait
  ([3.10](#310-at-run-time-the-sample)).
- Declare whether they're **causal** (only past samples, so they can run live) or need future
  samples (offline only), as in [SPEC 12.5](SPEC.md#125-analysis-plugins).
- One analysis plugin can require another's outputs (a saccade detector requiring `velocity`, a
  fixation detector requiring a saccade detector's measures).
  **They run in the order the profile lists them**; loading fails if a plugin requires an output
  of one listed after it. No hidden ordering. (*As built,* as every list since
  [18.4](#184-the-order-steps-run-in): a step after the steps it reads, otherwise in the profile's
  order.)
- `reset()` as for stages; re-runnable offline on any recording with different settings.
- **As built:** analysis plugins give events only: they get the sample read-only, so their
  measures (velocity, a filtered position) aren't built, nor the complete sample
  ([3.10](#310-at-run-time-the-sample)). `causal()` exists, but one that isn't causal is refused
  live and when reprocessing alike; none needs the future yet.

**Saccades read gaze** (decided 2026-11-11, the PI; built the same day): `saccades.velocity` (the
`events` plugin) requires **the gaze of both eyes together** (`oi/gaze/conjugate_angles`, [20](#20-gaze-each-eye-both-together-and-vergence-draft)),
always, not the pupil's center in pixels nor each eye's gaze (the PI: "saccades should always use
the binocular gaze"). Its threshold is in deg/s and its amplitudes and peak speeds in degrees, and
its events are for both eyes, not per eye. Every gaze calibration gives that gaze (the 3D eye model
and the per-eye regressions from their two eyes, or the one measured; the webcam network directly),
from one target on ([8.8](#88-one-target-and-a-model-from-the-start)); until then there are no
saccades. So the SaccadeJS profile gets saccades too (it names `saccades.velocity` alone: it has no
pupil for blinks), and the latency test, with no gaze calibration, names no analysis. **The
threshold is 30°/s by default** (the PI), the common value for real eyes; the synthetic eyes' smooth
movement reaches about 70°/s, so their tests set 100°/s. Events carry `"eye": "both"`,
`amplitude_deg`, `speed_deg_s` and `peak_speed_deg_s`. The golden recording has an eye model in
effect, so it keeps a saccade.

## 8. Calibration (draft)

**Status:** draft from the 2026-11-08 discussion; most of it is built (checked 2026-11-15).
Built (`calibration.hpp`): calibration plugins with procedures and an every-sample `apply()`, the
model store, the commands `calibration.list/set/start/stop/status/files/load/refit` and
`models.list/reset`, calibration files ([8.7](#87-calibration-files)), the eye model, and models
read by tracking stages (torsion reads the eye model and its reference). The calibrations: in the
core `gaze.eye_model` (also placed by hand, [8.8.1](#881-the-eye-model-placed-by-hand-draft)),
`gaze.pupil`, `head.pose` and `torsion.reference`; `gaze.dpi` (the
`dpi` plugin), `gaze.embedding` (`webcam`) and `gaze.iris` (`sam`, [16.6](#166-a-segmentation-network-for-videos-draft)).
*Not built:* presenters other than the app's window (8.3), validation
([UI-SPEC 11](UI-SPEC.md#11-open-questions)), blended calibrations and fit steps shared between
plugins (8.1, 8.4), and from the basic sets ([8.5](#85-the-basic-sets)) the head pose box,
`oi/model/viewing` and the screen projection. Details are still open ([15](#15-open-questions)).

**As implemented:** a procedure runs alongside Tracking or Recording (a calibration is usually
recorded), not as a `Calibrating` state; the core moves through the targets (settle, then
collect) on the analysis thread, tells the source (`show_target`: synthetic eyes look at it), and
emits an event per target, so a stimulus program can follow. The plugin's `apply()` runs on the
live thread after the eye pipelines; calibrated gaze goes to `oi/gaze/angles` and the outputs of
both eyes ([20](#20-gaze-each-eye-both-together-and-vergence-draft)).

Calibration follows the same rule as every other plugin: it declares inputs and outputs, and the
interface is optional. Its inputs are measures from the stages; its outputs are **models**
([3.3](#33-models)). Stages may themselves require models (a pupil stage using the 3D eye
model), and read them as fitted up to the previous frame, so there are no loops.

### 8.1 Collect, fit, apply

A calibration is a procedure that runs now and then, not on every frame:

1. **Collect.** For a period, samples are **tagged** with what is known about them: "looking at
   the target at (+10°, 0°)", or "straight ahead, head at rest". The tagged samples are saved
   with the calibration, recording or not, so any calibration can be fitted again offline
   ([8.7](#87-calibration-files)).
2. **Fit.** One or more **fit steps** turn tagged samples into models. Two common kinds:
   - **Reference (zero):** averages a stretch where the truth is "zero": the head reference, the
     eye's primary position, the torsion reference image. It's a fit with one target, whose model
     is an offset.
   - **Model fit:** regression over several targets (measures to gaze), or geometry over many
     frames (a 3D eye model from pupil ellipses).
3. **Apply.** A stage at the end of the pipeline, on every frame, cheap: raw measures plus the
   current models give calibrated measures (`oi/gaze/*`, head angles relative to the reference).

**Blended** calibrations are several fit steps run on one collection: a 9-point calibration whose
center target sets the zero while all nine fit the gaze mapping. Fit steps can build on each
other's models (eye model → kappa → gaze). Each step declares the tagged samples and models it
reads and the models it writes, and the steps run in that dependency order. "Reset head
reference" is the smallest calibration: half a second of collection and one reference step.
*Not built:* one calibration plugin holds its procedures, its fit and its `apply()`, and fits its
own models; there are no fit steps shared between plugins, so no blended calibrations. (A grid's
target nearest the center doesn't set a separate zero.)

### 8.2 Models are small and separate

Each model is a named output with fields, like a measure, but slow: its own ID, version and
**source** (default, fitted, typed in, or loaded from a file). Splitting by meaning lets each
part be replaced on its own. Proposed models:

| Model | Contents | Typically from |
|---|---|---|
| `oi/model/eye` | per eye: globe center and radius, cornea center offset and radius, kappa (optical to visual axis), primary position | population defaults; the 1-point procedure sets the primary position, the N-point one fits the rest |
| `oi/model/gaze_correction` | per eye: a polynomial in gaze angles, fitted on the eye model's residuals | the N-point procedure |
| `oi/model/head_reference` | the head's rest posture (the zero of its orientation) | a "look straight" period, optional |
| `oi/model/torsion_reference` | per eye: the iris pattern at zero torsion | a "look straight" period |
| `oi/model/viewing` | what the subject looks at: nothing known, a screen, a head-fixed display (VR) or a scene camera, and its geometry | settings, or a remote client |

(Kappa was a model of its own in the first draft; it's part of the eye model now, which is fitted
as a whole. The draft `oi/model/display` became `oi/model/viewing`, since there may be no display.)

Granular parameters start from defaults (a population cornea radius) and are replaced only when
a fit step estimates them.

**As built (2026-11-15):** a model has an ID, its `source` (`fitted` or `loaded`; an average eye's
map is `fitted` with `default`), who made it (`by`), when, its values and its quality; no version
([3.3](#33-models)). The models: `oi/model/eye`, `gaze_correction`, `head_reference`,
`torsion_reference`, `gaze_pupil` and `gaze_embedding` in the core's library, `dpi/model/gaze` and
`sam/model/gaze_iris` in the plugins'. `oi/model/camera` is the rig ([8.9](#89-the-camera-calibration)),
given from settings, not kept in the store. `oi/model/viewing` doesn't exist: the screen is the
settings `calibration.display.*`.

### 8.3 Targets and presenters

Most calibrations are **behavioral, with N targets**. The **protocol** (which targets, in what
order, how long, and when a target is accepted, for example a stable fixation for X ms) is
separate from the **presenter** that shows them:

- **The tracking computer:** a full-screen OpenIris window on a chosen monitor of the computer the
  engine runs on, shown by the interface running there.
- **A remote interface:** the same window, on the computer of an OpenIris interface connected over
  the remote API ([ENGINE-SPEC 5.11](ENGINE-SPEC.md#511-calibration-targets-three-places)). It
  says when each target appeared, in the engine's time.
- **A separate program** (a stimulus program) shows the targets. Either OpenIris leads ("show
  target k at (x, y)", the client replies when it's on screen, so the tags have the right
  timing) or the client leads and tells OpenIris "target at (x, y) now". The client also reports
  its display geometry (`oi/model/viewing`).
- **None:** for references only ("look straight ahead", or a button press).

**As built (2026-11-15):** the app's own window, full screen on `calibration.display.monitor`, with
its own engine or connected to one elsewhere; the engine times each target itself, and nothing
comes back from the window. A stimulus program can follow `calibration.status` and the target
events. A target is accepted after a fixed time, settling then collecting, not on a stable
fixation. *Not built:* presenters registering, a reply when a target is on screen, targets the
client leads, a client's display geometry, and *None* (every procedure shows a target, the
references' too). The messages are question 1 of [15](#15-open-questions).

**Where a target is drawn** (a fix, 2026-11-16): a target is the Fick angles of the line of sight to
it, as gaze is ([SPEC 9.3](SPEC.md#93-rotations)). On a flat screen square to straight ahead, at the
viewing distance d, it's drawn where that line meets the screen: x = d·tan H, y = d·tan V / cos H
(`fick_to_screen`, `calibration.hpp`). So a target toward a corner sits a little higher or lower
than one straight above or below (5.7 mm at (15°, 15°) and 600 mm), and the corners leave the screen
first. The regressions' screen point and the gaze shown on the calibration screen use the same.
Until then the window drew y = d·tan V, and so did the regressions' screen point, while the eye
model read the targets as Fick: the eye model was fitted to directions about 0.5° off at the
corners of a ±15° grid, 1.1° at ±20°. The PI kept Fick over angles symmetric in horizontal and
vertical: "sometimes there is no screen … I think fick is easier to document".

### 8.4 Plugin roles

| Role | Inputs | Outputs |
|---|---|---|
| **Protocol** | the presenter, accepted-fixation measures | tagged samples |
| **Fit step** | tagged samples, models | models |
| **Apply stage** | measures, models | calibrated measures |

All of it runs through commands, so the Calibrate tab, a remote stimulus program and offline
re-fitting are equal clients. While a calibration collects, the tracker is in the `Calibrating`
state ([SPEC 7.4](SPEC.md#74-state-machine)). (*As built,* it stays in Tracking or Recording: no
procedure enters `Calibrating`, 8; and one plugin has all three roles, 8.1.)

### 8.5 The basic sets

**Status:** agreed 2026-11-09. Built (checked 2026-11-15): the eye model, torsion, the first
pass and the pupil, the glints, `iris.manual`, the webcam's face, eye regions and
iris (`face.mediapipe`, `eyes.mediapipe`, `iris.mediapipe`, the `webcam` plugin), and a pupil
ellipse (`pupil.centroid`'s, from its area's moments; it was `pupil.hull`'s, the `dpi` plugin's,
until 2026-11-17). *Not built:* the head pose box and
`oi/head/camera_pose`, `oi/model/viewing`, the screen projection, a scene camera, and following a
headset's slippage. Three sets of plugins
cover most labs: **infrared, head fixed**, **webcam** (MediaPipe) and **head-mounted and VR**.
They differ in how they find the eye and the head and in what the subject looks at, and share
the eye model:

| Step | Infrared, head fixed | Webcam | Head-mounted and VR |
|---|---|---|---|
| Frame set | — | `face.mediapipe`: the face, its landmarks, the eyes' views, and the head's pose relative to the camera | — (later, on a scene camera's frames: markers for calibration) |
| Eye: first pass | `pupil.centroid.approx` | — | `pupil.centroid.approx` |
| Eye: glints | `glints.blob` (optional) | — | `glints.blob` (a headset's ring of lights: recommended, it follows slippage) |
| Eye: pupil | `pupil.centroid` | `iris.mediapipe` (iris as pupil, eye corners) | `pupil.centroid`, and the pupil's ellipse (seen at an angle; no stage gives it yet) |
| Eye: iris size | `iris.manual` (optional): typed in, for the pixel size at the eye | from the iris it finds (not yet) | `iris.manual` (optional) |
| Eye: torsion | `torsion.iris`, its reference from `torsion.reference` | — (the image is too small) | `torsion.iris` |
| Head pose | `head.fixed`: the rig's, where the calibration found the head (8.12 part 4, decision 17; first removed, then brought back as this) | the head pose box, from the face's camera-relative pose | none needed (the cameras move with the head); from the headset or an IMU when wanted |
| Eye model | the eye model: apply every frame; 1-point and N-point procedures | same | same, following slippage |
| Where gaze lands | the screen projection, when there is a screen | same | the head-fixed display's projection (VR), the scene camera's (head-mounted), or none |

**The head pose box** gives calibrated head pose in 3D: `oi/head/orientation` and
`oi/head/position` in the world frame, which, when there is a screen, is tied to it (axes like the
head's facing the screen squarely, position in mm from the screen's center). Its inputs are the
face stage's camera-relative pose (a new output, `oi/head/camera_pose`) and where the camera is
relative to the world (`oi/model/viewing`, or settings). An optional zero (`oi/model/head_reference`,
from "look straight ahead") makes the orientation relative to a rest posture instead. With a
chin rest or bite bar, no step gives the head: it's the rig's, so everything after it is the same
in both sets. It replaces `head.reference` and `oi/head/relative`. **As built (2026-11-17):** the
head pose box is `head.pose`, simple at first ([8.12](#812-the-eyes-places-parallax-and-the-head-draft),
part 3): `oi/head/orientation` and `oi/head/position` in the world, from a tracker's pose, the
face's pose from a camera (`face.mediapipe` writes `oi/head/camera_pose`), or, in a chin rest, the
eye models; its zero (`oi/model/head`) taken with a gaze calibration's one target; `head.reference`,
`oi/head/relative` and `oi/model/head_reference` gone. Not built: `oi/model/viewing`.

**The eye model** is a calibration plugin: two spheres per eye (the globe, and the cornea in front
of it) plus kappa, the angle between the optical axis and the line of sight (`oi/model/eye`). From
the pupil center (infrared; or the iris center and the eye corners, webcam) in mm, through the
view's scale ([4.1](#41-views)), and glints when there are some, with the lights' geometry, it
gives the eye's orientation in the head frame every frame: `oi/gaze/eye_orientation`,
`oi/gaze/direction`, `oi/gaze/angles`; torsion, when a torsion stage measures it, is the third
angle of the orientation. Two procedures (and, instead of a grid, the model placed by hand with no
target, a plugin of its own: [8.8.1](#881-the-eye-model-placed-by-hand-draft)):

- **One point (the default):** population values for the spheres and kappa, plus the camera's
  geometry, give roughly right gaze from the start; one look at a known target sets each eye's
  primary position. Enough for many tasks, and the only calibration some setups can do.
- **N points:** fits the spheres and kappa to the targets, then a polynomial correction on the
  remaining errors (`oi/model/gaze_correction`), in gaze angles in the head frame, so it doesn't
  depend on where the targets were shown. The correction is applied after the model, every frame.

**As implemented** (`gaze.eye_model`, `openiris/eye_model.hpp`): the pupil, or the pupil-to-glint
vector, turns on a sphere around the center of rotation (10.4 mm, the entrance pupil; minus the
cornea's 5.7 mm offset for the vector), seen orthographically from the camera's direction
(azimuth, elevation, image roll, through a mirror or not); kappa is an offset of the Fick angles
(5° nasal). The pixel size at the eye comes from the iris's width in the image when a step gives
it (`oi/iris/size`: `iris.manual`, typed in below each eye in the Eyes tab, with a circle to match; the
iris's true width, `view.iris_mm`, is 11.7 mm), else from a setting (`view.mm_per_px`); the
camera's direction is a setting too (`view.camera_azimuth`, `.camera_elevation`, `.direct_view`):
the view's, per eye, shared with the regressions ([8.8](#88-one-target-and-a-model-from-the-start)).
(*Since 8.9 (2026-11-11)* the pixel size and the camera's direction are the rig's,
`rig.camera<N>.*`, per camera; of the `view.*` settings only `view.iris_mm` is left.) One target places the eye
in the image, keeping what a grid fitted (so it re-zeroes after the camera moved) or starting from
typical values with that pixel size, which sets the eye's size in the image. It is the default
calibration (the webcam profile uses `gaze.pupil` on the iris center until the eye model reads
the view's scale and the eye corners). A grid fits the pupil's distance, the camera's direction and kappa (Levenberg-Marquardt,
typical values as priors, the eye's place free), then the correction: second order from 9 targets,
linear from 3 (*as built,* the image's roll is fitted too, a grid needs 5 targets seen, and the
correction is linear from 5 to 8; it has its own least squares, not the regression's code). On synthetic eyes, the model alone is within 0.1° on a ±10° grid; with the
correction, 0.06°. Not yet: the screen, the head's pose (targets are angles from straight ahead),
glints with the lights' geometry, following slippage, perspective.

**Targets are angles.** The calibration works in gaze directions in the head frame. Where a target
is comes from `oi/model/viewing`: on a screen, its position plus the head's pose (from the head
pose box, so the webcam's subject may move during a calibration) give its direction from each
eye; on a head-fixed display (VR) or a scene camera, the display's or camera's geometry gives it;
with no known geometry (a head-mounted tracker alone), targets are given as angles directly (a
laser grid, or "look straight ahead").

**The screen projection** is a step of its own (an apply stage, [8.4](#84-plugin-roles), with no
procedure), in the profile only when there is a screen: from each eye's gaze direction, its
globe's center (`oi/model/eye`), the head's pose and the screen's geometry (`oi/model/viewing`), it
gives where each eye's line of sight meets the screen (`oi/gaze/screen_point`, mm and pixels).
Likewise a head-fixed display's projection gives the point on the display, and a scene camera's
the point in its image. Gaze in angles never depends on any of them. *Not built:* the projection
step. The regressions write `oi/gaze/screen_point` themselves, in mm, from their angles and
`calibration.display.distance`, where the Fick angles' line of sight meets the screen (8.3; no
pixels); the eye model gives no screen point.

**Torsion** needs the eye model: the iris pattern turns with the eye, but the image of it is also
distorted by the eye's rotation and the camera's projection, which the model undoes. A torsion
stage (`torsion.iris`) reads the pupil center, the iris when there is one, `oi/model/eye` and
`oi/model/torsion_reference` (the iris pattern at zero torsion, from a "set torsion reference"
procedure looking straight ahead), and provides `oi/torsion/angle`. The two models are drafted in
[docs/outputs/oi/model/](../outputs/oi/model/).

#### 8.5.1 Torsion from the iris pattern

**Status:** design 2026-11-10, at the PI's request built the same night; reworked 2026-11-15 after
its first run on real irises (below). *Draft 2026-11-16* ([8.5.2](#852-raw-torsion-in-the-image-torsion-in-3d-from-the-eye-model-draft)):
the raw rotation in the image here, the torsion in 3D in the eye model. On the ray-traced eyes, against their exact torsion: a
median error of 0.02° (95 % within 0.04°) with the eyes moving ±15° and the eye model; 0.05°
(0.21°) with the eyes up to 30° off the camera's axis; 0.07° (0.22°) with the lids over the iris's
top and bottom. On the OpenIris demo videos (a head roll in front of cameras that stay still), the
two eyes agree within 0.53° (robust SD), and both are measured in 83 % of the frames, the
reference at the steadiest look. Open questions below. The method grew from the one OpenIris used
(Otero-Millan et al., 2015: the iris unwrapped around the pupil, corrected with the eye model, cross-correlated with a reference), written fresh
from this description rather than ported: the old code is AGPL, Johns Hopkins' and UC Berkeley's,
and OpenIris 2's license is still open ([SPEC 21](SPEC.md#21-compatibility-and-code)).

- **The pattern, every frame** (`torsion.iris`, per view): the iris sampled on rings around the
  pupil (8 by default) at every degree of angle (360 samples a ring), from just outside the pupil
  (1.25 times its radius) to inside the limbus (85 % of the iris's radius). Each ring is the mean
  of circles across its band, about one a pixel apart (up to 8), so every pixel of the iris counts.
  - **With the eye model** (`oi/model/eye`, fitted on the pupil): the samples lie on the iris
    plane in the eye's own frame, turned by where the pupil's axis points (its Fick angles,
    without torsion) and projected through the model, so the eye's rotation and the camera's
    oblique view are undone. The angle then turns with the eye about its axis: the torsion found
    is the Fick torsion, clockwise as the subject sees it, written in the image's sense (the
    model says whether the camera sees the eye directly or through a mirror) as `oi/torsion/angle`
    is defined. The iris's radius is the eye model's scale times 5.9 mm (a setting).
  - **Without it** (or with a model fitted on the pupil–glint vector, whose center isn't the
    pupil's): circles around the pupil in the image, the iris's radius from `oi/iris/ellipse`, a
    setting, or 2.4 pupil radii. Good near the camera's axis; the pattern's distortion grows with
    the eye's rotation.
  - **Masked:** samples outside the image, glints (bright, and within each `oi/glints` reflection's
    radius plus 2 px of halo), lashes (dark), and each ring's outliers (the lids: beyond 3.5
    robust deviations of the ring's median).
  - **Filtered:** each ring minus its moving average over 30°, so slow changes of light and
    shadow around the iris don't count, only its fine structure; then divided by its own spread
    (its median absolute value) and clipped at 1.5. The correlation weighs each sample by its
    contrast squared: without the clip a few strong edges (a lid's margin, a lash, a reflection)
    outvote the faint texture of the whole iris. On the demo videos the clip took the frames
    failed from 44 % to 12 % (the left eye) and the two eyes' disagreement from 1.4° to 0.7° (the
    earlier, more compressed demo videos).
- **Torsion,** in two steps:
  - **The whole iris:** the shift, within ±15° (a setting), that best matches the reference by
    normalized cross-correlation over the samples valid in both. Quality: this peak's correlation
    (0 to 1). Status `failed` below a minimum correlation (0.3), with fewer than 30 % of the
    samples valid, or with the peak at either end of the range (the torsion beyond it, or no
    match); `not_measured` without a reference.
  - **In wedges:** the iris in 12 wedges of 30°, all rings in each; each wedge's own peak near
    the whole iris's (within 6°, refined by a parabola). A wedge's shift is the torsion plus a
    distortion that varies smoothly around the iris — once around where the pupil isn't at the
    iris's center (its decentration, the cornea's refraction), twice around from the oblique view
    and the cornea, which the eye model undoes only in part and the image's circles not at all —
    plus, for some wedges, an error of their own (a lid, lashes, a reflection). A robust fit over
    the wedges of s(θ) = τ + a₁ cos θ + b₁ sin θ + a₂ cos 2θ + b₂ sin 2θ gives the torsion τ: each
    wedge weighed by its peak's height times its sharpness; the harmonics held near zero (a ridge,
    0.1 of the wedges' weight) where the wedges can't tell them from τ, as when the lids hide the
    top and bottom; wedges far off the fit (beyond 1.5°) weighed down (Huber: the robust form of
    a lasso on each wedge's own error). The fit is repeated once with each wedge's peak sought
    near what the first fit says for it. Too few wedges with a peak of their own: the whole iris's
    shift, refined by a parabola. Distortions symmetric about the gaze direction cancel in the
    whole iris's match only when every wedge counts equally; the fit doesn't need that. The
    overlay shows each wedge's weight: a dot at its middle, its area as the weight
    ([10](#10-what-every-plugin-can-declare)).
- **The reference** (`oi/model/torsion_reference`): the pattern looking straight ahead, per eye.
  The procedure *Set torsion reference* (calibration plugin `torsion.reference`, one target at the
  center, 1 s collected) records which frames each eye was collected over; the torsion step,
  which keeps its last 3 seconds of patterns (sampled at most every 20 ms), averages those frames'
  patterns into the reference and completes the model with it. A model holding a pattern (a
  recording's, *As recorded*, or a saved calibration's) is used as it is, sampled the way it was
  (in the image or through the eye model). The *Demo video* profile loads one with the profile
  (2026-11-16): the steadiest look of the demo videos, frames 190 to 240, in the image, saved
  beside the videos as `JorgeCalibration.json` (made again by the test tagged
  `[.demo-calibration]`); torsion is measured from the first frame.
- **Cost:** up to 8 × 360 × 8 samples and 31 shifts a frame and view; on the demo videos
  (320 × 240, 3 circles a ring) about 0.15 ms a frame and view on the development Mac. Only when the step is
  in the profile.

**Tried and left out (2026-11-15):** dropping the wedges that disagree with the majority (a
consensus, then the agreeing wedges pooled): more frames measured, but less accurately, since off
the camera's axis opposite wedges disagree by the distortion, not by error, and dropping one side
leaves the other's distortion in; the fit above keeps them all. Rings on an ellipse shaped as the
pupil (of the same area), to undo the oblique view in the image: slightly better on the ray-traced
eyes, worse on the demo videos (the pupil's shape is noisy, and the cornea refracts the iris
differently from the pupil). Each ring's sign alone (a clip near zero): noisier than the clip at 1.5.

**The video's compression (2026-11-16):** the demo videos were MP4s of 1.3 MB an eye (H.264 with
B-frames: three frames of every four rebuilt from their neighbours). Their iris moved in jerks locked
to that cycle, which OpenIris 1 measured too: the torsion's step into a full frame was 0.45 times the
local mean step, into the next two 1.3 and 1.5 times. While the head rolled, each eye's own noise
from frame to frame (what the two eyes don't share) was 0.42° RMS, against 0.15° on OpenIris 1's
full-quality recordings (uncompressed, 670 MB an eye). Re-encoded from those at CRF 12 without
B-frames (14 MB an eye; the OpenIris repository's sample-videos/README.md has the command), it is
0.19°, and the jerks are gone; CRF 15 gives 0.21° in 6 MB, CRF 18 0.27° in 3 MB, and below CRF 12
nothing improves. The demo videos are those since 2026-11-16, with their frame numbers unchanged.
OpenIris 2's own MP4 recordings cost torsion the same way (CRF 18 by default,
[SPEC 15.4](SPEC.md#154-video)); its `.oivid` and FFV1 recordings are lossless.

**Compared with OpenIris 1 (2026-11-15, the demo again 2026-11-16):** its method (TorsionTracking.cs,
rewritten call for call in a scratch program, not in OpenIris 2) on the same demo videos, each with
the reference at the steadiest look (OpenIris 1 one frame, 215; OpenIris 2 frames 190 to 240). On
OpenIris 1's full-quality recordings, OpenIris 2 jitters half as much while fixating (0.06° to
0.08° RMS frame to frame for 0.13° to 0.14°) and its two eyes agree twice as well (the RMS of left
minus right 0.52° for 1.10°, on the frames both measure). On the demo videos (CRF 12) the eyes
agree 0.53° for 1.21°, and the jitter is 0.07° for 0.06° to 0.13°. OpenIris 1 measures more frames
(88 % to 99 % for 80 % to 82 %), since nothing fails its match (only a missing pupil), but 30 to
50 % of the frames only it measures are more than 2° off (48 % on the demo videos). On the earlier,
more compressed demo videos the two were about even (0.75° for 0.71°).

**Open questions [open]:** where the band starts and ends (the PI: the pupil's margin holds
texture too, and "all the iris" should count). Measured 2026-11-15, as RMS errors on the ray-traced
eyes, and on the demo videos (the full-quality recordings and the earlier, more compressed MP4s,
the reference at frames 190 to 240) as the RMS of
left minus right on the frames both eyes measure, and the jitter while fixating. Starting at the
pupil's edge (1.0 pupil radii, not 1.25) helps on the ray-traced eyes (0.077° for 0.136° with the
lids over the iris, 0.15° for 0.23° up to 30° off the camera's axis), not on the demo videos (the
eyes 0.52° apart for 0.51° uncompressed, 0.81° for 0.73° on the MP4s, with more jitter: up to 0.15° for
0.08°). Ending at the limbus (95 % of the iris's true radius, 80 px on the demo, where 2.4 pupil
radii gives about 70) brings the demo's eyes a little closer (0.47° for 0.51°, 0.63° for 0.73°), with
a little more jitter and fewer frames measured (79 % for 82 %, 76 % for 83 %: the lids cover the
outer iris more), and is worse on the ray-traced eyes with the lids over the iris (0.23° for 0.14°,
ending at 93 %). Neither is clear enough to change the band; a sharper real recording would decide
it. The range: ±15°, where OpenIris 1 searched ±25° and the demo's head roll goes beyond 15°. How the
iris deforms with the pupil: the rings are spaced evenly from the
pupil's edge to the iris's (a linear "rubber sheet"); with the reference at a 4 mm pupil, the
ray-traced eyes measure as well at 3 mm and 6 mm (a median of 0.02° to 0.03°), but they deform their
iris the same linear way, and real irises don't: a nonlinear deformation in the rendered eyes, or
recordings with the pupil changing under a fixed gaze, would test it. Whether a run's file should
also hold the reference's pattern (it holds the request, the torsion step completing the model
after the file is written; a saved calibration and a recording hold the pattern,
[8.7](#87-calibration-files)); the wedges add jitter on a soft, low-resolution iris (0.06° to 0.08° RMS frame to frame while
fixating on the demo videos), which a filter over time on the distortion (it changes with the eye's
position, slowly) would remove; a few borderline matches (correlation just above 0.3) far up are
off by 3° on the ray-traced eyes; the old method's angular gradient clipped to its positive half, not tried against the clip
here; subject parameters per eye (the rings' range) when real eyes need them; torsion from a model fitted on the pupil–glint vector; the lids from the eyelids step
([24](#24-infrared-eyelids-the-first-step-that-reads-over-time-draft)) when it's built, instead of
each ring's outliers.

**Head-mounted and VR** uses the infrared set's eye stages, so it's a set of its own only because
of what surrounds them:

- **No head pose is needed.** The cameras move with the head, so the eye's orientation in the head
  frame is the result. When the head's pose in the world is wanted (walking, VR), it comes from
  the headset's own tracking (the VR application sends it, as a remote client) or from an IMU (an
  auxiliary sensor, [15](#15-open-questions)), through a head pose plugin that gives the same
  outputs as the head pose box. The first is Varjo's headsets: the source gives the head's pose
  with its eye cameras' frames ([9.1](#91-a-sources-own-outputs), [VARJO-SPEC](VARJO-SPEC.md)).
- **No screen.** In VR the display is fixed to the head: `oi/model/viewing` is a head-fixed display
  (per-eye field of view and resolution, from the VR application), and its projection gives where
  each eye looks on it, without the head's pose. Head-mounted, it's a scene camera: its projection
  needs how far the subject looks (from the eyes' vergence, or the calibration's distance), since
  the camera isn't at the eye. Alone, gaze stays in angles.
- **Targets come from the application or the world.** In VR the application shows them and leads
  ("target at (x, y) now", [8.3](#83-targets-and-presenters)), and usually wants gaze back fast
  (shared memory, UDP) for rendering. Head-mounted, markers held in front of the subject are seen
  by the scene camera; or "look straight ahead" and a laser grid, in angles.
- **The eye model follows slippage.** The headset moves a little on the head, which moves every
  eye relative to its camera; the globe's center is followed from the glints (the cornea's center,
  from the lights' geometry) or refitted slowly from the pupil's ellipses over the last seconds.
  The camera's geometry is fixed and known from the device, so the 1-point calibration starts
  closer than with other sets.
- Headsets that give only their own gaze, not images, are outside this set: their gaze can come in
  through a source that outputs measures directly ([9](#9-frame-sources)).

The head pose box is `head.pose` since 2026-11-17 ([8.12](#812-the-eyes-places-parallax-and-the-head-draft), part 3). `gaze.pupil` ([8.6](#86-one-regression-for-gaze))
replaced `gaze.poly`; one target on its average eye's map replaced `gaze.gain`
([8.8](#88-one-target-and-a-model-from-the-start)).

#### 8.5.2 Raw torsion in the image, torsion in 3D from the eye model (draft)

**Status:** drafted and decided 2026-11-16 (decisions 1 and 2, at the end); nothing built. From the iris's
outline ([8.13.1](#8131-the-iriss-outline-from-the-eye-model-draft), decision 2), the PI: "I think
iris center makes the most sense for the image computation. But then to define actual torsion we
need to be careful. Maybe the raw torsion step will give you just that rotation around that center.
But the actual torsion in the 3d pose will have to take into account the visual axis, kappa angle,
etc..."

**What's there now (8.5.1).** `torsion.iris` does both jobs at once. With the eye model it samples
the iris in the eye's own frame, turned by the pupil axis's Fick angles and kappa, so the angle it
finds is already the Fick torsion about the line of sight. Without the model it samples circles in
the image around the pupil, and the angle is the image's. So `oi/torsion/angle` means one thing or
the other depending on whether a model is in effect, and a reference taken in the eye's frame stops
measuring when the model is reset ("the reference needs the eye model"). The output's definition
already says the angle is raw, in the image, and that the calibrated torsion belongs in
`oi/gaze/eye_orientation`.

**Proposed: two steps, as for the pupil and gaze.**

1. **Raw torsion, in the image** (`torsion.iris`, `oi/torsion/angle`): the iris pattern's rotation
   about the iris's center, from the reference, clockwise as displayed. Its angle is the iris's own
   rotation, with no line of sight, kappa or coordinate system in it. It works without an eye model
   and measures better with one: the split is about what the angle means, not about what the step
   may read. The PI: "1 kinda needs an eye model or at least it could use it, to figure out the
   distortion".
   - **On the iris's own plane, from its outline:** an iris turned from the camera is an ellipse in
     the image, and the iris's circles are smaller ellipses of the same shape around the same center.
     So the rings are those ellipses, from just outside the pupil to inside the outline, at every
     degree around them, and an iris seen obliquely is sampled as evenly as one seen head on. The
     angle's zero is the image's horizontal, carried onto the iris's plane.
   - **The outline** is `oi/iris/ellipse`, from the iris from the eye model or a step that finds the
     iris. Without one, circles around the pupil, 2.4 pupil radii out, as now. The model's outline
     is steady from frame to frame; a measured one is not, and rings shaped by a measured shape
     were tried and were worse on the demo videos (8.5.1, *Tried and left out*: the pupil's shape).
     So with a model, its outline shapes the rings.
   - **The cornea's distortion, from the eye model** (the PI: "not sure if it would be helpful to
     set the current eye model as a prior somehow"). The iris is seen through the cornea, which
     shifts and stretches its pattern more the further the eye is turned from the camera. Today the
     wedge fit takes that out freely on every frame (once and twice around the iris), holding it near
     zero. With a model, the distortion can be predicted: the model has the cornea's sphere, and
     tracing the iris through it, as the rendered eyes do, gives how each wedge's pattern shifts at
     this frame's turn. The fit then holds the distortion near the prediction instead of near zero:
     a prior, which the wedges can still overrule where the subject's cornea differs. The
     prediction depends only on how far and which way the eye is turned from the camera, so it's a
     table made once per model, looked up each frame. Whether it helps is the test's to say: less
     jitter where the iris is soft (the wedges add 0.06° to 0.08° on the demo videos) and better
     far from the camera's axis, or it doesn't go in.
   - The masks, the clip, the whole iris then the wedges: as now.
2. **Torsion in 3D, in the eye model** (`gaze.eye_model`, `oi/gaze/eye_orientation`): the eye's
   orientation with its third angle, the torsion about the line of sight. The model knows where the
   eye points (its h and v), kappa (the line of sight against the pupil's axis), the camera's
   direction, and whether the camera sees the eye through a mirror. From these it works out where
   the raw angle's zero lies on the eye at this frame and at the reference's, and turns the raw angle
   into the Fick torsion: the raw angle plus the difference. The arithmetic is today's (the turns by
   the Fick angles and kappa), moved out of the pattern into the model.
3. **The reference** keeps its pattern as now, plus where the eye pointed when it was taken (its h
   and v, from the eye model then, if any), so the model can place its zero.

**What it gains:**

- `oi/torsion/angle` means one thing, with or without a model: the iris's rotation in the image.
- A torsion reference outlives the eye model: fitting the model again, or resetting it, doesn't stop
  the raw torsion (without a model it goes on with circles, less exactly far from the camera's
  axis), and the 3D torsion comes back with the next model.
- Kappa, the camera's direction and the mirror are in one place, the eye model, for the gaze and the
  torsion alike.

**What it costs:** the same per frame as now in the torsion step (ellipses in place of the eye
frame's projection, no slower); the model adds a few turns per eye and frame: microseconds.

**Tested against the truth** (the rendered eyes, which know their torsion about the line of sight):

- The 3D torsion as accurate as now: a median within 0.02° with the eyes moving ±15°, 0.05° up to
  30° off the camera's axis, 0.07° with the lids over the iris (8.5.1).
- The raw torsion of an eye turned 30° from the camera with no torsion: the rotation the geometry
  predicts, and the model's correction taking it to 0.
- A reference taken looking 15° aside and up: the 3D torsion still right everywhere (question 2).
- Resetting the eye model: the raw torsion goes on; the 3D torsion returns with the next model.
- The cornea's distortion as a prior: the predicted wedge shifts against the rendered eyes' (which
  trace a real cornea), then torsion with the prior and without it, on the rendered eyes up to 30°
  off the camera's axis and on the demo videos (the jitter while fixating).

**Questions**

1. *Answered (decision 1, below):* separate panels.
2. *Answered (decision 2, below):* Listing's law's, discounted.

**Decisions** (the PI, 2026-11-16):

1. **Separate panels in Monitor:** *Torsion*, a panel kind like *Gaze horizontal* and *Gaze
   vertical*: the torsion about the line of sight in degrees, each eye, from the eye orientation,
   once an eye model is in effect. The raw angle stays a panel of its own (*Any measure*,
   `oi/torsion/angle`), named as raw: the iris's rotation in the image. A profile chooses either or
   both; the demo videos' shows both.
2. **A reference away from primary position is discounted by Listing's law.** A reference is best
   taken near primary position (*Set torsion reference* shows the center target), and then its
   torsion is zero. When it isn't (the demo's steadiest look, a subject who can't look straight
   ahead), its torsion is taken as what Listing's law gives at its gaze, primary position straight
   ahead, and the torsion in 3D is measured from that. The PI: "Ideally we should try to get a
   reference near primary position, but we may not and if thats the case we discount it."

### 8.6 One regression for gaze

**Status:** design agreed 2026-11-10, and revised the same day into thin plugins (below).
Implemented: the regression library (`regression.hpp`), the base class (`gaze_regression.hpp`,
`calibration_regression.cpp`), `gaze.pupil` in the core, `gaze.dpi` in the `dpi` plugin,
`gaze.embedding` in the `webcam` plugin (it was the core's until 2026-11-11, 21.11; only with ONNX
Runtime); the fit and the choice of λ, the invariance, fallbacks, one target (8.8), angles and
screen points. Not yet: the fixate-and-move block, the left-out error over moving frames, the
warning when the eye moved past the invariance's range, the warning when the head moves away, and
a profile option to add one target's frames to a refit.

Every gaze calibration that isn't a physical model is a regression: measured signals in (the
pupil, the pupil and a glint, P4 − P1, a network's embedding), gaze out. They share **one
implementation**: the regression library and a base class, `GazeRegression`, which does the
targets, the fit, the invariance, the fallbacks, one target and `apply()`. Each kind of input
is its own **thin plugin**, a subclass whose inputs are fixed and typed in its `declare()`:

| Plugin | Inputs | Model | Targets |
|---|---|---|---|
| `gaze.pupil` (core) | `oi/pupil/center`; can use: the first glint of `oi/glints` | linear unless more terms are asked, λ chosen; with a glint, invariance ±3 mm | 9 at ±10° |
| `gaze.dpi` (`dpi` plugin) | `dpi/p1` and `dpi/p4`, two points ([8.10](#810-what-a-calibration-reads-draft), decision 13; it read `dpi/p4_p1` before) | linear unless more terms are asked (affine, as Ryan's gains and rotation), λ chosen; invariance ±3 mm | 9 at ±8° (P4 hides behind the iris beyond about ±10°) |
| `gaze.embedding` (`webcam` plugin) | `oi/eyes/embedding` (both eyes) | SaccadeJS's: linear, λ 3, no intercept, raw numbers, frames weighted by the network's rating | 13 at ±10° |
| pupil and glints, free head (not yet) | pupil, P1 (and more glints); can use: head pose | with the fixate-and-move block | |

They replace `gaze.poly` and `gaze.ridge`, deleted 2026-11-10 without aliases: a profile that names
those fails to load as for a missing plugin ([17.7](#177-when-a-plugin-is-missing)), and a
recording made with them reprocesses at its own commit.

**Why thin plugins.** The first version, the same day, was one plugin, `gaze.regression`, whose
inputs were output fields named in a setting: presets, and a custom list
(`oi/pupil/center:center@, oi/glints:glints[0].position@?`). That needed inputs declared at
run time and read through the layout's field table, a syntax for the list, presets that were
plugins in all but name, and a tracker that declared the plugins again whenever a setting changed
what one reads. Thin plugins keep every input visible and typed in `declare()`, as in every other
plugin, and all the hard parts stay shared. A new combination of inputs is a new thin plugin: a
few dozen lines (`plugins/dpi/calibration_dpi.cpp`).

**Inputs.** Each plugin's are fixed: **required** (`require<…>()`: no gaze without it) or
**optional** (`can_use<…>()`, [5](#5-requirements-and-checks)). They're given raw: with the pupil
and a glint the model learns p − P1 itself rather than the plugin fixing it.

**Model.** (Revised 2026-11-11, [8.10](#810-what-a-calibration-reads-draft) decision 8, and built
the same day: linear by default, quadratic, cubic and interaction terms options that are off by
default (`quadratic`, `cubic`, `interactions`), in place of choosing the order by left-out targets;
the model records `terms` instead of `order`. Decision 12 replaced the shifted copies below with a
rule in the fit.) Ridge regression, one per output coordinate, on the inputs' standardized numbers, with an
unpenalized intercept. Two orders are fitted, linear and second order (squares and cross terms, what
the old `gaze.poly` used), and the penalty λ is chosen over a range: the order and λ kept are those that
best predict **targets left out** of the fit (leave-one-target-out), and that error is the
calibration's reported quality. A plugin can fix the order and λ (`gaze.embedding` keeps λ = 3
and no intercept, SaccadeJS's published method). Frames are the examples, weighted by their inputs'
quality; frames far from their target's median (a saccade, a blink) are dropped.

**Head and camera movement.** Raw inputs can only learn that a shift of the eye in the image isn't
a change of gaze if the calibration shows such shifts, and with 9 to 13 still targets it doesn't.
So:

- **Declared invariance, by default:** a common shift of all the points of an eye image doesn't
  change gaze (camera or goggle slippage, a head drifting in a chin rest). It's built in by adding
  shifted copies of every calibration frame with the same target, over a range set in mm per rig
  (for example ±3 mm for a chin rest, ±0.5 mm for a bite bar), so the model learns it without the
  subject moving. (*As built:* a rule in the fit, decision 12 of 8.10, over the plugin's own
  setting `invariance`, 3 mm by default, at the rig's pixel size.) Its range is recorded; the plugin reports how far the eye has moved since the
  calibration (from P1's position) and warns beyond that range.
- **Refined by data:** frames where gaze is known and the eye moved in the image are just more
  rows. An optional **fixate-and-move** block (look at a target while turning the head, or while
  nudging the goggles) gives them for free heads and headsets; constrained rigs (bite bar, chin
  rest) skip it.
- **Head pose** (the webcam's face stage, a head tracker) is an optional input only when the
  calibration varied it; otherwise its coefficients are noise, so it's left out, and the plugin warns
  when the head moves away from where it was during the calibration
  ([16.4](#164-calibration-by-regression-on-features)).
- **One target after a grid** ([8.8](#88-one-target-and-a-model-from-the-start)): a single known
  target between blocks (the subject looks at the center). By default it **re-zeroes** the map (an
  offset, which takes up small head turns and leftover drift) and **reports** how far gaze was off
  (the drift), recorded with the session. Adding a check's frames to a
  full refit is a profile option. One target needs no movement from the subject, so it suits
  bite bars and chin rests.

**The honest error** includes movement: when there are moving frames, a stretch of them is left out
too and predicted from the rest, and that error is reported next to the left-out targets'.

**Conditioning.** Inputs are standardized (mean and scale) before the fit, so λ means the same
whatever their units: P4 − P1 changes a few pixels per degree, an embedding's numbers are of order
one, a pupil moves hundreds of pixels.

**Missing inputs.** A required input missing on a frame: no gaze on that frame, with the input's
status passed through (a DPI signal is good only when both P1 and P4 are). (*As built,* the gaze's
status is `not_measured`, not the input's.) An **optional**
input missing on a frame (a lost glint): the calibration also fits a **fallback model without it**
(a small extra fit) and uses it on that frame, and the sample's quality says it came from the
reduced model. An optional input the profile doesn't produce at all (no glint stage) is left out
of the fit: one model, at full quality.

**Outputs.** Always gaze **angles** (degrees from straight ahead, the targets' space): per eye
(`oi/gaze/angles`) when the inputs are per eye, one for both eyes (`oi/gaze/conjugate_angles`) for
`gaze.embedding`, whose input covers both. When the viewing geometry is a screen, also the **screen point** (mm), from the angles
and the viewing distance (`oi/gaze/screen_point`, or `oi/gaze/conjugate_screen_point` for both
eyes).

**The model** is each plugin's own (`oi/model/gaze_pupil`, `oi/model/gaze_embedding`, the DPI
plugin's `dpi/model/gaze`). It records each input by name and output ID, with that output
definition's hash (and a network's SHA-256 for learned features); the terms and λ (*as built:*
`terms`, not an order chosen), the
errors, the invariance and its range, the fallback models, and the drift each one target found
after the fit (time, offset, error). A model whose inputs' definitions or network changed isn't applied.

`gaze.eye_model` (a physical model with population priors) stays a separate plugin; the eye
model's correction after the model reuses the regression's fitting code (*as built,* a least
squares of its own). Before a grid, a
regression's one target gives an average eye's map ([8.8](#88-one-target-and-a-model-from-the-start)).

**In the interface:** the Calibrate tab offers each plugin's two procedures (*Calibrate, 1 target*
and *Calibrate, 9 targets*) and fits the targets to the screen; the result shows the terms and λ
(*Linear, λ …*) and the left-out errors (targets, and movement when there was any), and *Models in effect*
the last drift.
The Data pipeline shows their inputs as any plugin's.

### 8.7 Calibration files

**Status:** implemented 2026-11-10 (`calibration_file.hpp`, the tracker's `calibration.*` commands,
the Calibrate tab); saving, loading a recording's, and the steps they were made with 2026-11-16
(the PI: save and load a calibration from a file, the same thing a recording keeps, matched to the
pipeline with a choice when it isn't). Every procedure run is kept, so a calibration can be looked
at, put back, fitted again or corrected later, without the subject.

- **Every run writes a file**, recording or not, and whether the fit worked or not (a failed
  calibration can be looked at): `<data folder>/calibrations/<participant>_<date-time>_<plugin>_<procedure>.json`
  (no participant: date-time first). During a recording a copy goes in the session folder's
  `calibrations/` (SPEC 15.1). It holds the plugin, procedure, targets, timing and settings used
  (the plugin's and the display's); the steps in use (the pipeline and the calibration plugins);
  the models fitted, with their quality (the left-out errors), and the models in effect when it
  started (what the fit could read, one target's base); the build and the model files'
  fingerprints; and **every collected frame**: its frame number and time, the target showing and
  where, which views were filmed, and each input's numbers, status and quality, a column per
  field of the outputs the plugin reads (the ones the profile provided). The layout is in
  [file-formats.md](../file-formats.md#calibration-files-calibrationsjson).
- **Saving the calibration** (`calibration.save {file}`, or *Save the calibration…* in the
  Calibrate tab) writes every model in effect, with the steps in use, in one file: what a
  recording's sidecar keeps of the calibration (`pipeline`, `calibration`, `models`, from the same
  function, `Tracker::calibration_in_effect()`), with the rig. No frames: it can't be fitted
  again. Without a file, `<data folder>/calibrations/<participant>_<date-time>_saved.json`.
- **A model knows its file** (`file` in the model, and so in a recording's sidecar and its
  "model fitted" events), and the status of the last run names it.
- **Loading** (`calibration.load {file}`, or *Load a calibration…* in the Calibrate tab, which
  lists the newest runs, takes a path, and on this computer has the system's dialog) puts the
  models back in effect, as `loaded`, from any of three: a run's file, a saved calibration, or a
  **recording** (its folder or its `_samples.json`): the models in effect at its end, those at its
  start with each one fitted, loaded or reset during it. The log and a recording note it (a "model
  loaded" event with the model).
- **The steps must match** (the PI, 2026-11-16): each of the three says the steps it was made
  with, and loading compares them with the steps in use (`calibration.check {file}` says how they
  differ): the pipeline's two lists must name the same plugins in the same order, and the
  calibration in use must have the plugin of each of its models. When they differ, loading needs a
  choice: `"pipeline": "use"` changes the pipeline and the calibration to its own first (not while
  tracking), `"keep"` loads it with the steps in use (its models do nothing where their plugin
  isn't there). The app asks, with *Use its steps*, *Load anyway* and *Cancel*. Files written
  before files said their steps (version 1) don't load.
- **A profile can name one** (`"calibration_file"`, SPEC 13.1), loaded with it, after its steps
  are in and the models cleared. A relative path is beside the profile's file; a built-in profile
  has no file, and its path is beside its source's video files (the demo videos'). Missing, or made
  with other steps: the profile loads, says so, and keeps its steps.
- **Fitting again** (`calibration.refit {file, settings}`) rebuilds the collected frames from the
  file, has a new instance of its plugin fit them with the file's settings and the ones given
  changed (order, λ, invariance…), and writes a new file whose `from` names the first. The models
  in effect don't change: load the new file for that. The same settings give the same model
  (the numbers are kept exactly).
- **Updating offsets:** one target run on a calibration loaded from a file (a "look at the
  center" moment) re-zeroes its offset from new frames, without a full calibration,
  and its file's `from` names the file the calibration came from.

### 8.8 One target, and a model from the start

**Status:** built 2026-11-11, from the PI: every gaze calibration has a default model it can use
from the start, and one target shifts it; one target and the drift check are the same thing; Fixed
gain isn't needed. Decided the same day (the decisions at the end); "As built" says how.

**What changes**

- **Every gaze calibration gives gaze from one target,** before any grid, from a default model
  that the target places (where the eye is in the image, or the map's offset):
  - *3D eye model:* typical values (an average eye, the camera's direction, the pixel size at the
    eye), as now ([8.5](#85-the-basic-sets)).
  - *Regression (pupil):* a default map: the gain an average eye gives at that pixel size, with
    the signs from the camera's direction (decision 1).
  - *Regression (DPI):* an average eye's gain for P4 − P1 (decision 2).
  - *Regression (webcam network):* none: the network's numbers mean nothing until a grid is
    fitted (decision 3).
- **One procedure for one target,** the same in every gaze calibration: *Calibrate, 1 target*.
  The subject looks at the center target, and the model in effect, the default or a fitted one,
  is shifted so that look is straight ahead. For the 3D eye model the shift is where each eye is
  in the image, keeping what a grid fitted (what its one target did before); for a regression, an
  offset of the map in gaze angles, per eye (what the drift check did). It replaces three procedures: the eye
  model's one target, the regressions' drift check, and Fixed gain's center look.
- **N targets** fits the model, as now: *Calibrate, 9 targets* (or as many as the grid has). So
  every gaze calibration has the same two buttons in Calibrate.
- **Drift is what one target finds after a fit:** each run records how far gaze was off and the
  shift it made (time, offset, error), and Calibrate lists them over the session, for every gaze
  calibration. A one-target run on the default model is the calibration itself: there's nothing to
  compare with.
- **Fixed gain goes:** `gaze.gain`, its model (`oi/model/gaze_center`) and its settings. The pupil
  regression's default with one target does what it did, with the gain worked out instead of
  typed in.

**Open questions**

1. *Answered (decision 1, below):* an average eye's gain.
2. *Answered (decision 2, below):* an average eye's gain.
3. *Answered (decision 3, below):* only after a grid.

**Decisions (2026-11-11)**

1. **The pupil regression's default is a linear map with an average eye's gain:** degrees per
   pixel from an average eye's size and the pixel size at the eye, the signs from the camera's
   direction; one target sets its offset. The settings it needs are the 3D eye model's today
   (they were `calibration.gaze.eye_model.mm_per_px`, `.camera_azimuth`, `.camera_elevation`,
   `.direct_view`); they become the view's, shared by every calibration, as proposed with it.
2. **DPI's default is an average eye's gain too:** how far P4 − P1 moves per degree in Le Grand's
   eye (the rendered eyes' model), at the pixel size at the eye; one target sets its offset. The
   rendered eyes test how close it comes.
3. **The webcam network has no default:** SaccadeJS ships its network, not a population map from
   its numbers to gaze. Its regression gives gaze only after a grid; until then its *Calibrate,
   1 target* is greyed and says why. A population default is research for later.

**As built** (2026-11-11)

- **Procedures:** every gaze calibration has `one_point` (*Calibrate, 1 target*) and `grid`
  (*Calibrate, N targets*), one target first. (Since then: a regression a reference tracker can
  teach adds `reference`, [OMLAB-SPEC 5.1](OMLAB-SPEC.md#51-arkit-as-the-teacher); and `gaze.iris`,
  2026-11-12, has no grid: *straight ahead, now* and *the middle of the file*, its gaze always an
  average eye's, `basis` `average`, [16.6](#166-a-segmentation-network-for-videos-draft).) A procedure that needs a model in effect says so
  (`needs_model`, `needs` in `calibration.list`, with `ready`); `calibration.start` refuses it, and
  the Calibrate tab greys its *Run* with the reason. Only the webcam network's one target has one.
- **The view's settings:** `view.mm_per_px`, `view.iris_mm`, `view.camera_azimuth`,
  `view.camera_elevation`, `view.direct_view`, per eye (`ViewGeometry`, `eye_model.hpp`), declared
  by every calibration that needs them, the same settings. The regression's invariance range uses
  the view's pixel size too (its own `mm_per_px` setting is gone). (*Since 8.9, 2026-11-11:* the
  rig's settings, `rig.camera<N>.*`, replace them, through `EyeView`; only `view.iris_mm` is left,
  and `ViewGeometry` is gone.)
- **An average eye's map** (`average_eye_map()`, `eye_model.hpp`): the slope at straight ahead of
  the eye model's projection, for a point on a sphere of the given radius at the view's pixel size
  (from the iris's width when a step gives it), from its camera's place, inverted to degrees per
  pixel. In the model it's an ordinary linear fit centered on the input at the target, with
  `default: true`, so nothing else changes to apply it or to move it.
- **DPI's radius:** 6.5 mm (`dpi::kP4P1AverageRadiusMm`), measured on the rendered eyes: P4 − P1
  moves 0.114 mm per degree in Le Grand's eye, the same way as the pupil (0.182 mm per degree, a
  10.45 mm sphere through the cornea), linear to within 1 % over ±6°. A test checks it to 3 %.
- **Drift:** each one target after a grid appends `{time, group, error_deg, …}` to the model's
  `drift`, and `quality.drift_deg` per eye has the last; *Models in effect* shows it. For the 3D eye
  model, "after a grid" means its model fitted more than the eye's place.
- **Tested against the truth:** on synthetic eyes, the pupil regression's one target gives gaze
  within 0.3° at (6°, −4°) and (−8°, 5°); on rendered eyes, DPI's within 0.25° at (4°, −3°) and
  (−5°, 4°), with no grid; the 3D eye model's one target after a grid finds under 0.3° of drift when
  nothing moved, and keeps what the grid fitted.
- **The rendered DPI profile** has the view's settings for its camera (0.0255 mm/px, seen
  directly), so one target works there out of the box. (*Now* "Synthetic DPI rig (realistic)",
  in the `dpi` plugin: it names no such settings, the rendered source gives its rig.)

**How each sample's gaze was made: a label in the data (2026-11-11)**

Asked by the PI: a sample from an average eye isn't as good as one from a fitted model, and the
data file should say so, with other things about how sure the calibration is (out of the range
it was fitted on). Decided the same day: **one label**, not a label and a number. Built the same
day: the 3D eye model and every regression write it; tests check each value, and that a recording
has the word in its column.

- **`basis`, a field of the gaze angles** (`oi/gaze/angles`, per eye, and
  `oi/gaze/conjugate_angles`, both eyes together): one column next to h and v
  (`left_gaze_angles_basis`, `gaze_conjugate_angles_basis`), from every gaze calibration. Its
  values, from best to worst:
  - `fitted`: a grid's model.
  - `fitted, outside`: a grid's model, more than 1° beyond the targets it was fitted on
    (horizontally or vertically): the model is extrapolating.
  - `fallback`: a grid's reduced model this frame, an optional input missing (a lost glint).
  - `fallback, outside`.
  - `taught`, `taught, outside` (added 2026-11-11, [OMLAB-SPEC 5.1](OMLAB-SPEC.md#51-arkit-as-the-teacher)):
    fitted to another tracker's gaze rather than to targets; outside, beyond the range that gaze
    covered.
  - `average`: an average eye placed by one target, no grid yet (it has no range).
- **Both eyes together** take the worse of the eyes they're made from; a calibration on a picture
  of both eyes (the webcam network) labels its own.
- **Empty** when there's no gaze (the status says why).
- **Quality stays where it is,** in every output's header (0 to 1); the label says why it's what
  it is.
- **The range** is recorded with the model when a grid is fitted (`range_deg`: the lowest and the
  highest target, h and v, `{"h": [min, max], "v": [min, max]}`), for each eye on its own targets
  (with parallax they're lopsided: at 600 mm a ±10° grid is −7° to +13° for the left eye, 8.12;
  a regression keeps one per group, the eye model one per eye), and kept when one target moves it.
- **Nothing per frame worth measuring:** a small number per eye, written with the gaze.

#### 8.8.1 The eye model placed by hand (draft)

**Status:** draft 2026-11-15; the PI answered its eight questions the same day (Decisions, below),
and the design follows them. **Built** the same day, at the PI's request (*As built*, at the end).
**2026-11-16:** a procedure of the 3D eye model instead of a plugin of its own (decision 7
changed).
The PI: "we could create a calibration by
hand, which I think is something we should create. A calibration step that is manual and allows to
position the globe and the cornea and maybe kappa".

**Why.** Every eye model so far is placed by the subject looking at targets (one target, a grid).
Some eyes can't, and some videos never had any:

- **Videos and recordings with no calibration:** a clinic's video, a recording whose calibration
  failed. Gaze in degrees from the image alone, and torsion with the eye model's correction of the
  iris's distortion ([8.5.1](#851-torsion-from-the-iris-pattern)) in place of circles around the
  pupil.
- **Eyes that can't look at targets:** infants, low vision, nystagmus, an eye that deviates (each
  eye is placed on its own, so the deviating eye needs no fixation), animals.

**An alternative to the grid** (decision 6): the model is made by hand or by a grid of targets, not
by both together. A grid starts from typical values, as today, whatever was placed; a placement
replaces a grid's model and its correction. One target works after either (decision 5).

**What it can give.** The globe's size sets the gain (degrees per pixel) about as well as the
iris's width does today (`iris.manual`). The zero is only as good as the globe's center, which is
inside the eye and never seen: 1 px of center is about 0.25° at 0.045 mm per pixel (the rendered
eyes' camera at 70 mm), 0.14° at DPI's 0.0255. So by hand suits amplitudes, velocities and torsion;
where the eye points needs a zero: a reference frame in the calibration (below), or one target
afterwards. How well a person places the center is measured on the rendered eyes before it's
promised (*Tested*, below).

**The 3D eye model's third procedure** (decision 7, changed 2026-11-16): *Calibrate by hand*,
beside *Calibrate, 1 target* and *Calibrate, N targets* of `gaze.eye_model`, which makes
`oi/model/eye` and applies it: nothing else to add to a profile. Built first as a plugin of its
own, `eye_model.manual` (*3D eye model, by hand*), which had to be in the profile with the 3D eye
model that applied its model; gone.

**What's placed, and how** (decisions 1, 3 and 4). The procedure takes one frame and draws the eye
model on each eye's image, a wire model of the eye laid over it. The person moves it until it
matches:

- **The globe:** a circle (12.3 mm, the rendered eyes' sclera) with a cross at its center.
  Dragging the cross moves the globe's center (`center_px`: where the pupil is when its axis points
  at the camera, which is where the center of rotation is in the image); dragging its edge sizes it,
  which sets the pixel size at the eye (`mm_per_px`).
- **Drawn from the globe and the frame's pupil:** the pupil's axis, from the globe's center through
  the pupil (its length says how far the eye is turned from the camera); the **iris** (the limbus,
  `view.iris_mm`, 11.7 mm) as the ellipse that eye would show; and the **cornea**, its center 5.7
  mm along the axis, its outline 7.8 mm, dashed. The iris's edge is the sharpest thing to match:
  its size gives the scale, its roundness and tilt the globe's center. But an eye turned 30° from
  the camera shows its iris 35 px narrower than wide (at 0.045 mm per pixel), one turned 10° only
  4 px: on a frame with the eye near the camera's axis, the center is placed roughly.
- **The cornea:** follows the globe, on the axis. Sliding it along the axis changes how far the
  pupil is from the globe's center (`pupil_distance_mm`, 10.4 mm), and so the gain.
- **With glints** (decision 3), the cornea starts where they say (its center, from the glints and
  the rig's lights), and the globe on the line from the pupil through it at the typical ratio (the
  glints plus 1.2 times the pupil-to-glint vector, as [UI-SPEC 5.6](UI-SPEC.md#56-the-roi-following-the-eye-draft)):
  a start the person checks and can move.
- **Kappa:** typed in, per eye, 5° nasal by default (decision 4). Nothing on an image shows it.
- **The camera's direction** (azimuth, elevation, roll, mirror): the rig's
  ([8.9](#89-the-camera-calibration)), unless the frame is the reference (below).
- **Typed in too:** under each image, the center (x, y px), the globe's diameter (px) with the pixel
  size it gives, the pupil's distance and kappa, each with − and + ([UI-SPEC 13.3](UI-SPEC.md#133-setting-controls));
  the arrow keys nudge the globe a pixel. The image zooms.
- **It starts from** the last placement by hand when that's the model in effect; otherwise from
  typical values placed as if the subject looked straight ahead on that frame (what one target
  does), so the globe starts near the eye. Not from a grid's model (decision 6).

**One frame, and the reference** (decisions 2 and 8). One frame set: live, the one at *Run* (the
subject opens the eyes wide, so the iris's edge shows; the person can take another); on a file, the
frame shown, paused or playing, as one target takes it ([UI-SPEC 12](UI-SPEC.md#12-calibrate)).
Each eye is placed on its own image, from the camera the eye model reads (the eye's first view, as
`eye_view_of`); a camera that sees both eyes shows one image with both eyes placed on it. A second
camera on the same eye isn't placed: the eye model has one geometry per eye. Other frames are only
for looking: *Follow the video* draws the same model on the live or playing frames, each frame's
pupil turning it, and changes nothing.

- **The frame can be the reference:** a switch, *The subject looks at the zero position on this
  frame*. Then the globe stays where it was placed, and the zero sets the camera's direction as
  seen from the eye (its azimuth and elevation; the roll and the mirror stay the rig's), so that
  frame reads straight ahead (decision 8). Gaze is then right at zero whatever the center; a center
  that's off costs only away from zero, more the farther (measured, *Tested*). Without a reference,
  the zero is where the rig puts the camera, and one target afterwards corrects it.
- **A reference keeps its images:** every image of that frame set (each camera's), saved with the
  calibration's file, so the zero can be looked at, and the model rebuilt, without the video, which
  a clinic may not keep. Without a reference, the file holds numbers only, as every calibration's.

**How it becomes a model**

- **The grid's model, the same fields:** `oi/model/eye`, so whatever reads it works as it is:
  `gaze.eye_model` applies it every frame, torsion undoes the iris's distortion with it (8.5.1),
  and both eyes' gaze and the vergence follow ([20](#20-gaze-each-eye-both-together-and-vergence-draft)).
  With `use_glints`, the pupil-to-glint vector's center follows from the same placement and the
  frame's glint.
- **Marked as placed by hand:** `source` `by hand` (8.2's *typed in*, which nothing has used), `by`
  `gaze.eye_model: Calibrate by hand`, and what the hand set (`placed`: `center`, `scale`,
  `pupil_distance`, `kappa`, `zero` with a reference, and `corners` when the eye's corners were
  placed, for the lids on the eye model: [24.10](#2410-the-eyelids-on-the-eye-model-each-lid-on-the-globe-through-the-corners)) beside what targets fitted (`fitted`:
  nothing). A grid's correction (`oi/model/gaze_correction`) goes with the grid's model.
- **Its gaze's label is `by hand`** (the `basis` of 8.8), after `average`: no grid has checked it.
  Both eyes together take the worse, as now.
- **Saved and recorded as every calibration** ([8.7](#87-calibration-files)): a file per run, with
  the frame (its number and time; each eye's pupil, glints and iris), the placements in pixels on
  that frame, whether it's the reference, and the settings; a reference's images with it. In a
  recording, the "model fitted" event at that frame. *Load a calibration…* puts it back; fitting
  again rebuilds the model from the placements, with the settings changed (the iris's width, kappa).
- **Through commands,** as every procedure ([8.4](#84-plugin-roles)): the procedure keeps the frame
  and gives its images to whoever places (the app, an app connected from elsewhere, a script); the
  placements come back as the procedure's tags ([8.1](#81-collect-fit-apply): what is known about
  the frame is where the eye is, in place of a target). The commands are named when built.
- **No cost per frame:** the procedure makes a model, as the others do; the drawing is the
  interface's, while placing. Like one target's, a placed globe stays where it was put: the head
  moving in the camera moves gaze, unless the model reads the pupil-to-glint vector.

**With a target afterwards** (decision 5). The 3D eye model's *Calibrate, 1 target* after a
placement moves the globe to where the target says, keeping its size, the cornea, kappa and the
camera's direction, as it does after a grid; the shift and how far the placed model was off go in
the drift list (8.8), which says how good the placement was. A reference frame keeps the globe
instead because the globe was placed on that very frame; a target later finds where the eye is in
the camera now. A grid after a placement starts from typical values (decision 6). Neither moves the
eyes' places ([8.12](#812-the-eyes-places-parallax-and-the-head-draft), decision 8: only the grid,
at first).

**Who else wants the globe's center** (not designed here):

- **The ROI following the eye** ([UI-SPEC 5.6](UI-SPEC.md#56-the-roi-following-the-eye-draft)):
  `oi/eye/center`, the eye's center on the sensor. With glints, the calibrations that make an eye
  model fit its ratio k (decision 8 there), and a placement by hand gives one when the globe is moved
  off the typical ratio. With the pupil alone, a placed center is where the eye was on that frame,
  not a measure on every frame.
- **The infrared eyelids** ([24](#24-infrared-eyelids-the-first-step-that-reads-over-time-draft)):
  the PI noted the lids could use the globe's center when there's an eye model; the lids ride on
  the globe.

**Tested against the truth** (rendered eyes, synthetic eyes):

- **The truth gains the globe:** where the center of rotation and the cornea's center are in each
  image (the rendered camera knows), added to [RENDERED-EYE-SPEC 9](RENDERED-EYE-SPEC.md#9-ground-truth).
- **Placed from the truth:** the globe at the true center, its size from the true pixel size: gaze
  over ±20° against the truth (what the model gets wrong when nothing is placed wrong: an
  orthographic model of a pinhole camera), and the drawn iris against the rendered limbus
  (`iris_x`, `iris_y`, `iris_width`). On the synthetic eyes, drawn from the model's own geometry,
  exact.
- **What a careless hand costs:** the center 5 px off, the size 10 % off: the gaze error that
  follows, without a reference and with one (where it's zero at zero and grows away from it),
  stated in the procedure's help.
- **A person's placement:** someone in the lab places the globe on rendered frames at several gaze
  positions without seeing the truth: how far off, in pixels and degrees; then on real eyes, against
  a grid's model.
- **With glints:** the globe's center from the glints and the pupil against the truth.
- **The reference:** on a frame looking at zero, the camera's direction it sets against the rendered
  camera's; its images, saved and loaded, rebuild the same model.
- **Afterwards:** one target after a placement records its error at the target; torsion with a
  placed model is within what it is with a grid's.

**Not in this draft:** the globe's center found by the computer from the iris's or the pupil's
ellipses over many frames (8.10's roles, decision 6), which this could become; several frames
placed together (decision 2); kappa measured from a look into the camera (decision 4); a grid's
model drawn on the eye to look at it, and the model drawn on the Eyes tab's images all the time (it
would come with `oi/eye/center`); a second camera on the same eye; `gaze.iris`'s average eye
([16.6](#166-a-segmentation-network-for-videos-draft)) reading a placement, the same need on phone
clips.

**Questions**

1. *Answered (decision 1, below):* the globe, and the cornea along the axis.
2. *Answered (decision 2, below):* one frame per eye.
3. *Answered (decision 3, below):* start from the glints.
4. *Answered (decision 4, below):* kappa typed in only.
5. *Answered (decision 5, below):* one target moves the globe.
6. *Answered (decision 6, below):* an alternative to the grid.
7. *Answered (decision 7, below):* a plugin of its own.
8. *Answered (decision 8, below):* a reference frame, with its images.

**Decisions (2026-11-15, the PI)**

1. **What's placed:** the globe's center and size by dragging, the cornea slid along the pupil's
   axis (the pupil's distance), kappa typed in, the camera's direction the rig's.
2. **One frame per eye;** other frames only to look (*Follow the video*), not placed together.
3. **With glints, start from them:** the cornea on the glints and the globe at the typical ratio,
   checked and moved by hand.
4. **Kappa typed in only,** 5° nasal by default; not measured from a look into the camera.
5. **One target afterwards moves the globe,** keeping its size and the rest, as after a grid, and
   records how far off the placement was.
6. **An alternative to the 9-target calibration, not something that works with it** (the PI's
   words). A grid ignores a placement; a placement replaces a grid's model and its correction.
7. **A plugin of its own** that makes the eye model, which the 3D eye model applies (not a third
   procedure of the 3D eye model, nor settings in the Eyes tab). **Changed 2026-11-16:** a third
   procedure of the 3D eye model after all (the PI: "I think I was wrong. The calibrate by hand
   should just be an option of the npoint calibration. maybe"; asked how it shows, "Third
   procedure").
8. **A reference eye position, with its images** (the PI: the calibration may include a reference
   eye position, with all the images of the frame where the eye looks at the reference, zero,
   position). The frame placed on can be marked as the subject looking at zero, and the calibration
   then keeps every image of that frame. Asked the same day: the globe stays where it was placed,
   and the zero sets the camera's direction from the eye (not moved as one target moves it).
   Without a reference, numbers only.

**As built (2026-11-15)**

- **The procedure:** `by_hand` of `gaze.eye_model` (`calibration_eye.cpp`; until 2026-11-16 a plugin
  of its own, `eye_model.manual`), which `calibration.list` marks `"by_hand": true` with no
  targets. It uses the pupil, the glints and the iris's size when there, and the eyelid step's
  corners.
- **The commands:** `calibration.start` holds the frame shown (the latest sample and the frames it
  was measured on, copied; it waits up to 2 s for the first frame after tracking starts), phase
  `placing`, nothing done per frame meanwhile; `calibration.placing` gives each camera's image
  (gray, base64, with its place on the sensor), the views, and per eye the pupil, glints, iris
  size, the rig's camera and where to start; `calibration.place {placed}` fits it: a placement that
  doesn't fit is refused and the frame kept; `calibration.stop` cancels. `placed` is
  `{"left": {"center": [x, y], "mm_per_px", "pupil_distance_mm", "kappa_deg": [h, v]}, "right":
  {…}, "zero": bool}`, the frame's tag (`TaggedSample::placed`).
- **Where placing starts:** the placement in effect if it was by hand; else, with glints, the
  globe from them (`globe_from_glints`, `eye_model.hpp`): each of the rig's lights facing the
  cornea shows where the cornea faces halfway between it and the camera, seen through a pinhole at
  the rig's distance, so the cornea's center is the glints less those offsets (none for a light at
  the camera), found with the eye's axis that places it; the globe then 1.2 times the pupil-to-cornea
  vector beyond. Glints that don't match the lights that should show aren't used. Else typical
  values placed as if the eye looked straight ahead. On the rendered goggles (one light 14° off the
  camera, 24° below), the start is 0.35 mm from the true center looking straight ahead and 0.78 mm
  at worst over ±20° × ±15°; with a light at the camera, 0.20 and 0.58 mm (the glints' mean alone,
  before the lights were used: 4.4 mm with the goggles' light). The same model the other way,
  `glints_of_lights` (2026-11-17), says where each light's reflection shows for a pupil and a
  center seen where they are: the DPI plugin's P1 is looked for there (DPI-SPEC 7). On the same
  eyes, within 0.35 mm of the true P1 over ±20° × ±15°, from the true center or the rig's.
- **The zero:** Newton's method on the camera's azimuth and elevation (the roll and the mirror the
  rig's), so straight ahead shows the pupil where it is on the frame. Exact on eyes made by the
  model (a camera 20° below and 5° to the side, the rig saying straight ahead).
- **The model:** `oi/model/eye` with the same fields, `source` `by hand`, `fitted` empty,
  `placed` per eye (`center`, `scale`, `pupil_distance`, `kappa`, and `zero`), quality
  `{"by_hand": true, "zero": …}`; *Models in effect* says "placed by hand" (", its zero on the
  frame"). Its gaze's `basis` is `by hand` (`gaze_basis::kByHand`, after `average`). A grid's
  correction is taken out of effect (`FitResult::cleared`), with a "model reset" event a replay
  follows. One target afterwards (the 3D eye model's) moves the globe, keeps the rest and `placed`,
  sets `fitted` to `center`, and records the drift; the gaze stays `by hand`.
- **The file:** `placed` at the top, and with the zero `images`: each camera's frame as an 8-bit
  gray PNG beside the file, `<file>_camera<N>.png` (and in the session folder's copy); fitting again
  rebuilds the model from `placed`.
- **The drawing** (`eye_drawing`, `eye_outline`, `eye_model.hpp`): the globe at the sclera's
  radius (12.3 mm for an 11.7 mm iris, from the iris's width with Le Grand's cornea), the cornea
  (7.8 mm, dashed) at 5.7 mm along the pupil's axis, the limbus at 10.86 mm as the ellipse that
  axis shows, orthographic as the model. Against the rendered eyes, placed where the truth puts the
  globe: the drawn iris's width within 0.4 % looking straight ahead and 8 % at 20° up, 30° from the
  camera's axis, where the camera's perspective departs from the model; its middle up to 8 px from
  the limbus's (it follows the pupil seen through the cornea: the globe hardly moves it).
- **Against the truth** (rendered goggles, 0.045 mm per pixel at the pupil): placed where the truth
  puts the globe, gaze within 0.74° over ±20° from the model alone; through the commands with the
  zero, within 0.22° over ±15°, with the globe 5 px off within 0.66°, its size 10 % off within
  1.70°. On the synthetic eyes, the commands end to end: the same gaze as one target's, within
  0.5°.
- **The app** (UI-SPEC 12): the placement view, in place of the gaze field.
- **Not built:** the pupil-to-glint vector placed by hand (the model is the pupil's; with
  `use_glints` on, the 3D eye model's one target starts again from typical values); drawing with
  the camera's perspective; a calibration's kept images opened to place again; a second camera on
  an eye; the ratio k for the ROI following (UI-SPEC 5.6, not built either).

#### 8.8.2 A signal the eye model computes gaze from (draft, 2026-11-17)

The eye model (8.5, 8.8) computes gaze from the pupil, or the pupil-to-glint vector. A plugin can
give it another signal (`EyeModelSignal`, `make_eye_model_calibration`): its inputs, its fit on top
of the pupil's (the globe and kappa fitted from the pupil as always), and gaze from it. The eye
model does the rest with it: placing by hand, one target, the grid and its correction (on the
signal's residuals), the globe, the head and the slip. The calibration is the plugin's, with its own
name and settings, and gives the same `oi/model/eye` (the signal's values under each eye's
`signal`). The DPI plugin's `gaze.dpi` is the first ([DPI-SPEC 9](DPI-SPEC.md)). The core's
pupil-CR calibration stays as it is. *Built 2026-11-17* (DPI-SPEC 9, as built): the hook
(`eye_model_signal.hpp`: declare, read, fit, gaze, and center, so `center_seen_px` is where the
signal's own eye-center step puts it), and a setting for the correction's order (`correction`:
quadratic by default, or linear).

### 8.9 The camera calibration

**Status:** from the PI, 2026-11-11: "Add a camera calibration, a lot of the settings should move
from eye model to there." Decided the same day (8.10's questions 1 to 4 and 11, decisions 1 to 4,
9 and 11). **Built** 2026-11-11, but the calibration tool, the device's own calibration and the
mirror check by a grid ([8.9.1](#891-as-built)).

**What's there now.** What the calibrations know about the camera is five settings of the view,
per eye ([8.8](#88-one-target-and-a-model-from-the-start)): the pixel size at the eye
(`view.mm_per_px`), the iris's true width (`view.iris_mm`), the camera's direction seen from the
eye (`view.camera_azimuth`, `.camera_elevation`), and whether the camera sees the eye through a
mirror (`view.direct_view`). They show in the eye model's card. The eye model's grid fits the
direction again, and the image's roll, together with the eye. Nothing knows the lens (the camera
is taken as orthographic), where the lights are (for the glints), or where a webcam is relative to
the screen (a setting of the head pose box).

**The split proposed: the rig, and the subject.**

- **The camera calibration is about the rig,** done once per rig or given by the device, not per
  subject. For each camera:
  - its **lens**: the focal length (and so the pixel size at any distance) and its distortion;
  - whether it sees the eye through a **mirror** (a hot mirror);
  - where its **lights** are (the glints' LEDs), relative to the camera;
  - where the camera is **in the rig**: relative to the chin rest or bite bar (and so to where an
    eye usually is), to the headset's eye box, or to the screen (a webcam);
  - what it's **fixed to: the world or the head** (decision 9), as every display is too.
- **The eye model is about the subject,** fitted each session as now: where this subject's eye is
  relative to the camera (its distance and direction, from which the pixel size at the eye and
  the camera's direction seen from the eye follow), the globe, the cornea and kappa. It starts from
  where the rig says an eye usually is.
- **The iris's true width stays with the eye** (`view.iris_mm`): it's the subject's.

Why split there: the camera's direction seen from the eye isn't only the rig's, since each subject's
eye sits a little differently in the chin rest or the headset. The lens and the mirror don't change
between subjects; the eye's place does. Today's settings mix the two, and the grid refits them
together with kappa, which trades off against the camera's direction.

**The model:** `oi/model/camera`, one per camera ([19.2](#192-one-rule-a-step-is-about-one-thing-and-runs-once-for-each):
a camera is a thing), shared by its views: a camera that sees both eyes has one lens, one mirror,
one set of lights. Its source, as for any model ([8.2](#82-models-are-small-and-separate)): typed in
(the settings: the default), from the device (a headset that knows its cameras), or fitted by a
procedure.

**How it's calibrated** (decision 2):

- **Typed in, first:** the settings, with the numbers a profile for a known rig carries (the lab's
  rigs, the rendered eyes' rigs, a Varjo headset). The default, and enough for the eye model to
  start.
- **A camera calibration tool, later,** opened from Settings · Rig (decision 3), copied from
  the one the old OpenIris got on 2026-11-04 (*Tools > Camera calibration*: `CameraCalibrator.cs`,
  `CameraCalibrationTarget.cs`, `CameraCalibrationForm.cs`, `tools/make-calibration-target.py`, its
  manual page `camera-calibration.md`), with the PI's permission: it's the PI's code (UC Berkeley,
  2026), so the license question of 8.5.1 doesn't stop it. Eye cameras see 3 to 4 cm with a few mm
  of depth of focus, so the usual tilted checkerboard is mostly out of focus; instead a printed page
  of flat dot grids, one per eye at the eyes' place, facing forward, moves in known steps along the
  head's forward axis (a micrometer stage or spacers), and how the dots grow and move gives each
  camera's pixels per mm at the eye, focal length, distance, direction seen from the eye, roll, and
  radial distortion (k1). Both eyes at once; the printer's scale measured on the page's rulers.
  Without the steps it still gives the pixels per mm and the roll, the distance assumed.
- **From the device:** a headset's own calibration of its cameras, when its SDK gives it
  ([VARJO-SPEC](VARJO-SPEC.md) question 6). Not asked for yet.
- **The mirror, checked by a grid:** whether the pupil moves left or right when the eye turns to the
  subject's right tells it; the grid says when the setting is wrong. Not asked for yet.

**As the old OpenIris has it** (2026-11-02, "Camera extrinsics and lights as system settings, kept
in the calibration"): per camera, the intrinsics (focal length for the whole sensor, the principal
point at its center, square pixels) and the extrinsics (OpenCV's rotation and translation from the
head frame, x forward, y left, z up, mm, origin at the center of the eye the camera looks at, or
between the eyes for a camera that sees both, to the camera's); the lights in mm from the point
between the eyes, with the distance between the eyes; all of them settings of the eye-tracking
system (the rig), copied into each calibration when it's made. Unknown extrinsics: the camera faces
the eye at 50 mm. OpenIris 2 starts from the same model.

**Who reads it:** the 3D eye model (where the eye can be, the lens, the lights for the cornea's
center); the regressions' average eye (8.8: the gain from the pixel size and the camera's
direction); a regression's common mode in mm (8.10); the head pose box (where a webcam is relative
to the screen, and its field of view for the head's distance); a 3D pupil from two cameras
([19.7](#197-not-in-this-draft-open), question 3); and stages whose settings are in mm (every view
has a pixel size, decided 2026-11-08).

**Where it's seen and typed in: Settings · Rig** (decision 3, [UI-SPEC 4](UI-SPEC.md#4-setup)), a
tab before Data pipeline that draws the rig in 3D (the head and eyes, the cameras, the lights, the
screen) with its measurements, and edits them. The camera settings leave the eye model's card for
it. In the data flow, a *Rig* box at the start of the calibration band, next to *Target display*,
with dashed model lines to the steps that read it; clicking it opens the tab.

#### 8.9.1 As built

2026-11-11:

- **The rig is settings,** `rig.camera<N>.*` for each of the source's cameras (`fixed_to`, `mirror`,
  `distance`, `azimuth`, `elevation`, `roll`, `focal_length`, `pixel_size`, `principal_x`,
  `principal_y`, `k1`, `k2`, `k3`, `p1`, `p2`, and since 2026-11-17 `sensor_width` and `sensor_height`,
  8.12), and what the cameras share: `rig.eye_distance`
  (63 mm), `rig.lights` and `rig.lights_fixed_to`, declared with the source (`rig.hpp`). `oi/model/camera` is their name in the diagram and the output
  library; it isn't a model in the model store, so a calibration file loaded never replaces the
  rig. The calibrations read them as they read settings, off the live path.
- **The pixel size at the eye** is a pinhole's at the pupil: `pixel_size × (distance − 10.4 mm) /
  focal_length`, the distance to the eye's center. It reproduces the rendered eyes exactly (0.0447
  mm at 70 mm with an 8 mm lens on 6 µm pixels; 0.0255 for DPI's bench). A camera that sees both
  eyes is placed from the point between them; each eye sees it from its own side and distance.
- **The lights are the rig's** (the PI, the same day: not each camera's), each in mm from the point
  between the eyes in the head's frame (x forward, y left, z up), head-fixed or world-fixed
  together. Nothing reads them yet but the previews (decision 6).
- **Kept with the cameras:** `rigs.json` in the preferences folder: each camera by its source's
  `camera_key()`, what they share by its `rig_key()` (`FrameSource::rig_shared()` gives the
  source's): Teledyne cameras by serial (the rig typed in before the serial is known follows
  it when it's found), webcams by index, the rendered eyes by setup and rig, the synthetic eyes by
  camera; a person's edits (from an interface or a remote) are kept at once. A camera with nothing
  kept gets its source's geometry (`FrameSource::camera_rig()`: the synthetic eyes, the sample
  videos, webcams, the rendered eyes, a simulated Varjo headset), else the defaults (a camera facing
  the eye at 50 mm through a mirror, 8 mm on 3.45 µm). Machine settings: a profile neither saves
  nor resets them, and they're no unsaved change. `rig.reset {"camera": N}` forgets what's kept.
- **Recordings and calibration files keep a copy:** recordings as every setting; playing one, its
  rig is the cameras' while it plays (it describes the source, as the camera views do), and the
  cameras' comes back when it closes. A calibration file has the `rig.*` settings and which camera
  each view is (`frames.cameras`); a refit uses both.
- **Who reads it:** the 3D eye model (where the camera is and the pixel size, to start from; the
  roll too, now) and the regressions' average eye and shift rule; and every procedure that shows
  targets, which declares it (`oi/model/camera`, in place of a `targets` input): its targets are
  placed on the rig's screen. `calibration.list` lists the rig under `given` (what the core gives
  that calibrations read like models, apart from the models in the store), with where it comes
  from (`source`: "typed in", "the source's", "defaults") and the settings that hold it
  (`settings`: "rig."). `view.mm_per_px`,
  `view.camera_azimuth`, `view.camera_elevation` and `view.direct_view` are gone; `view.iris_mm`
  stays, the subject's. The built-in profiles name none of them: their sources give the rig.
- **Settings · Rig:** the rig drawn in 3D (the head, the eyes, each camera with its line to the eye,
  dashed through a mirror, the lights, the screen with each eye's line of sight to its center,
  head-fixed and world-fixed by color), turned by dragging, zoomed and moved; under it **what every
  camera would see**, together (UI-SPEC 4); a card per camera with its pixel size and distance at
  each eye it sees, and its settings, each resetting to the source's number; the eyes and the
  lights; the screen. The previews come from
  `rig.preview`, drawn by a source that simulates eyes (`SourceInfo::preview`: the rendered eyes,
  Le Grand's eyes looking at the screen's center with the rig's camera and lights); none on, no
  preview. The Data pipeline has a *Rig* box at the start of
  the calibration band, with lines to what reads it; clicking it opens the tab.
- **Not built:** the camera calibration tool (decision 2), the device's own calibration, the
  mirror checked by a grid; the lens's distortion and principal point are kept but nothing uses
  them yet, the previews included (decision 11).

### 8.10 What a calibration reads (draft)

**Status:** reviewed with the PI 2026-11-11 (decisions at the end). *Built since* (checked
2026-11-15): decisions 1 to 5, 8, 9 and 11 to 13, the rig with [8.9](#89-the-camera-calibration);
*not built:* the eye model's roles (decision 6, the plan) and the camera calibration tool.

**Where it started.** The PI: the eye model's fit and the regression could have any number of
inputs, chosen as Recording chooses among the signals; for the eye model each signal has a clear
role, and the fit does the best it can with those it has; for a regression, the inputs' average
(the common mode) would be the head's movement, and the inputs minus it would go into the model,
perhaps not for embeddings. Then, the same day: "Let's not try to make the calibration so
configurable."

**The eye model: known signals, each with its role.** The eye model knows which signals it can use,
and what each one is for; on a frame some are there and some aren't, and its fit, written for the
eye model alone, knows what to do without any of them. Nothing to configure. The roles, as the plan
(which to build, and when, is decided later: decision 6):

| Signal | Its role |
|---|---|
| Pupil center (required) | the eye's rotation: the pupil turns on a sphere around the globe's center |
| Pupil ellipse | the pupil's axis from its shape (roundness and tilt): the rotation without knowing the globe's place; over many frames, the globe's center |
| Glints, with the lights' places (8.9) | the cornea's center in 3D: follows the camera moving relative to the eye (a headset slipping, a head in a chin rest) |
| Iris size or ellipse | the eye's distance (the pixel size at the eye); its shape, the axis as for the pupil |
| Eye corners (webcam) | where the eye is in the head: the head moving relative to the camera |
| Torsion | the third angle of the eye's orientation (as now) |

A signal missing on a frame: the model does with what's there, and the sample's `basis` says so
(`fallback`, 8.8).

**A regression: all its inputs, stacked.** A regression puts all its inputs side by side in one
vector of numbers (each point's x and y, a vector's numbers) and regresses gaze on it. **Linear by
default; quadratic, cubic and interaction terms are options, off by default** (decision 8). It
learns the inputs' combination itself: given P1 and P4 it finds coefficients near 1 and −1, and can
make them a little different when the system is a little nonlinear, which a fixed P4 − P1 can't
(decision 7).

**What each calibration reads** is its own list, fixed in its `declare()` (decision 5); it uses
each one the pipeline gives. An optional input can be disconnected in its card, as any step's
([18.3](#183-connections)); there are no other switches. **As built:** `gaze.eye_model` still has
one, `use_glints` (off by default: the pupil-to-glint vector in place of the pupil). **[open]**
Should it go, so the eye model uses a glint whenever the pipeline gives one?

**Head movement from the eye images: an idea for head calibration.** The average of an eye image's
points moves mostly with the head or the camera: in DPI, (P1 + P4) / 2, through the rig's pixel
size, is the eye's movement relative to the camera, in mm. Rather than inside each eye calibration,
that could be a head calibration step that gives calibrated head data, which an eye calibration
then reads to give its own calibrated data. The PI is "not sure": it belongs with where head
calibration goes ([21.9](#219-open-questions), question 8) and with the rig's frames (decision 9).

**Open questions (8.9 and 8.10)**

1. *Answered (decision 1, below):* the rig, and the subject.
2. *Answered (decision 2, below):* typed in first; the old OpenIris's tool later.
3. *Answered (decision 11, below):* room for the full lens model, with defaults.
4. *Answered by decisions 3 and 4:* the screen is part of the rig, so a webcam's place relative to
   it is a rig number, not a setting of the head pose box.
5. *Answered (decision 5, below):* each calibration's own list.
6. *Set aside (decision 6, below):* too complicated for now.
7. *Answered (decision 7, below):* no common mode.
8. *Dropped with it:* embeddings go in as they are, as every input does.
9. *Dropped with it:* the webcam's scale and roll.
10. *Answered (decision 4, below):* with the cameras, on the computer.
11. *Answered (decision 10, below):* keep the shifted copies.
12. *Taken up in 8.11:* coordinate frames and references, now that each camera is fixed to the
    world or to the head.
13. *Answered (decision 13, below):* P1 and P4 as two points.
14. *Answered (decision 12, below):* as a rule in the fit.

**Decisions (2026-11-11)**

1. **The camera calibration is the rig; the eye model is the subject.** The camera calibration holds
   each camera's lens, mirror, lights and place in the rig (and so where an eye usually is); the eye
   model goes on fitting where this subject's eye is relative to the camera, starting from the rig's
   typical place, with the globe, the cornea and kappa. The camera settings leave the eye model's
   card; the iris's true width stays with the eye.
2. **Typed in first; a tool later.** The rig's numbers are typed in (or given by the source) to
   start with. A camera calibration tool comes later, copied from the old OpenIris's (2026-11-04)
   with the PI's permission; not built now.
3. **Settings · Rig:** a tab before Data pipeline draws the rig in 3D with its measurements (cameras,
   eyes, head, lights, screen) and edits them; a button there opens the camera calibration tool.
   *Built* (2026-11-11, [8.9.1](#891-as-built)), but the button: the tool is still to come, a
   greyed item of the ☰ menu.
4. **The rig is saved with the cameras:** on the computer they're attached to, for the source and its
   cameras (by serial number), so every profile that uses those cameras gets it, as the old
   OpenIris's system settings. A source that knows its own geometry (Varjo, the rendered eyes, the
   synthetic eyes) gives it as the start. The screen is part of the rig (Calibrate's *Targets are
   shown on* shows the same numbers). Every recording and calibration file keeps a copy of the rig
   it used.
5. **Each calibration has its own list of the signals it can use,** fixed in its `declare()` as now,
   and uses each one the pipeline gives. Not any signal in the pipeline: that was `gaze.regression`
   (2026-11-10). The thin regressions stay (8.6). First with a switch per signal, as Recording's
   card; revised the same day (the PI: not so configurable): no switches beyond disconnecting an
   optional input, as for any step.
6. **The eye model's roles are the plan, not the next step** (the PI: "too complicated for now"):
   the table above says what each signal would add; which to build, and when, is decided later.
7. **No common mode.** A regression is given its inputs as they are and learns their combination;
   the inputs' average isn't subtracted, for points or embeddings. The average as the head's
   movement goes to head calibration (above).
8. **A regression's terms:** linear by default; quadratic, cubic and interaction terms are options,
   off by default. This replaces choosing between linear and second order by left-out targets
   (8.6); λ is still chosen by them. Cubic terms need more than 9 targets (with two inputs, 10
   coefficients per coordinate). **Built 2026-11-11:** `RegressionTerms` in the library; the
   settings `calibration.<plugin>.quadratic`, `.cubic`, `.interactions` (not in `gaze.embedding`);
   squares, cubes and pairwise products of the standardized inputs; more than 12 inputs, linear
   only.
9. **Each part of the rig is fixed to the world or to the head** (the PI): every camera, with its
   lights, and every display says which. World-fixed: a desk camera, a webcam, a remote tracker, a
   screen (a chin rest or bite bar keeps the head still in front of them, but they're still the
   world's). Head-fixed: a headset's or goggles' cameras, a scene camera, a VR display. A head-fixed
   camera sees the eye in the head's frame; what a world-fixed one sees needs the head's pose to get
   there. This sets the head movement math and the coordinate frames (question 12). The Rig tab
   draws the two groups, the head-fixed parts moving with the head. **The two most distinct cases**
   (the PI): a desktop screen and eye tracker (cameras and screen fixed to the world) and a VR
   headset (cameras and displays fixed to the head); the others (a head-mounted tracker in front of
   a screen, a webcam) mix the two.
10. **The shifted copies stay** (8.6, as built). With the head still through a grid, the calibration
    never shows the eye moving across the image, so any mix of P1 and P4 (or of the pupil and a
    glint) fits the targets equally well; the copies, shifted by up to a few mm (set per rig) with
    the same target, are what teach the fit that the two go near 1 and −1, while still letting them
    differ a little. The PI, on hearing how it works: "quite a hack. Not sure completely how I feel
    about that"; replaced by decision 12, the same thing as a rule in the fit.
11. **The lens: room for the full model, with defaults** (the PI). The camera model has the full
    lens, as OpenCV describes it: focal length, principal point, and distortion (k1, k2, p1, p2,
    k3); some may stay at their defaults (distortion 0, the principal point at the sensor's center,
    square pixels; the focal length from the pixel size at the eye and the distance) until the tool
    or the device measures them. What uses them can start simpler (the eye model is orthographic
    today) and take more of the lens as headsets need it, without the model changing.
12. **The shifted copies become a rule in the fit** (the PI, on question 14). What they say, "a
    common shift of an eye image's points isn't gaze", is written as a penalty on how much the
    fitted gaze changes when all of an eye image's points move together, over the same range (a few
    mm, per rig). The same math as the copies (the change is a quadratic form in the coefficients,
    so the made-up rows fold into one penalty matrix), with no made-up frames, and stated plainly in
    the model and the calibration file. It replaces decision 10's copies; **built 2026-11-11**
    (`RegressionOptions::invariant_shifts`: for every frame and each of the 8 shifts of ±r px in x,
    y and both, the frame's weight times (φ(x + s) − φ(x))·β squared, in the frame's target's share
    of the fit so a target left out takes its part along; the model's `invariance` says `rule`). On
    the library's test, a 15 px slip moves gaze 0.006° with the rule, 1.9° without. **An option of
    each regression that reads points in an eye image** (the PI: "the embedding does not need to
    follow that rule"): `gaze.pupil` with a glint and `gaze.dpi`, on by default, its range in mm
    (0 turns it off, as `gaze.pupil`'s `invariance` setting does today). `gaze.embedding` doesn't
    have it: its numbers aren't points in an image, and its network sees the eyes already cut out
    along the face. With one point (the pupil alone) it has nothing to act on.
13. **DPI's calibration reads P1 and P4 as two points** (the PI), not P4 − P1 as one signal: the fit
    finds their weights, near +1 and −1, and may weigh them a little differently where the system is
    slightly nonlinear; the rule of decision 12 is what keeps a common shift from being gaze. The
    one-target default still starts from an average eye's P4 − P1 gain (8.8). **Built 2026-11-11:**
    `gaze.dpi` reads `dpi/p1` and `dpi/p4` (the rule at 3 mm by default); its average eye's map is
    the point P4 − P1 (`average_weights` {−1, +1}).

### 8.11 Frames and references

**Status:** reviewed 2026-11-11, from the PI: cameras can be fixed to the world or to the
head, which "will matter for head movement math and for how we decide what coordinate systems and
references we use"; the most distinct cases are a desktop screen and eye tracker, and a VR headset
(8.10, decision 9). It takes up [VARJO-SPEC](VARJO-SPEC.md) questions 9 (the head reference with a
tilted rest posture) and 10 (gaze in the world), and [21.9](#219-open-questions) question 8 (how
head movements are calibrated). Answered the same day (decisions at the end); not built.

**The frames stay those of [SPEC 9.2](SPEC.md#92-3d-frames-calibrated-data):** the camera's
(OpenCV), the head's (x forward, y left, z up, origin between the eyes), the world's (the head's
axes at a reference), and the screen's. What's new is that the rig says which frame each camera and
display lives in, and so how what a camera sees gets to the head.

**What a camera sees, by what it's fixed to:**

- **A head-fixed camera** (a headset, goggles) sees the eye in the head's frame: the eye model gives
  the eye's orientation in the head directly, and the head's pose isn't needed for it.
- **A world-fixed camera** (a desktop tracker, a webcam) sees the eye in the world's frame, the
  camera's place given by the rig. The eye in the head is the head's pose undone from that:
  eye in head = (head in world)⁻¹ × eye in world. With a chin rest or a bite bar, the head's pose is
  the rig's (a constant, no step); with a free head, a measured one (the head pose box from a
  webcam's face, a head tracker). (*As built:* `head.fixed`, a step with the pose typed in, is gone
  since 2026-11-17, [8.12](#812-the-eyes-places-parallax-and-the-head-draft), decision 4.)

**The two cases:**

| | Desktop screen and eye tracker | VR headset |
|---|---|---|
| Cameras, displays | fixed to the world | fixed to the head |
| The world's frame | the screen's: axes as a head facing it squarely, mm from its center (as 8.5's head pose box) | the headset's tracking space, given a zero (question 2) |
| Head pose | the rig's (chin rest), or measured (webcam, tracker) | from the headset |
| Eye in the head | the eye in the world, the head's pose undone | what the cameras see |
| A target's direction from each eye | from its place on the screen, the eye's place and the head's pose | from the display's geometry, in the head; no head pose |
| Gaze on the display | where each line of sight meets the screen, in the world | where it meets the display, in the head; no head pose |
| Gaze in the world | the eye in the world, before undoing the head | the head's pose times the eye in the head |

Other rigs mix the two: a head-mounted tracker in front of a screen has the headset's eye math and
the desktop's screen, which then needs the head's pose relative to the screen.

**What each output is relative to (proposed):**

| Output | Relative to |
|---|---|
| `oi/gaze/angles`, `oi/gaze/direction`, `oi/gaze/eye_orientation` | **the head**, in every rig, as now (question 1) |
| gaze in the world (new: VARJO-SPEC question 10) | **the world**, whenever the head's pose is known (question 3) |
| `oi/gaze/screen_point` | the screen; a headset's display point, the display |
| `oi/head/orientation`, `oi/head/position` | the world |
| `oi/head/relative` | the head's rest posture (to be the head pose box's optional zero) |

**The references (zeros):**

| Reference | What it zeroes | Set by |
|---|---|---|
| The eye's straight ahead | the eye's angles | one target (8.8): the eye model's place, a regression's offset |
| The head's rest posture | `oi/head/relative` | "look straight ahead, head at rest" (`head.reference` today; question 4) |
| The world's | the head's pose, gaze in the world | the screen (desktop); in a headset, question 2 |
| The torsion reference | torsion | *Set torsion reference* (8.5.1) |

**Relative orientations by quaternions:** relative = rest⁻¹ × now, then its Fick angles. Exact
for any rest posture, pitched or rolled (VARJO-SPEC question 9); it replaces subtracting yaw, pitch
and roll.

**Open questions**

1. *Answered (decision 1, below):* the head, in every rig.
2. *Answered (decision 2, below):* gravity's up, the heading zeroed at rest.
3. *Answered (decision 3, below):* yes, whenever the head's pose is known.
4. *Answered (decision 4, below):* the eye's one target sets the head's zero too.

**Decisions (2026-11-11)**

1. **Each eye's angles are relative to the head, in every rig** (`oi/gaze/angles`, `direction`,
   `eye_orientation`), as SPEC 9.2 has it. A world-fixed camera's view of the eye has the head's
   pose undone (with a chin rest, the rig's constant); a head-fixed camera's is already in the head.
   Gaze on the screen and gaze in the world are their own outputs.
2. **A headset's world keeps gravity's up, and zeroes only the heading at rest:** the head's pitch
   and roll are relative to gravity (what counter-roll and the otoliths care about), its yaw
   relative to where the subject faced at rest. (Varjo's tracking space is taken to have gravity's
   up: to check on the headset.) A desktop's world is the screen's, as 8.5 has it.
3. **Gaze in the world is an output,** per eye and both together, whenever the head's pose is known
   (a headset, a webcam's face, a head tracker): the head's orientation times each eye's in the head.
   Not with a chin rest, where it would equal gaze in the head. Names when built (for example
   `oi/gaze/world_direction` and `oi/gaze/world_angles`, with both-eyes forms as in 20.2).
4. **The eye's one target also zeroes the head** (21.9, question 8): the subject looks at the
   center with the head at rest, and that one run places the eyes (8.8) and, when the rig measures
   the head, takes the head's zero: in a headset the heading (decision 2); on a desktop the screen
   is the world, so there's no head zero to take. A blended calibration (8.1): one collection, two
   fit steps. No separate *Set head reference*. With the head pose box replacing `head.reference`
   and `oi/head/relative` (decided 2026-11-09), they go; the zero is applied by quaternions
   (rest⁻¹ × now), exact for a pitched or rolled rest. Which output holds the device's own pose and
   which the zeroed one, with the source giving the head (VARJO-SPEC 10), is settled when built.

### 8.12 The eyes' places, parallax and the head (draft)

**Status:** draft 2026-11-14, from a review of the head and calibration with the PI, keeping three
kinds of setup in mind: VR headsets, head-mounted trackers (goggles), and, mostly, head-fixed
trackers (a chin rest or a bite bar). The PI's answers so far are under Decisions; the rest is
open. Built 2026-11-17 (As built, at the end): part 1, the parallax; part 1b, where each eye is
from the eye models; part 2a, tracking the slip (`eye.center`); part 2b, gaze following the head
(`oi/head/moved`); part 3, the head pose, simple (`head.pose`). It builds on [8.11](#811-frames-and-references), whose decisions stand; the
sensors a head-mounted tracker needs are [9.2](#92-sensors-are-sources-draft).

**What's there**

- The head's pose comes from `head.fixed` (typed in; no built-in profile uses it), a webcam's face
  (`face.mediapipe`), the Varjo source (written for the headset too, run only on the simulated
  one), or, in close-ups, how the skin around each eye moves in the image (`head.skin`, the `sam`
  plugin: `sam/skin`, the skin's shift, roll and scale in each eye's image, not a pose; only
  `gaze.iris` reads it). `head.reference` takes the median yaw, pitch and roll at rest and
  subtracts them.
- No gaze calibration uses the head's pose in its gaze. `gaze.embedding` reads it only to leave out
  frames with the head turned away while a reference tracker teaches it; `gaze.iris` takes the
  head's movement in the image out (`sam/skin`, or the eye's corners on the face). The rig's
  `fixed_to` ([8.9](#89-the-camera-calibration)) is read only by the Rig tab's drawing.
- **Targets have no parallax.** A target is one direction from straight ahead, and both eyes are
  fitted to it (`show_target(h, v)`). On a screen at 60 cm each eye turns about 3° inward to look
  at the screen's center (atan(31.5 / 600)), so each eye's zero is "looking at the screen's
  center", not straight ahead, and vergence reads about 0° where it is about 6° (3.6° at a
  headset's 1 m). The synthetic and rendered eyes look parallel at a target, so no test sees it.
- **The rig's eyes are taken as exact.** The rig says where an eye usually is, and its help says
  *usually*, but the drawing shows each eye as a point, nothing keeps where this subject's eyes
  were, and the targets use neither. The PI: "the rig should indicate that the position of the eyes
  is approximately, eyes will never sit exactly there and exact position needs to be calibrated."
- **Nothing simulated moves the head** in front of world-fixed cameras, or slips a headset, so
  nothing about the head's movement can be tested against the truth.

**What each setup needs**

| | Head fixed (chin rest, bite bar) | Head-mounted (goggles) | VR headset |
|---|---|---|---|
| Cameras, displays | fixed to the world | cameras fixed to the head; a screen or a laser grid in the world | fixed to the head |
| The head's pose | the rig's: where the chin rest puts the head, facing the screen | from a sensor (an IMU), when there is one | from the headset |
| What moves | where each subject's eyes sit (a few mm to a cm in a chin rest), a slow drift through a session, small turns of the head | the goggles, slipping | the headset, slipping |
| Each eye's direction to a target | from the target's place on the screen and the eye's place | as on a desk, the head facing the screen while calibrating; or through the sensor's pose | from the display, the target's distance and the eye's place; no head pose |
| The eye moving in the camera (`oi/eye/center`, [UI-SPEC 5.6](UI-SPEC.md#56-the-roi-following-the-eye-draft)) | the head moving in the world | slip | slip |
| Waits for | nothing | sensors as sources (9.2) | the presenters' messages (roadmap, Next 1), the headset (Next 6) |

**The design**

1. **Each eye's place: the rig's, approximately, then calibrated** (decisions 3 and 5).
   - The rig keeps where an eye usually is (each camera's place from its eye, `rig.eye_distance`),
     and says so: the Rig tab draws each eye as a region around where it usually is, not a point,
     and its captions and the settings' help say *usually*.
   - Where this subject's eyes are is the subject's, as the eye model is (8.10, decision 1): a
     model, `oi/model/eye_place`, per eye, the center of rotation's offset in mm from where the rig
     says it usually is, in the head's axes (x forward, y left, z up): three numbers per eye, in
     every rig, a headset's too (decision 9). It starts at zero: the rig is a strong default. A
     calibration that measures the place may change it; at first only the 3D eye model's grid
     (decision 8), sideways and up and down from where it places the eye in the image (through the
     camera's place and pixel size), and in depth when it fits the eye's scale. The regressions
     read it and don't change it.
   - A source that measures the eyes gives what it knows as the default: a headset's IPD (Varjo
     reports the one it's set to) gives the sideways places, not the height or the depth.
   - **What matters most** (decision 9: all of it, some more than the rest):
     - *Sideways:* each eye's horizontal direction to a target (3 mm at 60 cm: 0.3°).
     - *Up and down, one eye against the other:* **the head's roll** (the PI: "that moves one eye
       up and the other down"), a head tilted in a chin rest or a headset tilted on the face. 5°
       of roll puts one eye 2.7 mm up and the other 2.7 mm down: each eye's vertical direction to a
       target is 0.26° off at 60 cm, in opposite directions, an apparent vertical vergence of about
       0.5° if it's left out, as large as the deviations some studies measure. The roll also turns
       the head's frame against the rig's (question 5).
     - *Depth:* for the targets, little (10 mm at 60 cm changes the angles about 2 %); for the
       cameras, the most: the eye's distance sets the pixel size at the eye, and so a one target's
       gain (10 mm nearer a camera at 50 mm is 20 %).
   - Once fitted, the Rig tab draws this subject's eyes over the regions, with the distance between
     them.
   - Kept as every model is: in the calibration's file and the recording (8.7). Loading a profile
     starts from the rig again.

2. **Targets from the point between the eyes; each eye fitted on its own direction** (decision 1).
   - A procedure's targets stay angles from the point between the eyes (h, v), as Calibrate and the
     presenters think of them.
   - Each target becomes a point: on a screen, where that direction meets it (the screen is the
     rig's, 8.10 decision 4; with a measured head, through the head's pose); in a headset, at the
     targets' distance along it (1 m, [VARJO-SPEC 11](VARJO-SPEC.md#11-targets-in-the-headset-draft),
     decision 2).
   - **Each eye's fit uses its own direction to that point,** from its place (1). A joint fit (the
     webcam network's embedding) uses the direction from the point between the eyes.
   - The tagged samples and the calibration file keep both: the target as shown, and each eye's
     direction to it.
   - One target at the screen's center places each eye at its true direction to it (about 3°
     inward at 60 cm), not at zero.
   - **The presenters' messages carry points** (a place on a screen, or a direction and a distance
     in a headset), not only angles, so a program that leads with its own targets gives each eye's
     direction too. Part of Next 1's design.
   - **Simulated eyes converge:** `show_target` gives the point, and the synthetic eyes, the
     rendered eyes and the simulated headset turn each eye to it from its own place, so the tests
     see the parallax.

3. **Two conventions** (decision 2):
   - **Gaze relative to the head** (`oi/gaze/angles`, `direction`, `eye_orientation`, the conjugate
     angles, vergence): zero is looking parallel, straight ahead along the head's x axis, in every
     rig (8.11, decision 1). Vergence is then the true one: about 6° at a screen at 60 cm.
   - **Gaze on the screen** (`oi/gaze/screen_point`, `conjugate_screen_point`): where the line of
     sight meets the screen, from each eye's place and direction (and the head's pose, when it's
     measured), in place of the angles taken at the viewing distance. In the screen's units, mm
     from its center (x right, y up) and pixels from its top-left, with no degrees (decision 6):
     the head's angles are the degrees, and the converters
     ([SPEC 9.4](SPEC.md#94-converters)) give a stimulus program's own from mm.

4. **The head:**
   - **`head.fixed` goes** (decision 4). With no step giving the head's pose, the head is the
     rig's: where the chin rest or bite bar puts it, facing the screen squarely, so the world's
     frame is the screen's (8.11). Where this subject's head really is shows in the eyes' places
     (1).
   - **Measured, the head pose box,** as decided in 8.11: the pose from a source (a headset, a
     sensor, 9.2) or a step (a webcam's face); its zero taken by the one target (a headset's
     heading, gravity's up kept) and applied by quaternions; `head.reference` and
     `oi/head/relative` go; gaze in the world whenever the pose is measured.
   - **A world-fixed camera with a measured head** (a webcam): the eye in the head is the head's
     pose undone from the eye in the world (8.11). Comes with the head pose box.

5. **Movement through a session: `oi/eye/center`** (UI-SPEC 5.6, decided): where the eye's center
   of rotation is on the sensor. The camera's `fixed_to` says what it means: with a world-fixed
   camera, the head moving in the world; with a head-fixed one, slip. Its first use after the ROI
   following is the warning when the eye has moved in the camera since calibration (the roadmap's
   backlog), beyond a range (question 2).

6. **Later, not in this draft:** the eyes' places followed through a session from
   `oi/eye/center`, not only set by a calibration; with world-fixed cameras on both eyes, the two
   eyes' centers as a head estimate for a chin rest (how far the head moved, and its roll from the
   line between the eyes); the fixate-and-move block ([8.6](#86-one-regression-for-gaze)), for
   goggles with a sensor and a free head.

**Tested against the truth** (rendered eyes, synthetic eyes, the simulated headset):

- each eye's gaze and the vergence on a screen at 40 to 60 cm, where today's fit is off by the
  parallax;
- a subject whose eyes sit 10 mm off the rig's place: gaze with the place from the rig alone, and
  with the eye model's grid fitting it;
- a head rolled 5° in a chin rest, and a headset tilted on the face: the vertical vergence stays at
  its truth;
- in a headset, targets at 1 m, each eye fitted on its own direction;
- the simulated sources themselves: the head moving in front of a desk rig, with the truth of
  where it is, and a headset slipping;
- a chin rest's profile without `head.fixed` gives what it gave with it at zero.

**Built in this order:** the simulated eyes converging and the head moving (they test the rest);
the eyes' places and the parallax, the screen point from geometry, `head.fixed` gone (the largest
gain, for head-fixed rigs); `oi/eye/center` and the warning; the head pose box (8.11); a headset's
targets with the presenters (Next 1).

**Open questions**

1. *Answered (decision 6, below):* mm and pixels.
2. *Answered (decision 7, below):* separate numbers, for now.
3. *Answered (decision 8, below):* the 3D eye model's grid, at first.
4. *Answered (decision 9, below):* all of it, and the head's roll.
5. **The head's roll and the head's frame.** With the eyes' places fitted, the line between them
   gives the head's roll against the rig (and its yaw, from a difference in depth). Whether the
   angles relative to the head then take it out (the eye in the head = the roll undone from the eye
   in the rig: the horizontal and vertical angles unmixed, torsion still relative to its own
   reference), or stay in the rig's upright frame until a head pose is measured. Taking it out is
   truer, but a place fitted to within 1 mm gives the roll only to within about 1°.
6. *Answered (decisions 10 to 12, below):* from the eye models, the rig known.

**Decisions (2026-11-14, the PI)**

1. **Parallax is taken into account:** targets are defined from the point between the eyes, and
   each eye is calibrated on its exact angles.
2. **Gaze relative to the head: zero is looking parallel,** straight ahead, in every rig; gaze on
   the screen is a convention of its own (question 1). A zero at the screen's center was weighed
   and set aside for one convention for the head's gaze.
3. **The eyes' places: a strong default from the rig;** some calibration models may change them.
4. **`head.fixed` goes.** (Reversed by decision 17: it comes back as the head-fixed setup's head step.)
5. **The rig's eyes are approximate:** the rig shows where eyes usually are; their exact place is
   calibrated.

**Decisions (2026-11-15, the PI)**

6. **Gaze on the screen is in the screen's units:** mm from its center and pixels, no degrees.
   SPEC 9.2's screen frame says so.
7. **One tolerance per rig or separate numbers: separate, for now** (the regression's invariance
   range and the warning's own), until they've been tried.
8. **Only the 3D eye model's grid moves the eyes' places,** at first.
9. **Every eye's place is three numbers, in every rig:** sideways, up and down, and depth all
   matter, some more than others (design, 1), and the head's roll, which moves one eye up and the
   other down, is not forgotten.

**As built (2026-11-17): part 1, the parallax, with the eyes where the rig says**

- **Each eye's own direction:** `eye_target()` (`calibration.hpp`) gives the Fick angles from an
  eye's place to a target shown at Fick angles from the point between the eyes, on the screen at
  `calibration.display.distance`; `eye_to_screen()` the way back. The eyes' places are the rig's
  usual ones, half of `rig.eye_distance` to each side (`usual_eye_places()`); nothing moves them yet
  (below).
- **Before every fit** the core sets each collected frame's `TaggedSample::eyes` (each eye's
  direction to its target, `place_eye_targets()`), live and when fitting again from a file, from
  the file's settings with any changed. The 3D eye model and every regression's per-eye fit (its
  targets, its range, one target's drift and an average eye's map) use them; a fit of both eyes
  together (the webcam network's) uses the target as shown. The calibration file keeps them
  (`eye_targets`, [file-formats.md](../file-formats.md#calibration-files-calibrationsjson)).
- **Each eye's range:** how far its targets went is now the lowest and the highest, h and v
  (`GazeRange`), per eye, not the largest of either sign: an eye's targets are lopsided (the left
  eye's ±10° grid at 600 mm is −7° to +13°), so with the old symmetric range its gaze at −12° was
  labelled `fitted` though 5° beyond its targets (8.8's `basis`).
- **Gaze on the screen:** a regression's `oi/gaze/screen_point` is where each eye's line of sight
  from its place meets the screen; both eyes together, from the point between them. The app's dots
  on the calibration screen do the same for the eye model, which gives no screen point, and
  Calibrate's gaze field draws each eye's dot where its line of sight meets the screen, seen from
  between the eyes as the targets are, so both eyes' dots sit on a target they look at (the numbers
  beside it are each eye's own angles).
- **Simulated eyes converge:** `FrameSource::show_target` takes the targets' distance (`kFarAway`:
  both eyes along the same line); the synthetic eyes, the rendered eyes (their `ipd`) and the
  simulated Varjo headset turn each eye to it from its own place.
- **`head.fixed` is gone** (decision 4): no built-in profile used it; with no step giving the
  head's pose, the head is where the rig says.
- **The Rig tab** draws each eye dashed, and its caption says no subject's eyes sit exactly
  there.
- **Tested** (`test_parallax.cpp`): the geometry (3.0° inward at 600 mm for 63 mm between the eyes,
  each eye's line of sight meeting the screen at the target at 400, 600 and 1000 mm, 0.52° apart
  vertically for a head rolled 5°); the pupil regression on synthetic eyes, each eye's gaze and
  point on the screen, the vergence about 6°; the 3D eye model on rendered eyes, fitted at 600 mm
  and looking at 600 and 400 mm: each eye within 0.27° of its truth, the vergence within 0.02°.
  The torsion reference is now taken with the eyes converged on the center target: on rendered eyes
  with the lids over the iris, a 95th percentile of 0.27° to 0.31° run alone, against 0.24° to
  0.28° with the target 5 m away (`test_rendered_eye.cpp`).
- **Checked in the app** (2026-11-17, screenshots): the Rig tab's dashed eyes and caption, and
  Calibrate's gaze field after one target on the synthetic eyes. A rig that isn't the camera's
  (this computer kept one for the synthetic cameras: 500 mm, 30° below, no mirror) gives an
  average eye that's wrong, as before; with parallax the two eyes are then wrong apart rather than
  together, since one target places each at its own angle.
- **Not built then:** the eyes' places from a calibration (built the same day, below);
  `oi/eye/center` and the warning (part 2); the head pose box (part 3).

**Decisions (2026-11-17, the PI)**

10. **The rig is known:** the cameras' places, how they're turned and their lenses, calibrated or
    typed in. What's not known is the head's pose in it.
11. **The head's distance, yaw and pitch are typed in, or assumed:** the distance is the screen's
    (`calibration.display.distance`, and the rig's distance from each camera); yaw and pitch are 0
    for now (typed in later, when a setup needs them).
12. **Its other two translations (sideways, up) and its roll come from the eye models,** each eye's
    model calibrated relative to its camera: where each eye is in the rig, so the head's place, its
    roll and the eyes' distance (no typed-in eye distance). The eye model takes the camera's
    direction from the rig, seen from where the eye is, rather than fitting it (fewer unknowns, and
    no trade-off with kappa).

**As built (2026-11-17): part 1b, where each eye is, from the eye models**

- **Where a camera points:** the rig's cameras point at the pupil of an eye where eyes usually are,
  looking straight ahead (a camera that sees both eyes: midway between them), as the rendered eyes'
  do; that pupil shows at the lens's center. The rig now has each camera's sensor size
  (`rig.camera<N>.sensor_width`, `.sensor_height`), so where the lens's center is in the images:
  given by the rendered and synthetic eyes and the simulated headset, typed in otherwise; 0 (not
  known) keeps the eyes where the rig says. `RigCameraPose`, `eye_center_from_image()` and
  `camera_seen_from()` (`eye_model.hpp`): a pinhole camera of the rig's lens.
- **Each eye's place:** after a fit, where the fitted eye puts its center in the image (from the
  pupil's own positions at the targets, less where the eye puts the pupil from its center, so with
  glints too), on that camera's line of sight, at the head's distance as the rig says. The fit then
  runs again from there, with that eye's own direction to each target and the camera seen from
  there, until the place moves less than 0.02 mm (a grid, up to 4 passes; one target, the same).
  Kept in `oi/model/eye` (each eye's `place_mm`), with the head (`head`: `left_mm`, `up_mm`,
  `roll_deg`, `eye_distance_mm`), said in the calibration's message ("head 2.0 mm left and 1.5 mm
  down of where the rig says, roll +3.0°, eyes 60.0 mm apart").
- **Everything uses it:** the core aims every fit's targets from where the eye model last found the
  eyes (else the rig's), live and when fitting again; the regressions' points on the screen; the
  app's gaze dots. The Rig tab draws this subject's eyes, solid, over the usual dashed ones.
- **The camera's direction isn't fitted:** the eye model's grid fits the eye's place in the image,
  the pupil's distance and kappa; the camera's direction and roll are the rig's. A rig that's off
  now costs accuracy the grid used to take up: on the bench, a rig 9° off in azimuth, 6° in
  elevation and 4° in roll left gaze about 3° off after the correction (the bench's test now has
  the rig right).
- **The rendered eyes' subject can sit off:** `source.rendered.head_x`, `_y`, `_z`, `head_roll` and
  `eyes_wider` move the subject's eyes from where the rig expects them (the cameras and lights stay
  put); the eyes turn in the rig's frame.
- **Tested** (`test_parallax.cpp`): the pinhole back and forth; on rendered eyes with the head 2 mm
  left and 1.5 mm low, rolled 3°, the eyes 3 mm closer than the rig says: one target finds each
  eye within 0.05 mm and the roll at 3.04°; a grid, within 0.15 mm and 2.88°; then each eye's gaze
  within 0.18° of its truth, the horizontal vergence within 0.004°, the vertical within 0.29° (each
  eye's own vertical error, either way).
- **Not built:** typing in the head's yaw and pitch; the real Varjo headset's, the webcam's and the
  Teledyne cameras' sensor sizes from the source (typed in until then, else the rig's eyes); `oi/eye/center` and the warning (part 2); the head pose box
  (part 3).

**As built (2026-11-17): part 2a, tracking the slip**

The PI: the ROI following the eye ([UI-SPEC 5.6](UI-SPEC.md#56-the-roi-following-the-eye-draft))
is slip, of the head against the camera or of goggles on the head; it stays out for now: "first
let's make sure we can track the slip". So the measure 5.6 decided, every frame, tested against the
truth:

- **`eye.center`** (a core eye step after the pupil and the glints) gives **`oi/eye/center`**:
  where the eye's center of rotation is in the image, moving when the eye moves against the camera
  and not when it turns. q = (1 + k)·glint − k·pupil, with the first glint (the one the eye model's
  pupil-to-glint vector uses), scaled about the lens's center.
- **k and the scale from the rig** (`slip_geometry`, `eye_model.hpp`), not 5.6's typical 1.2: a
  sphere's reflection moves less than the sphere when the light is near (1 − (R/2)(1/light +
  1/camera), R = 7.8 mm, the nearest of the rig's lights), the glint, on the cornea's surface, is
  nearer the camera than the pupil, and the center's image moves less than the pupil's, 10.4 mm
  deeper. On the goggles (camera at 70 mm) that's k = 0.92 and a scale of 1.12; on the desk (500
  mm), 1.19 and 1.00. The typical 1.2 left the goggles' center wobbling 5 px as the eye turned and
  20 % short of the slip.
- **The 3D eye model's grid fits each eye's k** (`center_k`, 5.6's decision 8): the k that keeps
  the center still across its targets; kept by later one-target runs. The scale is then worked out
  from it. On the rendered goggles it fitted 0.916 and 0.920 against the rig's 0.919.
- **Tested** (`test_slip.cpp`), the rendered eyes moving on their own (±12°), then the head 2 mm
  left and 1.5 mm down: the center within 0.6 to 0.95 px while the eyes turned; the head's 47.6 px
  followed within 1.4 to 1.7 px on the goggles, 0.2 to 0.4 px on the desk.
- **Which glint is the cornea's** (the PI: P1 is much brighter; P4 shows much only with DPI's
  setups): on the desk the rendered P4 (the lens's back, inside the pupil) passed the glints'
  threshold when the eye turned, and the glints step listed the spot nearest the pupil first, so the
  first glint wasn't the cornea's and the center jumped about 120 px, as the pupil-to-glint gaze
  would have. `glints.blob`'s first glint is now the nearest of the spots with at least a quarter of
  the brightest's light (the light summed over the spot); the others follow, nearest first, all kept
  (the eyelid step masks every glint). Tried and set aside: dropping the dim spots (the goggles'
  other light's own reflection has 5 to 25 % of the main one's light, the desk's P4 more than 10 %,
  and the eyelid step lost the masks), and the brightest first (looking down, a bigger bright spot
  on the lid or the sclera outshines P1 and the right eye's grid fitted k = 0.54). Telling the
  glints apart is still open (the PI: tricky, worth more work; the roadmap's backlog, *Which glint
  is which*): the quarter is tuned on rendered eyes only.
- **Not built then:** the uses (the warning and the eye model following the slip, built the same
  day, part 2b, below; the ROI following); DPI's center from P1 and P4; `eye.center` in the
  built-in profiles.

**As built (2026-11-17): part 2b, following the head**

The PI: "the thing that moves is the head. Then the calibration should take head into account to
adjust the centers". `eye.center` measures the head once per eye, where each camera sees it; the
3D eye model turns the two into one move of the head and moves each eye's model with it:

- **Where the head was:** each fit (a grid, and one target) keeps, per eye, where `eye.center`
  put the eye's center while it collected (`center_seen_px`, the median, with the k the model
  will have), beside where it found the eye (`place_mm`).
- **Where it is now:** `eye.center` also gives a steady center, the median over its window
  (`pipeline.eye.center.window`, 2 s, as the ROI following decided in UI-SPEC 5.6), since one
  frame's center wobbles a little as the eye turns. Each frame the eye model puts each eye's
  steady center on its camera's line of sight at the eye's depth (the head's distance as the rig
  says: forward and back, yaw and pitch aren't measured, decision 11), against where its center
  seen puts it: how far that eye has moved, left and up.
- **One move of the head** (`head_move_from_eyes`, `calibration.hpp`): the point midway between
  the eyes moved, and the line between them turned (the roll, right ear down +). One eye seen:
  its move, with the roll held from when both were. It's the eye model's output
  **`oi/head/moved`** (left, up, roll, how far the eye that moved most moved, and whether that's
  within `calibration.gaze.eye_model.moved_range`, 3 mm: the warning). No eye's center this
  frame: not measured, and gaze keeps the last move.
- **The eye models follow** (`calibration.gaze.eye_model.follow_head`, on; *replaced 2026-11-18 by
  part 5: the model moved by the poses*): each eye moved with the
  head (`moved_places`), its model's center moves in the image as that eye's input would, the eye
  not turning: the pupil's move, or the pupil-to-glint vector's (the pupil's less the glint's).
  Through the rig's pinhole for a typical eye looking straight ahead where the calibration found
  it, with the nearest light's reflection by the law of reflection (`SlipGeometry`'s px per mm,
  `eye_model.hpp`): a light 40 mm away and 20° off the camera's axis makes the glint's move differ
  by direction, which a single factor left as 0.5° on the goggles with the vector. The camera's
  direction from the eye is kept as calibrated: a 2 mm move turns it 1.6° at 70 mm, which by
  estimate costs about 0.1° of gaze at ±12°, not measured apart.
- **`eye.center` from the same pinhole:** its scale became a 2 × 2 map from q's move to the
  center's (`to_center`), from the same moves of the typical eye; the scalar one stays for a rig
  that doesn't give its sensor's size. It followed the goggles' head within 0.8 to 1.6 px of 47.6
  (1.4 to 1.7 before), the desk's within 0.4 to 0.5 px.
- **What moved, from the rig** (the PI: use it for gaze on the screen): the images show only the
  eyes moving against the cameras. The eyes' cameras' `fixed_to` says which moved, and
  `oi/head/moved` says so (`what`): fixed to the world (a desk, a chin rest), the head moved, so
  the eyes moved against the screen too; fixed to the head (goggles), the cameras slipped on it,
  and the eyes stayed where they were against a screen in the world. Gaze's angles follow either
  way (the eye moved against its camera); the screen's geometry follows only a head that moved
  (`eyes_in_world`, `calibration.hpp`). A headset's own display moves with its cameras, so there
  the eyes would move against it as on a desk; the app's screen is the world's for now. Cameras
  that slip turning (a roll) also turn gaze's angles against the world: not undone (question 5).
- **The app:** the status bar says *Head moved N mm*, or with cameras on the head *Cameras slipped
  N mm* (amber, *calibrate again*, beyond the range), with the move and the roll on hover; the
  gaze dots on the screen and in Calibrate's gaze field start from where the eyes are against the
  screen now.
- **Tested** (`test_slip.cpp`): the head's move from each eye's and back, with one eye; on rendered
  eyes calibrated with a grid, then the head moved 2 mm left, 1.5 mm down and rolled 2°: the move
  measured within 0.03 mm and 0.06°, said to be the cameras slipping on the goggles and the head
  moving on the desk; gaze, followed, a median of 0.43° to 0.45° on the goggles
  with the pupil (0.22° to 0.35° before the move), 0.23° to 0.35° with the pupil-to-glint vector
  (0.15° to 0.45°), 0.15° to 0.18° on the desk (0.08° to 0.12°); not followed, 11° off with the
  pupil and 3° with the vector. Flagged beyond 1 mm, not beyond 5.
- **Checked in the app** (2026-11-17, a screenshot): connected to an engine on the rendered
  goggles, calibrated with a grid, then the head moved as above: the status bar said *Head moved
  3.3 mm: calibrate again*, amber (rolled 2°, one eye moved 3.3 mm, past the 3 mm range).
- **Not built:** the regressions don't follow the head or warn (they don't know where the eyes
  are; they could keep the center seen too); the Rig tab still draws the eyes where the
  calibration found them; the head's move into the head's frame (question 5: gaze stays in the
  rig's upright frame); a center seen for a model placed by hand; the ROI following; DPI's center
  from P1 and P4; `eye.center` in the built-in profiles (following needs it in the profile).
  After the move on the goggles with the vector, 5 % of frames were 20° off: a wrong first glint
  (the backlog's *Which glint is which*); the steady center, a median, isn't moved by them.

**As built (2026-11-17): part 3, the head pose, simple**

The PI: "let's build the head pose and head calibration. Even if simple, we need something to work
around." The head pose box of 8.5 and 8.11, as a calibration plugin, **`head.pose`**, in place of
`head.reference`:

- **Who measures the head keeps their own pose:** a head tracker's in its tracking space,
  **`oi/head/tracker_pose`** (the Varjo source's, later an IMU's), and a camera's view of the face,
  **`oi/head/camera_pose`** (`face.mediapipe`'s, with the camera's index). 8.11 decision 4 left
  which output holds which to be settled when built: the devices' own here, the world's in
  `oi/head/orientation` and `oi/head/position`.
- **The head in the world, every frame** (`oi/head/orientation`, `oi/head/position`; SPEC 9.2's
  world, the origin midway between where the rig says the eyes usually are), from the first there
  is:
  - a tracker: Rz(-heading at rest) times its pose, its position less the one at rest turned the
    same way; pitch and roll stay relative to gravity (8.11, decision 2). Until a zero is taken the
    world is the tracker's space;
  - a camera's view of the face: the face's pose turned and moved by the camera's place in the
    rig (`rig_camera_pose`: x from the head toward the camera, z the image's up). The position is
    the nose's, as the face stage measures it, not the point between the eyes;
  - with the eyes' cameras fixed to the world and neither (a chin rest): the eye models' head
    (`oi/model/eye`'s `head`: left, up, roll where the calibration found it) plus the move since
    (`oi/head/moved`, part 2b, while it says the head moved), the last move held through frames
    without it; forward, yaw and pitch 0 (decision 11);
  - otherwise (cameras on the head, no tracker: goggles without a sensor) not measured.
- **The head's calibration is the gaze calibration's one target** (8.11, decision 4): a calibration
  plugin may now join another's procedure (`CalibrationPlugin::joins`, a blended calibration,
  8.1): when the run ends well, the core runs its fit on the same frames and adds its models to the
  run's. `head.pose` joins any `one_point`: the median heading and position over the run,
  `oi/model/head`, said in the run's message ("head zeroed: heading 40.0°"). No tracker: nothing
  taken, and the run is the gaze calibration's alone. A desk's world is the rig's, so nothing to
  zero there.
- **Gaze in the world, `oi/gaze/world`** (per eye: a unit vector and its Fick angles; 8.11
  decision 3): the head's orientation times `oi/gaze/direction`, when the eyes' cameras are on the
  head and the head comes from a tracker.
- **Profiles:** the Varjo profiles, the webcam's and the face video's (`sam`) have `head.pose`
  where they had `head.reference`. The Monitor's head panel shows the head in the world.
- **Tested:** the rotations; `head.pose` on a bench (the tracker's zero exact, gravity's pitch and
  roll kept, gaze in the world; a webcam 15° below: the head facing it pitched 15° down, at the
  origin within 12 mm; a chin rest from the eye models and the move, held); the simulated headset
  resting 40° right, 10° up and 5° rolled, zeroed by the eye model's one target: then the head in
  the world within 10⁻⁶° of the truth, and gaze in the world within 0.2° while the head turned
  ±30°; on the rendered desk the head moved 2 mm left, 1.5 mm down and rolled 2° after a grid: the
  head in the world within 0.04 mm and 0.11°.
- **Checked in the app** (2026-11-17, screenshots, the simulated headset): *Calibrate, 1 target*
  said "eye model placed; …; head zeroed: heading −28.8° (it moved 5.4° while collecting)" (the
  profile's simulated head keeps turning: in a headset the subject holds the head still), *Head
  zero* among the models in effect, and the Monitor's head panel the head in the world from there.
- **Not built:** typing in the head's yaw, pitch and distance on a desk (decision 11: 0 for now);
  undoing the head from gaze relative to the head on a desk or a webcam (question 5); gaze in the
  world with cameras on the world (a webcam with a measured head); both eyes' gaze in the world; an
  IMU (sensors as sources, 9.2); a head tracker's zero without a gaze calibration; refitting a
  calibration file does not run the joined fits again.

**Draft (2026-11-17): part 4, the globes in 3D, rigid with the head**

The PI, after the DPI stages' predictions of P1 and P4 took the eye's center from the rig: "we
have two eye centers. One from the rig that is approximate based on an average person. And then
the one you actually get during calibration. Do not confuse those. We should never use in the
pipeline the eye center from the rig." And: "we do need to be able to map the eye globe in image
coordinates to a 3D position of the globe. I feel that may be the piece that is missing and we've
been working around in ad hoc ways for many different pieces of the code." Decisions 10 to 12 and
part 1b did most of it for the fits; this part makes it the one way, for every procedure and every
reader. *Not built.*

**The frames, and who gives each transform.** The frames are SPEC 9.2's: camera, head, world,
screen. Each transform between them has one owner:

| Transform | What it is | Who gives it |
|---|---|---|
| camera → head (a camera on the head) or camera → world (on the world) | the camera's pose and lens | the rig (decision 10), typed in or calibrated; for a camera on the head, plus its slip (`oi/camera/slip`, decision 15) |
| head → world | the head's pose, six numbers: `oi/head/position`, `oi/head/orientation` | the setup's one head step (decision 17), never fitted (decision 16): `head.fixed` in a head-fixed setup (the rig's, where the calibration found it, decision 12; the distance, yaw and pitch assumed or typed in, decision 11); a sensor's, this frame, in a head-free one. At most a reference is set. Plus the slip (decision 15) |
| globe → head | each eye's center of rotation, a point in the head's frame (from `oi/model/eye`'s `place_mm` and `head`) | the eye model's calibration, every procedure |
| screen → world | the display | the rig |

The eye's own frame (turning with it: cornea, pupil, torsion) stays inside the eye model; no other
step needs it.

**Two eye centers, never mixed:**

- **The rig's usual eye** (`rig.eye_distance`, `usual_eye_places()`, `EyeView::usual`): an average
  person's, where the rig says eyes usually are. For placing the cameras and lights and drawing the
  rig (the dashed eyes). No step reads it while tracking: it reaches the pipeline only as the
  default eye model.
- **The default eye model** (decision 13): a typical eye (`EyePopulation`) at each usual place, at
  the head's distance from the cameras, in effect until a calibration and marked as the default. A
  starting point (where a calibration starts, where DPI looks for P1 and P4, the screen's geometry
  before a fit), never the gaze estimate: gaze comes from a calibration, which may use no eye model
  at all (SaccadeJS's embedding, `gaze.embedding`).
- **The globe:** this subject's eye, as a calibration found it. Once there is one, the eye center
  the pipeline uses.

**The globes:**

- **Set in the image, lifted to 3D.** Every procedure (by hand, one target, a grid) gives each
  globe's center in the image; it's put on that camera's line of sight at the head's distance as the
  rig says (`eye_center_from_image`, part 1b). What's kept is what the calibration measured: each
  globe in the rig's frame as it was then (`place_mm`), and the head those give when both eyes are
  placed (`head`: sideways, up, roll). The globe in the head's frame is `head`⁻¹ × `place_mm`.
- **Rigid with the head.** A globe in the world is the head's pose times its place; in a camera,
  through that camera's pose (the head's frame for a camera on the head, the world's for one on the
  world). When the head moves, both globes move; when cameras on the head slip, the globes move in
  their images.
- **No eye distance is kept:** the distance between the eyes is the distance between the globes.

**The data structures** (decision 15: these first, the algorithms that fill them after):

| What | Kept in | Frame | Today |
|---|---|---|---|
| Each camera's pose and lens, and what it's fixed to | the rig (`rig.camera<N>.*`, `RigCameraPose`) | the head's or the world's | built (decision 10, part 1b) |
| The slip, predicted for this frame: with cameras on the head, what's on the head moved against it, as one; with cameras on the world, the head moved against them | `CameraSlip` (`eye_model.hpp`: a rotation about the point between the eyes, then a translation), and the head's pose for cameras on the world; later a per-frame output, given before the eyes | the head's | the structure built (part 4a); nothing predicts it: part 2a's slip is the eye's 2D move in the image, and `oi/head/moved` says which moved |
| The head's pose | `oi/head/position`, `oi/head/orientation`, from the setup's head step; `HeadPose` | the world's | from `head.pose`, a calibration plugin (part 3); to become `head.fixed` or a sensor's step, before the eyes (decisions 16, 17) |
| The head's reference (its zero) | a model (`oi/model/head`), set by `head.reference` | — | today `head.pose`'s fit, joined to a one-target calibration |
| Each globe | `oi/model/eye`'s `place_mm` per eye, and `head` | the rig's, as at calibration | built for every procedure (part 4a) |
| The default eye model | what `globe_in_view` gives when no calibration found the eye (`calibrated` false) | the head's | built (part 4a) |
| The display | the rig | the world's | built |

**The head: fixed or measured, never calibrated** (decision 16). Its pose is known in the frame it
belongs to; nothing about it is fitted, and nothing about it is predicted:

- **Head fixed** (a chin rest, a bite bar; the eyes' cameras on the world): `head.fixed` gives the
  head where the rig puts it, moved to where the calibration found it (decision 12), with the
  reference: the same every frame until a calibration or the reference changes it. What moves is
  the slip: the head shifting in the chin rest, seen by the eyes.
- **Head free, cameras on the head** (goggles, a headset): the head is measured this frame by a
  sensor that comes with the frame (the headset's pose, a tracker's, an IMU's), before the eyes.
  What moves against the cameras is the slip: the cameras moving on the head, seen by the eyes.
- **Head free, cameras on the world** (a webcam): the head is measured this frame by a camera that
  sees the face (a frame-set step, before the eyes).
- **One head step per setup** (decision 17): `head.fixed`, the sensor's (the source's pose, a
  tracker's or an IMU's step), or the face's. Whichever the profile has, it writes
  `oi/head/position` and `oi/head/orientation` every frame, and everything reads those: no step
  means no head, never an implicit one.
- **A reference, at most:** the heading at rest, a tracker's space to the world's, set by a
  procedure (as torsion's reference is: `head.reference`, which may join a gaze calibration's one
  target) and kept as a model the head step reads. Never a fit.
- **Later, much later:** a head-free setup may calibrate how the headset sits on the head (the PI:
  "the head free setups could have a calibration, for example to know how the headset sits in the
  head"). That's a calibration of camera → head (the rig, fitted to this subject), not of the
  head's pose. Part of it is there: with cameras on the head, the head the eye model's calibration
  finds (`head`: sideways, up, roll) is how the goggles sit on this subject.

**The slip, predicted** (decisions 14 and 15). The one thing the eyes measure about where the head
is against its cameras: a head shifting in a chin rest, goggles moving on the head. It changes
slowly, so it's estimated from the past frames' eyes (how their globes moved in their cameras,
`oi/eye/center`) by a step before the eyes that reads the past window, and given for this frame as
a prediction: the search aids and the calibrated data use the same one. With cameras on the world
it moves the head against them (the head's pose fixed plus its slip); with cameras on the head, it
moves the cameras against the head (a shift added to the rig's camera pose, `oi/camera/slip`), the
head's pose untouched.

**One accessor** (`globe_in_view`, `eye_model.hpp`): where this eye's globe is and shows, for this
view now: from the eye model in effect (calibrated or the default), the head's pose, and the
camera's pose and slip. It gives the
globe in the head's frame and the camera's, where it shows in the image, the camera's direction and
distance from it, the pixel size there, and whether the eye model is calibrated or the default.
Every step and calibration that needs the eye's center asks it, with this frame's head and the
slip predicted for this frame (decision 14).

**What changes** (an inventory of the code, 2026-11-17):

1. **Placing by hand** lifts its globes to 3D and keeps `place_mm` and `head`, as the fits do.
2. **The readers ask the accessor** instead of their own: the DPI stages' predictions of P1 and P4
   (the rig's usual eye); torsion's and the eyelids' globe (the model's center as calibrated, not
   moved with the head); the regressions' points on the screen (the eyes' places, not moved); the
   Rig tab's solid eyes (not moved); `eye.center`'s slip geometry (built about the usual eye, while
   following the head uses the model's place).
3. **The head out of the calibrations** (decision 16): `head.pose` (a calibration plugin, part 3)
   goes. The head's pose comes from the setup's head step (decision 17): `head.fixed` back, for a
   head-fixed setup; a sensor's (a frame-set step or the source), before the eyes; its zero, today a fit joined to a gaze calibration's one target, becomes a reference
   (`head.reference`). The head's move (`oi/head/moved`, worked out inside `gaze.eye_model`'s
   apply, part 2b) becomes the slip, predicted before the eyes; what read it (`eyes_in_world`, the
   app's gaze dots, the eye model following the head) reads the slip. A face's pose is the nose
   tip's, so it needs the offset to the point between the eyes.
4. **The pipeline's structure:** frame-set steps get the past window and the models (`reads_past`,
   model inputs), as eye steps do: the slip's step reads the past frames' eyes.
5. **The simulated sources** aim each eye at a target from the default 63 mm apart, not from their
   own subject's eyes as the rig says (`rig.eye_distance`): a separate fix.

**Built in this order:** placing by hand keeps the globes; the default eye model, the accessor and
the slip's slot (part 4a); frame-set steps with the past and the models; the head's steps
(`head.fixed`, the sensors'), its reference, `head.pose` and `oi/head/moved` gone; the readers, each tested on the rendered eyes with the subject sitting off
(`source.rendered.head_x` …) and the head moving. Last, and to come back to: how the slip is
measured (decision 15).

**As built (2026-11-17): part 4a, the globes and the accessor**

- **Placing by hand keeps the globes:** each placed globe is put on its camera's line of sight at the
  head's distance (`eye_center_from_image`), the camera's direction then taken from there (decision
  12) unless the zero aims it, and kept as the fits keep theirs (`place_mm`, and `head` when both
  eyes are placed), said in the message ("head 2.0 mm left and 1.5 mm down …").
- **`globe_in_view`** gives, for an eye in one view: whether a calibration found it (`calibrated`)
  or it's the default eye model; the globe in the head's frame; where it shows; the camera's
  direction, distance and roll seen from it (the roll from the camera's image axes square to the
  line to it); the pixel size at the pupil (the model's, else the rig's at that distance); and the
  rig's lights from it. Everything is worked in the head's frame: the globe is `head`⁻¹ ×
  `place_mm`; a camera on the world is seen through the head's pose (`HeadPose`; none given: where
  the calibration found the head); a camera on the head, through the rig as seen from the head the
  calibration found, slipped by `CameraSlip`. Lights on the head go with the head, and slip when its
  cameras are on it too. An eye calibrated without the camera's pose has no 3D place: where it
  shows is the model's center.
- **The first readers:** the DPI stages' predictions of P1 and P4 (DPI-SPEC 7) take the globe from
  it, cached until the settings, the eye model or the camera change; the stages declare the eye
  model and the rig among what they read. The improvised centers they had (the rig's usual eye, the
  eye taken to face the camera, the center from P1 and the pupil) are gone.
- **Tested** (`test_parallax.cpp`, rendered eyes): placed by hand with the subject 2 mm left, 1.5 mm
  low, rolled 3° and the eyes 3 mm closer: each globe within 10⁻¹⁴ mm, the roll 3.0°, the eyes
  60.0 mm apart. With no calibration, the default eye where the rig's pinhole puts it, the camera's
  direction within 10⁻⁶°, its roll within 0.5° (it points at the pupil, not the center). Then the
  subject moving 1.5 mm further left, 1 mm up and 2° more roll: on the desk, given the head's pose,
  and in the goggles, given the slip, each globe within 10⁻¹² px of the truth; given neither, where
  the calibration found it. On the DPI camera (on the world), through the tracker before any
  calibration: P1's place within 0.03 mm, P4's within 0.09 mm (`test_dpi_rendered.cpp`).
- **Not built:** the head fixed or from a sensor outside the calibrations (decision 16), and the slip
  predicted for each frame (decision 14): the DPI stages take the head where the calibration found
  it; the other readers
  (torsion, the eyelids, the regressions' screen points, the Rig tab, `eye.center`'s slip geometry);
  the slip's measurement and its output (decision 15); the simulated sources' eye distance.

**As built (2026-11-17): part 4b, frame-set steps with the past, and the head's steps**

- **Frame-set steps get the past window and the models,** as eye steps do: `FrameSetContext`
  (`pipeline.hpp`) hands them the frame set, the settings, the sample, the models in effect and
  their window of the past (`reads_past`; the core keeps the longest any step declared). Tested: a
  frame-set step reads the frame before each frame, and gets the models.
- **The head's steps,** before the eyes, in place of `head.pose` (a calibration plugin, gone):
  `head.fixed` (a head-fixed setup: where the rig puts the head, as the eye model's calibration
  found it, the same every frame; level at the origin before a calibration) and `head.sensor` (a
  head-free setup: a tracker's pose through its reference, or the face's through the rig's camera;
  not measured without either). `head.reference` sets a tracker's heading and position at rest,
  joining a gaze calibration's one target (`oi/model/head`); nothing about the head is fitted.
- **Gaze in the world** (`oi/gaze/world`) is now the 3D eye model's: the head's orientation times
  the eye's line of sight, when the eye's camera is on the head and the head is measured.
- **Profiles:** the Varjo profiles have `head.sensor` and `head.reference`; the webcam's and the
  face video's `head.sensor` after the face step.
- **Tested:** a tracker's reference set by one target, then the head in the world exact
  (`test_calibration.cpp`); a webcam's view of the face through the rig; `head.fixed` where the
  calibration found the head; on the rendered desk, `head.fixed` where the eye model's grid found
  the head (`test_slip.cpp`); the Varjo profiles and recordings as before.
- **Not built:** no built-in head-fixed profile has `head.fixed` yet.

**As built (2026-11-17): part 4c, the slip before the eyes**

- **Inputs from earlier frames:** a step may declare an input it reads only from the past
  (`reads_from_past`, `DeclaredInput::past`): it may come from a step that runs after it in a
  frame, doesn't order the steps, and is listed as such (`"past": true` in the catalog).
- **`head.slip`,** a frame-set step: the slip (`oi/head/slip`, what `oi/head/moved` was),
  predicted for this frame from the frames before: from the newest earlier frame with each eye's
  center (`oi/eye/center`'s steady, read from the past), the same measurement part 2b made inside
  the eye model, now before the eyes; none in its window, the last held. Its range is the step's
  (`pipeline.head.slip.range`). `gaze.eye_model` reads it to follow the head and measures nothing
  itself (`moved_range` and `oi/head/moved` gone).
- **Tested** (`test_slip.cpp`): on the rendered goggles and desk, the head moved 2 mm left, 1.5 mm
  down and rolled 2° after a grid: the slip within 0.02 mm and 0.05°; gaze followed, a median of
  0.42° on the goggles with the pupil (0.20° before the move), 0.18° with the pupil-to-glint
  vector, 0.14° on the desk; not followed, 3° to 14° off. As before the slip moved before the eyes.
- **Not built:** the slip as six numbers (`CameraSlip`), and its measurement redone (decision 15).

**As built (2026-11-17): part 4d, the readers take the head and the slip**

- **The accessor in two:** `globe_setup` (once per view, settings and eye model: the model decoded,
  the rig's camera and lights) and `globe_now` (every frame, with the head and the slip: a few
  products, nothing allocated once warmed up); `globe_in_view` does both.
- **The slip in the accessor's terms:** `head_slipped` (the head this frame moved by the slip's
  left, up and roll: cameras on the world) and `cameras_slipped` (the same slip as what's on the
  head moving against the head the calibration found: cameras on the head). Tested against the
  renderer: from the slip's three numbers, each globe within 10⁻¹² px of the truth, on the desk and
  the goggles.
- **The DPI stages** read the head this frame (the setup's head step) and the slip predicted for it
  (`head.slip`), when the profile has them, and place the globe with them every frame. On the
  rendered DPI camera, calibrated by one target with `head.fixed`, `eye.center` and `head.slip`,
  the head drifting 1.5 mm left and 1 mm down after it: the slip within 0.01 mm, P1's place within
  0.02 mm and P4's within 0.07 mm (without the slip step, 0.80 and 0.31 mm off).
- **Not built:** the slip as six numbers and its measurement redone (decision 15); a center seen
  for a model placed by hand, so the slip follows a placement by hand.

**As built (2026-11-18): part 4e, the other readers take the globe**

- **One helper for every eye step** (`globe.hpp`): `GlobeInputs` (the head this frame and the slip,
  each a can-use input) and `GlobeOf` (the view's globe, set up again when the settings, the eye
  model or the camera change, placed every frame), moved from the DPI stages into the core.
  `GlobeOf::geometry` gives the eye model where the globe is now: in the model's own camera, the
  model as calibrated moved by as much as the globe has moved since the calibration found it (its
  center in the image; the camera's direction and roll as seen from the globe), so with nothing
  moved it is the model exactly; in another camera of the same eye, the model's eye where the globe
  shows there.
- **Each view its own camera:** `globe_setup` takes the view's camera (it took the eye's first
  view's for every view). The eye model's place is projected through that camera, with the model's
  pixel size in its own camera and the rig's elsewhere; a model calibrated without the camera's pose
  places the globe in its own camera only. `eye_view_in` gives an eye as any camera sees it
  (`iris_radius_px` and `eye.center` take it too).
- **Torsion and the eyelids** read the eye model through `GlobeOf::geometry` every frame, and only
  when it's the calibration's in that camera (before a calibration, or in a camera it doesn't place
  the globe in, torsion samples the image and the eyelids work without the model, as before: the
  rig's usual eye is never a measure). On the rendered goggles slipping 2 mm left and 1.5 mm down
  after the torsion reference (the eye's center 37 px off in the image), with `head.slip`: torsion
  within 0.10° of the truth (median; 0.16° at the 95th percentile); without the slip step, 2.0°
  (2.85°).
- **`eye.center`** builds its geometry about the eye where the calibration found it (else where the
  rig says eyes usually are), in its view's camera, as `head.slip` and the eye model take it.
- **The eyes against the screen** (the regressions' screen points, the Rig tab's solid eyes, the
  Calibrate tab's and the screen's gaze dots): where the eye model found them, moved with the head's
  pose this frame when their camera is on the world (`eyes_with_head_pose`: head now ∘ head
  found⁻¹), then by the slip (`eyes_in_world`). An eye whose camera is on the head stays where it
  was found: the head carries it, as a headset carries its display. *Not covered:* cameras on the
  head with a screen on the world (a head-mounted tracker in front of a monitor): the screen would
  need to say what it's fixed to. Both eyes together are placed from the point between them as they
  are now.
- **Found with it:** the rendered eyes' `head_roll` moved the eyes up and down without rolling
  them. It's rigid now (RENDERED-EYE-SPEC 6): the eyes, lids and skin roll against the rig, and an
  eye looking at a target turns to it in the head rolled. Torsion with the goggles slipping 2 mm
  left, 1.5 mm down and rolled 2°: within 0.17° of the truth (median; 0.23° at the 95th percentile)
  with `head.slip`, 3.7° (6.0°) without. Gaze followed loses a little with the roll (on the desk,
  0.38 to 0.42° in the median against 0.15 to 0.18°) while the eye model followed the slip by
  shifting its center in the image, which can't turn it; turning the model's camera by the globe's
  roll alone made it worse (0.59°): a roll about the head's forward axis isn't one about the
  camera's. Hence part 5.

**As built (2026-11-18): part 5, the eye model in one chain of poses**

The PI: "It should just be a pose and position of a camera, head, or eye, all related by matrices."

- **The frames:** the rig's (the world's for cameras on it); the head's, world ← head from the head
  step each frame (head.fixed, head.sensor), and at calibration the head the two eyes' places say
  (`head`: sideways, up, roll); each camera's, world ← camera from the rig, or head ← camera for
  cameras on the head, moved by the slip (`cameras_slipped`); the globe, head ← globe, where the
  calibration put it (`place_mm` through the head found). Composed as rotations and translations
  (`into_head`, `pose_in_head`, `head_slipped`), never as image shifts.
- **The camera seen from the globe** (its direction, its roll, its distance) is one function,
  `camera_from_globe`, from the camera's pose in the head's frame: the fits use it and so does the
  globe each frame (`globe_now`). Its roll comes from the pose's own image axes (a mirror's
  included), no longer the rig's roll setting copied (which turned a mirrored camera's image the
  other way, part 4's review).
- **The fits in the head's frame:** each eye's targets (its own direction to each, the parallax)
  and its camera seen from it are turned into the axes of the head the calibration finds. That head
  comes from both eyes' places, so a fit runs in the head the last calibration found (else where
  the rig expects it), then again in the head it found when that's elsewhere (`in_head`). Gaze is
  the eye's in the head. On the rendered eyes with the head rolled 3° in the rig before
  calibrating: each eye within 0.3° of the truth (it was 0.37 to 0.43° off, rotated by the roll).
  Until the fit has found where the eye is, each target is as the core worked it out for the eye,
  turned into the head's axes.
- **Every reader, every frame, the model where the globe is** (`GlobeOf::geometry`): the model as
  calibrated, moved as far as the poses have moved it since: its center in the image (the globe's
  image; for the pupil-to-glint vector, the vector a typical eye shows looking at its camera with
  the light nearest it, `vector_zero`), and the camera's direction and roll as seen from the globe.
  Nothing moved: the model exactly. The gaze model (`place_eyes`), torsion and the eyelids take it;
  the DPI predictions take the globe itself. The gaze model's own linear follow (`follow_head`'s
  pixels per mm of slip, `Follow`) is gone. On the rendered eyes, the head 2 mm left, 1.5 mm down
  and rolled 2° after calibrating, with `head.slip`, each frame's worse eye in the median: on the
  goggles 0.25° with the pupil and 0.29° with the pupil-to-glint vector, on the desk 0.14° (with the
  linear follow, 0.48, 0.38 and 0.42°; before the move, 0.23, 0.14 and 0.10°).
- **Not in it yet:** the pupil projected through the camera's lens (the model stays orthographic
  about the globe, its scale the iris's); a regression's gaze in the head's frame (its targets are
  the rig's); a screen fixed to the head and cameras on it in front of a monitor (where the screen
  is, part 4e).

**Decisions (2026-11-17, the PI)**

13. **A default eye model:** typical globes at a typical distance apart, at the head's distance from
    the cameras, in effect until a calibration. It doesn't hurt, and it's never the gaze estimate:
    gaze comes from a calibration, which may use no eye model at all (SaccadeJS).
14. **Only the slip is predicted.** "It's only the slippage that needs to have the weird
    prediction/past frame thing. In a head fixed system the head is fixed (head slippage will be
    added); in a head free system with head cameras head is measured in the current frame and a
    predictive slippage is added to get calibrated data." The head's pose belongs to its frame
    (fixed, or a sensor's); the slip, slow, is estimated from the past frames' eyes and given to
    this frame as a prediction, for the search aids and the calibrated data alike. (First written
    the same day as "the previous frame's head", then as an expected head before the eyes and a
    measured one after.)
15. **The slip: the data structures now, the algorithms later.** With cameras on the world, the slip
    is the head's pose changing (the eyes' features say the head moved). With cameras on the head
    (the head usually tracked in the world), it's a shift added to the rig's values. Not trivial.
    **To come back to at the end:** how the slip is measured; part 2a's and 2b's, built before this,
    are likely to be redone on these structures.
16. **The head is fixed or measured, never calibrated:** "the head data needs to be outside of the
    calibration. Most cases do sense head directly in world coordinates so no need for much
    calibration … at most it needs to set a reference." Fixed (the rig's) in a head-fixed setup,
    a sensor's in a head-free one; what the eyes see moving is the slip; never fitted.
17. **One head step per setup; `head.fixed` comes back** (reversing decision 4): "in a head fixed
    system the head pose is a step that is unique for head fixed systems." Every profile has the
    one step that gives its head (`head.fixed`, a sensor's, the face's), and everything reads its
    outputs; no step means no head, not an implicit rig's head.

### 8.13 The iris's true width, set by hand (draft)

**Status:** drafted and decided 2026-11-16 (decisions 1 to 4, at the end); built 2026-11-17
(*As built*, after the decisions), after the PI asked "where is the iris size slider at the end? I
don't see it in the calibration. I thought we had agreed to have it there to edit it by hand." The PI: "the iris width right now its a weird setting. not sure how to go about it. it seems to be in a few places",
then "it should be set by hand separate from the model. Because there will be cases where we do iris
by hand but rest of the model by fitting".

**What it's for: a ruler.** From the image alone, a bigger eye and a closer camera look the same:
the pupil's distance from the center of rotation and the size of a pixel at the eye trade off, so
one length has to be given. The iris's true width (white to white, about 11.7 mm in adults) is
the one that can be measured, or taken as typical, and its width in the image is easy to see.
Every procedure reads it; none fits it:

- **When a step gives the iris's width in the image** (`oi/iris/size`: SAM's iris; `iris.manual`,
  typed in under each eye in the Eyes tab, goes, decision 4), the pixel size at the eye
  is the true width over it. The 3D eye model's *Calibrate, 1 target* and *Calibrate, N targets*
  start from that pixel size, and the grid then fits the pupil's distance, the camera's direction
  and kappa in those millimeters ([8.8](#88-one-target-and-a-model-from-the-start)). An average
  eye's map (`gaze.pupil`, `gaze.dpi`) takes its slope from it, and SAM's `gaze.iris`
  ([16.6](#166-a-segmentation-network-for-videos-draft)) is built on it.
- **Calibrate by hand** draws the iris that wide, and the globe from it (12.34 mm for an iris
  11.7 mm wide, [8.8.1](#881-the-eye-model-placed-by-hand-draft)). Matching the drawn iris to the
  image's sets the pixel size.
- **When no step gives the iris's width in the image,** the fits take the rig's pixel size (the
  camera's lens and distance, [8.9](#89-the-camera-calibration)), and only Calibrate by hand uses
  the true width.

So the iris by hand and the rest fitted is already the usual case, not a special one.

**Steps that track the iris** (SAM's, a webcam's) give its outline in the image,
in pixels, frame by frame (`oi/iris/ellipse`, `oi/iris/size`): its width there changes with the
camera's distance and as the eye turns. None of them fits the true width, which stays a constant
of the calibration. The PI, 2026-11-16: "they track the outline, the size itself in mm is a
constant in the calibration". A step that ever needs the true width reads the same setting, and
the lock (decision 2) covers it, since what it gives feeds the models.

**What's wrong with it now:**

1. **It's declared by whatever reads it.** `view.iris_mm` (per eye, 11.7 mm, 8 to 16) is declared by
   each calibration that reads it: `gaze.eye_model`, `gaze.pupil` and `gaze.dpi` (for an average
   eye), and `gaze.iris`. It shows among those plugins' settings, and nowhere when none of them is
   in the profile. Its path is left over from the view's settings; the others went to the rig in
   8.9.
2. **Torsion keeps its own copies.** `pipeline.torsion.iris.iris_radius_mm` (5.9 mm, so 11.8 wide)
   places the limbus with the eye model, and changing the iris width doesn't change it. Its
   `iris_radius_px` (the iris's radius in the image, without the eye model or an iris step) holds
   what `iris.manual` already gives as `oi/iris/size`.
3. **Nothing records which width was used.** The eye model keeps the pixel size the width led to
   (`mm_per_px`), not the width; `gaze.iris` keeps the pixel size and the iris's width in the
   image. A calibration's run keeps the settings under its plugin's prefix,
   `calibration.display.` and `rig.`, but not `view.`, so fitting a saved run again uses the
   default width, not the run's.
4. **The app has its own default.** The placement view takes 11.7 when `calibration.placing`
   doesn't give the width.

**Proposed:**

1. **One setting, the core's, about the subject:** `subject.iris_mm`, per eye, 11.7 mm (8 to 16).
   The core declares it once, as it does the rig's and the target screen's settings, whatever is in
   the profile. `view.iris_mm` and torsion's `iris_radius_mm` go, with no old names kept. Every
   reader reads this one setting: the eye model's three procedures, an average eye's map,
   `gaze.iris` and Calibrate by hand's drawing.
2. **Set by hand, in Calibrate** (decision 1), **in the *Models in effect* card**, not a card of its
   own (the PI: "That screen is going to get crowded!"). Its first row is *Iris width*, left and
   right, typed in, with a lock at its end while it's locked (4). In Calibrate by hand it's also a
   row under each eye's numbers, locked the same way, and the drawn iris and globe follow it. Like
   the participant, it belongs to the subject, not the setup, so changing it doesn't count as a
   change to the profile.
3. **Each model records the width it was made with.** Each eye of `oi/model/eye` gets `iris_mm`,
   and so do `gaze.iris`'s model and an average eye's, beside the pixel size it gave. A recording
   then says which ruler its millimeters came from. A step that reads a model in effect takes the
   model's width, not the setting (torsion's limbus), so it stays consistent with the model's
   scale. A calibration's run keeps the `subject.` settings with the rig's, so fitting a saved run
   again uses the width it was made with.
4. **Locked while calibrated** (decision 2): the width can't be changed while a model made with it
   is in effect (the eye model, `gaze.iris`'s, an average eye's that took its scale from the iris).
   Its lock says why when hovered: "Locked: the eye model was made with it. Clear the calibration,
   or reset that model, to change it." So the width shown is always the one the models in effect
   were made with, and there's nothing to reconcile.
5. **Clear the calibration** (decision 2): a button beside *Save the calibration…* and *Load a
   calibration…* that forgets every model in effect at once, as each model's reset arrow does for
   one; the width unlocks. Every run is saved, so *Load a calibration…* can put it back.
   **Loading a calibration brings back its width**, which follows from the lock: the setting takes
   the loaded models' width, per eye, locked.
6. **Torsion's image radius goes too** (decision 3): torsion reads the iris's outline, from a basic
   iris step or one that finds the iris ([8.13.1](#8131-the-iriss-outline-from-the-eye-model-draft)),
   else 2.4 pupil radii, as now.
7. **The typed-in iris size goes** (decision 4): `iris.manual`, its *Iris diameter* under each eye
   in the Eyes tab, and the *iris-diameter* preview it alone uses. The pixel size at the eye comes
   from the rig, from a step that finds the iris (SAM's), or from Calibrate by hand.
8. **The app's own 11.7 goes:** `calibration.placing` always gives the width.

**What it costs:** nothing per frame. The setting is read when a calibration runs, and torsion
reads the model's width once per model.

**Tested against the truth** (the rendered eyes, whose iris is 11.7 mm wide):

- The setting exists once, the core's, with no calibration in the profile; `view.iris_mm`,
  `iris_radius_mm` and `iris_radius_px` don't exist.
- A grid with the true width gives the truth's pupil distance; with a width 10 % larger it gives a
  pupil distance about 10 % larger, and the gaze is the same within the fit's error. The model
  records the width it used.
- Fitting a saved run again uses the run's width, not today's setting.
- Torsion's ring with the eye model comes from the model's width.
- The width is locked while a model made with it is in effect, and unlocks when it's reset or the
  calibration cleared; loading a calibration sets the width, locked.
- In the app: the row in *Models in effect* and in Calibrate by hand, the lock and its reason,
  *Clear the calibration*.

**Not in this draft:**

- **The scale frame by frame.** The eye model takes its pixel size once, when it's calibrated (the
  iris's median width then). Where the camera's distance changes (a webcam, a phone), a tracked
  iris could give the pixel size on every frame: the true width over the iris's width on that frame.
- **Measuring the width.** With the camera's lens and distance known (the rig), the iris's width in
  the image times the rig's pixel size measures the true width, which could be offered instead of
  typing it.
- **Taking the scale from the glints instead.** The cornea's size against the glints' spacing gives
  a scale too, with its own assumption (the cornea's radius).

**Questions**

1. *Answered (decision 1, below):* in Calibrate.
2. *Answered (decision 2, below):* locked while calibrated.
3. *Follows from decision 2:* loading a calibration brings its width back, locked.
4. *Answered (decision 3, below):* it goes.

**Decisions** (the PI, 2026-11-16):

1. **Set in Calibrate,** and in a row under each eye's numbers in Calibrate by hand; not in the
   Eyes tab. Drafted as a card of its own, *The subject*; it became a row of *Models in effect*
   when the PI said the screen would get crowded.
2. **Locked while calibrated:** the width can't change while a model made with it is in effect;
   clearing the calibration, or resetting that model, unlocks it. A *Clear the calibration* button
   forgets every model in effect at once. The PI: "How about being locked and only unlock if
   calibration is cleared or reset. Which is an option that maybe we should have."
3. **Torsion's image radius goes:** `iris_radius_px` is removed; without an iris step's ellipse,
   torsion reads the iris's width in the image from `oi/iris/size` (the Eyes tab's *Iris
   diameter*), else 2.4 pupil radii. *Changed by decision 4:* torsion reads the outline only
   (8.13.1), else 2.4 pupil radii.
4. **The typed-in iris size goes** (`iris.manual`, the Eyes tab's *Iris diameter*, in pixels). It
   gave the pixel size at the eye by matching a circle to the iris, which Calibrate by hand does
   better, in Calibrate, and the rig and the steps that find the iris give it otherwise; no built-in
   profile used it, and it was one more iris number in another place. What's lost: a one-target
   regression's average eye takes the rig's pixel size instead of one set per subject. The PI agreed
   2026-11-16 ("ok"), unsure whether to keep it. **The circle to match moves to Calibrate by
   hand:** the iris drawn over the eye (an ellipse when the eye is turned), sized by dragging the
   globe's edge. Matching it sets how big a pixel is, never how wide the iris truly is, so the
   *Iris width* row has no circle of its own: the true width is measured, or 11.7.

**As built (2026-11-17)**

- **The setting:** `subject.iris_mm`, per eye (11.7 mm, 8 to 16), declared by the core
  (`declare_subject`, in `eye_model.hpp`) in the tracker and when a saved run is fitted again;
  read by path (`subject_iris_mm`) as the rig's settings are, so no plugin declares it and it shows
  in no step's card. `view.iris_mm`, torsion's `iris_radius_mm` and `iris_radius_px`, `iris.manual`
  and the *iris-diameter* preview are gone, with no old names. It's in the profile's settings like
  the participant, and like it not counted as a change to the profile; the Settings view has it in
  *This subject*, eyes side by side.
- **What each model records:** `iris_mm` beside `mm_per_px` in each eye of `oi/model/eye` (always:
  its pixel size, its drawing by hand and torsion's limbus come from it; an eye without it isn't an
  eye model), in each eye of `gaze.iris`'s model, and in an average eye's group when it took its
  scale from the iris (`from_iris`). `model_iris_mm` reads it.
- **The width a calibration uses** (`iris_width`): the one the models in effect were made with,
  when one was (the eye model's first), else the setting. So a model in effect and the next one
  always share one ruler, a refit uses the run's models before and settings, and the lock and the
  fits can't disagree.
- **The lock:** `iris_locks` finds, per eye, the model in effect made with a width; `settings.set`
  refuses another value for that eye with the reason, "Locked: the eye model was made with it.
  Clear the calibration, or reset that model, to change it." (another model's name in place of the
  eye model's when it's the one), and the tracker sets the setting to the models' width whenever
  they change through a command (a fit, a calibration loaded, a recording opened or closed, a
  profile or settings loaded while a recording's models stay). `calibration.list` gives
  `subject.iris_mm` per eye: `mm`, and `locked` with `model` and `reason`. Loading a calibration
  with another width than a model still in effect forgets that model (an event says so), so every
  model in effect has one ruler.
- **Clear the calibration** is `models.reset {}`, which existed; the button is beside *Save the
  calibration…* and *Load a calibration…*.
- **Runs:** a calibration's saved run keeps the `subject.` settings with its own, the display's and
  the rig's; `calibration.refit` declares the subject's settings and loads the run's.
- **Torsion** with the eye model rings out to 85 % of half the model's `iris_mm` (11.7 mm wide now,
  where its own radius said 11.8); without it, `oi/iris/ellipse`, else 2.4 pupil radii.
- **The largest pupil is the iris** (2026-11-17, the PI: "lets not make the max pupil size
  editable. It should just be iris size", following the width set in Calibrate):
  `pipeline.pupil.max_radius` and its range with the smallest (*Pupil size*,
  `pipeline.pupil.size`) went, with the *size-min* and *size-max* previews and the five-camera
  profiles' values, no old names kept. `pupil.centroid`'s rays look as far as `iris_radius_px`:
  the width a calibration uses over the pixel size at the pupil, the eye model's when a calibration
  found the eye in that camera (the eye's first view), else the rig's where eyes usually are; the
  whole eye region when neither is known. Worked out again when the settings, the eye model or the
  camera change, not per frame. The step's rays start inside what's seen of the pupil and stop at
  its edge, so how far they may look doesn't move it (on the rendered eyes, the same to 0.001 of a
  radius with the iris as with a radius set a bit above each pupil, UI-SPEC 13.3).
- **The app:** *Iris width*, left and right, typed in (`%.1f mm`), first in *Models in effect*, a
  padlock at its end while locked with the reason as its tooltip; the same under each eye's numbers
  in *Calibrate by hand*, where the drawn iris and globe follow it; `calibration.placing` gives each
  eye's `iris_mm` and the app has no width of its own.
- **Tested against the truth** (`test_eye_model.cpp`, rendered eyes, whose iris is 11.7 mm wide;
  a test step gives the iris's width in the image, 11.7 mm over the truth's pixel size, as SAM's
  would): a grid with the true width gave a pupil distance of 10.44 and 10.50 mm (truth 10.4) and
  gaze within 0.22° of the truth; with the width 10 % larger, 11.52 mm for both eyes (1.10 and 1.097
  times) and gaze within 0.11°; the first run fitted again with the setting at 12.87 mm used its
  own 11.7 mm and gave the same pupil distance. Torsion's ring on the rendered eyes with the eye
  model is the model's width within 2 % (`test_rendered_eye.cpp`). On synthetic eyes: the width
  recorded, locked (refused, with the reason), unchanged by the same value, unlocked by *Clear the
  calibration* and by resetting the eye model, and brought back locked by loading the saved
  calibration; a model in effect's width used over the setting; the setting the core's with no
  calibration in the profile, and no old names.
- **Not built:** the scale frame by frame, measuring the width from the rig, the glints' scale
  (*Not in this draft*); 8.13.1, the iris's outline from the eye model.

#### 8.13.1 The iris's outline from the eye model (draft)

**Status:** drafted 2026-11-16, with two questions at the end; question 2 answered the same day
(decision 2); nothing built. The PI: "the torsion
needs the outline though. So maybe we need a basic iris module that just puts the iris around the
pupil using the iris size from the calibration and that is what the torsion uses. So potentially the
iris would not need to be centered on the pupil".

**What's there now.** Torsion samples the iris on rings from the pupil's edge to near the limbus,
always around the pupil's center ([8.5.1](#851-torsion-from-the-iris-pattern)), and works out where
the limbus is by itself, three ways:

- with the eye model, from its own iris radius (5.9 mm, going: 8.13, decision 3);
- without the eye model, from an iris step's ellipse (SAM's, the webcam's), else from a radius typed
  in px (going too), else 2.4 pupil radii.

Nothing tells it where the iris is; it assumes the iris is centered on the pupil. The eyelids do
the same for their scale (the iris ellipse's width, else 2.4 pupil diameters). The plan was always
that torsion reads `oi/iris/ellipse`, whatever step gives it ([3.4](#34-ids-and-names)).

**Proposed: a basic iris step, `iris.eye_model`** ("Iris from the eye model"), in the core, one per
view, after the pupil:

1. **It gives the iris's outline,** `oi/iris/ellipse`, on every frame: the limbus as the eye model
   in effect shows that eye, from the frame's pupil and the width the model was made with, as
   Calibrate by hand draws it (`eye_drawing`). Without an eye model, not measured (the typed-in iris
   size it would have drawn from goes, 8.13, decision 4).
2. **Not centered on the pupil.** In the eye model the limbus is 10.86 mm from the center of
   rotation, further out than the pupil (10.4 mm). So when the eye turns, the iris's center in the
   image moves away from the pupil's: 0.23 mm at 30°, about 5 px at 0.045 mm per pixel. It's an
   ellipse, narrower the more the eye is turned from the camera. The model doesn't know a subject's
   pupil off the iris's center; a step that finds the iris in the image does.
3. **Not the iris's size.** It doesn't write `oi/iris/size`, the iris's width measured in the image:
   that's where a calibration takes the pixel size from (8.13), and an outline made from the model's
   pixel size would only give the model back its own.
4. **Torsion reads the outline only,** from this step or from one that finds the iris in the image:
   its rings go from the pupil's edge to the outline, around the outline's center (decision 2;
   [8.5.2](#852-raw-torsion-in-the-image-torsion-in-3d-from-the-eye-model-draft)). Its own limbus goes, and so does its reading of
   `oi/iris/size` (8.13, decision 4). Without any outline, 2.4 pupil radii around the pupil, as now.
5. **The eyelids get their scale from it** (they read the outline already), and the app draws it as
   the step's overlay: where torsion samples.
6. **Profiles:** each one with torsion gets the step (the demo videos, the rendered eyes). The demo's
   torsion reference, loaded with its profile, is remade, since the rings change.

**What it costs:** per frame and eye, the drawing's arithmetic, a few square roots: microseconds.

**Tested against the truth** (the rendered eyes, which draw their limbus):

- The outline within a pixel or two of the rendered limbus with the eye straight at the camera and
  15° and 30° off it; its center off the pupil's by the model's amount.
- Torsion with the outline from this step is as good as now (8.5.1's numbers).
- Torsion with its rings around the outline's center on eyes whose pupil is off the iris's center
  and changes size (the rendered eyes would need such a pupil): no torsion from the pupil moving.

**Questions**

1. **Name and place:** `iris.eye_model`, a core step, "Iris from the eye model" (recommended)?
2. *Answered (decision 2, below):* around the iris's center.

**Decisions** (the PI, 2026-11-16):

2. **Torsion's rings go around the iris's center,** the outline's, not the pupil's: "I think iris
   center makes the most sense for the image computation." With it, torsion splits into a raw
   rotation in the image and the torsion in 3D from the eye model
   ([8.5.2](#852-raw-torsion-in-the-image-torsion-in-3d-from-the-eye-model-draft), draft).

### 8.14 The cameras' models and the head model, in place of the rig (draft)

**Status:** discussed with the PI 2026-11-18 (decisions 1 to 8, below); not built. Revises 8.9.1
(the lights are the rig's) and 8.12's rig's usual eye.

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
| **The cameras' model** | each camera: its lens (focal length, pixel size, principal point, sensor size, distortion), its pose, whether it sees through a mirror, what it's fixed to, and its lights | the point between the eyes with the head at rest: the rig's frame | the setup: typed in (`rig.camera<N>.*`), or the source's own (a rendered rig) | a model with a part per camera (as `oi/model/eye` has one per eye), given by the cameras' source |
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
2. **Each camera lists its lights:** those whose reflections it sees, placed as the camera is, a
   light two cameras see listed by both, fixed to what its camera is fixed to (*"maybe it is ok to
   replicate each light in each camera, that may be cleaner"*). Revises 8.9.1 (2026-11-11: the
   lights are the rig's, not each camera's) and `rig.lights_fixed_to`.
3. **Cameras placed from the point between the eyes, the shift included:** *"it's ok to include
   the shift in the camera coordinates"*: a goggle's camera has its 31.5 mm or so to the side in
   its place. A camera that sees both eyes is placed so already.
4. **No eye distance setting:** *"rig should definitely not have that in there"*. `rig.eye_distance`
   goes: before a calibration the typical head's, after it the head model's. The rendered eyes'
   subject keeps its own (a setting of that source: the simulated truth).
5. **The head model is a model of its own,** fitted by the 3D eye model's calibration (one step
   fits both, 3.3): each eye in the head's frame and the head found, today inside `oi/model/eye`.
   `head.fixed`, `head.slip`, the regressions and the globe's accessor read it.
6. **The cameras' model is the cameras' source's output,** of the model kind, made from the
   settings `rig.camera<N>.*` (still where the rig is typed, Settings · Rig): a step that needs a
   camera's geometry reads it as an input (3.3), not the settings. The rig's box in the Data
   pipeline becomes the cameras' output.
7. **Settings · Rig draws the head,** a sphere as the Monitor's head view draws it, with the eyes in
   it from the head model (the typical head until a calibration finds this subject's).
8. **An eye-distance slider in Settings · Rig, for display only:** to see where the cameras and the
   lights fall against eyes further apart or closer (*"may become handy. It just needs to be clear
   that is for display only"*). Said so beside it; never kept, never read by a step.

**Built in this order:** (a) the head model (decisions 4 and 5); (b) the cameras placed from the
point between the eyes, each with its lights (decisions 2 and 3), the settings changed without
aliases and the sources giving theirs so; (c) the cameras' model (decisions 1 and 6): about 60
reads of the rig's settings move to the model, each decoded once when it changes; (d) Settings · Rig
(decisions 7 and 8).

**Later:** the screen as the target display's model; the eye's regions (the PI: *"Eye regions is a
mess"*, without copies), 3.2.

## 9. Frame sources

Unchanged from [SPEC 12](SPEC.md#12-plugins) and the current code, described as outputs: frames,
the **views** (which camera and region shows each eye, see [4.1](#41-views)), capabilities, and
for seekable sources pause, seek and step. A source may also **output measures directly** (a
smart camera, an FPGA, a headset's head pose, see [SPEC 22.1](SPEC.md#221-fpgas-and-smart-cameras)):
it declares them like a stage, and steps read them from the step `source` (9.1). A sensor at a
rate of its own (an IMU, a head tracker) is a source of its own (9.2, draft).

### 9.1 A source's own outputs

**Status:** agreed and built 2026-11-11, for the Varjo headset's head pose and gaze
([VARJO-SPEC 10](VARJO-SPEC.md#10-the-head-and-varjos-gaze-from-the-source), whose
decisions in 10.8 are this design). **As implemented** notes below say how. Before it, a source declared only its settings, handed
over images, wasn't a producer in the step plan, and a recording replayed no measures. A source that
receives measures from its hardware had to pass them to a frame-set step through the plugin's
own memory.

- **Declared like a frame-set step's.** A source may declare outputs (`provide<T>()`, any scope:
  frame set, eye or view) and describe them. It's declared when the pipeline is built (a profile
  loading, Start), so what it gives may follow its settings that apply at Start.
- **Written on the live thread, first.** For each frame set, before the frame-set steps, the core
  asks the source to write its outputs into the sample through its handles, by the set's frame
  numbers and times: one call, made only for a source that declares outputs. The source keeps
  what came with each frame until then, by frame number; it must not block.
- **In the step plan the source is producer 0, step ID `source`,** whatever its type, so
  connections hold when a recording replaces it. Inputs connect to it as to any step (18.3). It
  can't be added or removed: it comes with the source. `pipeline.list` and `source.describe` list
  its outputs; its columns have the plain names, the first producer's (18.8).
- **Recorded in the samples,** as any output: columns in the samples file, the sidecar's `columns`
  naming their `step` as `source`, their definitions in its `outputs` (18.10). A frame set the
  live path skipped ([SPEC 7.3](SPEC.md#73-paths-and-threads)) has no sample, so its values aren't
  kept (VARJO-SPEC 10.8, decision 2: rare, and simpler than a file of their own).
- **Replayed.** The recording source declares the outputs the recorded source gave (the sidecar's
  columns with step `source`), reads those columns from the samples file when it opens, and writes
  each frame's values by frame number: statuses, qualities and values as recorded (to the samples
  file's decimals). A frame with no row gives *not measured*; only what the record list kept
  comes back (by default, everything). Those outputs then have a producer (`source`), and the
  steps connected to it run as they did live. This closes
  [SPEC 16.2](SPEC.md#162-replaying-a-recording)'s open point on measures from the source.
- **Replaces** SPEC 12.2's *provides measures* capability (the declaration says it) and SPEC
  22.1's "the pipeline leaves out the steps that would compute them": with connections nothing is
  left out; a step reads the source's output or another step's.
- **Per frame set only** (VARJO-SPEC 10.8, decision 3). A source gives one value per frame set;
  a stream at its own rate (Varjo's gaze) waits for sensors as sources
  ([9.2](#92-sensors-are-sources-draft), draft, and the streams of [23](#23-time-streams-and-steps-that-read-over-time-draft)),
  not built.

**As implemented:**

- `FrameSource::declare(Declarations&)` and `FrameSource::write(const FrameSet&, SampleBlock&)`,
  both optional; `kSourceStep` (`"source"`). The tracker declares the source first, as producer 0,
  only when it provides something, so nothing changes for a source that gives nothing; the live
  path calls `write()` before the frame-set stages, only then. `StepGroup::Source` runs before the
  four lists and is in none of them; profiles don't list it.
- `pipeline.list`: `source` first in `order`, and in `steps` with `list` `"source"`, its `plugin`
  the source's name, no inputs; it's among an input's `candidates`. `source.describe`'s `outputs`
  add the source's own. The app names it *Source* in an input's menu; the diagram's line comes from
  the source's box. `Capabilities::provides_measures` is gone, from `source.describe` and the
  sidecar too.
- The recording source: `declare()` gives the outputs of the sidecar's columns whose `step` is
  `source` (registering a definition this build lacks from the sidecar's `outputs`); `open()`
  reads those columns from the samples file, as numbers (a status as its code, a label as its
  index); `write()` finds the row by camera 0's recorded frame number at the set's position (also
  in plain playback, where frames are numbered afresh), and writes it through a `SampleTable` of
  the run's layout, matched by column name (`SampleTable::write`, the opposite of `numbers()`),
  made on the run's first frame. `Declarations::provide(const OutputDef&)` declares an output
  known only at run time.

### 9.2 Sensors are sources (draft)

**Status:** draft 2026-11-14, from the PI: "sensors are sources. And the varjo plugin is a good
example of that. I think right now those may come with the frame but maybe we should put them as a
separate source." The PI's answers of 2026-11-15 are under Decisions; a form for devices and
sources is proposed (question 1). Not built. It takes the place of the auxiliary sensors of
[SPEC 12.1](SPEC.md#121-types) (a plugin type of their own, streams at their own rates, files of
their own), none of which is built, and of [15](#15-open-questions)'s question 4. Head-mounted
trackers need it for the head ([8.12](#812-the-eyes-places-parallax-and-the-head-draft)).

**What's there.** A profile has one source: the cameras tracked together
([SPEC 7.3](SPEC.md#73-paths-and-threads)), one frame set per sample. A source may give outputs
with each frame set (9.1): the Varjo headset gives the head's pose that came with each eye-camera
frame, matched by frame number, and Varjo's gaze nearest each frame, one per frame
([VARJO-SPEC 10.8](VARJO-SPEC.md#108-decisions-2026-11-11), decision 3). Nothing reads a sensor at
its own rate.

**Devices and sources** (proposed, question 1; the PI: "it could be that the rig or rig controller
or something is running and splits the data into frames for the camera source and sensor stuff"):

- **A device** is what a plugin opens once and runs: a headset, the cameras on one bus, an IMU, a
  DAQ, a recording being played. It owns the connection and splits what comes in into sources.
  The rig ([8.9](#89-the-camera-calibration)) stays what it is, a description of the geometry with
  no code of its own; the device is what runs.
- **A source is one stream a device gives,** of one of two kinds: **cameras** (frames, their
  views, and their own outputs with each frame, 9.1: `FrameSource` today) or **a sensor**
  (outputs at its own rate, each value with its time). A Varjo headset is one device with three
  sources: its eye cameras, its head's pose, its gaze. A webcam, or a set of Teledyne cameras, is
  one device with one camera source; an IMU, one sensor source; later a scene camera, a camera
  source that runs free (SPEC 7.3, [SPEC 22.3](SPEC.md#223-head-mounted-and-scene-cameras)).
- **The profile lists sources:** `"sources": [{"type": "varjo.cameras"}, {"type": "varjo.head"},
  {"type": "varjo.gaze"}]`, in place of `source` (no backward compatibility). Sources of one device
  share it, opened once. Leaving a source out is how a profile does without it
  (`source.varjo.gaze` goes).
- **Cameras get a role, not a kind of their own:** the profile's camera source makes the frame
  sets, which pace the samples, one sample per frame set as now (one camera source tracked per
  profile, for now). Every other source is read at the frame set's time (below).
- **In the step plan,** each source is a producer under its name in the profile (its type; a
  second of a type numbered, as steps are), and inputs connect to it as to any step
  ([18.3](#183-connections)). A recording gives each source back under the same name, so the
  connections hold: it's a device whose sources are the recorded ones (cameras from the videos,
  sensors from their files). Videos in place of cameras
  ([SPEC 16.1](SPEC.md#161-videos-replace-cameras)) replace only the camera source.
- **The auxiliary sensor stops being a plugin type** (SPEC 12.1; SPEC 8's *aux sample*): a sensor
  is a source.
- **Time:** each value comes with its time on the engine's clock, the offset and drift fitted as
  for cameras (SPEC 7.3, [SPEC 17.1](SPEC.md#171-timestamps)). A source says its rate.

**Read at the frame set's time.** A step reading a sensor's output gets its value at the frame
set's time (the exposure's):

- live, the newest value at or before it, never waiting; a value an earlier frame set already had
  is *held* (a sensor slower than the cameras); none within two of the sensor's periods, *not
  measured*;
- when reprocessing, the same rule (decision 1), so the numbers are the ones that ran live;
  interpolating between the values on either side waits for steps that read over time
  ([23](#23-time-streams-and-steps-that-read-over-time-draft));
- a step that needs a sensor's whole stream at its rate (a VOR gain from a 1 kHz gyroscope) is an
  analysis plugin; how it reads a stream is question 5.

**Recorded at its own rate:** a file per sensor in the session folder (`<session>_<source>.tsv`,
as [SPEC 15.1](SPEC.md#151-session-folder) sketches with `session01_imu.tsv`): its time, then its
outputs' columns, named as the samples file's; the sidecar lists it, with its outputs' definitions.
The value each frame set read is in the samples file too, as any input's (question 3). Playing a
recording, each sensor's file is replayed as that source, by its times.

**Varjo:** two ways to give the head's pose.

- **With each eye-camera frame** (9.1, today): exact, matched by frame number, if the SDK's pose
  is that frame's ([VARJO-SPEC 9](VARJO-SPEC.md#9-open-questions), question 2); only at the
  cameras' rate, and lost with a frame the live path skipped.
- **A source of its own** (*Varjo head*): the headset's pose at its own rate, matched by time and
  recorded whole; only as exact as the two clocks agree.

Decided (decision 2): **a source of its own,** *Varjo head*, even if somewhat artificially. The
device takes the pose that came with each eye-camera frame and gives it as the head source's
value at that frame's time, so the frame set's read finds exactly it; if the SDK gives the pose at
a rate of its own, the same source gives that instead. Varjo's gaze likewise (*Varjo gaze*), at
its own rate, in place of one value per frame (VARJO-SPEC 10.8, decision 3). 9.1 stays for what
truly comes with a frame and has no rate of its own (a smart camera's measures).

**In the app:** the Data pipeline starts with a box per source; *Add* offers sources as a kind
([UI-SPEC 13.4](UI-SPEC.md#134-adding-to-the-data-pipeline)); a sensor's outputs are Monitor panels
like any output's, plotted at the samples' rate (at the sensor's own: later).

**What it costs:** per frame set, one lookup per sensor something reads; per sensor, its thread or
callback filling a buffer, and its file while recording.

**Built in this order:** devices, and several sources in a profile; a sensor's buffer and the read
at the frame set's time; recording and replay; the Varjo device's three sources, first on the
simulated headset (its truth tests the rest), then on the headset, the first real sensor
(decision 3); the head pose box reading the head (8.12); an IMU for goggles, later.

**Open questions**

1. **Devices and sources** (proposed above, the PI having asked for a suggestion: everything a
   source, cameras and sensors as kinds, or cameras treated apart): whether that's the form. And
   whether a profile may have no cameras at all, a sensor only.
2. *Answered (decision 1, below):* the same rule as live, for now.
3. *Answered 2026-11-16 ([23.7](#237-questions-all-decided), question 5): both.* **The samples file:** also each frame set's value (as the Varjo head's columns today: next to
   gaze, easy to analyze), or only the sensor's own file.
4. *Answered (decision 2, below):* a source of its own.
5. **Streams at a sensor's own rate** for analysis plugins and remote clients. The PI: a big
   decision, put off so far, and tied to others. *Taken up in
   [23](#23-time-streams-and-steps-that-read-over-time-draft) (draft),* with how steps depend on time.
6. *Answered (decision 3, below):* the Varjo headset.

**Decisions (2026-11-15, the PI)**

1. **Reprocessing reads a sensor as live does,** for now: the newest value at or before the frame
   set's time. The PI: most of the pipeline is thought of as a calculation per frame, on its own,
   but there's value in steps that depend on time, on the past and, depending on the
   circumstances, on the future (non-causal filtering); interpolating sensors at different rates is
   a small version of that. Drafted in [23](#23-time-streams-and-steps-that-read-over-time-draft).
2. **Varjo's head pose is a source of its own,** even if rather artificially.
3. **The first real sensor is the Varjo headset.**

## 10. What every plugin can declare

Besides its inputs and outputs, each plugin can declare the following, all in the same
`declare()` ([3.10](#310-at-run-time-the-sample)):

- **Settings,** each with type, default, range, units and help ([SPEC 13.3](SPEC.md#133-declared-settings)),
  plus:
  - **per eye** or one value ([UI-SPEC 8.1](UI-SPEC.md#81-per-eye-settings));
  - a **preview** the interface draws on the eye's image while the setting is hovered or changed;
    a setting with one is a subject parameter, shown in the Eyes tab
    ([UI-SPEC 8.2](UI-SPEC.md#82-subject-parameters)): a **tint** of the pixels a gray level
    selects (below it, above it, or a band around it), a **circle** (the setting as its radius,
    diameter or area), or the two circles of a **range** (a min and a max setting). Its values come
    from the setting itself or from other settings by path, and its circles are centered on a
    point output (`oi/pupil/center`) or the image's center. It is data, not code: the plugin
    catalog carries it, so the Help and remote clients see it, and a new stage brings its previews
    with no change to the interface;
  - a **typed** number, one that names something rather than measuring an amount (a port, a
    camera's index): a box to type in, never a slider; and **named values**, values that mean
    something special, shown as words ("All cores" for 0 threads)
    ([UI-SPEC 13.3](UI-SPEC.md#133-setting-controls));
  - **groups:** settings that are one thing (a rectangle's x, y, width and height; a range's
    smallest and largest; a place's azimuth, elevation and distance), declared as a group of a kind
    (`Settings::declare_group`) after its parts. The parts stay settings of their own, with their
    paths; the interface draws the group as one row and changes it as one change, checked as a
    whole ([UI-SPEC 13.3](UI-SPEC.md#133-setting-controls)). Per-eye parts make a group per eye;
  - a **list of points:** a text that holds points ("40 -14 -24; 40 46 -24") names their fields
    (`ParamDesc::points`), and the interface shows a row of number boxes per point, with Add and
    Remove ([UI-SPEC 13.3](UI-SPEC.md#133-setting-controls)).
- **Settings are in physical units, never pixels.** Sizes in mm (a pupil's minimum and maximum
  diameter, a glint's size), areas in mm², speeds in deg/s or mm/s. A pixel count depends on the
  camera, the lens, the distance and the resampling of a view, so a setting in pixels breaks
  whenever any of them changes, and can't be shared between setups. To convert, **every view
  carries its scale** (mm per pixel at the eye), frame by frame, like its corners
  ([4.1](#41-views)):
  - **whoever defines the view gives its scale.** An eye camera barely moves relative to the eye:
    one value per camera, from the source when it knows it (synthetic eyes: exact), else measured
    once (an object of known size). A face stage defines the webcam's views every frame and gives
    their scale every frame too, from the distance it estimates (face size and field of view), or
    better from the iris (about 11.7 mm across); a resampled view's scale follows from its corners
    and its resolution;
  - **a starting value** covers the frames before anything is measured (the first frames, no face
    found): per camera, `cameras.N.mm_per_px`, defaulting by role (a webcam: a typical 600 mm away
    with its field of view). It is only that: a measured scale replaces it;
  - a stage reads its view's scale **every frame** and converts its settings with it, so limits
    in mm follow the subject moving closer or farther. Approximate is enough: limits and
    thresholds, not measures; the scale is recorded per view with the corners.
  Measures stay in image coordinates (px) as recorded; calibration turns them into degrees.
  *Not built:* many settings are still in pixels (the pupil's radii and smoothing, the glints'
  areas, DPI's margins, torsion's iris radius); views carry no scale, and there's no
  `cameras.N.mm_per_px`. The pixel size at the eye comes from the rig
  ([8.9](#89-the-camera-calibration)) or the iris's width, and only calibrations read it.
  **[open]** how a stage that keeps state across frames (a search window, a filter in pixels)
  handles a scale that changes.
- **An overlay** (built 2026-11-14, the PI: "we need a way to declare overlays about the tracking
  itself"; DPI's P1 and P4 were drawn nowhere): what a step draws on the eye's image **all the
  time**, as a list of **marks** made from its outputs' fields (`d.overlay(OverlayMark)`), data, not
  code, so any interface draws them from the sample, a remote one too. Each step's marks are drawn
  in the order the steps run, one over the other; a step may have none. Marks are in image
  coordinates, so they go wherever the image is drawn: an eye's crop, the whole sensor, or the eye
  image a step resampled from a tilted square (the interface maps them through the square). A
  mark:
  - **spot:** a point and, optionally, a number field with its diameter: a ring that size (at
    least a few px), and a label beside it ("P4"); in a list, each item ("glints.position",
    "glints.size"); on a polygon, each point, its diameter from the same place of a vector field
    (torsion's wedges, "wedges", "wedge_size"), unset points none;
  - **cross:** a point (a center);
  - **contour:** a radial field's outline, with gaps where unseen, and small faint dots on the unseen angles;
  - **ellipse:** an ellipse field (full axes, angle in degrees);
  - **outline:** a polygon field, closed (the eyelids, the face);
  - **line:** a polygon field, open, its label at its last point (the torsion spoke);
  - **square:** a point field, its center, with a number field for its side (`size`) and,
    optionally, one for its turn in radians (`angle`): where a step searched.

  With an output, a field by name and a color (`#RRGGBBAA`); optionally a **label** and a number
  field written after it (`value`: "Face 0.93"), the words said when the output isn't measured
  (`missing`: "Pupil not found", said on the eye's image, not drawn), and, for a frame's output,
  the number field naming the camera it's on (`camera`; without it, the first). `plugins.describe`
  gives each plugin's `overlay`; the interface reads the fields by name (`read_output_of_view`,
  `find_field`), so it names no output and draws nothing of its own about what was found. Declared
  now: the pupil (centroid) step its outline and center, the blob finder its glints, DPI's convex
  hull its ellipse and center, its P1 and P4 steps their spots, labelled; the webcam plugin's
  face step (`face.mediapipe`) its outline with the score and its search square, its iris step
  (`iris.mediapipe`) the eyelid outline, the iris ellipse and center; SAM's iris its ellipse and
  center; torsion (`torsion.iris`, the PI 2026-11-15:
  "torsion needs an overlay") a spoke across the iris turned by the torsion found (its angle was
  written at its end until 2026-11-17: the PI didn't want the number), with no words when it isn't
measured (*Torsion not measured* was said until 2026-11-17: the PI didn't need it on the eye). Its output also carries the ring
  of iris it reads (its inner and outer edges) and the 12 wedges the torsion is fitted from with
  their weights in the fit, as polygons and a vector in the shapes file, so the samples file and its
  Monitor panel keep only the angle. Those were drawn too (2026-11-15) and aren't since 2026-11-17
  (the PI: "just the horizontal line is fine"): kept in the output for debug images. A setting's **preview** is the other kind of
  drawing: made from settings, shown only while the setting changes
  ([UI-SPEC 8.2](UI-SPEC.md#82-subject-parameters)).
- **Traces:** which of its measures can be shown as Monitor panels, with units and a suggested
  scale ([UI-SPEC 6.1](UI-SPEC.md#61-trace-panels)).
- **Commands** for the remote API ([SPEC 14](SPEC.md#14-commands-and-remote-control)).
- **One optional panel** with its own draw function, shown in the Debug or Monitor tab, for
  things the declared pieces can't show (a torsion polar plot, calibration targets). Everything
  else in the interface is drawn by OpenIris 2 from the declarations.
- *Not built:* traces, commands and the panel. The Monitor offers any output by its ID, a line
  per number field with its definition's units ([UI-SPEC 6.1](UI-SPEC.md#61-trace-panels)); only
  a source kind adds commands (`source.<name>`, and `<name>.list` for one that lists its devices).
  `declare()` also gives what this list leaves out: the events a plugin emits (`emits`), its
  procedures, and the images it uses and gives (`uses`, `gives`). A source
  declares its settings in `declare_settings()`.

## 11. Defining and documenting

### 11.1 Output definitions

- **Each output is defined once, in its own small JSON file,** independent of any plugin (for
  example `docs/outputs/oi/pupil/center.json`): its ID, display name, descriptions, its fields with units and help, array
  sizes. Producers and consumers both refer to it, as with ROS's message files
  ([12](#12-prior-art)). The core's library is `docs/outputs/`; a plugin's own is its
  `outputs/` folder (`plugins/dpi/outputs`, [18.10](#1810-output-definitions-load-with-their-module)).
- JSON, like profiles and recording sidecars: one format, already read by C++, Python and MATLAB.
- **The build generates the C++ structs** from these files, with a small C++ tool run by CMake,
  so a plugin can't write a field that isn't defined, and recording sidecars take their column
  descriptions from the same files ([3.10](#310-at-run-time-the-sample)).
- **A measure's definition says where it lives** (`"scope"`): per view, per eye or per frame set,
  which decides how many of it each sample holds.
- A plugin that publishes a new output adds its definition file. Changing a definition's fields
  means a new ID ([3.4](#34-ids-and-names)).

```json
{
  "id": "oi/pupil/center",
  "name": "Pupil center",
  "kind": "measure",
  "scope": "view",
  "user": "Where the center of the pupil is in the image.",
  "developer": "Area centroid of the pupil region, image coordinates (SPEC 9.1, 10.2).",
  "fields": [
    {"id": "center", "name": "Pupil center", "type": "point", "units": "px"}
  ]
}
```

### 11.2 Two levels of description

Every plugin, output, setting and model has two descriptions (*as built,* a setting has one, its
`help`, beside its label):

- **For users:** what it does and when to use it, in plain words ("Finds the pupil. Works for
  most desktop eye trackers with infrared light.").
- **For developers:** the contract and how it works: inputs, outputs, models, the algorithm,
  assumptions, references.

A plugin also has a **short line** (2026-11-14): what it gives, in at most 60 characters, for lists
where a whole description is too long ("Head pose typed in, for a chin rest or bite bar"). It is
declared with the others, `describe(name, summary, user, developer)`, and `plugins.describe` gives
it as `summary`; the Add card and the Settings view show it ([UI-SPEC 13.4](UI-SPEC.md#134-adding-to-the-data-pipeline)).
A test checks every plugin has one.

### 11.3 Where the documentation appears

All three are generated from the declarations and definition files, so they can't drift from the
code. **As built:** `openiris2 --describe [plugin]` prints `plugins.describe`'s JSON (with `kinds`
and `modules`) rather than readable text; remotely, `plugins.describe` and `outputs.describe`; the
app's Plugins help reads the same. *Not built:* the generated reference pages
(`docs/outputs/README.md` is written by hand).

- **A describe command:** `openiris2 --describe pupil.centroid` (and the same through the remote
  API) prints a plugin's descriptions, inputs, outputs, settings and models, like GStreamer's
  `gst-inspect` ([12](#12-prior-art)).
- **Generated reference pages:** the build writes a Markdown page per plugin and per output into
  `docs/`: fields, units, which plugins produce and use it.
- **In the app:** hovering a plugin, output or setting shows its user description (the developer
  one on request); the plugin picker lists what each plugin needs and provides, and why one can't
  be used.

## 12. Prior art

The structure in this document is a known pattern, a **dataflow graph** ("pipes and filters"),
and it borrows from mature frameworks:

| Here | MediaPipe | GStreamer | ROS |
|---|---|---|---|
| A plugin declares inputs and outputs | a calculator's `GetContract()` | an element's pads | a node's topics |
| Checked when a profile loads | graph validation | caps negotiation | — |
| Output definitions in their own files | — | — | message files (`.msg`) |
| Output IDs namespaced by type library | — | — | `package/msg/Type`, plus a type hash |
| Models | side packets | properties | parameters |
| Feedback through models | back edges | — | — |
| Views (per eye, per camera) | loop calculators | — | — |
| Running a step per eye or camera, and joining ([19](#19-eyes-views-and-where-steps-run-draft)) | `BeginLoop` / `EndLoop`; inputs wait for one timestamp | `tee`, aggregators; DeepStream's `nvstreammux` batches cameras | one node per namespace; `message_filters` pairs by time |
| Describe command | — | `gst-inspect` | `ros2 interface show` |
| Profiles | graph configs (`.pbtxt`) | pipeline descriptions | launch files |

- **MediaPipe** (Google) runs graphs of *calculators*; its face and iris tracking is the webcam
  case of [4](#4-views-and-scopes): face → landmarks → eye crops → iris per eye.
- **GStreamer** is the standard media-pipeline framework on Linux; its elements' declarations
  are their documentation.
- **ROS** (the Robot Operating System, a framework for robot software) splits a robot into small
  programs that publish and subscribe to named topics, whose message types are defined in their
  own files.
- In eye tracking, **Pupil Labs** Pupil Capture orders its plugins by a number and fits its 3D
  eye model over time (models, [3.3](#33-models)); **Bonsai** is a dataflow language used in
  neuroscience labs.

**What's specific to OpenIris 2,** and why it doesn't adopt one of these frameworks:

- **Lists of steps** instead of a general graph: each input connected by output ID, the order
  worked out once when the pipeline changes, and no loops ([18](#18-steps-and-connections-not-slots)).
- **Latency:** the general frameworks schedule each node on a thread pool and queue data between
  nodes, which costs time and adds jitter. OpenIris 2 runs a view's stages back to back on one
  thread, which is how it reaches a 0.2 ms median at 1000 Hz.
- **Eye-tracking semantics:** views, held values, measures that become documented columns, and
  recordings that can be re-processed with other plugins and models.

Models from these frameworks (MediaPipe's face landmarks, for example) can still run inside an
OpenIris 2 stage.

### 12.1 Splitting into views and joining them

How others run a step once per camera or eye, and bring the results back together (the problem
of [19](#19-eyes-views-and-where-steps-run-draft)). From what these frameworks document; not
measured here.

- **ROS:** the same node is launched once per camera, each under its own namespace (`/left/…`,
  `/right/…`); how many is up to the launch file, not to what the cameras see. A node that needs
  several inputs (`stereo_image_proc`: depth from the left and right images) pairs their messages
  with `message_filters`, by equal or nearby time stamps. There is no notion of an eye or a view:
  every connection is a named topic. Each node runs when messages arrive, with no lock-step per
  frame, so order and latency aren't guaranteed, and each hop costs time that a 1000 Hz tracker
  can't spend.
- **MediaPipe** (the framework, not only its models) is the closest. A calculator with several
  inputs waits until each has a packet with the same time stamp: joining is the default. Splitting
  is explicit: `BeginLoop` and `EndLoop` calculators run a subgraph once per item found (each face,
  each hand) and collect the results into a list.
- **Bonsai:** joins are operators the user picks (`Zip` pairs by arrival, `WithLatestFrom` and
  `CombineLatest` by latest value); a branch per camera is copied by hand. Flexible, but the wrong
  operator quietly pairs frames from different moments.
- **GStreamer and NVIDIA DeepStream:** `tee` splits a stream, aggregators join. DeepStream's
  `nvstreammux` **batches** the frames of several cameras, so one call of a network processes all
  of them, much faster than one call each.

**What OpenIris 2 takes from them:**

- **Joins by the same frame set, not nearby times** (as MediaPipe): the sync thread already makes
  frame sets, so a join waits for the same instant and never pairs two moments.
- **How many times a step runs comes from the setup** (unlike ROS's launch files): from the views
  that what each camera sees makes ([19.4](#194-cameras-and-views)).
- **Batching** (as DeepStream): a step declared per view may ask for all its views at once, to
  run its network once per frame ([19.7](#197-not-in-this-draft-open); not built).

## 13. Changes to the main specification

| SPEC | Was | Now |
|---|---|---|
| [8](SPEC.md#8-data-model) | A FrameSet maps each eye to a region of a frame | Views: one eye in one camera, possibly several per eye, possibly resampled, possibly defined per frame by a stage ([4.1](#41-views)) |
| [8](SPEC.md#8-data-model) | A sample is a fixed structure of measures per eye | A sample is laid out when the profile loads from the outputs its plugins provide, written and read through handles ([3.10](#310-at-run-time-the-sample)) |
| [10.1](SPEC.md#101-core-measures) | Only core measures can be required; plugin outputs are extension columns nothing may depend on | Any plugin can publish outputs, required by ID ([3.4](#34-ids-and-names)) |
| [11.1](SPEC.md#111-steps) | A pipeline processes the image of one eye | Stages have a scope: one view, all views of an eye, or the frame set ([4.2](#42-scopes)) |
| [11.1](SPEC.md#111-steps) | A fixed sequence of slots, zero or one stage each; dependencies follow from position (until 2026-11-10) | Lists of steps, any number, several may produce one output; each input connected to a step that produces its ID; the order follows from the connections ([18](#18-steps-and-connections-not-slots)) |
| [11.2](SPEC.md#112-sharing-work) | Intermediate images cached when a step first asks | Images are stage outputs, produced every frame, passed to later stages ([3.2](#32-images)) |
| [11.3](SPEC.md#113-rates-and-state) | Each step can have its own rate, managed by the core | Rates are internal to the stage; measures are held between updates ([6.3](#63-rates-are-internal)) |
| [11.4](SPEC.md#114-overlays-and-timing) | Each step draws its own overlay | Overlays are drawing commands made only when the interface draws ([10](#10-what-every-plugin-can-declare)) |
| [12.1](SPEC.md#121-types) | Plugin types with "provides" and "requires" | One rule: every plugin declares inputs and outputs; models carry feedback ([2](#2-one-rule-inputs-and-outputs)) |
| [12.4](SPEC.md#124-building-and-loading) | Each plugin can declare its own UI panel | Declarations first; one optional panel ([10](#10-what-every-plugin-can-declare)) |
| [12.4](SPEC.md#124-building-and-loading) | Plugins are compiled into the application; loading at run time may come later, for cameras only | Every kind of plugin can be a module loaded at start-up, or built in; the core keeps the basics ([17](#17-loading-plugins)) |
| [15.3](SPEC.md#153-data-files) | Core columns always present; extension columns declared by plugins, all recorded | The recording is a consumer: the profile lists the outputs to record by ID; core columns always present ([3.8](#38-consumers-recording-streams-remote-clients)). *As built:* only what's produced and listed, core or not; **[open]** ([SPEC 23.1](SPEC.md#231-in-this-specification), question 9) |

## 14. Decisions

A log: later rows revise earlier ones. Where the code or a later decision differs, the row says so
in parentheses (2026-11-15).

| Date | Decision |
|---|---|
| 2026-11-08 | Any plugin can publish outputs that later plugins require. |
| 2026-11-08 | Outputs are measures (numbers, kept) or images (one frame, passed to later stages). A stage can provide any number of outputs. |
| 2026-11-08 | Image outputs can be recorded and viewed live in a Debug tab; debug-only images are computed only when watched or recorded. (Not built: [3.2](#32-images).) |
| 2026-11-08 | Each plugin provides an overlay as drawing commands, made only when the interface draws. (Since 2026-11-14 declared marks from its outputs: [10](#10-what-every-plugin-can-declare).) |
| 2026-11-08 | Outputs are named by what they are, not by the plugin; a name means a fixed field list. |
| 2026-11-08 | Plugins are declarative, with one optional panel of their own. |
| 2026-11-08 | Analysis plugins run in profile order, checked when the profile loads. (Since 2026-11-10 by their connections, [18.4](#184-the-order-steps-run-in).) |
| 2026-11-08 | Stage rates are internal to the stage; every measure is available every frame, marked `held` when repeated. (No stage holds yet: [3.1](#31-measures).) |
| 2026-11-08 | Image outputs are produced every frame or not at all. |
| 2026-11-08 | Stages are not necessarily per eye: work on the whole frame set (face detection, the webcam case) comes first, as frame-set stages in profile order, and can define the views. |
| 2026-11-08 | The unit of eye processing is a view (one eye in one camera); several cameras per eye give several views. One kind of stage declares its scope: one view (default), all views of an eye (joint, opt-in per slot), or the frame set. |
| 2026-11-08 | Every plugin, sources and calibration included, declares inputs and outputs. Per-frame outputs flow forward only; feedback goes through models fitted from past frames, applied from the next frame on. |
| 2026-11-08 | A view's region is four corners in the camera image (outer pixel edges, ordered from the image's top-left, clockwise); an upright rectangle needs no copy, any other quadrilateral is resampled by the stage that reads it, at its own resolution and with its own flip. Measures are mapped back to camera coordinates and the corners are recorded. |
| 2026-11-08 | Outputs are defined once in their own JSON files, independent of plugins (as in ROS); the build generates C++ structs and column descriptions from them. |
| 2026-11-08 | Outputs, their fields, settings and plugins have a unique ID (stable, used by code, profiles, recordings) and a display name (for people). Output IDs are namespaced by type library (`oi/pupil`, `dpi/p4`), not by producer, and carry a hash of their fields. |
| 2026-11-08 | Outputs are small facets with their own IDs (`oi/pupil/center`, `/size`, `/contour`, `/ellipse`), not one output per thing. Different stages may provide different facets of the same thing; each facet has one producer and its own status. Derived facets (an ellipse from a contour) come only from explicit stages. |
| 2026-11-08 | Core outputs, defined by OpenIris 2 with standard columns and built-in support: pupil, glints, eyelids, iris, torsion, head, gaze. |
| 2026-11-08 | Geometry types for fields (point, ellipse, radial, profile, polygon), each with a fixed recorded form and a built-in drawing. |
| 2026-11-08 | Calibration (draft): collect tagged samples, fit models in one or more steps, apply on every frame. References (zero) are one-target fits; blended calibrations are several steps on one collection. |
| 2026-11-08 | Models are small and separate (eye, kappa, gaze, reference, display), each with a version and a source (default, fitted, typed in, loaded). |
| 2026-11-08 | Calibration targets go through a presenter, local or remote (either side may lead), separate from the protocol that picks them. (Presenters not built: [8.3](#83-targets-and-presenters).) |
| 2026-11-08 | Recording, streams and remote clients are consumers: each chooses outputs from the same catalog by ID (wildcards allowed). Core outputs are always recorded; timing, events, settings changes, models and calibration samples are always kept; recording an image turns it on; recording chooses what is kept, not what is computed. (Revised the same day: only what's produced, [3.8](#38-consumers-recording-streams-remote-clients); always present core columns are **[open]**.) |
| 2026-11-08 | Stages declare which pixels they read: luminance (works on any camera) or color (SPEC 8.1). |
| 2026-11-08 | Orientations are a quaternion plus an `euler` field: three angles named by the axis they rotate about (z, y, x), in a sequence written in the standard notation (Fick `ZYX` by default, Helmholtz `YZX`…), chosen by the profile and stated in the sidecar. |
| 2026-11-08 | Two levels of description, for users and for developers, shown by a describe command, generated reference pages and the app. |
| 2026-11-08 | Follow the dataflow-graph pattern and borrow its vocabulary, but keep OpenIris 2's own small engine, for latency and simplicity. |
| 2026-11-08 | Settings are in physical units (mm, mm², deg/s), never pixels. Every view has an approximate mm-per-pixel scale from the start (per camera, from the source or a default by role, corrected or measured by the user; resampled views derive theirs), and stages convert their settings with it. Measures stay in image pixels. (Not built: [10](#10-what-every-plugin-can-declare).) |
| 2026-11-08 | The scale belongs to the view, frame by frame, given by whoever defines the view (a source for eye cameras, a face stage for a webcam, from the distance or the iris); a per-camera value is only the starting value until something measures it. Settings in mm then follow the subject's distance. |
| 2026-11-08 | Events are a fourth kind of output: sparse, with the time it happened and the time it was decided, recorded in the events file. They go only to consumers (recording, remote clients, streams, the interface), never to plugins; how a plugin decides to emit one is up to it. |
| 2026-11-08 | Outputs are held at run time in a sample laid out when the profile loads: one slot per output instance, written and read through typed handles, so a plugin can write only what it declared. Samples are pooled and shared by reference. Consumers (recording, remote, shared memory, LSL) work from the layout's field table. |
| 2026-11-08 | The C++ types for outputs are generated from the JSON definitions by a small C++ tool run by CMake; libraries of definitions outside OpenIris 2 do the same. |
| 2026-11-08 | Each plugin declares everything (settings, inputs, outputs, models, events) in one `declare()`; that is its contract, with no separate registration. |
| 2026-11-08 | A measure's definition states where it lives: per view, per eye or per frame set. |
| 2026-11-08 | A sample is ready twice: published (stages and calibration, on the live thread) and complete (analysis outputs added, on the analysis thread). Each consumer gets it at the earliest moment its chosen outputs are there; the recording writes complete samples. (The second moment isn't built: [3.10](#310-at-run-time-the-sample).) |
| 2026-11-09 | Column names come from the output IDs: eye, ID without `oi/`, field path; a field named like its facet or family left out; list items numbered from 1 (`left_pupil_center_x`, `left_glints_2_position_x`, `head_orientation_euler_z`). |
| 2026-11-09 | Every recorded output has a status column (`held`, `not_tracked` included); a quality column only when its definition says what its quality means (`"quality"` in the definition). |
| 2026-11-09 | Remote samples (TCP and UDP) are flat JSON objects keyed like the samples file's columns, timing included (`frame_number`, `hw_timestamp`, `host_time`, `latency`). |
| 2026-11-09 | A stream that names no outputs gets a core set: `oi/pupil/center`, `oi/pupil/size`, `oi/gaze/angles`, `oi/head/orientation`. |
| 2026-11-09 | Shared memory is self-describing (version 2): field names in the header, records of float64, a generation counter that tells readers when the fields change. |
| 2026-11-09 | Two basic sets, infrared head fixed and webcam (MediaPipe), sharing everything from the eye model on ([8.5](#85-the-basic-sets)). |
| 2026-11-09 | Head pose comes from one box (the head pose box, or `head.fixed`) in the world frame, tied to the screen when there is one, with an optional zero; it replaces `head.reference`. (Not built; revised by [8.12](#812-the-eyes-places-parallax-and-the-head-draft), decision 4.) |
| 2026-11-09 | Gaze comes from an eye model (globe and cornea spheres plus kappa, per eye): population defaults with a 1-point zero by default; an N-point fit of the model, then a polynomial correction on its residuals in gaze angles. |
| 2026-11-09 | Calibration works in gaze angles in the head frame; what the subject looks at (none, screen, head-fixed display, scene camera) is a model of its own (`oi/model/viewing`), and the projection onto a screen is a separate step, present only when there is a screen. |
| 2026-11-09 | Torsion stages read the eye model, to undo the iris image's distortion; `torsion.iris` is a wrapper with that contract until a method exists. |
| 2026-11-09 | A third basic set, head-mounted and VR: the infrared set's eye stages, no head pose needed, gaze onto a head-fixed display or a scene camera (or none), targets from the application or the world, and an eye model that follows the headset's slippage. |
| 2026-11-09 | The eye model (`gaze.eye_model`) is the default calibration; the webcam profile keeps `gaze.poly` for now. (Now `gaze.pupil`; the default per path: [21.10](#2110-decisions-2026-11-11), decision 11.) |
| 2026-11-09 | The iris's width in the image (`oi/iris/size`) gives the pixel size at the eye (the iris is about 11.7 mm in adults); `iris.manual` lets it be typed in per eye, and the one-target calibration uses it for the eye's size in the image. |
| 2026-11-09 | A setting's preview is declared as data (a tint, a circle or a range; values from settings by path; circles centered on a point output), not drawn by code that knows the setting; the old kind names are shorthands. (The shorthands are ways to declare one, not old names kept.) |
| 2026-11-09 | Calibration targets are shown in one of three places: on the tracking computer, on a remote interface's computer (in the OpenIris app), or by a separate program that talks to the calibration over the remote API ([8.3](#83-targets-and-presenters), [ENGINE-SPEC 5.11](ENGINE-SPEC.md#511-calibration-targets-three-places)). |
| 2026-11-09 | Learned models run with ONNX Runtime, the same on every platform (prebuilt per platform, hash-pinned), on the CPU by default for repeatable numbers; accelerators (CoreML) are a choice that's recorded ([16](#16-learned-models)). |
| 2026-11-09 | Every learned model file is recorded with its SHA-256, the published release it matches and what ran it (`model_files` in the sidecar, and the log). |
| 2026-11-09 | Feature vectors (a network's embedding) are outputs of a new field type, `vector`; their meaning comes only from the network that made them, and a calibration fitted on one network's numbers refuses another's. |
| 2026-11-09 | Webcam gaze from SaccadeJS (de Leeuw et al.): `eyes.saccadejs` (the network) and `gaze.ridge` (a ridge map to the screen, no eye model): gaze on the screen for both eyes together (`oi/gaze/conjugate_screen_point`), the simplest version; an eye model may be backtracked from the fit later. (`gaze.ridge` is `gaze.embedding` since 2026-11-10; both are in the `webcam` plugin since 2026-11-15.) |
| 2026-11-09 | A learned model's preprocessing is reproduced exactly, in the arithmetic it was trained with (OpenCV's x86 resize, CLAHE and gray conversion, written out), and checked byte for byte against its authors' reference data. |
| 2026-11-09 | A slow stage runs inline like any other; if the pipeline is slower than the camera, tracking skips frames (counted) and the recording keeps them all. No background stages for now. |
| 2026-11-10 | Plugins are modules loaded when a program starts (from `OPENIRIS_PLUGINS`, next to the program, then the user's plugins folder), or built in for tests and packages; one `OI_PLUGIN` registration either way. The core is a shared library and keeps the engine, the basic sources, the infrared stages and the basic calibrations ([17](#17-loading-plugins)). (What stays in the core: revised 2026-11-11, [21.2](#212-what-stays-in-the-core).) |
| 2026-11-10 | A module is refused unless it was built for the same plugin API, the same core headers (a fingerprint) and the same compiler; the reason goes to the log and `plugins.describe`. |
| 2026-11-10 | A plugin's settings are named after where it fits and what it is: an eye stage under its slot (`pipeline.pupil.`, shared by the stages that can fill it), any other plugin under its ID (`pipeline.face.mediapipe.`, `calibration.gaze.eye_model.`, `analysis.saccades.velocity.`), the prefix `declare()` is given, so plugins written apart can't collide. Names used before (`calibration.eye.grid`) still work in profiles, recordings and commands. (Superseded: no backward compatibility, decided 2026-11-10; the old names were removed 2026-11-11, [17.7](#177-when-a-plugin-is-missing). Eye steps' settings are named after the step since 2026-11-10, [18.7](#187-settings).) |
| 2026-11-10 | Installed copies load plugins at run time: the package carries its modules (`Contents/PlugIns` in the app), and a plugin can be added to the user's plugins folder without rebuilding ([17.5](#175-where-plugins-are-looked-for)). |
| 2026-11-10 | A profile that names something no loaded plugin provides fails to load, naming what's missing; nothing is left out quietly. Recordings list the modules that were loaded. |
| 2026-11-10 | One calibration plugin for gaze by regression, `gaze.regression`: N inputs (output fields: points, vectors, numbers, head pose), each required or optional, given raw so the model can learn their combinations; `gaze.poly`, `gaze.ridge` and the DPI calibration are its presets, the old names aliases; `gaze.gain` and `gaze.eye_model` stay ([8.6](#86-one-regression-for-gaze)). (Superseded the same day: no aliases, then thin plugins, below; `gaze.gain` went 2026-11-11, [8.8](#88-one-target-and-a-model-from-the-start).) |
| 2026-11-10 | The model: ridge per output coordinate on standardized inputs, unpenalized intercept; linear and second order both fitted, and the order and λ kept are those that best predict left-out targets (and left-out moving frames); a preset may fix them. (Revised 2026-11-11: linear unless more terms are asked, only λ chosen, [8.10](#810-what-a-calibration-reads-draft) decision 8.) |
| 2026-11-10 | Head and camera movement: a declared invariance by default (a common shift of an eye image's points doesn't change gaze; shifted copies of the calibration frames, over a range in mm per rig), refined by data when there is any (an optional fixate-and-move block for free heads and headsets); head pose an input only when the calibration varied it. |
| 2026-11-10 | Drift checks (one target between blocks) re-zero the map and report how far gaze was off, by default; adding their frames to a refit is a profile option. |
| 2026-11-10 | A missing optional input uses a fallback model fitted without it, and the sample says so; a missing required one gives no gaze on that frame. |
| 2026-11-10 | The regression outputs gaze angles (per eye, or one for both eyes when an input covers both), and the screen point when the viewing geometry is a screen. |
| 2026-11-10 | `gaze.poly` and `gaze.ridge` deleted, without aliases (the user): `gaze.regression`'s `pupil` and `embedding` presets replace them. A profile naming them fails to load as for any missing plugin; a recording made with them reprocesses at its own commit. |
| 2026-11-10 | The regression calibration becomes **thin plugins** (the user: one plugin with inputs named in settings was too complicated): `gaze.pupil` and `gaze.embedding` in the core (`gaze.embedding` moved out 2026-11-11, [21.11](#2111-as-built); now in `webcam`), `gaze.dpi` in the `dpi` plugin, each with fixed, typed inputs in `declare()`, over a shared base (`gaze_regression.hpp`) and the regression library, each with its own model. Gone: `gaze.regression`, its presets, the custom input list, inputs declared at run time (`Declarations::require_output`, `find_output_def`), and the tracker declaring the plugins again when a setting changes. A new combination of inputs is a new thin plugin ([8.6](#86-one-regression-for-gaze)). |
| 2026-11-10 | Calibrations are saved (the user): every procedure run writes a file, recording or not, failed or not, with its settings, models and every collected frame's inputs; a file can be loaded, fitted again with other settings (a new file naming the first), and a drift check of a loaded calibration names its file ([8.7](#87-calibration-files)). |
| 2026-11-10 | **Steps and connections, no slots** ([18](#18-steps-and-connections-not-slots)): a profile's pipeline is lists of steps (frame set, eye, calibration, analysis), any number, a frame-set or eye plugin usable twice (`glints.blob-2`). Several steps may produce the same output. Each input is connected to a step that produces an output with its ID (by default the first in the profile), saved in the profile; the order follows from the connections, loops refused. A step's own settings are named after it (`pipeline.<step>.`), shared ones (the pupil and glint thresholds) keep theirs; this replaces the slot-named settings above. |
| 2026-11-10 | **Output definitions load with their module** ([18.10](#1810-output-definitions-load-with-their-module)): a plugin's own outputs are generated with it and registered when it loads; an ID defined differently refuses the module; recordings, calibration files and remote clients carry the definitions they use. |
| 2026-11-10 | **No backward compatibility** for this change (OpenIris 2 is still being built): a profile with slots doesn't load, and the renamed pipeline settings have no old names. |
| 2026-11-15 | **Torsion reworked after its first run on real irises** ([8.5.1](#851-torsion-from-the-iris-pattern)): each ring the mean of circles across its band; each ring's pattern in units of its spread, clipped; the torsion from 12 wedges' own shifts, fitted robustly with a distortion once and twice around the iris (the PI's idea: wedges, and something like a lasso to drop those that disagree; dropping them outright was tried and was worse off the camera's axis); a peak at the end of the range searched is `failed`; glints masked with their halos from `oi/glints`. The demo videos' left–right agreement and the ray-traced eyes with the lids over the iris are tests. |
| 2026-11-17 | **A profile with a step whose plugin isn't here loads** ([21.4](#214-where-an-off-plugin-goes)), the step kept in place with its settings and connections, not run; tracking doesn't start until it's removed or replaced (the PI: a profile using a step since removed, `eye_model.manual`, couldn't even be opened to fix it). |
| 2026-11-17 | **Torsion draws only its spoke**, without the number (the PI: "just the horizontal line is fine", "I don't want the torsion number"), and says nothing on the eye when it isn't measured (the PI: "I don't need the torsion not measured pill in the eye view"); the ring of iris and the wedges with their weights stay in its output, not drawn, for debug images ([10](#10-what-every-plugin-can-declare)). |
| 2026-11-17 | **The globes in 3D, rigid with the head** ([8.12](#812-the-eyes-places-parallax-and-the-head-draft) part 4, draft; decisions 13 to 15): one owner per transform (the rig, `head.pose`, the eye model's calibration); the rig's usual eye never read while tracking, only as a default eye model, which is never the gaze estimate; placing by hand lifts its globes to 3D as the fits do; one accessor for where an eye's globe is and shows; steps before `head.pose` take the previous frame's head; the slip's data structures now (the head's pose with cameras on the world, a shift of the camera's pose with cameras on the head), its measurement later. Not built. |
| 2026-11-17 | **The head is fixed or measured, never calibrated; only the slip is predicted** ([8.12](#812-the-eyes-places-parallax-and-the-head-draft) part 4, decisions 14 revised and 16): the head's pose belongs to its frame, from the setup's one head step (decision 17: `head.fixed` back, for a head-fixed setup, the rig's where the calibration found the head; a sensor's in a head-free one), at most with a reference (`head.reference`), never a fit; what the eyes see moving (a head in a chin rest, goggles on the head) is the slip, slow, estimated from the past frames' eyes by a step before the eyes and given to each frame as a prediction, for the search aids and the calibrated data alike. `head.pose` as a calibration and `oi/head/moved` go; frame-set steps get the past and the models. Not built. |
| 2026-11-18 | **A model is read as any input** ([5](#5-requirements-and-checks)): `reads_model` goes, a step reads a model with `uses`, needed or only if there (the PI: "why is model special? model should be an output of another step too"). Every model read was taken as needed, so four profiles looked as if they couldn't run: Webcam (SaccadeJS) and Webcam (MediaPipe) for the eye model their regressions read, Webcam (MediaPipe) and Video of the face (SAM) for the head model `head.sensor` reads, Latency test for the eye model `pupil.centroid` reads; each works without. Revised the same day, below. |
| 2026-11-18 | **A model is an output and an input, as a measure is** ([3.3](#33-models)): the step that fits it provides it, readers require it or can use it with the same calls, connected to it as any input (from a step that runs later too); one step in a profile fits each model, and a required one nothing fits is refused at load. Steps reach models only through their handles (`Models`), not by ID; the eye-model helpers take the model, not the store. Models get generated types (`out::ModelEye`), so the SAM plugin's registers. The PI: "that find by name seems wrong. It should be only inputs and outputs!" `torsion.iris` still completes `torsion.reference`'s model (an open question to the PI); the rig (`oi/model/camera`), images and views are still read by name (`uses`): next. |
| 2026-11-18 | **The cameras' models and the head model, in place of the rig** ([8.14](#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft), draft): each camera's lens, pose and lights in a model the cameras' source gives, placed from the point between the eyes (the shift included); the eyes' places in a head model the 3D eye model's calibration fits (a typical head before); no eye distance setting; Settings · Rig draws the head and has an eye-distance slider for display only. Revises 8.9.1's lights. Not built. |
| 2026-11-18 | **Images between steps** ([3.2](#32-images), draft): an image is an input and output like any other; the cameras' source gives the cameras'; no copies; `uses` and `samples` go; the eye's regions stay as they are. The torsion reference from one pattern, not an average, and other ways to get it: later (the PI). Not built. |

## 15. Open questions

1. **Calibration details** (draft in [8](#8-calibration-draft)): the exact fields of each model,
   the remote presenter messages, how a target is accepted, and how fit steps report quality
   (validation error per target).
2. **Combining an eye's views** when no joint stage does it (two cameras per eye, each with a
   one-view pupil stage): is that always the calibration's job (eye model, triangulation)?
3. **Column names with several views per eye.** For now a second view of an eye is numbered
   (`left_2_pupil_center_x`); naming it by camera (`left_cam1_…`) is the alternative.
4. **Auxiliary sensor contract** (IMU, DAQ): streams at their own rates, and how stages or
   analysis plugins can use them. *Taken up in [9.2](#92-sensors-are-sources-draft) (draft):*
   sensors are sources; streams in [23](#23-time-streams-and-steps-that-read-over-time-draft).
5. **Review the proposed core facets** in [docs/outputs/oi/](../outputs/README.md); whether face box and
   landmarks become core.
6. **Variable counts:** glints are a variable number of items per frame, recorded as numbered
   columns up to a declared maximum. Is that enough for every case (for example a list of blobs
   from an ML detector)?
7. **The Debug tab** in [UI-SPEC](UI-SPEC.md): image outputs, debug images and plugin panels; to
   be added there.
8. **Binocular gaze on the screen:** whether the screen projection also gives one point from both
   eyes (where the lines of sight cross, or their average), and how it reports vergence. (*Partly
   answered* by [20](#20-gaze-each-eye-both-together-and-vergence-draft), built: the calibration
   gives both eyes together, their mean, and the vergence; the regressions give a screen point for
   both together. Mean or crossing point near the screen stays open, 20.6.)
9. **An eye model from a regression's fit:** whether an eye model can be backtracked from a
   regression's map (the head part is decided in [8.6](#86-one-regression-for-gaze)); and
   which plugins the fixate-and-move block is on for by default.

## 16. Learned models

**Status:** 2026-11-09. Implemented for SaccadeJS's eye network (`eyes.saccadejs`, and since
2026-11-10 `gaze.embedding` in place of `gaze.ridge`), and since 2026-11-12 for SAM 2.1 (16.6);
the MediaPipe networks of the webcam stages predate it and run with OpenCV's DNN module. Since
2026-11-15 SaccadeJS's and MediaPipe's steps are one plugin, `webcam` (SaccadeJS's only in a build
with ONNX Runtime).

A pure machine-learning method looks different from a geometric one: a network, trained once,
turns a picture into numbers that mean nothing by themselves, and a fit on each subject turns those
numbers into something measured. Four things follow for plugins.

### 16.1 Running networks

- **ONNX Runtime** runs them, with the same interface on Windows, macOS and Linux: Microsoft's
  prebuilt library for each platform, pinned by hash in `cmake/deps.txt`, shipped with the
  program. OpenCV's DNN module stays for the MediaPipe networks, which it runs; it can't run every
  network (SaccadeJS's uses an operation only ONNX Runtime has).
- **What computes is a choice, and part of the method.** The CPU is the default: the same numbers
  everywhere, offline and live. Accelerators (CoreML on macOS: the GPU or Neural Engine; later
  DirectML, CUDA) compute in lower precision, so their numbers differ slightly; choosing one is a
  stage setting, and it's recorded (16.2).
- **A bounded thread budget** per network (a setting, 4 by default), so it doesn't take the cores
  of the cameras and the live thread.
- **Speed:** a stage runs inline like any other ([6.3](#63-rates-are-internal)). SaccadeJS's
  network takes about 30 ms per frame on an M2 Pro with 4 threads: about a webcam's 30 Hz. On a
  slower machine tracking skips frames (counted); the recording keeps every frame, and processing
  it offline computes every one.

### 16.2 Model files are data

The weights decide the numbers as much as the code does. Every plugin that loads a model file
notes it (`openiris/model_files.hpp`): what it is, its **SHA-256**, the published release it
matches (from the release list shipped with it, as SaccadeJS's `releases.json`), the file's path
and what runs it ("ONNX Runtime 1.31.1, CPU, 4 threads"). Recordings write the list into the
sidecar (`model_files`), and the log gets a line, next to the program's build
([SPEC 5.1](SPEC.md#51-version-numbers)). Model files ship in `models/`, each with its license and
a README saying where it came from.

### 16.3 Feature outputs

- A network's **embedding** is an output like any other, of the field type `vector` (up to N
  numbers, a count; recorded in the shapes file): `oi/eyes/embedding`, 128 numbers per frame for
  SaccadeJS. Its **quality** is the network's own rating of the frame (0 to 1, low in a blink).
- **Its meaning depends only on the network.** The same ID from another network is a different
  space: a consumer fitted on it (a calibration model) records the network's SHA-256 and refuses
  another's numbers. Its length can differ between networks, but not within a session.
- **Binocular outputs:** a picture spanning both eyes gives one output per frame set (scope
  `frame`), not one per eye; so does whatever is fitted on it (`oi/gaze/conjugate_screen_point`).

### 16.4 Calibration by regression on features

`gaze.ridge` mapped a feature vector straight to where the targets were **on the screen** (mm from
its center, from the viewing distance): no model of the eye, no angles. As SaccadeJS fits it:
ridge regression without intercept (the screen's center is the zero), every frame one example
weighted by its quality, penalty 3, 13 targets. Its quality is reported both on the frames fitted
and **for each target predicted by a fit without it** (leave-one-target-out), the honest number.
It's valid for the network, the screen distance and the head position of the calibration. Since
2026-11-10 it's `gaze.embedding` ([8.6](#86-one-regression-for-gaze)), the
same fit in degrees from straight ahead (the screen point is their projection at the display's
distance); head pose as an input when the calibration varied it, and a warning when the head moves
away otherwise, are still to come (head pose is read only to leave out frames with the head
turned away when a reference tracker teaches it, [8.12](#812-the-eyes-places-parallax-and-the-head-draft)).
Later: backtrack an eye model from the fit ([15](#15-open-questions), 9).

### 16.5 Preparing the input exactly

A network gives numbers that look fine and mean nothing when its input isn't prepared exactly as
in training. So a learned stage reproduces its authors' preprocessing **in their arithmetic**, not
"the same algorithm": OpenCV on ARM resizes, equalizes (CLAHE) and converts to gray with different
rounding than the x86 OpenCV SaccadeJS trained with (up to tens of gray levels apart after CLAHE),
so `eyes.saccadejs` writes the x86 arithmetic out (ported from SaccadeJS's `crop.ts`), and the
sources convert color to gray in OpenCV's x86 BT.601 arithmetic on every platform. Tests check it
byte for byte against the authors' reference images (`plugins/webcam/tests/data`). The face mesh that
finds the eyes is a port too; the crop it gives can differ slightly from SaccadeJS's in a browser,
which only a comparison on the same video can measure.

### 16.6 A segmentation network for videos (draft)

**Status:** 2026-11-12, the `sam` plugin (`iris.sam`, `head.skin`, `gaze.iris`), merged into
`main` the same day; shipped, off at first. Its two profiles, *Video of the face (SAM)* and *Video
close-up (SAM)*, are in its `profiles/` folder.

Videos of eyes in visible light (phones, clinical videos such as NOVEL's) have far more detail than
MediaPipe's iris network uses: it sees each eye at 64 × 64, an iris about 10 px across where the
video has 100 or more; and a close-up of the eyes has no whole face for its face detector. A
general segmentation network, Meta's SAM 2.1, needs neither training nor a face:

- **What runs.** SAM 2.1 small's image path, exported to ONNX (encoder 138 MB, decoder 17 MB),
  at its 1024 × 1024 input. **Image mode**, frame by frame, prompted from the last frame where the
  iris was found (a box around its circle, that frame's mask): about 8 times faster than SAM 2's
  video mode, which keeps a memory of earlier frames (1.5 s a frame for two objects on an M2 Pro's
  GPU), and as good on color frames of a NOVEL clip (both eyes on every frame, within 0.7 px of
  video mode).
- **The iris is a circle on its edge next to the sclera.** The iris mask's center is not the
  iris's: lids cut it (8–13 px off on that clip). Lids and lashes cut the iris with no sclera
  beyond, so the circle is fitted to the mask's edge where a second mask, the sclera, lies just
  outside. A circle on image edges alone (rays from a first guess) agreed with it to 0.3–0.4 px
  horizontally, and found the iris on fewer frames (47–84%).
- **Gray needs the lids pointed out.** The plugin was first built on gray frames. On one eye of
  that clip (a dark iris, heavy lids, eyeshadow) the iris mask bleeds into the lash line without
  color: image mode found it on 8% of frames in gray, against 100% in color (SAM 2's video mode:
  84% in gray). Negative clicks on the lids, above and below the iris, in both prompts bring gray
  to 100%, within 0.75 px of color's video mode. Since SPEC 8.1's color frames, `iris.sam` asks for
  color and gives SAM the eye's colors when the camera has them; whether the clicks are still
  needed in color is untried. [open]
- **The iris doesn't change size.** Its usual radius (the median of recent good frames) sizes the
  prompts and refuses circles more than 15% off it; when a frame's circle fails, the center alone
  is fitted at that radius. Without this, one bad fit made the next prompt bigger, its masks worse,
  and the next fits worse: the plugin found that eye on 62% of frames; with it, 98%.
- **Fast movements and corners.** A saccade can take the iris out of the last frame's box; SAM then
  segments what's in it (the white of the eye) and the circle lands there. So a circle must be
  darker inside than beside it, and a frame after a loss looks for the iris again (the darkest
  disc of its usual size). Strong side gaze with a light iris is still the weak case: with most of
  the iris in the eye's corner, the masks catch the pupil or a sliver, and the stage reports
  failed. On a NOVEL clip of a girl with blue eyes looking hard to each side, about half the
  frames of that stretch. [open]
- **Slow, and that's fine for files.** About 1 s per eye and frame on the CPU and 0.2 s with
  CoreML on an M2 Pro: offline (SPEC 16.5 processes every frame), not live. CoreML took only 600 of
  the encoder's 678 operations, in 27 pieces, until the export rewrote its windowing (Hiera's
  6-dimensional reshapes, which CoreML lacks) with 4 dimensions, the same numbers: then all of
  them, twice as fast. The networks load once per program (CoreML compiles the encoder for about
  a minute): a file's whole-file calibration and its processing share them.
- **One CoreML process at a time.** Running processes stopped silently, with no crash report, when
  another process compiled a CoreML model on the same computer. [open: reproduce and report]
- **Model files aren't in the repository.** 155 MB: made with `plugins/sam/export_onnx.py` from
  Meta's checkpoint (Apache 2.0). How they ship (a release asset, a download on first use) is
  [open].
- **Rough angles without targets** (`gaze.iris`): the iris's width (11.7 mm) gives the scale and a
  reference gives straight ahead (one target, or the median over the whole file, a procedure that
  learns from every frame as the reference tracker's does), on the core's eye model with kappa
  zero. With a face stage, each iris position is first carried into where the eye's corners were
  (midpoint, angle, spacing): the eye in the head, the head's shift, roll and distance out. A
  close-up has no face: its angles are in the camera's frame, and a moving head or phone moves
  them; the skin around the eyes as the head's reference there is [open]. *Built since:*
  `head.skin` (an eye step, no network, 20 to 40 ms per eye and frame) follows the skin around each
  eye from the first frame, as a shift, roll and scale (`sam/skin`), and `gaze.iris` takes that
  movement out, as it does the eye's corners on a face. How well it holds on real close-ups is for
  testing; that the skin is the head's reference is no longer open.


## 17. Loading plugins

**Status:** 2026-11-10. Implemented: the core is a shared library, plugins are modules loaded when
a program starts, or built in (`OPENIRIS_BUILTIN_PLUGINS`). The plugins in `plugins/` are built
both ways and tested as modules on macOS; Windows and Linux are designed for but not built yet.
*Since 2026-11-11* Windows builds and runs, with the plugins as modules (OpenCV's Windows package,
ONNX Runtime's DLLs next to the modules); Linux isn't built yet ([17.9](#179-untested)).

A plugin is code the core doesn't need: a pipeline step with a heavy or optional dependency, a
camera with its maker's SDK, a calibration or an analysis beyond the basic ones. Each is built as
its own library (a **module**: `.dylib` on macOS, `.dll` on Windows, `.so` on Linux) that every
OpenIris 2 program loads when it starts. Someone without a camera's SDK, or without ONNX Runtime,
builds and runs everything else; a lab can add a plugin to an installed copy without rebuilding
it.

### 17.1 What stays in the core

*Revised 2026-11-11* by [21](#21-turning-plugins-on-and-off), built: saccades and blinks left
the core for an analysis plugin shipped with it (`events`), and the webcam network's calibration
for `saccadejs` (since 2026-11-15 the `webcam` plugin); plugins can be turned on and off. What
the core keeps is [21.2](#212-what-stays-in-the-core)'s; the tables below are as of 2026-11-10.

The core (`src/core`, the library `openiris_core`) keeps what every setup needs, and nothing that
brings a dependency of its own beyond OpenCV's basic modules:

| In the core | Why |
|---|---|
| The engine: frame pool, sync, the live path, state, commands, settings, profiles, the output store and sample layout, recording and replay, the log, versions, the remote API (`src/remote`) | Everything else is built on it |
| The frame source interface and the basic sources: synthetic eyes, video files and the sample videos, webcams, recordings | Milestone 1 runs on them, and tests need them; their one optional dependency, OpenCV's video module, is the core's |
| The infrared stages: `pupil.centroid` and its first pass, `glints.blob`, `iris.manual`, `torsion.iris` (and `head.fixed` until 2026-11-17, 8.12) | A plain build still tracks, and they are the reference for the live path's speed |
| The basic calibrations: `gaze.eye_model` (the default), `gaze.pupil`, `gaze.embedding`, `head.pose` | The basic sets ([8.5](#85-the-basic-sets)) |
| The basic analysis: `saccades.velocity`, `blinks.status` | The engine's default analysis: a missing module would otherwise drop saccade events from every profile, or stop every profile from loading ([17.7](#177-when-a-plugin-is-missing)); no dependency |
| The registries of every kind of plugin, the analysis thread, the plugin catalog (`plugins.describe`) and the loader | They're what plugins plug into |

The rest are plugins, each in its own folder of `plugins/`:

| Plugin | Gives | Needs |
|---|---|---|
| `mediapipe` | `face.mediapipe` (frame-set stage), `iris.mediapipe` (eye stage): webcams | OpenCV's dnn and calib3d modules |
| `saccadejs` | `eyes.saccadejs` (frame-set stage): webcam gaze on the screen, with the core's `gaze.embedding` | ONNX Runtime |
| `spinnaker` | the `spinnaker` source (Teledyne cameras) and `openiris2-spinnaker` | Teledyne's Spinnaker SDK |

**As built (2026-11-15),** eight plugins, each with its own README in `plugins/`: `webcam`
(`face.mediapipe`, `eyes.mediapipe`, `iris.mediapipe`, and with ONNX Runtime `eyes.saccadejs` and
`gaze.embedding`: `mediapipe` and `saccadejs` merged), `events` (`saccades.velocity`,
`blinks.status`), `dpi` (`glints.p1`, `dpi.p4`, `dpi.center`, `gaze.dpi`), `sam` (`iris.sam`,
`head.skin`, `gaze.iris`), `rendered` (the realistic synthetic eyes), `varjo` (headsets),
`spinnaker` (Teledyne cameras) and `omlab` (OMLab Mobile's recordings, a file reader). On at first:
`webcam`, `events`, `spinnaker`, `omlab` ([21.10](#2110-decisions-2026-11-11)). The core keeps no
analysis and no calibration beyond `gaze.eye_model`, `gaze.pupil`, `head.pose` and
`torsion.reference`.

Every kind of plugin works from a module: sources, frame-set and eye stages, calibrations (the
three above) and analysis (the loader's tests build a module with a stage, a source and an
analysis plugin, `tests/plugins`). Later candidates: torsion and DPI stages, and any analysis or
calibration beyond the basic ones.

A plugin's folder holds its sources, its tests, its README, and its own output definitions when it
defines outputs no other plugin shares (outputs in the `oi/` library stay in
[`docs/outputs/oi`](../outputs/README.md), [3.4](#34-ids-and-names)). Its build makes their C++
types (`<plugin>/outputs.hpp`), and the module registers them when it loads, before its plugins;
recordings and calibration files carry them, so they read without the plugin
([18.10](#1810-output-definitions-load-with-their-module)). Its model files stay in
`models/<plugin>/` ([16.2](#162-model-files-are-data), 17.6).

### 17.2 Built as modules or built in

- **Modules** (the default, `OPENIRIS_BUILTIN_PLUGINS=OFF`): the core is a shared library
  (`libopeniris_core.dylib`, `openiris_core.dll`, `libopeniris_core.so`) that every program and
  every plugin links, so they all share one copy of the registries, the log and the settings. Each
  plugin is a module named `openiris-<plugin>` in the build's `bin/plugins` folder.
- **Built in** (`OPENIRIS_BUILTIN_PLUGINS=ON`): the plugins are compiled into the core, which is
  then a static library, as before: one self-contained program per tool, for packages that want
  that, and to test that the plugins don't depend on being modules. The core registers them before
  it loads any module; a module of the same name is then skipped.
- **A plugin is the same code either way.** It has one registration function, written with the
  `OI_PLUGIN` macro (`openiris/plugin.hpp`); the build turns it into the module's entry points or
  into an entry in the core's list of built-in plugins.
- **Each plugin can be left out** (`OPENIRIS_PLUGIN_<NAME>=OFF`), and is left out by itself when
  its dependency isn't found (the Spinnaker SDK, ONNX Runtime, OpenCV's dnn module), with a line
  in CMake's output saying so.

### 17.3 The entry points

A module exports two C functions, made by `OI_PLUGIN(name, version, description) { … }`:

- `const OiPluginInfo* oi_plugin_info(void)`: what the module is, in a plain C struct the core
  reads before running any of the module's C++: the **plugin API version** it was built for, its
  name and version, a one-line description, the **core fingerprint** and the **compiler** it was
  built with, and the core's build (`0.1.0+b427aaf`).
- `int oi_plugin_register(oi::PluginContext*)`: registers its pieces, exactly as built-in code
  does (`StageRegistry::instance().add(…)`, `FrameSetStageRegistry`, `CalibrationRegistry`,
  `AnalysisRegistry`, `SourceRegistry`); returns 0, or non-zero with a message in the context. An
  exception is caught and reported the same way.

The loader stamps everything a module registers with its name, which `plugins.describe` shows.
Modules are never unloaded: what they registered (factories, sources' commands) lives as long as
the program.

### 17.4 Built for this core, or refused

A plugin is C++ that uses the core's classes (settings, declarations, the sample) directly: it
works only with the core it was built against, **built with the same compiler** (and standard
library, and on Windows the same runtime, Release or Debug). The loader checks, in order, and
refuses a module with a clear message in the log and in `plugins.describe`:

1. **The plugin API version** (`OI_PLUGIN_API_VERSION`, an integer raised when the entry points
   or `OiPluginInfo` change): *"built for plugin API 1; this OpenIris 2 has 2: rebuild it"*.
2. **The core fingerprint** (`OI_CORE_ABI`): a hash of the core's headers (`src/core/include` and
   the core's own generated output types, from `docs/outputs`; a module's own outputs don't count,
   [18.10](#1810-output-definitions-load-with-their-module)), computed at every build. Any change
   to them, which could change a class's layout, changes it: *"built for another version of the
   core (fingerprint 1a2b3c4d, this core 5e6f7a8b): rebuild it with this version of OpenIris 2"*.
   Changes to the core's `.cpp` files don't matter, so a plugin needn't be rebuilt for every
   commit, only when the headers change. In practice: **build plugins with the same version of
   OpenIris 2 as the program that loads them**, as the build in this repository always does.
3. **The compiler** (`OI_COMPILER_ID`: compiler, version, standard library, and on Windows the
   runtime): *"built with GCC 13.2 libstdc++; this core with AppleClang 17.0 libc++"*.
4. **The name**: a module whose plugin is already there (built in, or found first in another
   folder) is skipped, with where the first one came from.

A module that the system can't load (a missing dependency, such as the Spinnaker SDK on a computer
without it; the wrong architecture) is reported with the system's message. Nothing a refused or
failed module would provide is registered; the program runs without it.

### 17.5 Where plugins are looked for

Every folder below, in this order; the first copy of a plugin wins:

1. **`OPENIRIS_PLUGINS`:** folders separated by `:` (`;` on Windows), for development and tests.
2. **With the program:** `plugins` next to the program (the build's `bin/plugins`; on Windows
   next to `openiris2.exe`); on macOS, inside the app (`OpenIris2.app/Contents/PlugIns`) and
   `plugins` next to `OpenIris2.app`; on Linux, installed, `../lib/openiris2/plugins`.
3. **The user's plugins folder,** for plugins added to an installed copy:
   `~/Library/Application Support/OpenIris2/plugins` on macOS, `%LOCALAPPDATA%\OpenIris2\plugins`
   on Windows, `~/.local/share/openiris2/plugins` on Linux (`$XDG_DATA_HOME`). Not the data
   folder: program code doesn't belong in a folder that a cloud service syncs.

Only files named `openiris-*` with the system's library extension are loaded, so a plugin's own
dependencies can sit next to it. On Windows a module's folder is searched for its dependencies
(`LoadLibraryEx` with `LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR`); on macOS and Linux a module finds them
through its run-time search path, set by the build.

### 17.6 Models next to the program or the plugin

One lookup for every plugin's model files (`model_folders()`, `openiris/app_folders.hpp`): a
model is a path below a models folder (`saccadejs/eye_embedding.onnx`), looked for in
`$OPENIRIS_MODELS`; the copy installed with the program (`OpenIris2.app/Contents/Resources/models`,
`models` next to the program on Windows, `../share/openiris2/models` on Linux); `models` in each
plugins folder ([17.5](#175-where-plugins-are-looked-for), so a plugin added by a user brings its
models next to it); `./models`; and last the source tree's `models`, compiled in, which only a
build on its own computer finds.

### 17.7 When a plugin is missing

A plugin can be missing: not built (no SDK), refused (17.4), or removed. Then:

- **The program starts and runs** with what's there. The log lists the folders searched and each
  module found, loaded or not and why; `plugins.describe` and `engine.describe` return the same
  list (`modules`).
- **Profiles** that name a stage, source, calibration or analysis plugin that isn't there stay in
  the profile list; choosing one fails with a message naming what's missing and the plugins that
  didn't load: *"unknown frame-set stage "eyes.saccadejs": no plugin loaded provides it (didn't
  load: saccadejs, built for another version of the core)"*. Nothing is left out quietly: a
  profile that detects saccades doesn't run without its saccades.
- **Settings** belong to the plugin that declares them, named after it (the prefix `declare()` is
  given: `calibration.gaze.eye_model.grid`; an eye step's under its ID, `pipeline.glints.blob.`,
  [18.7](#187-settings)): without the plugin they aren't declared, and a profile's values for them
  are kept in the profile file, untouched. A renamed setting has no old name: while OpenIris 2 is
  being built nothing is kept for backward compatibility (decided 2026-11-10, and the old names
  removed 2026-11-11).
- **Recordings** list the modules that were loaded (`plugins` in the sidecar: name, version, file,
  the core build they were built with), next to the program's build and the model files. A
  recording made with a plugin plays back without it (its samples are data); reprocessing it
  as recorded needs the plugin, and says so.

### 17.8 What it costs

Nothing per frame. Stages, sources, calibrations and analysis plugins were already called through
virtual functions; a call into a module is the same call. Loading happens once, before the first
profile is applied. The core being a shared library adds an indirection to calls from the programs
into it, not to calls inside it, where the live path runs.

### 17.9 Untested

- **Windows:** the core exports every function (CMake's `WINDOWS_EXPORT_ALL_SYMBOLS`), so it needs
  no export macro on each class; global variables would need one (`OI_CORE_API`), and the core has
  none today. Windows limits a library to 65,535 exported symbols, which the core may exceed (it
  instantiates many templates); then it needs explicit exports. *Built and run since 2026-11-11*
  with Visual Studio: the core links with every function exported, the modules load, and the app
  tracked the sample videos. Not yet: the plugin kit and a package on Windows.
- **Linux:** designed (`dlopen` with `RTLD_NOW | RTLD_LOCAL`, `$ORIGIN` search paths), not built.
- **Packages:** an installed copy has to carry the modules (`Contents/PlugIns` in the app on
  macOS), with their search paths set to find the core and their dependencies there.

## 18. Steps and connections, not slots

**Status:** Implemented 2026-11-10: the core, the commands, the app and the built-in profiles.
Where the build differs from the draft or settles it, an **As implemented** note says so (18.3,
18.5 to 18.10). It replaced the fixed slots of [SPEC 11.1](SPEC.md#111-steps), the slot parts
of [4.2](#42-scopes), [5](#5-requirements-and-checks) and [6](#6-stages), the rule that only one
plugin may provide an output ([3.4](#34-ids-and-names)), and output definitions compiled into the
core ([17.1](#171-what-stays-in-the-core)). OpenIris 2 is still being built, so nothing older is
converted: profiles and recordings saved before this change are test data, and a profile with
slots doesn't load (*"there are no slots"*).

### 18.1 The words

| Word | Means | Example |
|---|---|---|
| **Plugin** | One component: an ID, its inputs, its outputs, its settings | `glints.p1`, `pupil.centroid`, `gaze.dpi` |
| **Kind** | What a plugin works on: a **source** (makes frames), a **stage** (every frame: one view, all views of an eye, or the whole frame set, [4.2](#42-scopes)), a **calibration** (fits models), an **analysis** (works on samples), a **consumer** (records or sends data; *not a plugin kind yet:* the consumers are the core's) | `glints.p1` is a stage |
| **Step** | A plugin in use in a profile: one block in the Data pipeline, with its own ID in the profile | `glints.p1`; a second copy of it would be `glints.p1-2` |
| **Connection** | Which step feeds one input: always an output with the input's own ID | P4's "P1" input ← `glints.p1` |
| **Module** | A file that brings one or more plugins ([17](#17-loading-plugins)); people rarely need the word | `openiris-dpi`: P1, P4, the eye's center, `gaze.dpi` |

**There are no slots**, no limit on the number of steps, and no limit on how many steps produce
the same output.

### 18.2 Why the slots go

The slots fixed the order of an eye's stages (rough pupil, eyelids, glints, pupil, iris, torsion,
extras), one stage per seat. They were chosen ([SPEC 11.1](SPEC.md#111-steps)) before plugins
declared what they read and produce, so that "dependencies follow from position". Every plugin
declares its inputs and outputs ([2](#2-one-rule-inputs-and-outputs)), and the seats added
rules of their own that got in the way:

- **A seat the plugin's author picks, not what it produces.** P1 sat in the glints seat; "Add a
  step" offered empty seats only, so with the blob finder in use P1 couldn't be found
  (2026-11-10). P4 sat in "Extras", and its card was titled "Extra measures".
- **One plugin per seat, the extras' too.** P4 and another extra measure couldn't both be chosen.
- **Seats don't describe plugins that do several things.** The webcam iris stage sat in the iris
  seat and also gives the pupil center and the eyelids.
- **Each new kind of image needs its own seats.** Retinal frames would have needed another fixed
  list ([SPEC 22.4](SPEC.md#224-retinal-images)).

And one producer per output forbade useful setups: the blob finder's glints for the eye model
next to P1 for DPI, two pupil finders compared on the same frames, a filtered eye image next to
the camera's.

[SPEC 2](SPEC.md#2-principles) principle 7 ("simple over general") still holds at run time: the
live path runs a fixed list of steps, worked out when the pipeline changes.

### 18.3 Connections

**Every input of every step is connected to one step that produces it**, shown in the step's
panel (18.5) and saved in the profile. Nothing is matched behind the scenes.

- **Connections match by ID.** An input is fed by an output **with the same ID**: pupil center
  from a pupil center, P1 from P1, glints from glints. What a connection chooses is only **which
  step** it comes from, among the steps that produce that ID, run before this one (18.4), and
  don't themselves read from it, directly or not. A model, or an output read from earlier frames,
  may come from a step that runs after it, and doesn't order them ([3.3](#33-models)).
- **An ID has one type.** Two plugins can never mean different things by one ID: definitions
  load with their modules, and a module that defines an ID differently from one already loaded is
  refused (18.10).
- **When a step is added,** each input is connected to the step that produces its ID; if several
  do, to the first of them in the order steps run, and the input shows that there was a choice
  (*"2 sources"*). An optional input that nothing produces is left unconnected.
- **When a step is removed,** inputs it fed are connected again by the same rule, or left
  unconnected; a required input left unconnected shows *"Needs P1: choose a source"* (*as
  built:* an input with a producer is always connected, so the message is *"Needs P1, which no
  step produces. Add Glints (P1) first."*).
- **When a step's plugin is changed** (its Plugin menu), connections from the outputs the new
  plugin also produces are kept.
- **Consumers are blocks too** ([3.8](#38-consumers-recording-streams-remote-clients)). The
  recording's list (`oi/pupil/*`) takes the matching outputs of every step that produces them; a
  stream or remote clients send what their inputs are connected to, chosen the same way.

**As implemented:** an input the profile doesn't connect is connected to the first step **in the
profile** that produces its ID, in the same list or one that runs before it (18.4); a connection
to a step that isn't there connects by that rule again. The card shows a menu wherever there's a choice,
not a *"2 sources"* tag. Consumers have no connections yet: the recording, remote samples (TCP,
UDP, shared memory, LSL) and a Monitor panel that names an output take that output from every
step that produces it, the first step's columns with the plain names and the others' named after
their step (18.8); the app's overlays and
readouts read the first step in the order they run. Naming one step (`step:ID`) isn't built
(18.12).

### 18.4 The order steps run in

**The order follows from the connections:** a step runs after every step it reads from. It's
worked out when the pipeline changes (a sort that keeps the profile's order where the
connections don't decide), and the profile is saved in that order. No one places steps by hand,
and there's no "before" or "after" to get wrong.

The kinds keep their places in each frame, as now: the source, the frame-set stages, each eye's
stages (both eyes at once), the calibrations' every-frame part, the sample published, then
analysis on its own thread ([7](#7-analysis-plugins)) and the consumers. So a frame-set stage
can't read an eye stage's output, and a stage reads a calibration only through its model, from
the frame before ([3.3](#33-models)).

### 18.5 The block's panel (the app)

Clicking a block opens its panel on the right, as now. It shows:

- **Inputs:** each input the plugin declares (fixed by the plugin) and the step it comes from:
  *"Pupil center ← Pupil (hull)"*. When several steps produce it, a menu chooses among them.
  Optional inputs can be set to *None*.
- **Outputs:** each output, with the steps and consumers that read it.
- **Plugin**, settings and **Remove this step**, as now.

The diagram's lines are the connections. The **Add** card lists every plugin not in use, by kind
([UI-SPEC 13.4](UI-SPEC.md#134-adding-to-the-data-pipeline)): those that can be added (each
required input has something to connect to), then those that need something first (what's
missing, and which plugins produce it). Adding never replaces anything; replacing
a step is its Plugin menu. (*As built, 2026-11-14:* the card shows one kind at a time, opened by
the add buttons under the diagram, with a search; plugins in use are listed too, under *In use:
add another*.)

**As implemented:** the outputs are one line, *Read by*, naming the steps that read them (the
consumers aren't named). The Plugin menu offers the plugins of the same kind that produce at
least one of the same outputs (`pipeline.replace`). A step's own settings are in its card; a
shared one (18.7) is in the card of the last step that uses it.

### 18.6 Several steps producing the same output

Allowed. Examples:

- **DPI with an eye model:** the blob finder's glints feed the eye model, and P1 feeds P4.
- **Comparing two pupil finders** on the same frames: both record their pupil center; the
  calibration and the traces use the one their inputs are connected to.
- **A filtered eye image** (*not built:* images aren't step outputs yet, [3.2](#32-images)): a stage that denoises the image produces another `image`; the pupil
  stage can read either.
- **The same plugin twice** (two glint finders with different settings): the second step is
  `glints.blob-2`.

**As implemented:** a frame-set or eye plugin can be used twice; a calibration or analysis plugin
at most once in its list. A calibration reads the pupil its input is connected to; the Monitor's
traces can't choose one yet (18.3).

### 18.7 Settings

- **A step's own settings are named after the step:** `pipeline.<step ID>.<setting>`
  (`pipeline.glints.blob.max_area`, `pipeline.dpi.p4.roi_radius`, `pipeline.glints.blob-2.max_area`),
  like calibrations and analysis now ([17.7](#177-when-a-plugin-is-missing)). Today an eye stage's
  own settings take its seat's name (`pipeline.glints.max_area`); those names go.
- **Shared settings keep the name of what they describe:** the pupil threshold
  (`pipeline.pupil.threshold`, read by `pupil.centroid.approx`, `pupil.centroid` and `dpi.p4`) and the glint
  threshold (`pipeline.glints.threshold`). They are the subject's parameters, per eye, set once in
  the Eyes tab; changing the pupil plugin keeps them. A plugin uses one through a shared declaration,
  as now (`declare_pupil_threshold`). Which of today's seat-named settings are shared and which
  belong to one plugin is settled plugin by plugin when this is built.

**As implemented:** calibration and analysis steps' settings are `calibration.<step ID>.` and
`analysis.<step ID>.`. Shared, names kept: `pipeline.pupil.*` (threshold, softness, min_radius,
angles, glint_level, blur; the largest pupil is the iris, 8.13, with no setting), `pipeline.glints.threshold`,
`pipeline.dpi.blur` and `pipeline.dpi.search_radius`. Renamed to their step, with no old names kept:

| Was | Now |
|---|---|
| `pipeline.pupil_approx.step` | `pipeline.pupil.centroid.approx.step` |
| `pipeline.glints.min_area`, `max_area`, `max_count`, `search_radius` | `pipeline.glints.blob.*` |
| `pipeline.extras.dpi.p4.*` | `pipeline.dpi.p4.*` |
| `pipeline.iris.diameter` | `pipeline.iris.manual.diameter` |
| `pipeline.iris.blink_ratio`, `eye_image_size`, `iris_as_pupil` | `pipeline.iris.mediapipe.*` |

### 18.8 Files, names and commands

- **Profiles:**

  ```json
  "pipeline": {
    "eye": [
      {"step": "pupil.centroid.approx"},
      {"step": "glints.p1"},
      {"step": "pupil.centroid"},
      {"step": "dpi.p4", "inputs": {"dpi/p1": "glints.p1", "oi/pupil/center": "pupil.centroid"}}
    ]
  },
  "calibration": [{"step": "gaze.dpi", "inputs": {"dpi/p1": "glints.p1", "dpi/p4": "dpi.p4"}}]
  ```

  `step` is the step's ID; `plugin` is added when it differs (`{"step": "glints.blob-2",
  "plugin": "glints.blob"}`). Every input's connection is written: its ID, and the step it comes
  from. The example shows two of them to keep it short; a profile written by the app has them
  all.
- **Names of outputs:** an output in a run is `step:output ID`. The plain ID still works where
  only one step produces it, for the remote API, streams, traces and scripts; where several do,
  the plain ID is refused with the choices named.
- **Columns** keep their plain names when one step produces an output (`left_pupil_center_x`).
  When several do, each column also names its step; the exact form is decided with the naming
  of several views per eye ([15](#15-open-questions), question 3), the same problem.
- **Recordings** record, in the sidecar, the steps, their plugins and versions, and every
  connection, so a session can be reprocessed exactly.
- **Commands:** `pipeline.set {"frameset": [...], "eye": [...]}` sets the steps (as in the profile);
  `pipeline.add {"plugin": ID}` adds one, connected by 18.3; `pipeline.remove {"step": ID}`;
  `pipeline.connect {"step": ID, "input": ID, "from": step ID}`; `pipeline.list` returns
  every plugin with its scope, the steps in use with their connections, and what each input could
  be connected to. The calibration and analysis lists take the same step objects.
- **Plugins** no longer name a seat when they register (`StageRegistry::add` loses its slot).
  Modules are rebuilt for the new core ([17.4](#174-built-for-this-core-or-refused)).

**As implemented:**

- **Profiles:** a step can also be just its plugin's ID (`"glints.p1"`), as the built-in profiles
  are written; `"inputs": {ID: null}` leaves an optional input unconnected. The engine writes the
  profile back with every connection and in the order the steps run; an input nothing produces
  stays out. A profile with other keys than `frameset` and `eye` in `pipeline` doesn't load.
- **Names of outputs:** `step:output ID` isn't built, and a plain ID that several steps produce
  isn't refused (18.3, 18.12).
- **Columns:** when several steps produce an output, the first in the order they run keeps the
  plain names, so the Monitor's traces, the streams and scripts still find them; the others'
  columns end in `__` and their step's ID, every character but letters and digits made `_`:
  `left_glints_1_position_x` (glints.blob) and `left_glints_1_position_x__glints_blob_2`.
  The sidecar's `columns` give each one's `step`. One producer: plain names, as before.
- **Recordings:** the sidecar's `pipeline`, `calibration` and `analysis` are the steps, with every
  connection; `plugins` the modules and their versions; `outputs` the definitions (18.10).
- **Commands:** as above, and `pipeline.add` returns `{"step": ID}`; `"from": null` in
  `pipeline.connect` leaves an optional input unconnected; `pipeline.replace {"step", "plugin"}`
  puts another plugin of the same kind in a step's place, keeping the connections from the outputs
  the new plugin also produces, and returns its `step`. `pipeline.list` returns `available` (each
  frame-set and eye plugin: `name`, `description`, `scope`), `in_use` (`frameset`, `eye`),
  `calibration`, `analysis`, `order` (every step ID, in the order they run) and `steps` (each
  step's `plugin`, `list` and `inputs`: per input ID its `name`, `from`, `required` and
  `candidates`). `calibration.set` and `analysis.set` take `{"plugins": [steps]}`.
  `pipeline.frameset` and `pipeline.set {slot, stage}` are gone.
- **Plugins:** `StageRegistry::add({name, description, factory})`; `Stage` has no `slot()`. The
  plugin API is 2.

### 18.9 The check

When the pipeline changes (and when a profile loads), the core checks that every required input
is connected to a step that produces its ID and runs before it, and that the connections make no
loop. It replaces "only one plugin may provide a given output" ([3.4](#34-ids-and-names),
[5](#5-requirements-and-checks)). Messages name the step and the input: *"dpi.p4 needs P1: no
step produces one"*.

**As implemented:** the messages name output IDs, not their names: *"dpi.p4 needs dpi/p1: no
plugin in the profile provides it"*, *"dpi.p4 reads dpi/p1 from pupil.centroid, which doesn't produce
it"*, *"these steps read each other's outputs in a loop: …"*. They are listed, as other problems
([3.10](#310-at-run-time-the-sample)), and tracking doesn't start until they're fixed;
`pipeline.connect` refuses a connection that makes a loop.

### 18.10 Output definitions load with their module

Plugins load when a program starts ([17](#17-loading-plugins)), and now so do their output
definitions. Before, every plugin's `outputs/` folder was compiled into the core, so a module could
only produce IDs the core was built with, and a lab adding a plugin with a new output would have
had to rebuild the core.

- **A module carries the definitions it uses:** those of the outputs it produces, and those it
  reads that aren't the core's (a lab's plugin reading `dpi/p4_p1` carries that definition too).
  Its build makes its C++ types from its own `outputs/` folder, with the same generator as the
  core; the core keeps the `oi/` library ([`docs/outputs/oi`](../outputs/README.md)) and nothing
  else.
- **The core registers them when it loads the module,** before any pipeline is built. A
  definition is complete as the module gives it: ID, name, fields with their types and units, its
  size and the place of each field (from the module's compiled type), and the hash of its fields
  ([3.4](#34-ids-and-names)).
- **Clashes are caught then, at load time:**
  - The same ID with the same definition (the same hash): one output. Two plugins from different
    labs can both produce `dpi/p1`.
  - The same ID with another definition: the module is refused, and the log and
    `plugins.describe` name both: *"dpi_lab: dpi/p1 is defined differently by dpi (fields x, y,
    diameter) and dpi_lab (fields x, y): not loaded"*. The core's definitions come first, then the
    modules in the order they're found ([17.5](#175-where-plugins-are-looked-for)); the first
    definition stays.
  - A module can't define an ID in `oi/`: that library is the core's.
- **Recordings carry the definitions of their outputs** in the sidecar, with their layout in the
  sample, so a recording reads without the modules that made it. Calibration files carry those of
  their inputs, for the same reason.
- **Nothing changes per frame.** An output's index in the catalog is given when its definition
  registers instead of when the core is compiled; plugins keep typed access to their outputs
  (`oi::out::PupilCenter`), and a step's handles point at the places in the sample its
  connections chose, set when the pipeline changes (18.3).
- **The core's fingerprint** ([17.4](#174-built-for-this-core-or-refused)) covers the core's own
  headers and the `oi/` types only, so adding a module's outputs doesn't change the core.
- `outputs.describe` lists every definition with where it came from (the core, or which module).

**As implemented:** `oi_add_plugin` generates the types of a plugin's `outputs/` folder
(`<plugin>/outputs.hpp`), and `OI_PLUGIN` registers the definitions when the module loads, before
its plugins, all or none. The fingerprint covers the core's own output types, all of
`docs/outputs`. The sidecar's `outputs` holds the definition of each recorded output with its
layout (size, where each field is); each of a calibration file's `inputs` has its `definition`,
and a refit registers one this build lacks. A remote client gets them in `samples.layout`
(`definitions`) and registers the ones it lacks. `outputs.describe` gives each definition's
`source`: `core`, a module's name, `remote` or `calibration file`.

### 18.11 What stays the same

- **The live path's cost.** Connections are turned into places in the sample when the pipeline
  changes; per frame, a stage reads its inputs where they are, as now.
- Scopes ([4.2](#42-scopes)), facets ([3.5](#35-small-outputs-facets)), models and feedback
  through models ([3.3](#33-models)).
- **"Stage"** stays the developer's word for the kind of plugin that runs every frame, and the
  code's names (`Stage`, `FrameSetStage`, `StageRegistry`) stay. In the app and the user's
  documentation, people see plugins, steps and connections.

### 18.12 Not in this change [open]

1. **A step that needs both eyes' results** (a binocular stage after the eye steps). Today that
   is analysis or calibration ([4.2](#42-scopes)). **Proposed (draft):** a frame-set step placed
   after the eyes by what it reads ([19.2](#192-one-rule-a-step-is-about-one-thing-and-runs-once-for-each)).
2. **A second copy with its own subject parameters** (two pupil finders with different
   thresholds): shared settings are shared by every step that reads them.
3. **Consumers choosing a step** (`step:output ID`, 18.8): the recording, remote clients, streams
   and Monitor panels take every step that produces an output, and the app's overlays the first;
   none can name one, and a plain ID that several steps produce isn't refused.

### 18.13 The work, once agreed

**Done** 2026-11-10, with `pipeline.replace` (18.8) added; item 3 of 18.12 left. (*Checked
2026-11-15:* 18.12's items 1 and 2 aren't built either, and of item 6's tests these weren't found:
a loop refused with its message, a module's new output recorded, a recording read with its module
gone.)

1. **Core:** steps with IDs and connections; the order from the connections; the sample laid out
   per step and output; the check; settings named by step; definitions registered when modules
   load (18.10), and carried in recordings and calibration files.
2. **Commands:** `pipeline.set`, `add`, `remove`, `connect`, `list` as in 18.8.
3. **App:** the panel's inputs and outputs, Add a step's two groups, the diagram's lines from the
   connections.
4. **Built-in profiles** rewritten as steps.
5. **Documents:** SPEC 2 (principle 7's example), 11.1 to 11.4, 12.1, 15.3, 22.1, 22.4; this
   document's 3.4, 4.2, 5, 6.1, 6.2, 13, 14, 17.1, 17.4; DPI-SPEC 3; UI-SPEC 4; docs/plugins.md;
   docs/remote.md; docs/file-formats.md; docs/outputs/README.md.
6. **Tests:** every built-in profile tracks as it does now; two producers of one output, each read
   by a different step; the order from the connections; a loop refused; a removed step's readers
   reconnected; a test module with a new output loads and records it; one defining an ID
   differently is refused; a recording reads with its module gone.

## 19. Eyes, views and where steps run (draft)

**Status:** draft for review, 2026-11-10. Built so far: any number of views (19.4, and 19.6's
first item and the Eyes tab), tried on the rendered eyes' five rigs (one camera per eye, one
eye, one camera for both, three per eye, five cameras with six views; RENDERED-EYE-SPEC 6.1); each view's eye steps run on
its eye's thread, and calibrations read each eye's first view; steps that give views on a face
camera, each eye's or one of both eyes (the two webcam profiles). Not built: cameras as a scope,
one list of steps, combining an eye's views. (*Checked 2026-11-15:* also built, several cameras
per eye in profiles and in the sidecar's views, and the boxes' counts, "× 4 images, 2 per eye".
Also not built: a frame-set step after the eyes, more than the two threads (live and its helper),
the Data pipeline's rows per kind (it has bands), and camera outputs. Vergence and both eyes
together came with [20](#20-gaze-each-eye-both-together-and-vergence-draft), from the calibration.) It builds on views and scopes
([4](#4-views-and-scopes)) and steps ([18](#18-steps-and-connections-not-slots)), and answers
18.12's first question (a step that needs both eyes' results).

### 19.1 What's missing

*As of 2026-11-10, before this section was built (its status says what is).*

- **Two eyes, one view each, always.** A frame set holds one region per eye; when two cameras see
  the same eye, the first one wins. The app always shows two eyes.
- **Fixed places for steps.** A step runs on the whole frame before the eyes, or on one eye;
  only calibrations run after both eyes. Nothing can combine an eye's cameras, or both eyes'
  results (vergence), except as a calibration or analysis.
- **"Both eyes" means two things** that nothing tells apart: one image of both eyes together
  (SaccadeJS's strip), or each eye on its own and then together (vergence).

### 19.2 One rule: a step is about one thing, and runs once for each

Each frame set holds four kinds of things:

| Thing | How many | Example |
|---|---|---|
| **The frame set** | one | everything this instant |
| **A camera** | one per camera | camera 2, the scene camera |
| **An eye** | left, right, or both: the eyes some view sees | the left eye |
| **A view** | one eye in one camera ([4.1](#41-views)) | the left eye in camera 0 |

A view belongs to one camera and one eye; cameras and eyes belong to the frame set.

- **Every output is about one thing** (its scope): the pupil center about a view, a calibrated
  gaze about an eye, the head pose or a both-eyes gaze about the frame set, a face mesh about a
  camera.
- **Every step is about one kind of thing** (its plugin says which), and **runs once for each**
  in the frame set: the pupil step once per view, a 3D pupil once per eye, SaccadeJS once per
  frame set.
- **A step reads what's about its own thing, what contains it, and what it contains:** a view
  step its view and its camera's and eye's outputs; an eye step all of its views; a frame-set
  step everything. Never a sibling's: a view never sees another view, an eye never the other
  eye.
- **The order follows the connections** (18.4), with nothing else fixed: a step runs after what
  it reads. **Things that don't read each other run at the same time** (the two eyes, three
  cameras), planned when the pipeline changes, not per frame.

That's all. There are no bands to learn; where a step sits follows from what it's about and what
it reads:

- **Before the eyes** ("split"): a frame-set or camera step that eye steps read: the face mesh, the
  eye regions found on it.
- **After the eyes** ("join"): a frame-set step that reads eye outputs: vergence, a gaze from both
  eyes', a calibration's both-eyes gaze. (*Superseded for gaze* by [20.6](#206-decisions-2026-11-10),
  decision 6: the calibration gives vergence and both together. A frame-set step after the eyes
  isn't built: a connection to a later list is refused.)
- **Combining an eye's cameras:** an eye step that reads its views (a 3D pupil).

Two things stay as they are: **models** are the way back, from one frame to the next
([3.3](#33-models)); **analysis** runs on samples, after each is sent, on its own thread
([7](#7-analysis-plugins)).

### 19.3 The two kinds of "both"

Both are frame-set outputs; what they read tells them apart:

- **Joint:** made from one image of both eyes, before any eye step, never split into eyes.
  SaccadeJS (a strip across both eyes → `oi/eyes/embedding`, and from it `gaze.embedding`'s
  both-eyes gaze).
- **Combined:** made from each eye's results, after them. Vergence; one gaze from the two eyes';
  how well the eyes move together.

A calibration gives what its inputs allow: from a joint input, a both-eyes gaze only (there's
nothing per eye in it); from each eye's measures, each eye's gaze, and a combined step can make a
both-eyes gaze from those (*as built,* the calibration itself gives it, 20).

### 19.4 Cameras and views

- **What each camera sees makes the views** (`cameras.N.sees`): one eye (a view of it, its whole
  image), both eyes (a view of each, in its regions), or something else (a face, a scene: no
  view by itself). **Any number of cameras may see an eye**, each giving it a view.
- **A step can define views:** eye regions found on a face camera every frame. It declares which
  views it gives, so the views are known when the profile loads: the sample's layout needs their
  number. Built 2026-11-10: a frame-set step says it gives **each eye's** view (`eyes.mediapipe`,
  Eye regions) or **one view of both eyes together** (`eyes.saccadejs`, its strip), on each
  camera that sees the face, and sets their regions every frame. A camera that sees the face gives
  only the views its steps give. A view of both eyes comes after the eyes' views; no eye step runs
  on it, and the samples have no eye outputs for it; its region is in the sample (for the
  interface) and the recording (*as built,* the sidecar names the view; its region on each frame
  isn't recorded).
- **The eyes are those some view sees:** a camera on the left eye only tracks the left eye, and
  the app shows only it. A profile whose steps define no views (a webcam network alone) has no
  eyes: only frame-set and camera outputs.
- **Views are named by eye and camera** ("left · camera 0"); the sidecar records each view's eye
  and camera. In columns, an eye's first view keeps the plain names (`left_pupil_center_x`), its
  others are numbered among the eye's views (`left_2_pupil_center_x`, the sidecar giving each
  view's camera), settling question 3 of [15](#15-open-questions).
- **An eye's subject parameters** (its pupil threshold) are each view's own: a view after the
  eye's first has `<setting>.left_2`… (UI-SPEC 8.1), starting at the first view's value. Built
  2026-11-10. A profile keeps them: they exist once its rig has made the views, so it loads them
  last (2026-11-16; before, a profile with them reported each as unknown and lost it).

### 19.5 Examples

| Setup | Cameras | Views | Steps, by what they're about |
|---|---|---|---|
| One camera per eye | 0 left, 1 right | L·0, R·1 | view: pupil first pass, glints, pupil · eye: gaze (eye model) |
| One eye | 0 left | L·0 | view: the same · eye: gaze (left) |
| One camera, both eyes | 0 both | L·0, R·0 | the same as one camera per eye |
| Two cameras per eye | 0, 1 left; 2, 3 right | L·0, L·1, R·2, R·3 | view: pupil (×4) · eye: 3D pupil from its two views (×2) · eye: gaze from the 3D pupil |
| Eye cameras and a scene camera | 0 left, 1 right, 2 scene | L·0, R·1 | view: pupil · camera 2: markers on the scene · frame set: where on the scene each eye looks |
| Webcam (MediaPipe) | 0 face | L·0, R·0, from eye regions | camera 0: face mesh, head pose, eye regions · view: iris · eye: gaze |
| Webcam (SaccadeJS) | 0 face | none needed (*as built:* one of both eyes, its strip, 19.4) | camera 0: face mesh · frame set: SaccadeJS, then its both-eyes gaze |
| Vergence | 0 left, 1 right | L·0, R·1 | view: pupil · eye: gaze · frame set: vergence, after both eyes' gaze (*as built:* the gaze calibration gives it, 20.6) |

### 19.6 What changes

**In the core:**
1. **Frame sets hold views,** not one region per eye: {eye, camera, region or corners}, up to 8
   (`kMaxViews`), from what each camera sees and the views steps declare; the sample is laid out
   for them (the layout already takes any list of views).
2. **Scopes:** frame set, camera, eye, view (camera is new; the others exist as output scopes).
   A plugin declares its scope; each step runs once per thing of that kind.
3. **One list of steps:** the profile's `frameset`, `eye` and `calibration` lists become one,
   `steps`, since what each step is about comes from its plugin; `analysis` stays its own. A
   calibration is a step with procedures; its every-frame part is placed like any step.
4. **The schedule:** worked out when the pipeline changes, from the connections and the things;
   the live thread and its helper run the two eyes at the same time, as now.
5. **Profiles** let several cameras see an eye; recordings name views by camera.

**In the app:**
- **The Data pipeline:** a row per kind of thing (frame set, each camera, each eye, each view),
  boxes left to right in the order they run, so a step before the eyes and one after them sit in
  the same row on either side. A box says how many times it runs when not once ("× 4 views").
- **The Eyes tab:** a panel per eye some view sees, its views side by side. No eyes: the cameras.
- **Monitor, Calibrate, the gaze overlay:** each eye that has the output, in its color, and "both"
  only where a both-eyes output exists.

### 19.7 Not in this draft [open]

1. ~~Subject parameters per view~~: built (19.4).
2. **More than two threads,** for rigs with many cameras at high rates.
3. **The rig's geometry** (where each camera is) as a model, and the procedure that fits it, for a
   3D pupil from two cameras.
4. **A joint step on two views' images** (a network taking both eyes' own images together): a
   frame-set step reading the views' images, once images are step outputs ([3.2](#32-images)).
5. **The eye regions step's settings:** its smoothing is `eyes.mediapipe`'s (2026-11-10); how much
   around the eye's corners (2.3 eye widths, fixed) and the image size (the iris step's) aren't
   yet.
6. **Batching:** a step declared per view that asks for all its views at once, so a network runs
   once per frame on all of them, as DeepStream batches cameras ([12.1](#121-splitting-into-views-and-joining-them)).
   It still reads and writes each view's outputs as its own; only the call is shared.

## 20. Gaze: each eye, both together, and vergence (draft)

**Status:** reviewed 2026-11-10 (answers in 20.6); built the same day, except 20.4 (targets for
one eye) and the eye model's own both-together. It follows 19.3's two kinds of "both" for
calibrated gaze: what a calibration gives for each eye, for both eyes together, and how far apart
the two eyes point.

### 20.1 What's there and what's missing

*Before 2026-11-10.* Now every per-eye calibration (the eye model, the pupil and DPI regressions,
and `gaze.iris`) gives both eyes together and the vergence too (20.3).

| Output | Scope | Fields | From |
|---|---|---|---|
| `oi/gaze/angles` | eye | h, v (deg) | per-eye calibrations: the eye model, the pupil regression, DPI |
| `oi/gaze/screen_point` | eye | point (mm), point_px | the regression, with the screen's geometry |
| `oi/gaze/direction`, `oi/gaze/eye_orientation` | eye | unit vector; quaternion and Euler angles | the eye model |
| `oi/gaze/conjugate_angles` | frame | h, v (deg) | joint inputs only (the webcam network) |
| `oi/gaze/conjugate_screen_point` | frame | point (mm) | joint inputs only |

Missing: gaze for both eyes together when each eye is calibrated on its own; **vergence**; and
which eye saw each target, so a calibration can fit an eye from only what it saw (an occluder, a
headset showing a target to one eye).

### 20.2 The outputs

Three ways to say where the subject looks, and one for how the eyes differ:

| Output | Scope | Fields | What it is |
|---|---|---|---|
| `oi/gaze/angles` | eye | h, v | **Each eye's** line of sight (as now): left, right. |
| `oi/gaze/conjugate_angles` | frame | h, v | **Both eyes together:** where the subject looks, as well as what's measured allows (20.3). Renames `binocular_angles`. |
| `oi/gaze/vergence` | frame | h, v, t | **How the eyes differ:** left minus right of their Fick angles (H, V, T: SPEC 10.8), or of the angles the profile chooses for eye orientation (Helmholtz…; *not built:* always Fick). h > 0 when they converge; v > 0 when the left eye is higher; t (cyclovergence) once torsion is measured in both eyes, unmeasured until then. |
| `oi/gaze/screen_point` | eye | point | **Each eye's** point on the screen (as now). |
| `oi/gaze/conjugate_screen_point` | frame | point | **Both eyes'** point on the screen, as well as what's measured allows (20.3). Renames `binocular_screen_point`. No vergence on the screen. |

With h positive to the subject's right, converging turns the left eye right and the right eye
left: left minus right is then positive, so convergence is positive without a sign flip.

### 20.3 Who gives what

**Both together is a sense of where the subject is looking:** almost always available, in angles
or on the screen (not necessarily both), the best that what's measured allows.

| Calibration | Each eye | Both together | Vergence |
|---|---|---|---|
| Per eye, both eyes calibrated (eye model, pupil regression, DPI) | yes | from the two eyes | yes |
| Per eye, one eye only (a monocular rig, or the other eye lost) | that eye | that eye's | no |
| Joint (SaccadeJS's embedding, `gaze.embedding`) | no | fitted directly | no |

- **They're all outputs of the same calibration** (decided 2026-11-10): the one that gives each
  eye's gaze gives both together and the vergence too, every frame. A calibration on a joint input
  fits both together directly.
- **The same way in every calibration:** the core's `BothEyesGaze` (calibration.hpp), which a
  calibration declares with its outputs and fills from its per-eye gaze at the end of `apply()`:
  the mean of the two eyes' angles (and screen points), or the one eye that's measured; the
  vergence, left minus right. A calibration whose model knows better (the eye model, from where
  the two lines of sight cross) may give its own both-together instead: not yet.
- **This frame:** an eye not measured (a blink) gives no vergence, and both together falls back to
  the other eye.

### 20.4 Which eye saw the target

- A target says which eyes see it: **both** (the default), **left** or **right**. The Calibrate tab
  chooses it for a procedure (both eyes; left eye only; right eye only) when the setup can show a
  target to one eye: an occluder, a headset, a haploscope.
- **A per-eye fit uses only the targets its eye saw.** A calibration of both eyes with an occluder
  is two procedures, one per eye; each fits its eye and keeps the other's model.
- The covered eye is still measured and recorded: where it points while the other eye fixates is
  the deviation behind the cover (a phoria), worth a measure of its own later.
- A joint fit uses only targets both eyes saw.

### 20.5 Shown

- **Monitor:** the *Gaze* panels show left, right and both together (white); vergence is a panel
  added by its output (*Add panel*, `oi/gaze/vergence`: h, v, t).
- **Calibrate:** the plot shows each eye's points and the both-together point (white); the gaze
  overlay on the screen stays one dot per eye (as asked, 2026-11-10), both together only when no
  eye has its own (a webcam network).
- **Recordings:** `gaze_conjugate_angles_h`, `_v` (and `_basis`), `gaze_vergence_h`, `_v`, `_t`
  columns, next to each eye's.

### 20.6 Decisions (2026-11-10)

1. **Names:** *conjugate*, for both eyes together.
2. **Signs:** left minus right: h > 0 converging, v > 0 left eye higher.
3. **Both together from two eyes:** what the calibration's model gives; without one, the mean of
   the two eyes'. **[open]** Whether the mean or the crossing point is the better default for
   near targets (as built, the mean).
6. **All outputs of the same calibration,** not a separate step.
4. **One eye calibrated, or one lost this frame:** both together is that eye's gaze. It should
   almost always be there, in angles or on the screen.
5. **Torsional vergence:** inside `vergence` (t), in the same angles as h and v: Fick by default,
   as eye orientation (*as built,* Fick only: no profile chooses the angles yet).

## 21. Turning plugins on and off

**Status:** 2026-11-11, asked by the PI; decided (21.10) except the head (21.9, question 8), which
stays in the core until it's settled and doesn't hold up the rest. Built, all three steps of 21.7
([21.11](#2111-as-built)). It revises
[17.1](#171-what-stays-in-the-core) (what stays in the core) and adds a Plugins tab to Settings
([UI-SPEC 4](UI-SPEC.md)). *Revised 2026-11-16:* the rendered eyes are in the core again (21.2).

**Why.** Every plugin found is loaded and offered everywhere. The Profiles list has 15 built-in
profiles (on 2026-11-11; 20 on 2026-11-15, 16 of them from plugins, 22.4), five of them rendered rigs and two each for Varjo headsets and DPI. *Add a step*, each step's
choice of plugin, the calibrations and the sources list every one. A lab with two infrared cameras
sees webcam networks, simulators and a headset it doesn't have. A step's settings appear only when
a profile uses it, so the crowding is in the lists of choices, not the settings. And some of what
a lab may never use is in the core, where it can't be removed at all: saccades and blinks (a
lab may want its own), and the webcam network's calibration, which only SaccadeJS uses.

### 21.1 What changes

- **Everything that's a choice is a plugin:** a step, a calibration, an analysis, a source. The
  core is the engine, the files it plays, and one infrared path that tracks and calibrates (21.2).
- **Plugins are shipped with OpenIris 2 or added.** *Shipped* plugins are built from `plugins/`
  in this repository and installed with the program, as modules ([17.2](#172-built-as-modules-or-built-in));
  *added* ones are a lab's own, in the user's plugins folder ([17.5](#175-where-plugins-are-looked-for)).
- **Each can be turned on and off on a computer.** An off plugin isn't loaded, so nothing of it
  is offered anywhere (21.4). Only a few shipped plugins are on at first; the rest wait to be
  turned on (21.3).
- **A plugin is turned on and off as a whole.** One plugin can give several pieces (`webcam`:
  the face, the eye regions, the iris, and SaccadeJS's network and calibration); they go together.

### 21.2 What stays in the core

| Stays in the core | Why |
|---|---|
| The engine, the registries, the loader and the catalog, settings, profiles, recording and replay, the log, the remote API | Everything else plugs into them |
| The sources that play files and test: video files and the sample videos, recordings, synthetic eyes (basic, and since 2026-11-16 the rendered eyes); webcams | Playing a file is the engine's ([SPEC 16](SPEC.md#16-offline-processing)); every test and the first profile run on synthetic eyes; webcams need only OpenCV's video module, which the core has anyway |
| One infrared path: `pupil.centroid` and its first pass, `glints.blob`, `gaze.eye_model`, `iris.manual`, `torsion.iris` and `torsion.reference` | A plain build still tracks, calibrates and measures torsion; the reference for the live path's speed; `iris.manual` is how the eye model gets its scale without glints |
| The other basic calibration: `gaze.pupil` (the regression on the pupil, and a glint) | The regression is the usual method, and the webcam path's; which calibration is the default is question 9. `gaze.gain` is gone ([8.8](#88-one-target-and-a-model-from-the-start)) |
| The head: `head.pose` (`head.fixed` and `head.reference` gone 2026-11-17) | The head pose box, simple at first (8.12, part 3) |
| The shared math: the regression ([8.6](#86-one-regression-for-gaze)), the eye model's geometry, both eyes' gaze ([20](#20-gaze-each-eye-both-together-and-vergence-draft)) | Plugins use it (DPI's `gaze.dpi` uses the regression, torsion the geometry) |

Moving out, with their tests:

| To | Gives | Used by the built-in profiles |
|---|---|---|
| `events`, a new analysis plugin, shipped and on at first | `saccades.velocity`, `blinks.status` | All but Webcam (SaccadeJS), as the default analysis (*as built:* all but the latency test, six of them naming it, 21.11) |
| `saccadejs` (already a plugin) | gains `gaze.embedding`, which only SaccadeJS's numbers use | Webcam (SaccadeJS) |

The plugins already out of the core stay as they are: `mediapipe`, `saccadejs`, `dpi`, `rendered`,
`varjo`, `spinnaker`. (2026-11-15: `mediapipe` and `saccadejs` became one plugin, `webcam`, the PI:
"saccade js and mediapipe should all be under openiris webcam plugin"; 22.4.)

*2026-11-16:* `rendered` came back into the core, beside the basic synthetic eyes, so the two can
become one source with a model to choose, simple or ray traced, and the same rigs, ground truth and
rig previews (the basic eyes drew none). The PI: "have all the rendered sources code in the core …
then it is just the profiles themselves that are separated into core and advanced", the advanced
ones being "different configurations of sources already included in core". Its code is
`src/core/src/rendered_eye.cpp`, its profiles `src/core/profiles/realistic_*.json` (the core's
others are files there too now), its tests in `tests/`, `openiris2-render` in `src/tools/`; it
can't be turned off. Done in steps: the move; a simple model in the rendered source; the tests
moved from the basic eyes to it, the basic eyes then gone; the profiles split into core and
advanced.

Two things that depend on these today change with them:

- **The default analysis.** A profile without an analysis list gets `saccades.velocity` and
  `blinks.status` (the tracker's default). After the move, the default is whatever the `events`
  plugin gives, and nothing if it's off. The built-in profiles name none, so they take the default
  and turning `events` off hides none of them (as built: 21.11). (*Checked 2026-11-15:* six do name
  it, Webcam (SaccadeJS), SAM's two and the Teledyne cameras' three, so turning `events` off hides
  them; the latency test names an empty list.)
- **The app names no plugin.** It has settings headings for each calibration (*Regression (pupil)*: "the model,
  the targets and their timing…"), knows which calibrations' targets *Fit to the screen* changes,
  and has a placeholder torsion step in the Data pipeline. Each plugin describes these itself instead (its settings
  group's name and line; which setting is its targets' amplitude), so an off plugin leaves no
  trace in the interface and the app works with plugins it has never heard of.

### 21.3 On and off

- **Per computer**: the computer the engine runs on. The list is in `plugins.json`, in the same
  per-user folder as the app's preferences (`~/Library/Application Support/OpenIris2` on macOS,
  `%APPDATA%\OpenIris2` on Windows, `~/.config/OpenIris2` on Linux). The loader reads it, so the
  app and `openiris2-serve` agree. It holds only what someone chose
  (`{"dpi": true, "varjo": false}`); a plugin not in it is as it is at first.
- **At first,** a shipped plugin is on or off as its build says (`ON_AT_FIRST` in its
  `oi_add_plugin`, [21.11](#2111-as-built)): only a few are on (which: question 7). A plugin added to the
  user's plugins folder is on: someone put it there to use it. Installing will later ask what the
  computer is mostly for and turn on what that needs (not designed yet).
- **Off means not loaded at start.** Its module isn't opened: no SDK loaded, nothing registered,
  no settings declared, nothing in any list. That also makes starting faster for a plugin with a
  heavy SDK.
- **Turning one on loads it at once.** Turning one off removes its pieces from every list at once
  (the registries skip it), and it isn't loaded at the next start; a module can't be unloaded
  ([17.3](#173-the-entry-points)). Only while not tracking.
- **The current profile's plugins can't be turned off.** The switch says which of the profile's
  steps use it.
- **The core can't be turned off.** With the plugins built in (`OPENIRIS_BUILTIN_PLUGINS`), off
  only removes a plugin's pieces from the lists.
- **Commands, as everything the interface does:** `plugins.describe` gains `on` and `shipped`;
  `plugins.set {"name", "on"}` turns one on or off, only while not tracking, from a remote
  interface too.

### 21.4 Where an off plugin goes

- **Lists:** none of its steps, calibrations, analysis or sources are offered: the *Add* card, a
  step's choice of plugin, the source menu. The Plugins help window lists it under *Off* (*not
  built:* the help lists only what's on; an off plugin is in the Plugins tab only).
- **Profiles:** a built-in profile that needs an off plugin isn't listed, so turning off
  `rendered` removes the five rendered profiles (*now* its four, and DPI's realistic one). The user's own profiles stay listed, marked with
  what they need ("Needs DPI, which is off"); choosing one offers to turn it on.
- **A step whose plugin isn't here** (not in this build, removed since, or from an off plugin the
  profile was loaded without; the PI, 2026-11-17: "loading the profile is ok, running it is of
  course not until the issues are solved in the pipeline"): the profile loads, and the step stays
  in its list, in its place, with its settings and connections as the profile has them, saved
  with it unchanged; it isn't run. Tracking doesn't start (`plugin_problems`: "eye_model.manual
  isn't available: remove it, or replace it with another plugin") until it's removed or
  replaced, or its plugin turned on (then it runs, with the settings kept for it).
  `pipeline.list` gives these as `missing` (`step`, `plugin`, `list`, `why`). A step a command
  adds (`pipeline.set`, `pipeline.add`, `pipeline.replace`) must still have its plugin: a new one
  that doesn't is a mistake, refused. No step is renamed for a plugin that changed (no old forms:
  the person decides what takes its place). Before, such a profile was refused whole, so it
  couldn't be opened to fix it.
- **Recordings** made with it still play: their samples are data and carry their output
  definitions ([18.10](#1810-output-definitions-load-with-their-module)). Reprocessing one *As
  recorded* needs it, and offers to turn it on; loaded without it, its steps are kept but not
  run, as above.
- **Calibration files** whose models came from it load with a message naming it; its models
  aren't put in effect.

### 21.5 The Plugins tab

Settings gets a tab, *Plugins*, between *Data pipeline* and *System* (*as built,* between
*Profiles* and *System*, [UI-SPEC 13.1](UI-SPEC.md#131-the-tabs); each row's line is the plugin's
description, its version shows when the row opens, and a count of those on is above the list):

```
┌─ Plugins ─────────────────────────────────────────── [ search ] ┐
│ Shipped with OpenIris 2                                         │
│ (●) Saccades and     Saccades from the eye's speed; blinks from │
│     blinks           the pupil being lost.                      │
│                      Gives: Saccades, Blinks                    │
│ ( ) Rendered eyes    Ray-traced eyes with exact truth, to test. │
│ (●) Varjo headsets   Can't load: Varjo's SDK isn't installed.   │
│ (●) Teledyne cameras Spinnaker 4.2                              │
│ Added on this computer                                          │
│ (●) mylab-saccades   …/Application Support/OpenIris2/plugins    │
└─────────────────────────────────────────────────────────────────┘
```

Each plugin has a switch, its name and one line. A row opens to show what it gives, its version,
where it came from, and whether it loaded (and why not, [17.4](#174-built-for-this-core-or-refused),
[17.7](#177-when-a-plugin-is-missing)). The switches grey while tracking, and for a plugin the
current profile uses (the tooltip names its steps). One that can't load can still be turned
off, which stops its message. The search box filters as in Profiles.

### 21.6 What it costs

Nothing per frame: an off plugin is simply not there. Fewer modules loaded makes starting faster
and uses less memory.

### 21.7 Built in this order

1. The switch: `plugins.json`, the loader skipping what's off, the registries skipping what's
   turned off while running, `plugins.set`, and the Plugins tab.
2. The app stops naming plugins (21.2), and the default analysis comes from what's on.
3. Moving the pieces out of the core, each with its tests and docs: saccades and blinks into
   `events`, `gaze.embedding` into `saccadejs`.

### 21.8 Tested

- An off plugin isn't loaded, and none of its pieces is in any registry or list.
- Turning one on while idle makes its pieces available. Turning off one the current profile
  uses is refused, naming the steps.
- A built-in profile needing an off plugin isn't listed; a user's profile is listed and marked.
  Choosing it says what to turn on.
- With every shipped plugin off, the core alone still tracks and calibrates synthetic eyes, and
  the app lists only the core's.
- A recording made with a plugin that's now off plays back.
- Every test still runs with every plugin on, wherever its code now lives: tests and the tools
  ignore the computer's `plugins.json` (`OPENIRIS_PLUGINS_ALL_ON`), so a result never depends on
  what someone turned off.

### 21.9 Open questions

1. *Answered (21.10, 1):* per computer.
2. *Answered (21.10, 3):* hide the built-in ones, mark the user's own.
3. *Answered (21.10, 4):* only a few; installing asks later.
4. *Answered (21.10, 5 and 6):* one infrared path in the core; one infrared and one webcam path
   on at first.
5. *Answered (21.10, 2):* sets.
6. *Answered (21.10, 7):* at once.
7. *Answered (21.10, 8 to 10):* torsion in the core; saccades and blinks an analysis plugin;
   `spinnaker` on at first, `rendered` and `saccadejs` off.
8. *Answered ([8.11](#811-frames-and-references), decision 4, and
   [8.12](#812-the-eyes-places-parallax-and-the-head-draft), decision 4):* the eye's one target
   also takes the head's zero; `head.fixed` goes (with no head step, the head is the rig's), and
   the head pose box replaces `head.reference`. Built simply 2026-11-17 (`head.pose`, 8.12 part 3).
9. *Answered (21.10, 11):* per path: the 3D eye model for infrared cameras, the regression for
   webcams.

### 21.10 Decisions (2026-11-11)

1. **Per computer** (21.3): the lists of choices are about what a lab has and uses, which is the
   computer's; a profile already says which plugins it uses.
2. **A plugin is a set,** turned on and off as a whole (21.1): its steps, calibrations, analysis
   and sources together, never one step on its own. Which pieces make each set matters the more
   for it (question 7).
3. **A profile that uses an off plugin** (21.4): a built-in one isn't listed; the user's own is
   listed, marked with what it needs, and choosing it offers to turn that on.
4. **Only a few shipped plugins are on at first** (21.3); the others are turned on when needed.
   Deploying and installing come later, and could ask what the computer is mostly for and turn
   on the plugins that needs.
5. **The core keeps one infrared path** that tracks and calibrates (21.2): `pupil.centroid` and
   its first pass, `glints.blob`, `gaze.eye_model`, `iris.manual`, with the engine and the
   sources that play files, synthetic eyes and webcams.
6. **On at first: one infrared path and one webcam path** (21.3). The infrared path is the
   core's; the webcam path is `mediapipe` (the face, the eye regions, the iris), with what its
   profile needs (`gaze.pupil` and `head.pose`, in the core: 21.2), and `events` (saccades
   and blinks, which every infrared profile uses too). **Off at first: no headsets, no DPI**
   (`varjo`, `dpi`). The Profiles list then starts with five profiles (synthetic eyes twice,
   the sample videos, the latency test, Webcam (MediaPipe)) instead of 15. (*As built, 2026-11-15:*
   nine of 20: the core's four, the webcam plugin's two and the Teledyne cameras' three; six
   where the `spinnaker` plugin isn't built.)
7. **A change takes effect at once,** while not tracking (21.3): turning a plugin on loads it
   then; turning one off takes its pieces out of every list then, and it isn't loaded from the
   next start (a module stays in memory until the program ends).
8. **Torsion stays in the core** (`torsion.iris`, `torsion.reference`), part of the infrared path.
9. **Saccades and blinks are an analysis plugin,** shipped and on at first (`events`: the name
   to confirm; built as `events`, titled *Saccades and blinks*).
10. **The rest of what's on at first:** `spinnaker` on (the infrared path's real cameras; where
    Spinnaker isn't installed it only says so in the Plugins tab); `rendered` (for testing) and
    `saccadejs` (the second webcam path) off. With decision 6: on at first are the core,
    `mediapipe`, `events` and `spinnaker`; off are `varjo`, `dpi`, `rendered` and `saccadejs`.
    **As built (2026-11-15):** on at first, the core, `webcam`, `events`, `spinnaker` and `omlab`;
    off, `varjo`, `dpi`, `rendered` and `sam`. With `mediapipe` and `saccadejs` merged into
    `webcam` (22.4), SaccadeJS is on at first wherever ONNX Runtime is built in, against this
    decision. **[open]** Is that wanted, or should SaccadeJS's steps be off until asked for (a
    plugin is turned on and off as a whole, 21.1)? And the `spinnaker` plugin is built only where
    the SDK is installed at build time: a build without it has no plugin to show; *Can't load*
    appears for a module built with the SDK on a computer without it.
11. **The default calibration is per path:** the 3D eye model for infrared cameras (it gives the
    eye's 3D orientation, which torsion needs, and holds beyond the targets), the regression on the
    pupil for webcams (the eye model can't read a webcam's eye yet), as the built-in profiles have
    it. Both start from an average eye with one target (8.8), so the default only picks the method.

### 21.11 As built

Step 1 of 21.7, 2026-11-11:

- **What the core knows of a plugin without opening it.** A shipped plugin's title, line, what it
  gives and whether it's on at first are in its build: `oi_add_plugin(dpi TITLE "DPI" DESCRIPTION
  "…" GIVES glints.p1 dpi.p4 dpi.center gaze.dpi [ON_AT_FIRST] …)`. The build writes them into the
  core (`shipped_plugins()`), and the module's own description (`OI_PLUGIN_DESCRIPTION`) comes from
  the same line. Reading them from the module, as 21.3 first said, would open it, loading its
  SDK. A module's file is named after its plugin (`openiris-dpi.dylib`): that's how an off one is
  known without opening it. An added plugin has none of this until it's loaded; it's on at first.
  A test checks that every shipped plugin registers exactly what its GIVES says.
- **The choices:** `plugins.json` in the per-user folder (`preferences_folder()`), holding only
  what differs from how each plugin is at first, written whole on each change. The app and
  `openiris2-serve` follow it; the tests and the other tools turn every plugin on
  (`set_plugins_all_on()`, or `$OPENIRIS_PLUGINS_ALL_ON`) and neither read nor write it.
- **The registries are one type** (`Registry<Info>`, `registry.hpp`), safe from any thread: their
  lists are copies. Turning a plugin off takes its pieces out of all five (*now* seven, with file
  readers, [SPEC 16.8](SPEC.md#168-files-a-plugin-reads), and profiles, 22.4), kept aside by the
  loader; turning it on puts them back, or opens its module if it wasn't loaded. Which plugin gave
  a piece stays known while it's out, so a message can say *"glints.p1 (it comes from DPI, which
  is off: turn it on in Settings, Plugins)"*. Built in (`OPENIRIS_BUILTIN_PLUGINS`), a plugin is
  always registered and off only takes its pieces out.
- **Commands:** `plugins.set {"name", "on"}` (only while idle; refused for a plugin the profile
  uses, naming its steps); `plugins.list`, the plugins found with `on`, `shipped`, `title`,
  `provides` and `in_use` (what of each the profile uses), cheap enough for an interface to read
  after every change; `plugins.describe`'s `modules` are the same. A change notice, `plugins.on`,
  makes every list of choices stale ([ENGINE-SPEC 5.2](ENGINE-SPEC.md#52-change-notices)).
  `profile.list` gives each profile's `needs` (its plugins that are off, with their titles) and
  leaves out the built-in ones that have any.
- **The app:** the Plugins tab ([UI-SPEC 4](UI-SPEC.md)); the profile lists mark the user's
  profiles that need an off plugin, and loading one asks to turn it on. The lists of choices read
  `plugins.describe` again when which plugins are on changes.
- **Not done (step 1):** a plugin that replaced one of the core's pieces (same ID) and is turned off leaves
  that ID empty until the next start (none does). A source's command (`source.rendered`) stays
  after its plugin is turned off, and refuses, naming the plugin. Reprocessing *As recorded* with a
  plugin that's off fails with that message; offering to turn it on is with the profile lists'
  question, not yet in the reprocessing window. Calibration files from an off plugin load as before
  (21.4 says they should name it).

Steps 2 and 3, 2026-11-11:

- **The app names no plugin.** A step's settings are in its card, titled as its plugin describes
  itself; the quit dialog names a step's changed settings after its plugin the same way. The
  app's own list of settings sections keeps only the core's: a plugin source's settings are under
  its title and line (`SourceInfo::title`, `summary`). *Fit to the screen* changes the setting a
  procedure names as its targets' amplitude (`ProcedureInfo::amplitude_setting`, in
  `calibration.list`). The diagram's placeholders (`--mock-calibration`, with the torsion step) are
  gone; `--calibrate` starts the first calibration in use that has a grid.
- **Every plugin source the same way.** Teledyne cameras had an entry of their own in the source
  list; now every source a plugin gives is listed as it describes itself, and one that lists its
  devices (`SourceInfo::list`, the command `<name>.list`, now `{"devices": [{"title", "detail",
  …}]}`) has *Look for devices* in its card. `engine.describe` no longer says whether faces can be
  tracked or Spinnaker is there (`face_tracking`, `spinnaker`); its `plugin_source_info` says which
  sources list devices (`lists`).
- **The default analysis comes from what's on:** an analysis says it runs by default
  (`AnalysisInfo::by_default`); a profile that names no analysis, and a new tracker, run every one
  that does (`default_analysis()`). The core registers no analysis of its own.
- **Moved out of the core,** with their tests: saccades and blinks into the `events` plugin
  (`plugins/events`, on at first); `gaze.embedding` into `saccadejs` (since 2026-11-15 `webcam`),
  registered with `eyes.saccadejs`, still on the core's regression (`gaze_regression.hpp`). Their
  output definitions stay in the core's library (`oi/eyes/embedding`, `oi/model/gaze_embedding`).
- **Still to do:** the head (question 8); the labels of the core path's settings in the Eyes tab
  (*Pupil threshold*, *Glint threshold*) are made by the app from their paths. (*Done since,
  2026-11-14:* the steps declare the labels, and the app shows them.)
- **Checked 2026-11-15:** the built-in profiles do name analysis, unlike 21.2 says: Webcam
  (SaccadeJS), SAM's two and the Teledyne cameras' three name `events`' plugins, so turning
  `events` off hides them; the latency test names none.

## 22. Plugins built outside OpenIris 2 (draft)

**Status:** 2026-11-12, asked by the PI: the DPI plugin leaves OpenIris 2 for a fork of Ryan
Ressmeyer's repository, which builds it for OpenIris 2. Decided (22.9) and approved by the PI;
built on macOS ([22.11](#2211-as-built)), not yet on Windows. Questions 22.8 remain (question 1
answered 2026-11-15). Built: the kit and profiles from plugins; the heading keeps "draft" only so
links to it hold.
**2026-11-14: the move is reversed** (22.9, decisions 4 to 7): Ryan wants DPI distributed with
OpenIris 2, so it's a shipped plugin in `plugins/dpi` again, and the fork is deleted. The plugin
kit (22.2, 22.3) and profiles from plugins (22.4) stay; 22.5 and 22.6 are history.

**Why.** [21.1](#211-what-changes) has *added* plugins, a lab's own, in the user's plugins folder.
Nothing outside this repository can build one yet: a plugin compiles against the core's headers
and links the core, and only this repository's build has them. DPI is the first such plugin. The
method is Ryan's, his repository is GPL-3.0, and the plugin belongs next to his code: a fork of his
repository keeps his license and credit, and holds the OpenIris 2 plugin in a folder of its own.

### 22.1 What changes

- **OpenIris 2's build makes a plugin kit:** what another project needs to build a plugin for that
  build of OpenIris 2 (22.2).
- **A plugin can bring its own profiles,** as it brings its output definitions
  ([18.10](#1810-output-definitions-load-with-their-module)) (22.4).
- *Reversed 2026-11-14 (22.9, decision 4):* **DPI moves to the fork** `ocular-motor-lab/OpenIrisDPI`, in a folder `openiris2/`: the plugin,
  its three profiles, its tests and DPI-SPEC leave this repository (22.5).

### 22.2 The plugin kit

- **Every build of OpenIris 2 writes `OpenIris2Config.cmake`** in its build folder: CMake's way of
  describing a package. An outside project finds it with `find_package(OpenIris2)`, given that
  folder (`-DOpenIris2_DIR=~/Developer/OpenIris2/build`).
- **It gives:**
  - the core library and its headers, with the generated ones (the `oi/` output types, the
    fingerprint, the build's version) and the headers of the JSON library the core is written
    with (the same copy, since the core's classes use it);
  - the output generator, for the plugin's own `outputs/` folder;
  - `openiris2_add_plugin(<name> ENTRY <file> SOURCES <files…> [LIBRARIES …]
    [INCLUDE_DIRECTORIES …])`: the module `openiris-<name>`, with its `outputs/` and `profiles/`
    folders as a shipped plugin has them, and its code as a library of its own, for its tests
    (as `plugins/` does: the tests link the code and load the module);
  - where that build's modules and programs are (`OpenIris2_PLUGINS_DIR`, `OpenIris2_BIN_DIR`), so
    an outside plugin's tests can load the shipped plugins it works with;
  - the rendered eyes' code, for tests: they're how a plugin is tested against exact truth
    ([RENDERED-EYE-SPEC](RENDERED-EYE-SPEC.md)), and a test reads that truth from their code (in
    the core since 2026-11-16, `openiris/rendered_eye.hpp`; before, `OpenIris2::rendered`);
  - the compiler the core was built with: configuring with another stops with a message, rather
    than building a module that [17.4](#174-built-for-this-core-or-refused) would refuse.
- **One recipe for every plugin.** `oi_add_plugin` in `plugins/` becomes `openiris2_add_plugin`
  plus what only a shipped plugin has: its TITLE, DESCRIPTION, GIVES and ON_AT_FIRST
  ([21.11](#2111-as-built)), being built into the core (`OPENIRIS_BUILTIN_PLUGINS`), and its tests
  in `openiris_tests`. An added plugin is built as a shipped one is.
- **Against a build folder, for now.** A module built with the kit loads into the OpenIris 2 built
  in that folder, or any copy with the same fingerprint and compiler (17.4). An installed copy that
  carries the kit, for a lab without OpenIris 2's source, comes later (question 2).
- **Windows:** the same, with Visual Studio's compiler (and the core's import library,
  `openiris_core.lib`). Neither OpenIris 2 nor the kit has been built on Windows yet
  ([17.9](#179-untested)). (*As built:* OpenIris 2 has, since 2026-11-11; the kit hasn't.)
- **Tested here:** a small example plugin outside the main build (`tests/kit/`) is configured and
  built with the kit by a test, and its module loaded and run. So the kit can't break without
  OpenIris 2's own tests saying so, whether or not the fork is around.

### 22.3 Where the module goes

- **Installed:** `cmake --install` of the outside project copies its module (and its model files,
  if any, [17.6](#176-models-next-to-the-program-or-the-plugin)) into the user's plugins folder
  ([17.5](#175-where-plugins-are-looked-for)): `~/Library/Application Support/OpenIris2/plugins` on
  macOS, `%LOCALAPPDATA%\OpenIris2\plugins` on Windows. There it's an added plugin: on at first,
  under *Added on this computer* in the Plugins tab ([21.5](#215-the-plugins-tab)).
- **While developing it:** `OPENIRIS_PLUGINS` pointing at the outside project's build folder.
- **When OpenIris 2's headers change,** the installed module is refused with *"rebuild it"*
  (17.4) until the outside project is rebuilt against the new build. The Plugins tab says so.
- **OpenIris 2's own tests don't look in the user's plugins folder,** as they don't read the
  computer's `plugins.json` (21.8): what a computer has installed never changes a test's result.
  The programs, the tools included, do look there.

### 22.4 Profiles from plugins

- **A plugin's `profiles/` folder** holds profile files, in the format of a profile a user saves
  (`openiris2_profile`, [SPEC 13.1](SPEC.md#131-profiles)). Its build puts them in the module,
  which registers them when it loads, with its other pieces.
- **They're listed with the core's built-in profiles,** read-only like them, and with what they
  need like them ([21.4](#214-where-an-off-plugin-goes)): one that needs a plugin that's off isn't
  listed. "Synthetic DPI rig (realistic)" needs `rendered` as well as `dpi`.
- **Turning the plugin off takes its profiles out at once,** with its other pieces
  ([21.11](#2111-as-built)); turning it on puts them back. A profile a user saved from one is the
  user's, in their folder, and is marked when it needs the plugin (21.4).
- **Two profiles with the same name:** the core's come first, then the plugins' in the order they
  load; a later one is left out, with a line in the log naming both.
- **The core keeps only the profiles that use only the core** (`profiles.cpp`: the basic
  synthetic eyes, the demo video, the latency test). A profile that uses a plugin comes with it, in
  its `profiles/` folder (the PI, 2026-11-15, question 1): the realistic synthetic eyes' four
  (`rendered`), the webcam plugin's two, SAM's two, Varjo's two, DPI's three (*DPI binocular rig*,
  *Synthetic DPI rig (basic)* and *(realistic)*), and the Teledyne cameras' three (`spinnaker`: one
  per eye, one eye, both eyes; the PI: "we are missing a bunch of profiles for IR cameras"). One
  that uses two plugins comes with the one it's for (SAM's video of the face uses the webcam
  plugin's face too). A test checks it: the core's use no plugin, a plugin's uses that plugin. Why
  their settings are what they are is in each folder's README (*not yet* in `plugins/dpi/profiles`:
  the plugin's own README names its three).
- **Names say what they are** (the PI, 2026-11-15): the core's synthetic eyes are the *basic* ones
  and the `rendered` plugin's the *realistic* ones (its title, *Realistic synthetic eyes*); the
  sample videos' profile is *Demo video*, with torsion on.
- **`profile.list` names the plugin that brings each** (`plugin`, absent for the core's and the
  user's), and the start screen's list, also on top of Settings · Profile, groups them by it, under the plugin's title
  ([UI-SPEC 4](UI-SPEC.md#4-setup)).

### 22.5 DPI moves to the fork

*Reversed on 2026-11-14 (22.9, decision 4): kept as the record of what was done.*

**The fork:** `ocular-motor-lab/OpenIrisDPI`, a GitHub fork of `ryan-ressmeyer/OpenIrisDPI`
(public and GPL-3.0, as his is). His C# plugin for OpenIris stays as it is, on his branch
`master`; the folder `openiris2/` is added:

| In `openiris2/` | From |
|---|---|
| `CMakeLists.txt` | new: finds OpenIris 2's kit and builds `openiris-dpi` and its tests |
| `plugin.cpp`, `dpi.hpp`, `stages_dpi.cpp`, `calibration_dpi.cpp` | `plugins/dpi`, unchanged but for the model's ID |
| `outputs/dpi/` | `plugins/dpi/outputs`, plus the calibration's model, now `dpi/model/gaze` (the core's `oi/model/gaze_dpi`: a module can't define an ID in `oi/`, 18.10) |
| `profiles/` | "DPI binocular rig", "Synthetic DPI rig (basic)" and "Synthetic DPI rig (realistic)", from `profiles.cpp` |
| `tests/` | `plugins/dpi/tests`, and gaze.dpi's test from `tests/test_gaze_regression.cpp` |
| `README.md` | what it is, how to build it on macOS and on Windows, how it differs from the C# plugin |
| `DPI-SPEC.md` | `docs/spec/DPI-SPEC.md` |
| `CMakePresets.json` | the usual ways to configure it: macOS with Ninja, Windows with Visual Studio |

- **Credit:** the fork itself shows the work is Ryan's; the README and DPI-SPEC keep his paper and
  the commit read (`71785d4`). The OpenIris 2 code is the lab's, written from a reading of his,
  and is GPL-3.0 with the rest of the fork, which settles DPI-SPEC's open licence question.
- **OpenIris 2 keeps** the general pieces DPI uses, which other plugins can use too: the
  regression gaze.dpi is built on ([8.6](#86-one-regression-for-gaze)), the pupil and glint
  thresholds it shares (`declare_pupil_threshold()`, `declare_glint_threshold()`), smoothing,
  synthetic eyes' P4 (`source.synthetic.p4`) and the rendered eyes' DPI camera
  (`source.rendered.setup` = `dpi`).
- **OpenIris 2 loses** `plugins/dpi`, the three profiles, `oi/model/gaze_dpi` and DPI-SPEC;
  [docs/plugins.md](../plugins.md) points to the fork. Nothing is kept under an old name.
- **Tests that used DPI as the example of a plugin** take others:
  - turning plugins on and off (`test_plugins_on.cpp`): `varjo` where a shipped plugin that's off
    at first is needed (its simulated headset needs no SDK), and the tests' own module
    `test_good`, which gives a step, where a step is needed;
  - a plugin's own outputs (`test_output_store.cpp`): varjo's (`varjo/gaze`);
  - the DPI camera's rig (`test_rig.cpp`): the rendered source with `setup` = `dpi`, without the
    profile;
  - gaze.dpi on synthetic eyes (`test_gaze_regression.cpp`): moves to the fork.

### 22.6 Building the fork

*The fork was deleted on 2026-11-14 (22.9, decision 5).*

On macOS, once OpenIris 2 is built in `~/Developer/OpenIris2/build`:

```
git clone https://github.com/ocular-motor-lab/OpenIrisDPI ~/Developer/OpenIrisDPI
cmake --preset macos -S ~/Developer/OpenIrisDPI/openiris2 -DOpenIris2_DIR=~/Developer/OpenIris2/build
cmake --build ~/Developer/OpenIrisDPI/openiris2/build
ctest --test-dir ~/Developer/OpenIrisDPI/openiris2/build
cmake --install ~/Developer/OpenIrisDPI/openiris2/build    # into the user's plugins folder
```

On Windows the same, with the `windows` preset (Visual Studio 2022, x64), against OpenIris 2 built
on Windows with the same Visual Studio. Written, not yet run: there is no Windows build of
OpenIris 2 yet.

### 22.7 What it costs

Nothing per frame: a module is a module. Building: the kit is a few files OpenIris 2's build
writes; the fork builds only its own plugin and tests, in seconds.

### 22.8 Open questions

1. ~~**The shipped plugins' profiles:** move them into their plugins the same way (22.4), so the
   core keeps only the profiles that use only the core?~~ Yes (the PI, 2026-11-15): moved, and
   grouped by plugin on the start screen.
2. **An installed OpenIris 2 carrying the kit,** so a lab can build a plugin without OpenIris 2's
   source: with the packages, when OpenIris 2 is published.
3. **Licences:** the fork is GPL-3.0 and its module links OpenIris 2's core, which has no licence
   yet. To give them out together, OpenIris 2's licence must be compatible with the GPL (the old
   OpenIris's AGPL-3.0 is). (*Since the fork is gone,* **[open]** in another form: DPI's code is in
   OpenIris 2 again, written from a reading of Ryan's GPL-3.0 plugin; which licence covers it, and
   OpenIris 2, is SPEC 19's licence question, [SPEC 23.1](SPEC.md#231-in-this-specification) 4.)
4. **Who can build the fork:** it's public, but while OpenIris 2's repository is private only
   people who can get OpenIris 2 can build its `openiris2/` folder. (*Moot:* the fork is deleted,
   22.9 decision 5.)
5. **The latency test, and tools as plugins** (the PI, 2026-11-15: "latency test should move to a
   plugin that is disabled by default"; then "I don't think we need both, maybe tools are types of
   plugins too. not sure"). Today there are two: the *Latency test* profile (the core's: synthetic
   eyes, the pupil only, no analysis, for the live path's latency) and the *Latency test* window
   (Tools: a simulated loop with known delays, in the core, `latency.cpp`, and
   `openiris2-latency`). Open: whether one of them goes; whether a plugin can be a **tool** (a
   window or a command of its own, off at first) and the latency test the first one, which would
   take its code out of the core and let the app show the Tools item only while it's on. Until
   then both stay as they are.

### 22.9 Decisions (2026-11-12, the PI)

1. **A new GitHub fork of Ryan's repository, in ocular-motor-lab** (public, as a GitHub fork of a
   public repository must be). The lab's earlier private copy, `ocular-motor-lab/OpenIrisPDPI`
   (the pupil, P1 and P4 fusion work on the old OpenIris), is separate and stays as it is.
2. **The fork's `openiris2/` gets the current plugin as it is,** not a fresh port of the C#.
3. **OpenIris 2 drops `plugins/dpi` entirely:** its code, profiles, tests and DPI-SPEC.

2026-11-14, the PI, after talking with Ryan:

4. **DPI ships with OpenIris 2 again,** as Ryan would like: `plugins/dpi`, a shipped plugin, off
   at first (21.10, decision 6). It keeps what the move gave it: its three profiles are files in
   its own `profiles/` folder (22.4), not the core's, and its calibration's model is its own
   output, `dpi/model/gaze`. DPI-SPEC is back in `docs/spec`, its tests in `plugins/dpi/tests`.
5. **The fork `ocular-motor-lab/OpenIrisDPI` is deleted** once the plugin is back in OpenIris 2:
   one copy of the code.
6. **Credit only:** the README and DPI-SPEC credit Ryan, his paper and his repository, as before;
   the sentence saying his agreement was still to be confirmed goes.
7. **The plugin interface favors performance** (still being thought about): a plugin uses the
   core's C++ classes directly and is rebuilt for each version of OpenIris 2's headers (17.4),
   rather than going through a stable binary interface that would cost on every call. With AI,
   updating a plugin to a new version of OpenIris 2 is a small job.

### 22.10 Built in this order

1. The kit, with `oi_add_plugin` built on it, and the test that builds an example plugin with it.
2. Profiles from plugins, with their tests; OpenIris 2's tests stop looking in the user's plugins
   folder.
3. The fork: created on GitHub (asking first), `openiris2/` built and tested on macOS against this
   build, its Windows files written.
4. OpenIris 2 without DPI: `plugins/dpi`, the profiles, `oi/model/gaze_dpi`, the tests (22.5), the
   docs.
5. All of OpenIris 2's tests and the fork's; the DPI profiles from the fork's installed module, in
   the app.

### 22.11 As built

2026-11-12, all five steps of 22.10:

- **The recipe** is `cmake/OpenIris2Plugin.cmake`: `openiris2_add_plugin`, and its parts
  `openiris2_plugin_code`, `openiris2_plugin_outputs`, `openiris2_plugin_profiles`, which the
  tests' own modules use too. `oi_add_plugin` (`plugins/CMakeLists.txt`) is it plus the shipped
  list, built-in mode and tests. In the ENTRY file, `OI_PLUGIN_VERSION` is the plugin's version
  (its project's, for one built outside).
- **The kit** is written by `cmake/PluginKit.cmake`: `OpenIris2Config.cmake` (from
  `cmake/OpenIris2Config.cmake.in`), `OpenIris2ConfigVersion.cmake` and `OpenIris2Targets*.cmake`,
  with `OpenIris2::core` (the rendered eyes' code in it since 2026-11-16) and
  `OpenIris2::outputs_gen`. It checks the compiler (its name and major version, as the loader does) and sets
  `OPENIRIS2_INSTALL_PLUGINS_DIR` to the user's plugins folder.
- **Installed as built:** a module built with the kit has its search path set when it's built
  (`@loader_path`, `$ORIGIN`), so `cmake --install` copies it as it is. On a Mac whose first
  `install_name_tool` isn't Apple's (Anaconda's), rewriting it at install broke its signature, and
  the system wouldn't load it.
- **Profiles from plugins:** `ProfileRegistry` (`profiles.hpp`), turned off and on with the plugin
  by the loader; `built_in_profiles()` is the core's, then the plugins'. A plugin's profile that
  isn't valid fails the plugin; one named like the core's or an earlier plugin's is left out, with
  a warning naming both.
- **The tests** set `OPENIRIS_NO_USER_PLUGINS`, which keeps the user's plugins folder out of
  `plugin_folders()`. The kit's test is a CTest of its own ("plugin kit: …", `tests/kit/run.cmake`):
  it configures and builds `tests/kit` against the build and runs its check, a few seconds.
- **The build's plugins folder** is cleared, when CMake runs, of any `openiris-*` module this build
  doesn't make: the old `openiris-dpi` stayed there and loaded before the fork's.
- **Tests moved:** turning plugins on and off uses `events` (analysis), `varjo` (a source, off at
  first) and the tests' `test_good` (a step, and its profiles: `tests/plugins/profiles_good`); the
  recording that plays without its plugin was made with `events`' analysis. The rig's DPI camera
  is the rendered source with `setup` = `dpi`, opened again.
- **The fork** (deleted 2026-11-14, 22.9; [ocular-motor-lab/OpenIrisDPI](https://github.com/ocular-motor-lab/OpenIrisDPI),
  created 2026-11-12): `openiris2/` as in 22.5. Its tests take Catch2 from OpenIris 2's build when
  it has it, and two of them now load the plugins before reading the profiles, which come with the
  module. 20 tests pass on macOS, those on rendered eyes included; `openiris2-serve`, given the
  installed module in a user's plugins folder, loads it and its "Synthetic DPI rig (basic)".
- **Not done:** Windows (the kit's import library and the fork's preset are written, not run; the
  preset went with the fork).
  `validate_profile()` listed the source types it knew by name, so a profile whose source comes
  from a plugin built outside OpenIris 2 was refused: changed in 22.12.

2026-11-14, decisions 4 to 7 of 22.9: `plugins/dpi` is back, from the fork's `openiris2/` as it
was there (its profiles in `profiles/`, its model `dpi/model/gaze`, `OI_PLUGIN_VERSION`), with
gaze.dpi's test as `plugins/dpi/tests/test_dpi_gaze.cpp`; DPI-SPEC is back in `docs/spec`. The
tests that took other plugins as their example while DPI was away keep them.

### 22.12 A profile's check names no source (draft)

**Status:** 2026-11-12, drafted to close the last item of 22.11's *Not done*; **built** the same
day (merged as `8a390c3`): `validate_profile()` checks a source's shape and the core's own
sources' fields, and an unknown type fails when the profile is chosen, naming the plugins that
didn't load. The *Why* below describes the check before it. The open question at the end stays
**[open]**.

**Why.** `validate_profile()` accepts a profile only if its source is one of a list it knows by
name: the core's (`synthetic`, `samples`, `webcam`, `video`, `recording`) and three plugins'
(`rendered`, `spinnaker`, `varjo`). So the core names plugins, which it mustn't
([21.2](#212-what-stays-in-the-core)), and a profile whose source comes from any other plugin is
refused: a plugin built outside OpenIris 2 can't bring one (its module fails to load, 22.4), and a
user's profile saved with that plugin's source is left out of the list without a word, which
[17.7](#177-when-a-plugin-is-missing) forbids.

**The rule.** Checking a profile checks its shape, not what's on this computer:

- **`source`** is an object with a `type` that is a word (a non-empty string). Which types exist
  isn't checked there.
- **The core's own sources' fields** are still checked, since the core knows them: `video` needs
  `files`, `recording` needs `folder`. A plugin's source checks its own fields when it's made, and
  a profile that gets them wrong fails to load with the source's message.
- **Whether the source exists** is said where it already is, as for steps:
  - a source from a plugin that's off: the user's profile is listed and marked "Needs …"; a
    built-in or a plugin's profile isn't listed ([21.4](#214-where-an-off-plugin-goes));
  - a source no plugin here gives: the profile is listed, and choosing it fails naming the type and
    the plugins that didn't load ([17.7](#177-when-a-plugin-is-missing)), e.g. *unknown source type
    "lab_camera" (plugins that didn't load: …)*.

**Open question for the PI.** A user's profile whose source or steps come from a plugin that isn't
on this computer at all, or from an added plugin that's off (the core doesn't open it, so it can't
know what it gives, [21.11](#2111-as-built)), is listed *unmarked*; only choosing it says what's
missing. Should the list mark it as well, for example *"Needs lab_camera, which no plugin here
gives"*? Not part of this change.

## 23. Time: streams, and steps that read over time (draft)

**Status:** draft 2026-11-15, asked by the PI after the direction in 23.3. It takes up
[9.2](#92-sensors-are-sources-draft)'s question 5, streams at a sensor's own rate, which the PI
called "a big decision I have been postponing", tied to others; and the PI's note with 9.2's
decision 1: "Right now most is thought of as a per frame independent calculation but there is value
in implementing things that depend over time. then they may depend on past and future depending on
the circumstances. Interpolating sensors with different rates is a mini version of that." Not
built. **Every question decided** (23.7): question 4 on 2026-11-15, the rest on 2026-11-16
(analysis plugins kept a kind of their own; lookaheads live, as a declared delay; a longer window
for reprocessing, if the step declares one; a sensor in both files; streams to remote clients by
name, at their own rates). Question 4 decided 2026-11-15, which is all the window of the
past (23.8, step 2) needed. **Built:** the window of the past (step 2, 2026-11-15) and lookaheads
(step 3, 2026-11-17), each with its *As built* in 23.8.

### 23.1 What's there

- **One timeline: the frame sets.** One sample per frame set ([3.10](#310-at-run-time-the-sample)),
  and each step computes from that frame set's images and the outputs before it.
- **The past lives inside steps,** unseen: on the live path a step may keep state across frames
  ([SPEC 11.3](SPEC.md#113-rates-and-state)). Torsion keeps its last 3 s of patterns for the
  reference (8.5.1); `head.skin` the first frame's skin and the last frame's fit; the ROI following, when built, the median of the
  last 2 s ([UI-SPEC 5.6](UI-SPEC.md#56-the-roi-following-the-eye-draft)); the eye model following
  a headset's slip would refit from the last seconds (8.5). Calibrations feed back through models
  fitted up to the previous frame ([8](#8-calibration-draft)).
- **Analysis plugins** ([7](#7-analysis-plugins)) see every sample in order on their own thread and
  keep their own state. A causal one runs live; one that needs future samples (`causal()` false)
  only offline, refused live (*as built,* refused when reprocessing too; none needs the future
  yet). Their measures join the sample later (published, then complete: 3.10; *as built,* they
  give events only). Events already have two times, when it happened and when it was decided
  ([3.9](#39-events)): a saccade's onset is dated back from the sample that decided it.
- **Data at other rates has no place:** sensors (9.2), Varjo's gaze (cut to one value per frame,
  [VARJO-SPEC 10.8](VARJO-SPEC.md#108-decisions-2026-11-11), decision 3), cameras that run free
  ([SPEC 7.3](SPEC.md#73-paths-and-threads)), a retinal tracker's strips, several samples per frame
  set ([SPEC 22.4](SPEC.md#224-retinal-images)), which the sample can't hold.
- **Reprocessing** runs the same steps on the recorded frames, causally, as live.

### 23.2 What's wanted

- Sensors at their own rate, read by steps at a frame set's time, and interpolated there (for now
  the newest value before: 9.2, decision 1).
- Filters and smoothing, including non-causal ones (zero phase); filling a blink's gap.
- Detection over a window: saccades, blinks, fixations (the analysis plugins' work today).
- Several values per frame set (retinal strips).
- The same numbers live and reprocessed wherever possible (the PI's reason for 9.2's decision 1).
- The live path's latency unchanged for everything that doesn't read time.

### 23.3 The direction

Agreed with the PI to draft (2026-11-15): **one pipeline clock, streams beside it, and steps that
say how much time they read.**

1. **The frame sets stay the pipeline's clock.** One sample per frame set, the steps of one frame as
   now, with the latency they have now.
2. **Streams.** A stream is a timeline of its own: values, each with its time on the engine's clock.
   - **What gives one:** a sensor source (9.2); later a camera that runs free (its measures); a step
     that gives several values per frame set (retinal strips) writes to a stream, not to the
     sample. Events are already one, sparse. The samples are the stream the frame sets pace.
   - **Laid out as the sample is:** a stream's outputs are declared and defined as any outputs
     (3.4, 11.1), with their scope (a headset's gaze is per eye), and its values are small records
     of them, laid out at Start.
   - **Recorded** in a file of its own (`<session>_<stream>.tsv`: its time, then its outputs'
     columns, named as the samples file's); the samples file is the samples' stream.
   - **Consumers subscribe by name:** the recording, remote clients, LSL (an outlet per stream),
     shared memory (a block per stream), the Monitor (plotted at the stream's own rate).
3. **Steps declare a window:** how far back they read (the past) and how far ahead (a lookahead),
   in ms, of the samples and of any stream they're connected to. A step of one frame has both at
   zero, as today. The step's declaration sets it, not a setting of the window's own; a step may
   take the length from one of its own settings, read at Start (a filter's length) (23.7,
   decision 4).
   - **The past is handed over:** the core keeps the history a window asks for, in rings sized at
     Start (no allocation while running, SPEC 7.3), and gives it to the step, which no longer keeps
     its own copy (torsion's patterns, the ROI following's median). State that isn't a window (a
     recursive filter's) stays in the step, as SPEC 11.3 allows.
   - **A lookahead is a delay:** a step with one runs that far behind the newest frame set. Its
     outputs join the sample that much later; what doesn't read them isn't delayed. The sample is
     ready in stages, published (the steps of one frame), then each lookahead's outputs, then
     complete: 3.10's two moments, more of them. A consumer gets the sample when what it chose is
     there, as now.
   - **The same live and reprocessed:** a lookahead is a delay, not a mode. Live, the step waits
     for its lookahead; reprocessing, it reads the same window. So the numbers are the same, which
     keeps the reason for 9.2's decision 1, and steps can still read the future.
   - **Steps that read a whole recording** (a two-pass filter, a refit over the session): only
     when reprocessing, refused live, as `causal()` false is today.

Examples:

| Step | Past | Lookahead |
|---|---|---|
| The pupil, glints, gaze: one frame | 0 | 0 |
| A sensor at the frame set's time, newest value before (9.2 now) | one sensor period | 0 |
| The same, interpolated | one sensor period | one sensor period |
| Torsion's reference, the ROI following | 2 to 3 s | 0 |
| The infrared eyelids ([24](#24-infrared-eyelids-the-first-step-that-reads-over-time-draft)) | 2 s: the last reliable pupil, the pupil's usual size, last frame's lids | 0 (24.8, decision 5) |
| Smoothing gaze, zero phase, over 20 ms | 20 ms | 20 ms |
| Saccades | its window | its decision delay (the longest it waits before deciding) |
| Filling a blink's gap | its window | the longest blink |

### 23.4 What follows

- **A delay goes along connections.** A step reading an output with a lookahead is behind by that
  much too (its own lookahead added). A step of the live path (the steps of one frame, a
  calibration's `apply()`) can't read a delayed output: the load check refuses the connection,
  rather than delaying the live path quietly.
- **Each output's delay is known** from the windows: shown in the Data pipeline, written in the
  sidecar, and what the latency test measures.
- **Late outputs keep their times:** the Monitor and remote clients get them later, stamped with
  the sample's time, not with when they arrived.
- **At a recording's end** the last lookahead has no future: the window is cut short, and the
  outputs there say so in their status. **Across a seek** a window refills, as `reset()` does now.
- **Analysis plugins could have become steps with windows:** one kind instead of two, "causal or
  needs the future" becoming the window. Decided against (question 1): they stay a kind of their
  own.

### 23.5 What it costs

- **Memory:** each window's history, sized at Start (a 1 kHz sensor over 1 s: a thousand values).
- **Time:** nothing for the steps of one frame; a lookahead step runs off the live path (on the
  analysis thread, or one of its own), and its outputs are as late as its lookahead.
- **Files:** one per stream; the samples file's rows are written once complete, as now.

### 23.6 Other ways considered

- **Everything brought to the frame sets:** sensors read at frame times and nothing else kept.
  Simplest, but rates are lost (a 1 kHz gyroscope with 250 Hz cameras, Varjo's gaze), and retinal
  strips can't be held.
- **Every stream equal, with no clock that paces** (as LSL or ROS: nodes on streams): general, but
  the frame sets' latency and the sample's one row per frame set would go, for much more machinery.
- **The future only when reprocessing:** simpler (nothing late live), but live and reprocessed
  would differ, and live gets no smoothing or interpolation at all.

### 23.7 Questions (all decided)

1. **Analysis plugins as steps with windows** (one kind), or kept as a kind of their own: decided
   (the PI, 2026-11-16: "Keep them apart"). They were made apart so that a slow one never delays a
   frame (their own thread, after the sample is published), a slow one drops samples rather than
   stalling tracking (a bounded queue, the pool sized for it full), and they can run again from a
   recording's samples alone, without its images. One kind could have kept all three, but only
   by building each into the steps; apart they have them already. They keep their own history
   and `causal()`; the windows are the steps'.
2. **Lookaheads live:** decided (the PI, 2026-11-16: "Yes, as a delay"): allowed live, as a
   declared delay. A step that reads ahead runs that far behind the newest frame set, and only what
   reads its outputs waits; the live path's steps of one frame don't. Live and reprocessed give the
   same numbers (23.3, 3).
3. **A window that depends on the circumstances** (the PI: "past and future depending on the
   circumstances"): decided (the PI, 2026-11-16: "Yes, if declared"). A step declares its live
   window, and may also declare a longer one used only when reprocessing (filling a blink's gap
   whole, which live would have to wait the longest blink for). The recording and its sidecar say
   which window each output was made with, so offline numbers that differ from live are never
   hidden; a step that declares one window gives the same numbers either way.
4. **Who sets a window:** decided (the PI, 2026-11-15: "The step declares it"): the step's
   declaration, which may take the length from one of the step's own settings, read at Start.
5. **The samples file and streams:** decided (the PI, 2026-11-16: "Yes, both files"): a stream the
   pipeline reads is recorded whole in its own file, and the value each frame set read is in the
   samples file too, next to gaze, so analyzing them together needs no matching by time (as the
   Varjo head's columns are). It answers 9.2's question 3.
6. **Streams for remote clients:** decided (the PI, 2026-11-16: "Yes, own rate"): a client
   subscribes to a stream by name and gets it at its own rate (a 1 kHz IMU, Varjo's gaze), in
   messages of their own ([ENGINE-SPEC 5](ENGINE-SPEC.md#5-the-interface-protocol): their form
   when it's built); LSL gets an outlet per stream. The samples keep each frame set's value
   (question 5), so a client that wants only the samples sees no change.

### 23.8 Built in this order

1. Streams from sensor sources (9.2): their buffers, the recording, replay, and the read at the
   frame set's time (newest before), with the Varjo headset's head and gaze (9.2, decision 3).
2. Windows of the past handed over by the core; torsion's patterns moved there; the infrared
   eyelids, the first step written on them, waiting for it (24.8, decision 4: "Memory first").
   It needs no streams, so it can come before step 1; of 23.7 it needs only question 4 (who sets a
   window).
3. Lookaheads: the sample ready in stages, the delay along connections, the delay shown;
   interpolating sensors in place of the newest value before; a smoothing filter as the first
   step that reads ahead.
4. *Not built: analysis plugins stay a kind of their own (question 1).*
5. Steps that write streams (several values per frame set), with the first retinal step.

**As built (2026-11-15): step 2, the window of the past, for eye steps.**

- **Declared:** `Declarations::reads_past(ms, note)`, or `reads_past_setting(path, note)` for one of
  the step's own settings (ms), read at Start (question 4). The help (`plugins.describe`) says it.
- **Kept:** when tracking starts the core sizes a ring of the last samples for the longest window
  any eye step declared, at the cameras' rate (a quarter more, within 60 s), with room for them in
  the sample pool; nothing when no step declares one. The live thread adds each processed sample
  between frames (a reference, nothing copied); a jump empties it, as the steps are reset; a
  sample of another layout empties it first; stopping lets the samples go.
- **Handed over:** `ViewContext::past` while a step processes a frame: `past.at(1)` the previous
  sample to `past.at(past.count())` the oldest within the step's own window, by the camera's clock
  (by the frame period without one). A step reads its own earlier outputs through its Out handles
  (`SampleBlock::get(Out)`), its inputs through its In handles.
- **The first step on it:** the infrared eyelids (24). What isn't a measure can't be in the window,
  which holds samples: the eyelids keep where the lids met themselves. Torsion's patterns aren't
  moved yet (a review of torsion was under way); they are the same case, data a step reads back
  that isn't a measure.
- **Tests:** `test_past.cpp`: the ring, windows by time and by frame period, a profile's change;
  a step reading its own outputs of the 20 samples before at 1000 Hz, none without a window, a window
  from a setting.

**As built (2026-11-17): step 3, lookaheads.** Interpolating sensors waits for streams (step 1).

- **Declared:** `Declarations::reads_ahead(ms, note)`, or `reads_ahead_setting(path, note)` for one
  of the step's own settings (ms), read at Start, beside `reads_past` (question 4); a longer one used
  only when reprocessing, `reads_ahead_when_reprocessing(ms)` or `_setting(path)` (question 3).
  Declaring one at all makes the step one that reads ahead, even when its setting says 0. For eye
  steps, for now; one of another kind is refused, and so is one that uses `image` or `color` (the
  frames are gone by the time it runs: it works on the samples). The help (`plugins.describe`) says
  it (`ahead`).
- **Where it runs** (question 2): after the calibrations, so it may read gaze (`run_rank`: the
  source, frame-set steps, the live path's eye steps, calibrations, eye steps that read ahead,
  analysis), never on the live path: the live path publishes the sample as before and hands it to a
  thread of their own (`oi-ahead`, `lookahead.hpp`), which keeps the samples in a ring sized at
  Start for the longest past plus delay, at the cameras' rate (a quarter more, within 60 s), with
  room for them and its queue in the sample pool. Each step processes the sample its **delay**
  behind the newest, by the camera's clock (by the frame period without one): its lookahead, plus
  the delay of any step that reads ahead whose outputs it reads (23.4: a delay goes along
  connections), so what it reads ahead is there. It gets `ViewContext::past` and `ahead`
  (`ahead.at(1)` the next sample … `ahead.at(ahead.count())` the furthest within its lookahead), no
  image, and a copy of the view's record. Real time, a full queue drops the sample, counted; offline
  the live path waits.
- **The sample in stages** (3.10): published, then each step that reads ahead adds its outputs to
  the same block and sets its bit; each consumer gets it once the outputs it chose are there:
  `Tracker::on_sample(callback, outputs)` for a listener (with no outputs of a step that reads
  ahead, it's called at publish as before), the recording when it records them (before it closes,
  it waits for the samples still on their way; a paused file's are finished at once, cut short),
  the analysis when a plugin reads them, the Monitor's traces (their late channels filled in at the
  sample's time). The others don't wait.
- **The load check** (23.4): a step of the live path (eye steps of one frame or with only a past,
  frame-set steps, a calibration's `apply()`) connected to an output of a step that reads ahead is
  refused, by the rule or by name; such outputs aren't offered as its connections.
- **The delay shown:** `pipeline.list` gives each such step's `reads_ahead` (`past_ms`,
  `lookahead_ms`, `delay_ms`, and `reprocessing_lookahead_ms` when longer); the Data pipeline puts
  it in the band after each sample, with how far behind it is, its outputs marked +ms, and its card
  says it in words. The sidecar's `lookaheads`: each one's outputs, the window they were made with
  and their delay, and `window`, `live` or `reprocessing` (question 3).
- **Live and reprocessed:** the same samples give the same windows, so the same numbers, except
  where the recording's samples stop: its first and last window (a live recording's last rows had
  the frames after it; reprocessing has none).
- **Where the samples stop:** at the end of the source, when tracking stops, and at a jump (a seek,
  a file looping), the samples waiting are processed with what there is, and `Ahead::cut()` (or
  `Past::cut()`, just after a start or a jump: less than half a frame period short counts as whole)
  says the window was cut short; outputs then say `cut_short`, a new status. After a jump the
  ring is emptied and the steps that read ahead are reset on their own thread (the live path resets
  only its own), so the windows fill again.
- **The first step that reads ahead:** `gaze.smooth`, in the `smoothing` plugin (off at first):
  each eye's gaze averaged over ±`window` ms (20), zero phase, as `smoothing/gaze`; cut short, both
  sides to the shorter one.
- **Not yet:** shared memory, remote streams and LSL get each sample when it's published, so the
  outputs of a step that reads ahead come to them as not measured (`on_sample(callback, outputs)`
  is there for them); the analysis waits for all the steps that read ahead its plugins read, as one
  consumer; only eye steps read ahead.
- **Tests:** `test_lookahead.cpp`: the windows before and after, cut short; each step at its delay
  and each consumer when its outputs are there (unit); in the tracker, 1000 Hz synthetic eyes:
  published without them, a listener of the live path's outputs not waiting, those that read them
  in order, each sample at least its delay behind the newest (10 ms, 15 ms along a connection);
  the refused connection (by the rule and by name) and the refused image; a recording and its
  reprocessing equal row for row but for the end, which is cut short; the reprocessing-only window
  (8 ms live, 40 ms reprocessed, both sidecars); a file looping, the windows cut short either side
  of the jump and filled again. `plugins/smoothing/tests/test_smoothing.cpp`: a ramp unchanged and
  a sine in phase, the start, end and a seek cut short, a blink left out.

## 24. Infrared eyelids: the first step that reads over time (draft)

**Status:** decided 2026-11-15. Tried the same day on the sample videos with a prototype (24.6),
which changed the method: the lid is found in every frame by what most columns agree on, not
tracked by matching. The PI answered questions 1, 4, 5 and 6, and the test answered 2 and 3
(24.8). **Built the same day** on the core's window of the past (23.8, *As built*): 24.9. **The
lids on the eye model,** each on the globe through the eye's corners: drafted, decided and built
2026-11-16 (24.10). The
PI: "any way to do eyelids tracking in sub-ms timing?"; "but eyelashes complicate that a lot"; "it
is also a test of the [steps] that use a window of time. Something we haven't done yet."

### 24.1 Why

- **Infrared cameras have no eyelid step** ([SPEC 10.5](SPEC.md#105-eyelids)). The webcam's
  (`iris.mediapipe`) takes milliseconds on color faces; SAM (`iris.sam`) about 0.2 s a frame,
  offline. Blink kinematics and the eye's opening at 500 to 1000 Hz need a step well under 1 ms a
  frame and view, which stays on the lid through lashes and mascara.
- **It's the first step to read its past through the core's window** (23.3), instead of keeping it
  inside itself: the test that 23.8's second step needs, on a step that depends on time by nature.

### 24.2 What it gives

Per view, step `eyelids.edges`:

- `oi/eyelids/opening` ([SPEC 10.5](SPEC.md#105-eyelids)): the upper and lower lid's y at the
  pupil's column, and the opening (px; mm when calibrated). Closed, the opening is the gap the
  lids' lashes leave, near 0.
- **The lids' shape, as three points** (decision 1): each lid is a parabola, given by the eye's two
  corners, which both lids share, and the upper lid's highest point or the lower lid's lowest
  (`oi/eyelids/landmarks`, SPEC 10.5's landmarks). The corners are where the two lids' parabolas
  meet, held as their median over the last 2 s: they're fixed on the head, while one frame's
  estimate wanders (24.6). Each frame then measures each lid's height through them. Corners
  outside the image, as in the sample videos, are extrapolated, and their status says so.
- A status and a quality for each lid: the lower lid has less contrast and is often in shadow, so
  it may fail where the upper lid doesn't.

It needs the pupil (`oi/pupil/center` and its size) on the same view, and uses the iris's size when
a step gives it (`oi/iris/ellipse`), else 2.4 pupil radii, as torsion does (8.5.1).

### 24.3 How, per frame and view

For each lid, a **band** of 16 columns across the iris (±0.45 iris radii around the pupil's
column), each 5 px wide, averaged, from half an iris radius on the far side of the pupil's center
to 1.7 iris radii outward, so a lid over the pupil, or a closed eye, is still in it. In a blink the
pupil is lost (or found wrongly), so the band stays where the last reliable pupil was.

1. **Lashes out first.** Lashes run roughly up and down and the margin side to side: a closing
   along each row (a maximum, then a minimum, 9 px, wider than a lash) removes the lashes and
   keeps the margin; then the band is smoothed sideways (7 px). Glints are masked.
2. **Candidates in each column**, up to six:
   - a **rise**: where the profile passes the iris's level plus 0.3 of the way to the skin's, with a
     real step behind it;
   - a **dark valley**, darker than the iris: in infrared the upper lid's margin is a thin dark
     line along the top of the iris (the lid's edge in shadow, the lashes' roots), with the dense
     lashes above it. Taking the rise to the bright skin instead lands on the top of the lashes,
     about 20 px too high (24.6).

   The iris's level is measured beside the pupil (rarely under a lid), the skin's in each band:
   running medians of the last second.
3. **What most columns agree on.** Every triplet of candidates spread across the columns proposes
   a parabola, kept only if it has a lid's shape: an arch, no tighter than a circle of 1.4 iris
   radii (the iris's own edge is tighter). The count of columns with a candidate within 3 px of it
   decides; at least 6 of the 16. Among the curves with at least 75 % of the best count, the
   **innermost** wins, since whatever lies outward of the margin is lid and lashes; last frame's
   lid breaks near-ties (within 4 px). Then least squares on the agreeing columns. The triplets are
   enumerated, not drawn at random, so live and reprocessed agree.
4. **Leaving last frame's lid needs support:** a move of more than 6 px is taken only if the new
   curve has at least as many agreeing columns as the best one near last frame's lid. A blink
   leaves nothing where the lid was; a stray curve inside the iris leaves the old one standing.
5. **Through the corners:** once the corners are held (24.2), each lid's height is fitted through
   them, one number per lid and frame.

**No matching between frames.** Tracking by correlation from frame to frame, as first drafted,
drifted by about 10 px over a few seconds in the prototype; finding the lid in every frame, with the
past only as a guide (the levels, the tie-break, the support rule, the corners), was better (24.6).

**Cost** (estimated; measured when built): about 15,000 pixels filtered and a few thousand curves
checked against 16 columns per lid: roughly 0.1 ms per lid in C++. At 1000 Hz the lid moves a tenth
as far between frames as at 100 Hz, so the search can narrow around last frame's lid.

**The lids must be in the picture.** A window cropped tight around the pupil for speed leaves them
out, and a taller one reads more rows, which is what limits most cameras' frame rate. A camera
turned 90° puts the lids along the rows, which cost little. When the ROI follows the eye
([UI-SPEC 5.6](UI-SPEC.md#56-the-roi-following-the-eye-draft)), the bands move with it, since
they're placed from the pupil.

### 24.4 What it reads over time

Its window (23.3), all small numbers, no images:

- **Past:** the last reliable pupil's center (a blink loses it); a second of the iris's and the
  skin's levels; last frame's lids (the tie-break and the support rule); 2 s of the corners where
  the lids met, whose median holds the corners. The lids and corners are its own outputs; the levels
  are small state of its own (SPEC 11.3), or quality fields if they're worth recording.
- **Lookahead: none** (decision 5: not yet).
- **A seek** empties the window: the corners are held again after 2 s, the free parabolas meanwhile.

What it tests in 23: the core's rings of the past, sized at Start; a step reading its own last
outputs and another step's (the pupil's); a seek refilling the window; the same numbers live and
reprocessed.

### 24.5 Testing

- **The sample videos** (24.6), again on the built step, as a regression test: how often each lid
  is found, its frame-to-frame jitter, its jumps, and the frames checked by eye.
- **Rendered eyes:** lids with lashes, blinks, the upper lid following the eye's vertical movements,
  and the lids' true margins ([RENDERED-EYE-SPEC](RENDERED-EYE-SPEC.md)), with **thick, dark lashes
  as an option** of the rendered eyes, for mascara (decision 6). At 1000 Hz, fixating, in pursuit and
  saccades, and through blinks: each lid's error at the pupil's column and at the corners, the
  opening, and the lid's speed through a blink against the truth. The time it takes, measured.
- **Real recordings** from the lab's infrared cameras at 500 to 1000 Hz, with blinks: against a few
  hundred frames marked by hand.
- **Live and reprocessed** give the same numbers; after a seek it settles again and agrees.

### 24.6 Tried on the sample videos (2026-11-15)

The old OpenIris's sample videos (`JorgeLeft.mp4`, `JorgeRight.mp4`: 40 s each, 100 Hz,
320 × 240, infrared, iris radius about 72 px; eye movements in every direction and one full blink),
the pupil from `openiris2-process` with the *Demo video* profile, the lids from a Python prototype
of 24.3 (steps 1 to 4; step 5 tried separately):

| | Left eye | Right eye |
|---|---|---|
| Upper lid found | 100 % of frames | 98.6 % |
| Lower lid found | 96.0 % | 96.0 % |
| Frame-to-frame change of the upper lid, median | 0.27 px (0.02 mm) | 0.35 px |
| Upper lid moves of more than 10 px in a frame (the blink's real ones included) | 26 | 18 |

- **By eye,** on 24 evenly spaced frames of each eye: about 9 lids in 10 on the margin. The rest:
  the upper lid on the lashes' line when the eye looks down and to the side (the margin's dark line
  is faint there), and the parabola's ends straying where it's extrapolated beyond the iris.
  Through the blink both lids follow, the upper lid down to the lashes' line of the closed eye.
- **What didn't work:** the first rise to bright skin as the margin (on the lashes' top); the
  closest curve to last frame's lid instead of the innermost (it stayed on a lash curve once there);
  matching profiles between frames (drift).
- **The corners:** where the two parabolas meet lies 2.1 to 2.3 iris radii from the pupil
  (plausible; the corners themselves are mostly outside these images). One frame's estimate wanders
  ±0.6 iris radii; held as the median of 2 s they move 0.1 px a frame. Lids fitted through held
  corners came out about as good: a little smoother, the lower lid found a little less often (93 %
  and 86 %).
- **The old OpenIris** looked for Hough lines on four segments of the lids; lashes are lines too.
- **At 100 Hz** a lid moves up to about 20 px a frame in a blink; at 1000 Hz a tenth of that, which
  makes the support rule and the narrowed search stronger.

### 24.7 Not in this draft

- **With an eye model: each lid a circle on a sphere** (the PI: "maybe instead of fitting a
  parabola we should fit whatever a projection of a circle on a sphere makes"). The lid's margin
  slides over the globe: a circle on a sphere around the eye, whose image is an ellipse. With the
  globe's center and size on the image, each lid is one or two numbers (its circle's height and
  tilt), the corners are where the two circles meet, and the lids near the corners follow the eye
  instead of a parabola's extrapolation. Without a model a free ellipse has five numbers, too many
  for the stretch across the iris where it's measured, over which a parabola differs from it by
  well under a pixel: the parabola until a model is there. A calibration that places the globe,
  the cornea and kappa by hand, drafted separately, would give one without targets. Drafted in
  24.10, once that calibration was built.
- **A small neural network for anchoring**, trained on infrared eyes (the rendered eyes can make the
  training images, with the lids' truth): later, if the edges aren't enough.
- **The lids' outline beyond the parabola** near the corners.
- **Filling the pupil's gap during a blink**, a step with a lookahead of its own (23.3's examples).

### 24.8 Decisions and questions

**Decisions** (the PI, 2026-11-15, and the test):

1. **The lids' shape:** the parabola's parameters, as three useful points (the PI: "if you are
   fitting a parabola it should just be the parameters of the parabola. Maybe parameterized in a
   useful way as the 3 points … two canthi and highest point"): the two corners, shared, and each
   lid's highest or lowest point. Not the 16 columns.
2. **What tracking matches** and 3. **how often it anchors again:** the PI wasn't sure; the test
   answered both: nothing is matched between frames, the lid is found in every frame (24.3).
5. **A lookahead when reprocessing:** not yet.
4. **The order:** the core's window of the past first (23.8, step 2: the core keeps the last
   seconds of a step's numbers for any step that asks), then this step written on it, its first
   test (the PI: "Memory first").
6. **Mascara:** thick, dark lashes as an option of the rendered eyes.

### 24.9 As built (2026-11-15)

`eyelids.edges`, a core eye step (`src/core/src/stages_eyelids.cpp`), on the window of the past.

- **As 24.3**, with what building it on the sample videos and the rendered eyes added:
  - only rows the camera sends count: a lid outside its window isn't guessed;
  - the pupil's own circle isn't a lid (a lid over the pupil cuts it inside the circle);
  - where the lid's skin is darker than the iris (as on the rendered eyes), the lid is a fall instead
    of a rise; the skin's level is then the band's outer part;
  - the triplets are counted by columns and at most 6000 evaluated.
- **The window** (2 s): the last reliable pupil, the pupil's usual size, last frame's lids. **Where
  the lids met** on each frame isn't a measure, so the step keeps those itself (a ring sized once)
  for the corners' median: the window holds samples (23.8, *As built*).
- **The outputs:** `oi/eyelids/opening` from each frame's arches at the pupil's column;
  `oi/eyelids/landmarks`, the held corners (inner by the eye and the rig's mirror) and each arch's
  vertex between them; `oi/eyelids/outline`, each lid the parabola through the corners and its
  extreme (decision 1), 32 points, the corners at 0 and 16. The overlay draws the outline and the
  corners.
- **The sample videos** (`test_eyelids.cpp`, 3960 frames each): the upper lid found in 100 and
  97.9 % of frames, the lower in 97.7 and 96.9 %; median frame-to-frame change 0.36 and 0.43 px;
  17 and 10 moves over 10 px, the blink's included (the prototype: 26 and 18). Within a pixel of the
  Python prototype in the median; where they differ by more than 5 px, the built step is more often
  the one on the margin (the prototype followed the iris's edge).
- **The rendered eyes' truth** (`test_rendered_eyelids.cpp`, the whole sensor; the truth now has the
  eye's corners): the upper lid 1.4 to 2.2 px from the truth, the lower 3 to 4 px, with an iris 256 px
  across; with `source.rendered.mascara` (lashes about twice as thick, longer, much darker), the upper
  lid 5 to 6 px. Not yet: the corners against the truth (they're outside the sample videos'
  pictures, and extrapolated).
- **Cost:** 0.17 ms of CPU a frame and eye in the median, 0.31 ms at the 99th percentile (a hidden
  `[.timing]` test measures it), most of it the band's filtering.
- **No settings.** Not built: the lookahead (decision 5). On an eye model: 24.10.

### 24.10 The eyelids on the eye model: each lid on the globe, through the corners

**Status:** drafted and decided 2026-11-16 (the PI answered all six questions), **built the same
day** after two more decisions on what building it showed (7 and 8): *As built* below. The PI:
"the eyelid tracking is not very good … I
think it should be better locked to the eye model"; earlier, "maybe instead of fitting a parabola we
should fit whatever a projection of a circle on a sphere makes" (24.7). The eye model placed by
hand ([8.8.1](#881-the-eye-model-placed-by-hand-draft)) gives a model without targets.

**What's loose now (24.9).** Each frame's lid is a free parabola, three numbers, fitted on 16
columns across the iris. The corners are where the two parabolas cross, held as a 2 s median; they
are mostly outside the picture, so they're extrapolated, and the outline between the iris and the
corners bends with them. Nothing ties a lid to the eye, so a lash line or the iris's edge with a
similar arch can win.

**The geometry.** In the eye model's head frame ([8.5](#85-the-basic-sets)): the center of
rotation, seen orthographically from the camera's direction (`camera`), at `mm_per_px`, placed at
`center_px`.

- The lids slide over the front of the eye: their margins lie on a **lid sphere** around the
  center of rotation, a little bigger than the globe (12.3 mm for an iris 11.7 mm wide), since the
  lid rides over the cornea, whose apex is 13.5 mm from the center. The rendered eyes put their
  lids on a sphere of 13.8 mm.
- The eye's **corners** are two points on that sphere, fixed on the head: they don't move when the
  eye turns or the lids open.
- A lid's margin, as drafted, is **the circle where a plane through both corners cuts the sphere**.
  The plane turns about the line between the corners, like a hinge, so each lid is **one number** a
  frame: the elevation of its middle, in degrees as seen from the eye's center (the rendered eyes'
  upper lid, open, is at about 18°, the lower at −22°). **As built, a fuller arch** (decision 8): a
  circle can't follow a real lid from its corners (*As built*).
- In the image each lid is the arch that curve makes, from corner to corner.

**How, per frame.** 24.3's steps 1, 2 and 4 stay: lashes closed away, the candidates in each column,
the support rule. Step 3 changes:

- **Each candidate proposes an angle.** Its point in the image, taken onto the front of the lid
  sphere, and the two corners make one plane, so one elevation. For each proposal, the count of
  columns with a candidate within 3 px of its arc decides, as now; the innermost among the near-best
  wins, last frame's angle breaks near-ties; then least squares on one number.
- **The shape isn't free any more.** An arch tighter or flatter than the sphere and the corners
  allow can't win: a lash line has to fit the corners to be picked.
- **The columns could reach beyond the iris,** over the sclera to the corners, since the arc there
  is no longer extrapolated: tried on the sample videos and the rendered eyes, kept if it helps.
- **Cost:** about a hundred proposals of one number instead of up to 6000 triplets; the filtering
  stays most of it (24.9: 0.17 ms a frame and eye).

**The corners** (decision 1: both). **Found by the step** over the first seconds, as the two
points on the lid sphere that best explain the free arcs (24.3) over many frames, which narrows the
parabolas' crossings; the free parabolas meanwhile. **Moved by hand if wrong:** two more points per
eye on the held frame where the eye model is placed (8.8.1), kept with the eye model, so a session
that loads it starts with them and the step doesn't look for them again. Fixed on the head means
fixed with the eye model: if the model's center moves in the camera
([UI-SPEC 5.6](UI-SPEC.md#56-the-roi-following-the-eye-draft)), they move with it.

**The lid's surface** (decision 2: one sphere), a little bigger than the globe, so each lid stays a
circle. Its radius starts at 13.5 mm (the cornea's apex) and is found with the corners. Not the
globe and the cornea as they are: where the lid crosses the cornea it rides on its bulge, about
1.2 mm out of the globe's sphere, which with the camera 20 to 30° below the eye is about half a
millimeter in the image, around 5 px on the sample videos, over the iris only; a lid that is no
longer a circle there costs more to fit. The rendered eyes show what's left.

**When** (decision 3): only with an eye model that a calibration fitted or a person placed, as for
the ROI following; else the parabola (24.3), as now. A population model is centered on a guess, and
lids held to a globe in the wrong place would be worse than free ones.

**What it gives:** the same outputs (24.2): the opening at the pupil's column; the landmarks, the
corners now fixed and each lid's extreme; the outline, the two arcs. New (decision 4): **each lid's
elevation in degrees**, the same kind of number as the eye's vertical position, for the lids'
saccades and how the upper lid follows the eye; the opening in degrees too. They're three more
fields of `oi/eyelids/opening` (`upper_deg`, `lower_deg`, `opening_deg`), unmeasured without an
eye model; the fit gives them, so they cost nothing more.

**What it reads:** the eye model (`oi/model/eye`, as torsion does, 8.5.1), the pupil, and its window
(24.4): last frame's angles, and while the corners are being found, the free arcs' frames.

**Testing:**

- **The corners first** (decision 6: what looked worst as built, the ends of the lids bending
  toward corners guessed outside the picture): against the rendered eyes' truth, how far each
  corner is and how much it moves over a recording; on the sample videos, by eye, with the placed
  models.
- **The rendered eyes:** their lids lie on a 13.8 mm sphere around the center of rotation, with
  fixed corners, but their margin isn't a plane's cut (its elevation follows a sine to the power
  0.7 between the corners), so the test also shows how far a circle is from a lid it doesn't
  exactly fit. Against the truth: each lid at the pupil's column, the corners (testable now), each
  lid's elevation against the truth's, with lashes and with mascara, through blinks. The eye model
  from the truth, and from the hand placement's starting guess (the globe from the glints, 8.8.1).
- **The sample videos:** an eye model placed on each (decision 5: by Claude from their frames,
  starting from the glints as 8.8.1 does and the iris's width, shown to the PI to check), saved as
  calibration files the test loads; then 24.9's numbers side by side: how often each lid is found,
  the jitter, the jumps, and frames checked by eye.
- **Speed,** as 24.9 measures it.

**Decisions** (the PI, 2026-11-16):

1. **The corners:** both: found by the step, moved by hand if wrong (the PI: "Yes, both").
2. **The lid's surface:** one sphere a little bigger than the globe (the PI: "Yes, one sphere").
3. **When:** only with an eye model that was fitted or placed, the parabola otherwise (the PI:
   "Yes, only then").
4. **Each lid's elevation in degrees,** and the opening, as new fields of `oi/eyelids/opening` (the
   PI: "Yes, add it").
5. **The sample videos' eye models:** placed by Claude from their frames, for the PI to check (the
   PI: "you place them").
6. **What looked worst** in the tracking as built: the corners (the PI: "The corners"). They're
   tested first.

Then, from building it (2026-11-16):

7. **Corners a video doesn't show:** placed by hand, beyond the image's edge (the PI: "Corners by
   hand"), not the free arches there. The step's own search put them where nobody could check them,
   and differently from run to run.
8. **The lid's shape:** a fuller arch, its fullness fitted (the PI: "Fuller arch, fitted"): with
   the corners where the lids really meet, a circle through them couldn't follow the lids. Then,
   from the PI's look at the app ("something is wrong with the curvature" on the right eye): each
   lid's peak over where the eye points, as a lid drapes over the cornea, by an amount found once.

**As built (2026-11-16).** `eyelids.edges` on the eye model, in `src/core/src/stages_eyelids.cpp`.

- **The shape** (decision 8): on the lid sphere, through the corners. Along a lid its azimuth goes
  evenly from one corner to the other, and its elevation from the corners' line toward its
  **peak's**, m, rising from each corner as a quarter sine to a power p, the lid's **fullness** (1 a
  sine; below 1 fuller near the corners; the rendered eyes' own lids are 0.7 with the peak midway,
  RENDERED-EYE-SPEC 4). m is the one number a frame, `upper_deg` and `lower_deg`. **The peak sits
  over where the eye points** (its pupil's axis, horizontally, from the eye model), by a fraction
  and an offset: a lid drapes over the cornea. First built with the peak midway between the
  corners: with the corners as placed on the sample videos, 78° and 38° either side of the eye, the
  peak sat 20° off, and the fit made the arch nearly boxy to reach the margin (the PI's screenshot
  of the right eye); with the peak midway, or held, the lower lid sagged when the eye looked aside. **Why not the circle:** with the corners where the lids meet, a
  real upper lid rises steeply from its corner and then flattens; a circle through the corners rose
  too slowly, cut through the iris or lay flat, and whatever else fitted it (the iris's top edge)
  won for stretches of frames: on the sample videos 57 and 31 moves of over 10 px, against the free
  arches' 17 and 10. The step's own search put the corners too high for the same reason.
- **Per frame:** each candidate gives the lid through it at once (its elevation on the sphere, less
  the corners' line, over sin(πs)^p), no search; agreement within 3 px, the innermost, the support
  rule, as 24.3; then the weighted mean of the agreeing columns' m, each weighted by how far a
  degree moves it. When too few columns agree (a lid isn't exactly the shape), the free arch, and the
  lid through its point at the pupil's column: on the model a lid is never lost that the free search
  finds. **0.10 ms** a frame and eye in the median, 0.16 ms at the 99th percentile (the free
  arches': 0.13 and 0.22), the hidden `[.timing]` tests.
- **Each lid's form**, found over the first seconds: its fullness (0.3 to 1.2), how far its peak
  follows the eye sideways (0 to 1) and the peak's offset from where the eye points (within 15°);
  from 40 frames' free arches, 50 ms apart, half their columns agreeing, the columns across ±0.9 iris
  radii meanwhile (more of each lid), each frame with where the eye pointed; Nelder and Mead's
  simplex, one step a frame (0.5 ms at most while it lasts); 0.7, half-following, until then. Kept
  through a seek; a new eye model starts again. The bounds keep each lid a broad arch: freer, the
  lower lid's fit went to a narrow dip under the cornea with straight sides (its points are all
  near the pupil). On the sample videos: the upper lids' fullness about 0.5, following the eye by
  half and 0.9; the lower lids' at the bounds (1.2, following fully).
- **The corners** (decisions 1 and 7): placed in *Calibrate by hand* ([UI-SPEC 12](UI-SPEC.md#12-calibrate)):
  each eye's two corners as squares to drag, starting where the eyelid step has them, zoomed out to
  reach them beyond the image (`calibration.placing` offers them, `calibration.place` takes them); kept with the eye model as `lids` (each corner's Fick angles and the
  sphere's radius, 13.5 mm or as far out as a corner is) and `corners_px`. Unplaced, the step finds
  them over the first seconds as drafted above, the fullness held at 0.7 and each peak straight
  ahead (found with the corners, the form trades with where they are): approximate, as decision 7
  found, 0.15 to 0.4 iris diameters from the truth from run to run on the rendered eyes.
- **The rendered eyes** (`test_rendered_eyelids.cpp`, the eye model placed where the truth puts the
  globe; an iris 260 px across; medians):

  | | Free arches | On the model, corners found | Corners placed at the truth |
  |---|---|---|---|
  | Inner corner, from the truth | 107 px, wandering | 78 px, fixed | 0 |
  | Outer corner | 70 px, wandering | 41 px, fixed | 0 |
  | Upper lid at the pupil's column | 1.6 px | 1.7 px | 2.0 px |
  | Lower lid | 4.6 px | 2.6 px | 3.4 px |
  | Each lid's elevation (upper, lower) | | −3.1°, +0.3° | +2.1°, −1.8° |

  With the corners at the truth what's left is mostly the eye model's orthographic view of a camera
  70 mm away: the lids' middles, 13 mm nearer it than the eye's center, look a few percent farther
  out.
- **The sample videos** (`test_eyelids.cpp`), on eye models placed by Claude (decision 5): the globe
  from the glints, as *Calibrate by hand* starts (the median over every frame of the point 1.2 times
  beyond each glint from the pupil), 144 px for the iris's 11.7 mm, no zero; the outer corners where
  the lids meet in the pictures, the inner ones beyond them where the margins converge, read by eye.
  In `tests/data/sample-videos-eye-models.json`, made again by the hidden test tagged
  `[.sample-eye-models]`.

  | | Free arches | On the model, corners placed |
  |---|---|---|
  | Upper lid found (left, right eye) | 100 %, 97.9 % | 100 %, 98.6 % |
  | Lower lid found | 97.7 %, 96.9 % | 100 %, 99.8 % |
  | Frame-to-frame change, median | 0.36, 0.43 px | 0.21, 0.30 px |
  | Moves over 10 px (the blink's included) | 17, 10 | 20, 13 |

  The points 4.0 and 4.4 px from the lids in the median square (5.3 and 5.0 with the peak midway).
  By eye: the upper lids on their margins through the eye's movements, rising steeply from the
  outer corner and peaking over the cornea; the lower lids on theirs, but straighter than they are
  from the outer corner when the eye looks far aside (about 10 px off in the middle there).
- **Open:** the lower lid hugs the cornea's bulge under the pupil, which one arch between far
  corners can't (decision 2's other surface, the globe and the cornea, would); a close camera's
  perspective (the eye model is orthographic everywhere); the corners the step finds itself are
  approximate (placing them is the remedy); the lookahead (decision 5 of 24.8).
