# OpenIris 2: plugin contracts

**Status:** draft, decisions from 2026-11-08. Items marked **[open]** still need a decision.

This document details what a plugin promises and what it can count on. It extends sections
[10 to 12 of the main specification](SPEC.md#10-measures) (measures, pipelines, plugins) and
replaces them where they differ; the differences are listed in [9](#9-changes-to-the-main-specification).
The interface parts (settings in Adjust, Monitor panels, the Debug tab) connect to the
[user interface specification](UI-SPEC.md).

## Contents

1. [Goals](#1-goals)
2. [Plugin types](#2-plugin-types)
3. [Outputs: measures and images](#3-outputs-measures-and-images)
4. [Requirements and checks](#4-requirements-and-checks)
5. [Pipeline stages](#5-pipeline-stages)
6. [Analysis plugins](#6-analysis-plugins)
7. [Frame sources](#7-frame-sources)
8. [What every plugin can declare](#8-what-every-plugin-can-declare)
9. [Changes to the main specification](#9-changes-to-the-main-specification)
10. [Decisions](#10-decisions)
11. [Open questions](#11-open-questions)

---

## 1. Goals

- **Extending OpenIris 2 shouldn't mean editing the core.** A new stage (iris, torsion, DPI, an ML
  pupil detector) brings its own outputs, settings, overlay and traces.
- **Plugins depend on what, not on who.** Torsion needs an iris, from whichever stage provides it.
- **No work done twice, and nothing paid for that isn't used.** Images computed once are shared;
  debug images and overlays cost nothing unless someone looks at them.
- **Mistakes show up when a profile loads,** with a clear message, never in the middle of a
  recording.

## 2. Plugin types

| Type | Works on | Produces | Contract |
|---|---|---|---|
| **Frame source** | cameras, files | frames, the eye mapping, capabilities | [7](#7-frame-sources) |
| **Pipeline stage** | one eye's image, per frame | measures and images | [5](#5-pipeline-stages) |
| **Analysis** | samples (both eyes) | events and measures | [6](#6-analysis-plugins) |
| **Calibration** | measures | eye model, gaze | **[open]**, designed with calibration |
| **Auxiliary sensor** | its own device | timestamped streams (head orientation, triggers) | **[open]** |

All plugins are compiled into the application and register themselves with one line
([SPEC 12.4](SPEC.md#124-building-and-loading)).

## 3. Outputs: measures and images

Everything a plugin produces for others is an **output**, declared once with a name. There are two
kinds.

### 3.1 Measures

- **Numbers that are kept:** recorded, sent to remote clients, plotted, required by other plugins.
- A measure is a **named list of fields**, each a number with a name and units (for example `p4`:
  `x` px, `y` px, `intensity`), plus **fixed-length arrays** (for example the pupil's 32 radii).
  Each field becomes a column in the recording
  ([SPEC 15.3](SPEC.md#153-data-files)), per eye.
- Every measure has a **status** (`good`, `no_pupil`, `blink`, `held`… see
  [SPEC 10.7](SPEC.md#107-status-and-quality)) and, when the plugin can tell, a **quality** (0–1).
- **Every measure is available on every frame.** A stage that doesn't update a measure on some
  frames (because it runs at a lower rate, see [5.3](#53-rates-are-internal)) repeats its last
  value with the status **`held`** and the frame number it came from, so analysis can tell a
  repeated value from a new one.

### 3.2 Images

- **Images produced by a stage for later stages in the same frame:** a blurred image, a mask,
  thresholded pixels, edges. The first stage computes it, every later one reads the same image, so
  nothing is computed twice.
- They live **for one frame and one eye**, then they're dropped.
- An image output is produced **on every frame or not at all**. A stage that skips frames can
  publish measures but not images, so no stage ever reads an image that doesn't match the frame.
- **Recordable:** a profile can ask to record an image output (for example the mask) as its own
  video, next to the camera videos, for debugging.
- **Visible live** in a Debug tab of the interface ([UI-SPEC](UI-SPEC.md)).
- **Debug-only images:** a stage can declare an image as debug-only. It is computed only while
  someone is watching it in the Debug tab or recording it; the stage asks whether it's wanted and
  skips the work otherwise. **No cost when nobody looks.**

### 3.3 Names

- **Names describe the output, not the plugin:** `pupil`, `glints`, `iris`, `p4`, `mask`,
  `velocity`. Two stages that provide `pupil` are interchangeable; torsion requires `iris`, not a
  particular iris stage.
- **A name means one fixed list of fields.** Changing the fields of a published output means
  giving it a new name, so a consumer never gets fields it doesn't expect.
- **Any plugin can publish** a new output, and later plugins can require it. The outputs OpenIris 2
  ships with (the measures of [SPEC 10.1](SPEC.md#101-core-measures)) follow the same rules.
- In one profile, **only one plugin may provide a given name**. Two providers of `pupil` (other
  than the approximate and refined slots, which are different names) fail when the profile loads.
- Recordings name, in the sidecar, the plugin and version that produced each output.

## 4. Requirements and checks

- Each plugin declares the outputs it **requires** (and optionally the ones it **can use** if
  present) and the source **capabilities** it needs ([SPEC 12.2](SPEC.md#122-capabilities)).
- Requirements name outputs and capabilities, **never another plugin**.
- When a profile loads, OpenIris 2 checks that every requirement is met by something **earlier**
  (an earlier slot, or an analysis plugin listed before), with a clear message, for example:
  *"torsion.iris_pattern needs `iris`: no stage before it provides one."*
- The interface offers only the plugins whose requirements are met, and shows why the others
  aren't. The remote API applies the same check.

## 5. Pipeline stages

### 5.1 What a stage is

- A stage processes **one eye**: one instance per eye, so it may keep state across frames (on the
  live path, each eye's frames arrive in order).
- It sits in one **slot** of the fixed sequence
  ([SPEC 11.1](SPEC.md#111-slots)): pupil (approx) → eyelids/mask → glints → pupil → iris → torsion
  → extras. The slot order is what makes outputs of earlier stages available to later ones.
- Per frame it receives the eye's image, the settings snapshot for that frame and the outputs of
  earlier stages; it writes its own outputs.
- **`reset()`** forgets any state: called when tracking starts, after a seek, and when a recording
  is re-processed.

### 5.2 A stage declares

| Item | Example (pupil stage) |
|---|---|
| Name, slot, description | `pupil.centroid`, pupil, "Area centroid and radial shape" |
| Requires / can use | requires `pupil_approx`; can use `glints`, `mask` |
| Outputs | measure `pupil` (x, y, area, diameter, 32 radii); debug image `pupil.threshold` |
| Settings | threshold, softness, min area, max radius… with roles and previews ([8](#8-what-every-plugin-can-declare)) |
| Overlay | the pupil contour, unseen angles, the center |
| Traces | horizontal, vertical, pupil size |

### 5.3 Rates are internal

The core doesn't schedule stages at different rates. A stage that is too slow for every frame (a
torsion or ML stage, for example) decides by itself when to work, and on the other frames repeats
its measures with the status `held` ([3.1](#31-measures)). Offline, a stage can choose to work on
every frame. Every measure is therefore available on every frame, and the core stays simple.

### 5.4 Binocular work

A stage sees one eye. Anything that combines the two eyes (vergence, the latency test's two pupils,
binocular filtering) is an **analysis plugin** ([6](#6-analysis-plugins)) or part of the
calibration.

## 6. Analysis plugins

- Work on **samples** (both eyes, all measures), never on images.
- Produce **events** (saccade start and end, blinks…) and **measures** (velocity, filtered
  position…), published by name like stage outputs.
- Declare whether they're **causal** (only past samples, so they can run live) or need future
  samples (offline only), as in [SPEC 12.5](SPEC.md#125-analysis-plugins).
- One analysis plugin can require another's outputs (a saccade detector requiring `velocity`).
  **They run in the order the profile lists them**; loading fails if a plugin requires an output
  of one listed after it. No hidden ordering.
- `reset()` as for stages; re-runnable offline on any recording with different settings.

## 7. Frame sources

Unchanged from [SPEC 12](SPEC.md#12-plugins) and the current code: cameras, which camera and
region shows each eye, capabilities, and for seekable sources pause, seek and step. A source may
also **provide measures directly** (a smart camera, an FPGA, see
[SPEC 22.1](SPEC.md#221-fpgas-and-smart-cameras)): it then declares them as outputs like a stage,
and the stages that would compute them are left out.

## 8. What every plugin can declare

Besides its outputs and requirements, each plugin can declare:

- **Settings,** each with type, default, range, units and help ([SPEC 13.3](SPEC.md#133-declared-settings)),
  plus:
  - **per eye** or one value ([UI-SPEC 8.1](UI-SPEC.md#81-per-eye-settings));
  - a **role**: *subject* (shown per eye in Adjust) or *advanced*;
  - a **preview** the interface draws while the setting changes (threshold tint, size range,
    edge band).
- **An overlay:** a function that turns the plugin's latest outputs into **drawing commands** in
  image coordinates: lines, circles, polygons, points, text, and a tinted pixel mask. The interface
  calls it **only when it draws** (about 60 times a second, from the latest results), never per
  frame, so tracking never pays for it. The same commands draw the Eyes view, the Cameras view and
  the thumbnails, sharp at any size.
- **Traces:** which of its measures can be shown as Monitor panels, with units and a suggested
  scale ([UI-SPEC 6.1](UI-SPEC.md#61-trace-panels)).
- **Commands** for the remote API ([SPEC 14](SPEC.md#14-commands-and-remote-control)).
- **One optional panel** with its own draw function, shown in the Debug or Monitor tab, for
  things the declared pieces can't show (a torsion polar plot, calibration targets). Everything
  else in the interface is drawn by OpenIris 2 from the declarations.

## 9. Changes to the main specification

| SPEC | Was | Now |
|---|---|---|
| [10.1](SPEC.md#101-core-measures) | Only core measures can be required; plugin outputs are extension columns nothing may depend on | Any plugin can publish outputs, required by name ([3.3](#33-names)) |
| [11.2](SPEC.md#112-sharing-work) | Intermediate images cached when a slot first asks | Images are stage outputs, produced every frame, passed to later stages ([3.2](#32-images)) |
| [11.3](SPEC.md#113-rates-and-state) | Each slot can have its own rate, managed by the core | Rates are internal to the stage; measures are held between updates ([5.3](#53-rates-are-internal)) |
| [11.4](SPEC.md#114-overlays-and-timing) | Each slot draws its own overlay | Overlays are drawing commands made only when the interface draws ([8](#8-what-every-plugin-can-declare)) |
| [12.4](SPEC.md#124-building-and-loading) | Each plugin can declare its own UI panel | Declarations first; one optional panel ([8](#8-what-every-plugin-can-declare)) |

## 10. Decisions

| Date | Decision |
|---|---|
| 2026-11-08 | Any plugin can publish outputs that later plugins require. |
| 2026-11-08 | Outputs are measures (numbers, kept) or images (one frame, passed to later stages). A stage can provide any number of outputs. |
| 2026-11-08 | Image outputs can be recorded and viewed live in a Debug tab; debug-only images are computed only when watched or recorded. |
| 2026-11-08 | Each plugin provides an overlay as drawing commands, made only when the interface draws. |
| 2026-11-08 | Outputs are named by what they are, not by the plugin; a name means a fixed field list. |
| 2026-11-08 | Plugins are declarative, with one optional panel of their own. |
| 2026-11-08 | Analysis plugins run in profile order, checked when the profile loads. |
| 2026-11-08 | Stage rates are internal to the stage; every measure is available every frame, marked `held` when repeated. |
| 2026-11-08 | Image outputs are produced every frame or not at all. |

## 11. Open questions

1. **Calibration plugin contract,** with the calibration design.
2. **Auxiliary sensor contract** (IMU, DAQ): streams at their own rates, and how stages or
   analysis plugins can use them.
3. **Fixed-length arrays and variable counts:** glints are a variable number of items per frame;
   their recorded form is numbered columns up to a declared maximum. Is that enough for every case
   (for example a list of blobs from an ML detector)?
4. **The Debug tab** in [UI-SPEC](UI-SPEC.md): image outputs, debug images and plugin panels; to
   be added there.
