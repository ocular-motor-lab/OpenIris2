# OpenIris 2: specification

**Status:** draft, in discussion. Items marked **[open]** still need a decision.

This document says what OpenIris 2 is and the main design decisions behind it. It describes
requirements and architecture, not code. It builds on the experience of
[OpenIris](https://github.com/ocular-motor-lab/OpenIris): its overall design was right (grab →
process → record, real-time vs. offline, plugins, a library separate from the user interface), so
OpenIris 2 keeps those ideas and changes how they're built.

## Contents

1. [Mission](#1-mission)
2. [Principles](#2-principles)
3. [Users](#3-users)
4. [Scope](#4-scope)
5. [Performance targets](#5-performance-targets)
6. [Architecture](#6-architecture)
7. [Data model](#7-data-model)
8. [Pipelines](#8-pipelines)
9. [Plugins](#9-plugins)
10. [Profiles and settings](#10-profiles-and-settings)
11. [Commands and remote control](#11-commands-and-remote-control)
12. [Recordings](#12-recordings)
13. [Offline processing](#13-offline-processing)
14. [Timing and latency](#14-timing-and-latency)
15. [User interface](#15-user-interface)
16. [Technology](#16-technology)
17. [Testing](#17-testing)
18. [Compatibility with OpenIris](#18-compatibility-with-openiris)
19. [Open questions](#19-open-questions)
20. [Doors kept open](#20-doors-kept-open)

---

## 1. Mission

An open framework for video-based eye tracking research that makes it easy to:

- **track eyes** with existing hardware, reliably and with precise timing;
- **extend it** with new cameras, tracking methods, calibrations and sensors.

## 2. Principles

These settle most design arguments.

1. **The recording comes first.** Tracking can fail on a frame. The recording must never be lost
   or corrupted.
2. **Every frame is recorded, live tracking is as fresh as possible, and both are measured.**
3. **Timing is an output, not a detail.** Every sample has a timestamp traceable to the camera's
   hardware clock.
4. **Reproducible.** A recording holds the raw video, the full settings and the software version.
   Reprocessing it gives the same results.
5. **Live and offline are the same path.** Offline adds seek, pause, and re-processing the paused
   frame while tuning.
6. **Easy to extend.** A new camera is one class of a few hundred lines. A new pipeline stage is one
   class plus its settings.
7. **Simple over general.** Choose fixed structures (pipeline slots, a fixed list of measures) over
   general ones. Generalize only when a real case needs it.
8. **Standard formats wherever possible.** Use custom formats only where they're truly needed.

## 3. Users

| User | Needs |
|---|---|
| **Experimenter** | Pick a profile, check the images, calibrate, record, controlled by a stimulus program |
| **Stimulus program** (MATLAB, Python, PsychoPy…) | Start/stop, events, live gaze with low latency, sync |
| **Pipeline developer** | Write a tracking stage, tune it on videos, compare against ground truth |
| **Hardware integrator** | Add a camera, illuminator, head sensor or trigger I/O |

## 4. Scope

### In scope

- **Acquisition:** 1 to N cameras. Each frame has a hardware timestamp and frame number. Dropped
  frames are detected. Hardware sync and triggers.
- **Tracking:** pupil, corneal reflections, eyelids, iris and torsion. Plugins add more (for
  example DPI).
- **Calibration:** camera intrinsics and extrinsics, the eye model, gaze calibration (auto, manual,
  remote-driven), with quality and accuracy reports.
- **Recording:** raw video, data, events, auxiliary sensors, and a full description of the session.
- **Offline:** play, pause, seek, re-process with new settings, batch-process folders.
- **Remote control and streaming:** commands, low-latency live data, LSL.
- **Configuration:** profiles, settings per computer or rig, settings changed live.
- **User interface:** camera views with overlays, live traces, settings, calibration, status.
- **Latency measurement:** built in (see [14](#14-timing-and-latency)).

### Out of scope

- Showing stimuli. That's the stimulus program's job (PsychoPy, Psychtoolbox…).
- Analysis such as detecting saccades or fixations. That belongs in MATLAB or Python, maybe in a
  companion library.
- Training ML models. Running them is fine, through a plugin (for example ONNX Runtime).
- Head-mounted or mobile tracking with a scene camera, FPGA or smart cameras, and embedded boards
  aren't v1 goals, but the design keeps them possible (see [20](#20-doors-kept-open)).

## 5. Performance targets

The numbers are proposals. **[open]** Confirm them, and choose a reference PC.

| | Target |
|---|---|
| Cameras | up to 4 |
| Frame rate | 500 Hz binocular, recorded and tracked live without drops on the reference PC. **[open]** Is 1000 Hz+ needed? |
| Recording drops | 0 at the rated frame rate, sustained for 1 hour+ |
| Live latency, frame arrival → sample pushed | < X ms, worst case, not just average, at 500 Hz. **[open]** X depends on the hardest gaze-contingent use case. |
| Platforms | Windows and Linux. **[open]** macOS in v1? |

## 6. Architecture

### 6.1 Overview

```
                          ┌─► RECORDING path: every frame, big buffer, never blocked → raw video
camera ─► frame pool ─────┤
(hw timestamp)            └─► LIVE path: newest frame first, no queue → sample pushed at once
                                    │
                                    └─► everything else reads the published sample asynchronously:
                                        data file, UI, traces, calibration, LSL

OFFLINE path (after a session, or for any video): re-process the recorded video → complete data
```

"No dropped frames" means: **every frame the camera delivers is recorded, and can be tracked
offline.** The live path may skip frames under load. It should rarely need to, and it reports every
skip.

### 6.2 Frame pool

- All frame memory comes from a pool allocated before tracking starts. No memory is allocated per
  frame.
- Frames have reference counts. A frame returns to the pool when its last user releases it. Who
  owns a frame is never ambiguous.
- Frames are **read-only** once captured. Results are separate objects. This allows the same frame
  to be processed again and again with different settings (re-processing a paused frame).
- The pool holds several seconds of frames, so the recording path can absorb disk hiccups.

### 6.3 Paths and threads

| Thread | Job | Priority |
|---|---|---|
| One per camera | Get frames from the SDK into the pool | Highest, pinned to a core |
| Pairing | Group frames that belong to the same moment into a FrameSet (by frame number or timestamp) | High |
| Live processing | Run the pipeline on the newest FrameSet, eyes in parallel, and publish the sample | Highest, pinned to cores |
| Recording | Write raw frames, then samples, events and auxiliary data | High, never blocks the cameras |
| Consumers | UI, traces, calibration, LSL, remote clients, each with its own queue | Normal |

Rules:

- **Nothing slow sits on the live path.** The sample is published first. Recording, the UI and
  calibration read it afterwards.
- **Parallelize within a frame, not across frames.** The live path makes each frame as fast as
  possible (both eyes in parallel) and doesn't put frames back in order.
- **Offline mode** may process several frames at once for throughput, with a single thread that puts
  results back in order and is the only one to hand them on.
- **Operating system tuning:** Windows MMCSS, Linux `SCHED_FIFO` with isolated cores, macOS
  time-constraint threads. The UI redraws at about 60 Hz on other cores.

### 6.4 State machine

OpenIris is always in one explicit state. State is never inferred from which objects are null.

```
Idle ─► Starting ─► Tracking ─► Recording
                      │  ▲          │
                      ▼  │          ▼
                   Calibrating   (back to Tracking)
any ─► Stopping ─► Idle            any ─► Error ─► Idle
```

- All transitions happen in one place.
- Each command declares in which states it's allowed (see [11](#11-commands-and-remote-control)).
- Video playback uses the same states, plus play, pause and seek controls (see
  [13](#13-offline-processing)).

### 6.5 No global state

There are no singletons or static mutable state. The core is a library object. Several instances
can run in one process (for example in tests, or batch processing next to a live session).

## 7. Data model

| Type | Contents |
|---|---|
| **Frame** | Pixels (read-only, from the pool), camera ID, **role**, frame number, hardware timestamp, host arrival timestamp |
| **FrameSet** | The frames that belong to the same moment, plus a **mapping from eyes to regions of those frames** |
| **Sample** | Per-eye measures, calibrated eye position and gaze, head data, quality flags, per-stage timestamps, settings version. Measures come from the pipeline or **directly from the source** (see [20.1](#201-fpgas-and-smart-cameras)). |
| **Event** | A timestamped message from the stimulus program, the UI, a plugin or the core (for example a settings edit) |
| **Aux sample** | Data from an auxiliary sensor (IMU, DAQ…) at its own rate, with its own timestamps |

**Every frame says what it is.** Its role is `eye`, `scene` or `other`. Frames of any role can be
recorded. They're processed only if the profile assigns them a pipeline. A scene camera is
therefore just another frame source whose frames are recorded and, later, maybe processed (see
[20.3](#203-head-mounted-and-scene-cameras)).

The eye mapping replaces OpenIris's "one camera = one eye" model. It supports:

- one camera seeing both eyes;
- two cameras, one per eye;
- two cameras on one eye (3D);
- the latency test, where one camera sees two "pupils" on a screen.

## 8. Pipelines

### 8.1 Slots

A pipeline processes the image of one eye. It follows a **fixed sequence of slots**:

```
1 pupil (approx) → 2 eyelids/mask → 3 CRs → 4 pupil (refined) → 5 iris → 6 torsion → 7 extras
```

- Each slot holds **zero or one** implementation. For example, the pupil slot holds a centroid
  detector or an ML detector, and the torsion slot is filled or empty.
- **Extras** (slot 7) hold add-ons such as DPI. They can read anything computed before them, but no
  slot depends on them.
- Dependencies follow from position, so there's no general dependency graph.
- A refined measure is a different measure from the approximate one (`pupil.approx` vs. `pupil`).
  Nothing is overwritten.

### 8.2 Sharing work

- Each measure is computed once per frame and every later slot can read it.
- Intermediate images (thresholded, downsampled, the mask) are computed when a slot first asks for
  them, then cached for the rest of the frame.
- Slots read the same read-only frame through ROI views, without copies.

### 8.3 Rates and state

- **Each slot can have its own rate**, for example torsion every 5th frame live and every frame
  offline.
- On the live path, each eye's frames go through in order, so a slot can keep state across frames
  (for example eyelid filtering).

### 8.4 Measures

**Only core measures can be required.** Plugins can add outputs (they become extension columns,
see [12.3](#123-data-files)), but nothing can depend on a plugin's private output.

Core measures (draft): `pupil.approx`, `pupil`, `cr` (list), `eyelids`, `mask`, `iris`, `torsion`,
`quality`.

**[open]** For each measure: its type, units and coordinate frame (full image or ROI). This
section is the contract between plugins and must be written carefully, together with the needs of
DPI and torsion.

### 8.5 Overlays and timing

- Each slot draws its own overlay (pupil ellipse, CRs, iris ring, P4…). Nothing outside a slot
  needs to know its settings.
- The core times every slot automatically, and the times are saved with each recording.

## 9. Plugins

### 9.1 Types

| Type | Provides | Requires |
|---|---|---|
| **Frame source** | Cameras, the eye mapping, **capabilities** | — |
| **Pipeline stage** | Measures, for one slot or as an extra | Measures from earlier slots, sometimes capabilities |
| **Calibration** | Eye model, gaze mapping | Measures, sometimes capabilities |
| **Auxiliary sensor** | Timestamped streams (head orientation, triggers…) | — |
| **Output** **[open]** | Consumes samples (for example a custom UDP stream) | — |

### 9.2 Capabilities

A short, fixed list:

- **seekable** (video files)
- **movable ROI**
- **exposure control**
- **hardware timestamps**
- **illuminator geometry** known (needed by DPI or a 3D eye model)
- **stimulus channel** connected (needed by remote-driven calibration)
- **provides measures** (the source computes some measures itself, see
  [20.1](#201-fpgas-and-smart-cameras))

### 9.3 Rules

- **Requirements name measures or capabilities, never another plugin.** Torsion requires an iris,
  not a particular pipeline.
- Requirements are checked when a profile loads, with a clear message (for example *"Torsion needs
  `iris`: add an iris stage"*).
- The UI offers only options that fit, and shows why the others don't.
- The remote API applies the same check.

### 9.4 Building and loading

- Plugins are **compiled into the application** and register themselves with one line.
- Camera SDK plugins are **optional build switches**, so people without an SDK can still build.
- Loading plugins at runtime may come later, through a small C interface for camera plugins only.
- Each plugin can declare commands and its own UI panel.

## 10. Profiles and settings

### 10.1 Profiles

Profiles are the unit users choose: the frame source, the pipeline slots, the calibration and all
their settings.

- **Built-in profiles** ship with OpenIris 2, are read-only, and are tested in CI. For example:
  desktop binocular pupil-CR at 500 Hz, head-mounted with torsion and IMU, DPI, latency test.
- **User profiles** start as a copy of a built-in profile. Updates improve the built-in profiles
  without changing anyone's copy.
- A frame source can name its default profile.
- Profiles are checked when they load (see [9.3](#93-rules)).

### 10.2 Layers

```
defaults → built-in profile → user profile → rig → session changes
```

- **Rig** settings belong to the machine: camera serial numbers, geometry, illuminator positions.
  One profile works on every rig of the same type.
- **Session** changes come from the UI or remote commands while running.
- Each value shows which layer it came from.

### 10.3 Declared settings

Each setting is declared once, with:

- type, default, range or allowed values, units, help text;
- **static** (needs a restart of tracking) or **dynamic** (applies live);
- an optional check that can reject a value with a message.

Each setting has one path (for example `pipeline.pupil.threshold`) used by the UI, profiles, the
remote API and the logs. The UI builds its forms from the declarations. Profiles are saved as JSON,
with a schema version and migrations for renamed settings.

### 10.4 Applying and logging changes

- Processing reads a **read-only snapshot** of the settings at the start of each frame. A change
  becomes a new snapshot at the next frame boundary: no locks, no half-applied changes.
- Every sample carries the settings version that produced it.
- **Edits are logged, not individual values.** While a slider is dragged, each value applies live,
  but only *edit started* and *edit finished = value* are logged as events. Analysis can then
  exclude the data recorded while a setting was changing.
- Edits are logged only while recording. Remote changes are always logged. Profiles are saved once
  at the end of an edit.

## 11. Commands and remote control

### 11.1 One command registry

Every action is a command declared once:

- name, typed parameters, result, help text;
- **the states in which it's allowed**;
- whether it finishes immediately or runs long (calibration, processing a video), sending progress
  and completion notifications.

Every front end dispatches through the registry: UI buttons, keyboard shortcuts, remote clients.
Plugins register their own commands (move camera, LED on). Settings are commands too
(`settings.get`, `settings.set`). Every command is logged with a timestamp.

### 11.2 Protocols

| Channel | Use |
|---|---|
| **JSON-RPC 2.0** over TCP (one message per line) and WebSocket | Commands, replies, and notifications pushed from the server (state changes, settings changes, errors) |
| **Shared memory** | Live samples on the same computer, with small MATLAB, Python and C clients. Microseconds of latency. |
| **UDP push** | Live samples over the network, one packet per sample |
| **LSL** | Logging and sync with other devices. Not for gaze-contingent control. |
| **Legacy adapter** | Translates OpenIris's text protocol (`STARTRECORDING`…) so existing scripts keep working |

**[open]** Does the stimulus program usually run on the same computer as OpenIris 2?

## 12. Recordings

### 12.1 Session folder

```
session01/
  session01_samples.tsv     one row per frame: core columns + extension columns
  session01_samples.json    sidecar: columns, units, stages and versions, full settings
  session01_events.tsv      messages, commands, settings edits
  session01_frames.tsv      timing per frame: hardware timestamp, arrival, drops
  session01_imu.tsv         auxiliary sensors at their own rate (one file per sensor)
  session01_calibration.json  calibrations and their validation results
  session01_left.mkv        raw video, one file per camera
  session01_right.mkv
```

### 12.2 Frame accounting

For every frame number, the session records whether it was delivered by the camera, recorded, and
tracked live. Losses at the camera or USB level are reported separately, because no software can
recover them.

### 12.3 Data files

- **TSV** (tab-separated text) with a **JSON sidecar** describing every column. Text can be appended
  while recording, so a crash doesn't lose data. MATLAB and Python read it directly.
- **Core columns** are always present, NaN if not measured: frame number, timestamps, per-eye status
  and quality, pupil, CRs, eye position (H, V, T), calibrated gaze. **[open]** The exact list: the
  columns your lab's standard scripts need.
- **Extension columns** are declared by stages, with the stage as a prefix (`dpi.p4_x`). The sidecar
  gives units, description, and the stage and version that produced each column.
- Columns are fixed for the whole session.
- **Raw measures are always saved.** Calibrated columns come from the calibration in effect, so a
  session can be re-calibrated offline without re-tracking.
- Follows the **BIDS** conventions (column names, sidecar fields) where they exist, so files are
  BIDS-ready. An optional export arranges sessions into a BIDS study layout. **[open]** Check the
  current version of the BIDS eye-tracking specification.
- Small reader libraries for MATLAB and Python load a session as a table with units.
- Optional export to Parquet or HDF5 at the end of a session.

### 12.4 Video

- **Record fast, compress later.** During recording, write something cheap enough to never fall
  behind: raw frames, or fast lossless compression per frame (LZ4/zstd). Convert to **FFV1 in
  MKV** (lossless, standard, seekable) after the session or in the background.
- Optional lossy H.264/HEVC (GPU encoding) for long sessions.
- `frames.tsv` holds the frame number and timestamps of every frame. They're never inferred from a
  frame's position in the video.

### 12.5 Checks and warnings

- **Before recording:** disk write speed, USB bandwidth, camera buffer count. Warn before the
  session, not after.
- **During recording:** buffer fill levels always visible, and an alarm if the recording backlog
  grows.

## 13. Offline processing

- A video is a **seekable** frame source: play, pause, seek, step.
- **While paused, the current frame is re-processed** whenever a setting changes, so you can tune a
  pipeline on a hard frame and see the result immediately. The decoded frame is cached, so it isn't
  decoded again on every pass.
- A video is processed as it was live: the frame source that recorded it provides the same
  preprocessing (flips, eye split, post-processing).
- **Processing a video** never drops frames: reading waits for processing.
- **Batch processing** of folders, from the UI or the command line.

## 14. Timing and latency

### 14.1 Timestamps

- Each frame carries the camera's hardware timestamp and the host arrival time. The core fits the
  mapping between the two clocks continuously, including drift.
- Each sample carries per-stage timestamps: arrival, processing start and end, sent.
- LSL, data files and remote clients all take timing from this single source.

### 14.2 Built-in latency test

Based on Anderson, Cooper & Otero-Millan (2026), *A method for measuring closed-loop latency in
gaze-contingent rendering without extra equipment*, Behavior Research Methods 58, 16,
https://doi.org/10.3758/s13428-025-02864-3.

The tracker is pointed at a screen showing two simulated pupils. The first moves along a set path.
The second is drawn at the measured vertical position of the first. The time lag between the two
recorded traces is the latency of the whole loop: camera, processing, transmission, rendering and
display. No extra hardware is needed.

- **Two modes:**
  - **OpenIris alone:** OpenIris 2 draws the pupils in its own full-screen window. This measures
    OpenIris and the display.
  - **The real experimental loop:** reference clients (a port of the
    [MATLAB/Psychtoolbox script](https://github.com/mattanderson94/Measure-Gaze-Contingent-Latency),
    and a Python/PsychoPy version) use the same push channel as real experiments.
- **The paper's analyses, built in:** matching each display update (gives the distribution),
  cross-correlation (one robust number), and the velocity-based estimate for tracker rates close to
  the display rate.
- **A latency test profile:** pupil only, centroid, no filtering.
- **The breakdown:** the end-to-end result minus OpenIris's internal stage times gives the part
  outside OpenIris (exposure, transfer, rendering, display).
- The last result is saved with each recording, for methods sections.
- Docs note: displays emit little infrared, so trackers with an IR filter may need it removed.

## 15. User interface

- **Dear ImGui + ImPlot**, in the same process as the core.
- Camera views with overlays drawn by each slot. Live traces at full rate. Settings forms built from
  the declarations. Calibration views. Status: frame rates, drops, buffer levels, latency.
- **Plugins add their own panels** with a single draw function.
- The UI runs every action through the command registry, so everything the UI does can also be done
  remotely.
- The core can run without the UI (headless), controlled remotely.

## 16. Technology

| Area | Choice |
|---|---|
| Language | C++20 |
| Build | CMake + vcpkg, CI on Windows, Linux and macOS |
| Image processing | OpenCV (Apache-2.0), only the modules needed |
| Video | FFmpeg (FFV1/MKV, H.264/HEVC) |
| Sync and streaming | liblsl |
| Settings and JSON | glaze (or similar), structs described with `boost::describe` or glaze |
| UI | Dear ImGui + ImPlot |
| Logging | spdlog |
| Tests | Catch2 or GoogleTest |
| Cameras | Vendor C APIs (Spinnaker C…), each an optional build target |

**[open]** License: OpenIris is AGPL-3.0. Keeping AGPL is simplest. Moving from Emgu CV to OpenCV
removes Emgu's GPL/commercial constraint, which leaves room to choose.

## 17. Testing

- **Synthetic eyes** with known ground truth, for accuracy of each slot.
- **Regression tests** on sample videos: results must not change unexpectedly.
- **Every built-in profile** runs in CI on synthetic eyes and sample videos.
- **Timing tests:** latency and drop counters under load.
- **Recording integrity tests:** kill the process mid-recording and check what survives.

## 18. Compatibility with OpenIris

- **[open]** Must OpenIris 2 re-process recordings made with OpenIris (its videos and data files)?
- **[open]** Should it be able to write OpenIris's data file layout during the transition, so
  existing analysis scripts keep working?
- The legacy remote protocol is supported through an adapter (see
  [11.2](#112-protocols)).
- The current OpenIris keeps serving users until OpenIris 2 covers their setups.

## 19. Open questions

1. **Hardware for v1:** Spinnaker and webcams for sure. FlyCapture (legacy)? Micromedical? IMU head
   sensors? Which DAQs?
2. **Platforms for v1:** Windows + Linux, or macOS too?
3. **Limits:** 4 cameras at 500 Hz, or 1000 Hz+?
4. **Hardest gaze-contingent use case:** sets the live latency target.
5. **Stimulus program location:** same computer (shared memory) or another one (UDP)?
6. **Core columns** of the data files.
7. **Measure definitions:** types, units and coordinate frames (section 8.4).
8. **Compatibility** with OpenIris recordings and data files.
9. **License.**

## 20. Doors kept open

These aren't goals for v1. The design must not close them off: each one rests on a small decision
taken now that costs little.

### 20.1 FPGAs and smart cameras

Some hardware tracks on the camera itself (an FPGA or an on-sensor processor), at kHz rates.
OpenIris 2 won't target FPGA development, but it can host such devices:

- **A frame source may deliver measures, not just frames.** It declares the **provides measures**
  capability and which core measures it fills (for example `pupil` and `cr`). The pipeline skips
  the slots already filled. Later slots (torsion, extras) can still run, if the source also sends
  images.
- **Images are optional.** A source may send measures only, measures with images at a lower rate,
  or full images. Recording saves whatever arrives.
- Source-provided measures carry the same timestamps and the same frame accounting as everything
  else, so recordings, streaming, calibration and the latency test work unchanged.

### 20.2 Embedded Linux boards

Small Linux boards (Jetson Orin, Raspberry Pi 5, RK3588 boards) could run the core as a headless
tracker. Constraints from day one:

- The core has no desktop dependencies. The UI is separate and headless mode works.
- No x86-only optimizations without an ARM fallback.
- CMake cross-compiling, and an **arm64 Linux build in CI**, so portability never quietly breaks.

What would decide whether a board works is hardware, not code: camera SDKs available for ARM,
enough CPU for about 2 ms per eye per frame at 500 Hz (per-slot rates help), NVMe storage rather
than SD cards, USB bandwidth, thermal throttling, and real-time behavior (PREEMPT_RT is now in the
mainline kernel).

**Microcontrollers** (ESP32, Teensy, STM32, RP2350) are peripherals, not trackers: trigger and
sync, IMU, LED control. They connect as auxiliary sensors or as plugin-controlled devices through a
simple protocol.

### 20.3 Head-mounted and scene cameras

Head-mounted or mobile tracking adds a **scene camera** that films what the person sees. Frames
already say what they are ([7](#7-data-model)), so this needs no special case:

- A scene camera is a frame source whose frames have the `scene` role.
- Scene frames are **recorded** like any other, with their own timestamps and frame accounting,
  synchronized with the eye cameras through the shared clock mapping.
- They're **processed** only if the profile assigns them something to run. That can be added later
  without changing the core:
  - a calibration type that maps eye position to scene-camera coordinates (gaze on the world);
  - optional scene processing as plugins (markers, objects).
- Head-mounted rigs usually carry an IMU, which is already an auxiliary sensor.
- Scene video is often large and color. Its compression is chosen separately from the eye videos
  (for example H.264/HEVC), since lossless isn't usually needed there.
