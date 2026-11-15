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
5. [Milestones and version numbers](#5-milestones-and-version-numbers)
6. [Performance targets](#6-performance-targets)
7. [Architecture](#7-architecture)
8. [Data model](#8-data-model)
9. [Coordinate conventions](#9-coordinate-conventions)
10. [Measures](#10-measures)
11. [Pipelines](#11-pipelines)
12. [Plugins](#12-plugins)
13. [Profiles and settings](#13-profiles-and-settings)
14. [Commands and remote control](#14-commands-and-remote-control)
15. [Recordings](#15-recordings)
16. [Offline processing](#16-offline-processing)
17. [Timing and latency](#17-timing-and-latency)
18. [User interface](#18-user-interface)
19. [Technology](#19-technology)
20. [Testing](#20-testing)
21. [Compatibility and code](#21-compatibility-and-code)
22. [Doors kept open](#22-doors-kept-open)
23. [Open questions](#23-open-questions)

---

## 1. Mission

An open framework for video-based eye tracking research that makes it easy to:

- **track eyes** with existing hardware, reliably and with precise timing;
- **extend it** with new cameras, tracking methods, calibrations, sensors and analyses.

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
7. **Simple over general.** Choose fixed structures (a fixed list of measures, lists of steps run
   in a fixed order) over general ones. Generalize only when a real case needs it.
8. **Standard and explicit.** Use standard formats and conventions wherever possible, and state
   every convention (units, axes, signs) explicitly, in the docs and in every recording.

## 3. Users

| User | Needs |
|---|---|
| **Experimenter** | Pick a profile, check the images, calibrate, record, controlled by a stimulus program |
| **Stimulus program** (MATLAB, Python, PsychoPy…) | Start/stop, events, live gaze with low latency, sync |
| **Pipeline developer** | Write a tracking stage, tune it on videos, compare against ground truth |
| **Analysis developer** | Write event detection or derived signals that run live or offline |
| **Hardware integrator** | Add a camera, illuminator, head sensor or trigger I/O |

## 4. Scope

### In scope

- **Acquisition:** 1 to N cameras. Each frame has a hardware timestamp and frame number. Dropped
  frames are detected. Hardware sync and triggers.
- **Tracking:** pupil, glints, eyelids, iris and torsion. Plugins add more (for example DPI).
- **Calibration:** camera intrinsics and extrinsics, the eye model, gaze calibration (auto, manual,
  remote-driven), with quality and accuracy reports.
- **Analysis:** event detection (saccades, fixations, blinks…) and derived signals, live or
  offline, as plugins (see [12.5](#125-analysis-plugins)).
- **Recording:** raw video, data, events, auxiliary sensors, and a full description of the session.
- **Offline:** play, pause, seek, re-process with new settings, batch-process folders.
- **Remote control and streaming:** commands, low-latency live data, LSL.
- **Configuration:** profiles, settings per computer or rig, settings changed live.
- **User interface:** camera views with overlays, live traces, settings, calibration, status.
- **Latency measurement:** built in (see [17.2](#172-built-in-latency-test)).

### Out of scope

- Showing stimuli. That's the stimulus program's job (PsychoPy, Psychtoolbox…).
- Training ML models. Running them is fine, through a plugin (for example ONNX Runtime).
- Head-mounted or mobile tracking with a scene camera, FPGA or smart cameras, and embedded boards
  aren't goals for now, but the design keeps them possible (see [22](#22-doors-kept-open)).

## 5. Milestones and version numbers

The work is planned in **milestones**, groups of features, separate from the **version numbers**
of releases ([5.1](#51-version-numbers)).

| Milestone | Contents |
|---|---|
| **Milestone 1** | **No camera hardware.** Frame sources are **synthetic eyes** (known ground truth) and **sample videos played in a loop**. Includes the core (frame pool, live and recording paths, state machine, settings, command registry), a simple pupil pipeline, **recordings**, offline processing, and the **user interface**. Runs on **Windows, Linux and macOS**. |
| **Milestone 2** | **Spinnaker and webcams.** The remote API (JSON-RPC, shared memory, UDP, LSL) with MATLAB and Python clients. The latency test, which needs a real camera. |
| **Milestone 3** | Calibration (3D eye model), glints, torsion, DPI, analysis plugins. |

Milestone 1 deliberately proves the architecture before any SDK gets in the way. Synthetic eyes and videos
are enough to build and test everything except camera drivers.

**Implemented ahead of schedule** (on `main`): from milestone 2, the remote API (JSON-RPC,
UDP push, shared memory), the OpenIris text protocol, Python, MATLAB and C clients, the LSL bridge,
webcams with face tracking (MediaPipe's face, face mesh and iris networks through OpenCV's DNN
module, as a frame-set stage: face, eyes, irises, eyelids, head pose; [PLUGINS-SPEC 4](PLUGINS-SPEC.md#4-views-and-scopes))
and the latency test's analyses on a simulated loop; from milestone 3, glint detection and analysis plugins (saccades, blinks).

### 5.1 Version numbers

- **One version for the program,** MAJOR.MINOR.PATCH ([semantic versioning](https://semver.org)),
  set in one place: `project(... VERSION ...)` in the top `CMakeLists.txt`. The app, the tools, the
  remote API and recordings all read it from there.
  - **0.x while things can still change:** file formats, setting names, the remote API. Any
    0.x release may change them; its notes say what.
  - **1.0.0 when the lab runs real experiments with it** and the file formats are frozen. From then
    on MAJOR goes up only when old recordings, profiles or client scripts would no longer work;
    MINOR for new features that keep them working; PATCH for fixes.
- **The exact build is recorded everywhere:** the version, the git commit it was built from, and
  `dirty` if it was built with changes not yet committed, written as `0.1.0+b427aaf` or
  `0.1.0+b427aaf.dirty`. It's in every recording's sidecar (`software`), at the top of every log,
  in the remote API's `remote.hello` and the `version` command, so any dataset can be traced to the
  code that made it. A build from a copy without git says only the version.
- **File formats and protocols have their own integer versions** (the `.oivid` frame file, the
  shapes file, the remote protocol), raised only when an older reader couldn't read the new one.
  Readers check them and refuse versions they don't know.
- **Releases** get a git tag (`v0.2.0`) and a short note of what changed. Milestones aren't
  releases: a release can come in the middle of one.

## 6. Performance targets

| | Target |
|---|---|
| Headline rate | **1000 Hz with 2 cameras and the simplest pupil pipeline** (centroid), recorded and tracked live without drops. That's about 1 ms per eye per frame. |
| Other setups | Up to 4 cameras. Heavier pipelines (glints, torsion) and more cameras may run at lower rates. |
| Recording drops | 0 at the rated frame rate, sustained for 1 hour+ |
| Live latency, frame arrival → sample pushed | **< 2 ms, worst case (99.9th percentile)**, at 1000 Hz with the simple pipeline. Set by the hardest use case: **retinal stabilization**. |
| Platforms | Windows, Linux and macOS (Apple Silicon), from milestone 1 |

In milestone 1 the targets are tested with synthetic eyes and videos fed at the target rate. They're
verified with real cameras in milestone 2.

### 6.1 Reference machine

The targets are measured on a defined machine for every release. Cloud CI machines are shared and
noisy: CI checks that the timing tests run, but doesn't judge the targets.

**For now (milestone 1):** a MacBook Pro 14" (Mac14,9), Apple M2 Pro, 10 cores (6 performance + 4
efficiency), 16 GB RAM, 512 GB internal SSD, macOS 27. Measured plugged in to power.

Notes:

- macOS doesn't let programs pin threads to specific cores on Apple Silicon. OpenIris 2 uses
  real-time (time-constraint) thread policies there instead, so latency results on macOS may differ
  from Windows and Linux.
- What matters most in a reference machine: single-core speed (it drives live latency), about 8 or
  more cores (camera, live, recording and UI threads each get their own), NVMe storage with enough
  sustained write speed for raw video, and from milestone 2 on, a separate USB3 controller per camera.

**[open]** A Windows and Linux reference machine (a current mid-range desktop, dual-booting both
systems), needed by milestone 2 when real cameras arrive.

## 7. Architecture

### 7.1 Overview

```
                          ┌─► RECORDING path: every frame, big buffer, never blocked → raw video
camera ─► frame pool ─────┤
(hw timestamp)            └─► LIVE path: newest frame first, no queue → sample pushed at once
                                    │
                                    └─► everything else reads the published sample asynchronously:
                                        data file, UI, traces, calibration, analysis, LSL

OFFLINE path (after a session, or for any video): re-process the recorded video → complete data
```

"No dropped frames" means: **every frame the camera delivers is recorded, and can be tracked
offline.** The live path may skip frames under load. It should rarely need to, and it reports every
skip.

### 7.2 Frame pool

- All frame memory comes from a pool allocated before tracking starts. No memory is allocated per
  frame.
- Frames have reference counts. A frame returns to the pool when its last user releases it. Who
  owns a frame is never ambiguous.
- Frames are **read-only** once captured. Results are separate objects. This allows the same frame
  to be processed again and again with different settings (re-processing a paused frame).
- The pool holds several seconds of frames, so the recording path can absorb disk hiccups.

### 7.3 Paths and threads

| Thread | Job | Priority |
|---|---|---|
| One per camera | Get frames from the SDK into the pool | Highest, pinned to a core (where the OS allows it) |
| Sync | Group the frames of all synchronized cameras that belong to the same moment into a FrameSet (by frame number or timestamp) | High |
| Live processing | Run the pipeline on the newest FrameSet, eyes in parallel, and publish the sample | Highest, pinned to cores |
| Recording | Write raw frames, then samples, events and auxiliary data | High, never blocks the cameras |
| Consumers | UI, traces, calibration, analysis plugins, LSL, remote clients, each with its own queue | Normal (causal analysis plugins feeding live events: high) |

Rules:

- **Synchronized cameras share one frame rate.** The cameras tracked together (eye cameras, a face
  camera) form one synchronized group, ideally on a shared hardware trigger: the sync thread waits
  for a frame from each, and a FrameSet holds one frame per camera. Tracking refuses to start if
  their reported rates differ by more than 1%, rather than throwing away most frames of the faster
  cameras as unmatched. Cameras at other rates (a scene camera, a retina camera) will run **free**:
  outside the group, recorded with their own timestamps and matched to the samples by time through
  the shared clock, like auxiliary sensors, and given to a stage as its latest frame when one asks.
  Until free cameras exist, every camera of a source is in the group.
- **Matching frames into a FrameSet.** Each camera's timestamps are mapped to the host clock (an
  offset and a drift rate, fitted continuously). By default the sync thread matches by **time**: for
  each frame of a leader camera, the other cameras' frames nearest in time, within half a frame
  period. Free-running cameras drift apart by tens of parts per million (at 500 Hz and 50 ppm, a
  whole frame every 40 s or so); when one gains a frame, that frame has no partner and is dropped
  from the live path, counted as unmatched (it is still recorded). This works for realistic rigs:
  fast cameras stamp frames with their own clock (microseconds of error), and cameras without
  timestamps (webcams) are slow enough that arrival-time jitter of a millisecond or two is well
  inside half a period. When the source (or the profile) says the cameras are on a **hardware
  trigger**, frame numbers are trusted instead: exact from the first frame, before the clock fit has
  settled. The timestamps are then a check: frames the numbers pair but whose times differ by more
  than a frame period are reported (a miswired trigger, a camera that missed one). The frames of a
  set without a trigger can be up to half a period apart; each keeps its own timestamp, recorded,
  so analyses that need it (vergence) can interpolate. Today only matching by frame number is
  built (triggered and synthetic cameras); matching by time comes with the first camera pair
  without a trigger.
- **Nothing slow sits on the live path.** The sample is published first. Recording, the UI and
  calibration read it afterwards. On the live thread after the pipeline there are only the live
  listeners (shared memory, the UDP push: microseconds each, never waiting) and hand-offs: a copy
  of the sample into the recorder's queue and the analysis plugins' queue, and into fixed-size
  histories for the UI. Analysis plugins run on their own thread. In real time a full queue drops
  the sample (counted, `analysis_dropped`) instead of making the live thread wait; offline it waits,
  so every sample is analysed.
- **No allocation while running.** Frames come from the pool; every queue and history (ingest,
  sync, live, recording, analysis, traces, latency windows) is a ring allocated when tracking
  starts. Plugins that make images (masks, eye crops) allocate their buffers when the pipeline is
  built.
- **Parallelize within a frame, not across frames.** The live path makes each frame as fast as
  possible (both eyes in parallel) and doesn't put frames back in order.
- **Offline mode** may process several frames at once for throughput, with a single thread that puts
  results back in order and is the only one to hand them on.
- **Operating system tuning:** Windows MMCSS, Linux `SCHED_FIFO` with isolated cores, macOS
  time-constraint threads. The UI redraws at about 60 Hz on other cores.
- **Spinning before sleeping:** while waiting for a frame, the live threads spin for a short time
  (setting `engine.live_spin`, 2 ms by default) before sleeping. Waking a sleeping thread can take
  milliseconds when its core has gone idle; milestone 1 measurements showed 99.9th-percentile latency drop
  from 8.8 ms to under 0.5 ms with spinning. Offline processing doesn't spin, nor do machines with
  fewer than 6 cores, and spin loops yield the core regularly: on Windows CI (4 cores), spinning
  high-priority threads starved the others and stopping hung.

### 7.4 State machine

OpenIris is always in one explicit state. State is never inferred from which objects are null.

```
Idle ─► Starting ─► Tracking ─► Recording
                      │  ▲          │
                      ▼  │          ▼
                   Calibrating   (back to Tracking)
any ─► Stopping ─► Idle            any ─► Error ─► Idle
```

- All transitions happen in one place.
- Each command declares in which states it's allowed (see [14](#14-commands-and-remote-control)).
- Video playback uses the same states, plus play, pause and seek controls (see
  [16](#16-offline-processing)).

### 7.5 No global state

There are no singletons or static mutable state. The core is a library object. Several instances
can run in one process (for example in tests, or batch processing next to a live session). The
exceptions are what belongs to the process: the plugins loaded and the kinds of stage, source,
calibration and analysis they registered, and the log.

## 8. Data model

| Type | Contents |
|---|---|
| **Frame** | Pixels (read-only, from the pool) in a **pixel format** ([8.1](#81-pixels-and-color)), camera ID, **role**, frame number, hardware timestamp, host arrival timestamp, ROI |
| **FrameSet** | The frames that belong to the same moment, plus a **mapping from eyes to regions of those frames** |
| **Sample** | Per-eye measures ([10](#10-measures)), calibrated eye orientation and gaze, head data, status and quality, per-stage timestamps, settings version, derived signals from analysis plugins. Measures come from the pipeline or **directly from the source** (see [22.1](#221-fpgas-and-smart-cameras)). |
| **Event** | A timestamped message from the stimulus program, the UI, a plugin, an analysis plugin (saccade, blink…) or the core (for example a settings edit) |
| **Aux sample** | Data from an auxiliary sensor (IMU, DAQ…) at its own rate, with its own timestamps |

**Every frame says what it is.** Its role is `eye`, `scene` or `other`. Frames of any role can be
recorded. They're processed only if the profile assigns them a pipeline. A scene camera is
therefore just another frame source whose frames are recorded and, later, maybe processed (see
[22.3](#223-head-mounted-and-scene-cameras)).

The eye mapping replaces OpenIris's "one camera = one eye" model. It supports:

- one camera seeing both eyes;
- two cameras, one per eye;
- two cameras on one eye (3D);
- the latency test, where one camera sees two "pupils" on a screen.

### 8.1 Pixels and color

OpenIris 2 handles **color as well as monochrome** cameras: webcams, color machine-vision cameras,
scene cameras, color videos (including for pose tools such as DeepLabCut). Infrared eye cameras,
the common case, stay monochrome and pay nothing for this.

- **Every frame has a pixel format.** At first:
  - **`gray8`:** 8-bit monochrome. The default, and what infrared cameras give.
  - **`yuv420`:** 8-bit color as planar YUV 4:2:0 (I420): a full-resolution **luminance (Y)
    plane** plus two quarter-size color planes (U, V). 1.5 bytes per pixel.
- **Luminance is always there, for free.** Every format has a full-resolution 8-bit luminance
  plane, and that is what a frame's pixels are by default. A stage that works in gray (pupil,
  glints, most eye stages) reads it the same way from any camera, with no conversion and no copy.
- **Color is there when wanted.** A stage that needs color (a neural network trained on color
  images) declares it, reads the color planes, and converts only the region it uses (an eye or a
  face, not the whole frame). On a monochrome camera such a stage either works from luminance or
  the profile is refused when it loads, as the stage declares ([12.3](#123-rules)).
- **Why YUV 4:2:0:** it's what color cameras and webcams deliver (directly, or by decoding MJPEG),
  so it usually costs no conversion; it's half the size of RGB, which matters for recording; its Y
  plane is the gray image; and it's the native input of the standard video codecs (FFV1, H.264),
  so recordings convert to standard files without a color conversion.
- **Sources convert anything else once, on capture,** to a supported format (packed RGB or BGR,
  YUYV, MJPEG). Formats that are worth keeping as they are can be added later without changing
  stages, as long as they offer a luminance plane: **`gray16`** (cameras with more than 8 bits)
  and **`bayer8`** (raw color sensors, converted to color only on demand) are the likely next ones.
  **[open]** whether and when.
- **The pool** sizes frames by format ([7.2](#72-frame-pool)); a color frame is still one block
  from the pool, read-only once captured.
- **Recordings keep the format** ([15.4](#154-video)): a color camera records in color, and the
  sidecar and frame files say which format each camera used. A profile may choose to record a
  color camera in gray to save space.
- **The interface** shows color frames in color.

**As built (2026-11-12):** frames are `gray8` or `yuv420` (`Frame::format()`), and `data()`,
`row()` and `at()` give the luminance in either. A step says it uses color with
`d.uses("color", note, required)`: [`color`](../outputs/color.json) is one of the things sources
hand on, like `image`. When a step of the profile uses it, the engine tells the source at Start
(`FrameSource::set_color`), and the cameras that give color (`CameraInfo::color`: video files and
webcams so far) fill yuv420 frames, converted once from what OpenCV decodes, with U and V from
each 2 × 2 block's mean color (full-range BT.601) and the luminance exactly the gray conversion's;
the pool's frames then hold 1.5 bytes a pixel (`pool.format` in the stats). Without such a step
nothing changes: gray frames, a gray pool, no conversion. A step reads a region as RGB
(`Frame::rgb()`, `EyeImage::rgb()`: each pixel's luminance with its block's color); on a gray
frame it gets the luminance in all three, so a step that can use color reads any camera the same
way. A step that needs color (`required`) refuses, when the profile loads, a source whose cameras
give only luminance. `iris.sam` is the first to use it. Not yet: recording color (recordings keep
the luminance), showing it in the interface, color from cameras added by plugins, from recordings
or from the sample videos.

## 9. Coordinate conventions

There's no universal standard for coordinate systems: software disagrees on handedness, on which
axis points up, and even on the order of quaternion components. OpenIris 2 picks the conventions of
its field, uses them everywhere, states them in every recording's sidecar, and offers converters
for other conventions. Some users will prefer other conventions. The converters are for them.

### 9.1 Image coordinates (raw data)

The OpenCV convention:

- **Units:** pixels, with sub-pixel precision.
- **Origin:** the top-left corner of the image. **x to the right, y down.**
- **Pixel centers at integer coordinates:** (0, 0) is the center of the top-left pixel.
- **Always full-sensor coordinates,** never relative to an ROI. The ROI itself is saved per frame.
- **Per camera:** raw data always names the camera it came from.
- **Angles** in the image are measured from +x toward +y, which is clockwise as the image is shown
  on screen.

### 9.2 3D frames (calibrated data)

**Right-handed, x forward, y to the subject's left, z up:** the head-fixed frame of 3D oculomotor
research (Haslwanter 1995), shared with robotics (ROS).

| Frame | Axes | Units | Where it appears |
|---|---|---|---|
| **Camera** | OpenCV: x right, y down, z forward (out of the lens) | mm | Only in calibration files (intrinsics, extrinsics) |
| **Head** | x forward, y left, z up. Origin between the eyes. | mm | All calibrated eye data, **including gaze vectors** |
| **World/rig** | Same axes as the head at its reference position | mm | Head position and orientation |
| **Screen** | Origin at screen center, x right, y up | mm, and pixels (origin top-left) | Gaze on the screen. No degrees: the head frame's angles are the degrees ([PLUGINS-SPEC 8.12](PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head-draft)). |

### 9.3 Rotations

- **Quaternions** are the primary representation of eye and head orientation: **(w, x, y, z)**,
  **w first**, in the named frame. They're unambiguous and have no gimbal lock.
- **Euler angles** in degrees are provided as well, because they're what labs analyze: **Fick by
  default** (sequence `ZYX`: horizontal, vertical, torsion), or another sequence chosen by the
  profile (Helmholtz `YZX`…), stated in the sidecar. Each angle is named by the axis it rotates
  about (z, y, x), never by its place in the order. **Positive = rightward, upward and clockwise,
  from the subject's point of view.** See [outputs/README.md](../outputs/README.md#euler-angles).
- **Gaze direction** is a unit vector in the head frame. There's no separate "up" vector: it follows
  from the quaternion.
- **Transforms** between frames are 4×4 matrices in calibration files, named by direction, for
  example `camera_left_to_head` and `head_to_world`.
- **Sign trap, documented explicitly:** the friendly Fick signs don't all match the right-hand rule
  in the head frame. A right-handed rotation about z (up) moves the gaze to the subject's **left**.
  The sidecar states both conventions.

### 9.4 Converters

The client and reader libraries convert to common other conventions, for example `to_unity()`
(left-handed, y up), `to_opengl()` (right-handed, y up), and screen coordinates for PsychoPy and
Psychtoolbox.

## 10. Measures

Measures are the contract between plugins. Raw measures are in image coordinates
([9.1](#91-image-coordinates-raw-data)). Calibrated ones are in the head frame
([9.2](#92-3d-frames-calibrated-data)).

### 10.1 Core measures

| Measure | Per frame | Fixed (in the eye model) |
|---|---|---|
| `pupil.approx` | Center (approximate), used by later steps | — |
| `pupil` | Area centroid, area, equivalent diameter, radial shape ([10.2](#102-pupil)) | — |
| `glints` | Position, size, labels ([10.3](#103-glints)) | — |
| `eyelids` | Upper and lower lid position, eye opening ([10.5](#105-eyelids)) | — |
| `mask` | The region of the eye where tracking applies (an intermediate result, not recorded by default) | — |
| `iris` | Center, ellipse ([10.4](#104-iris)) | Radius in mm |
| `torsion` | Raw angle in the image ([10.6](#106-torsion)) | Reference image |

Each measure also has a **status** and a **quality** ([10.7](#107-status-and-quality)).

**Only core measures can be required** by other plugins. Plugins can add outputs (they become
extension columns, see [15.3](#153-data-files)), but nothing can depend on a plugin's private
output.

### 10.2 Pupil

The pupil isn't assumed to be an ellipse. Eyelids cut it off, glints overlap its edge, the cornea
distorts it, and in patients it can be irregular. So:

- **Position:** the **area centroid** of the pupil region, defined for any shape.
- **Size:** the **area** (px²) and the **equivalent diameter** (the diameter of a circle with the
  same area), in px raw and in mm when calibrated.
- **Shape: a radial function.** The radius r(θ) at **N equally spaced angles** (default **32**,
  configurable), in px.
  - The origin is the area centroid. θ follows the image convention (from +x toward +y).
  - **NaN where the edge wasn't seen** (hidden by an eyelid or a glint, or outside the image). The
    data says what was seen and what wasn't.
  - The radii themselves are stored, not a fitted model. Reader libraries compute Fourier
    harmonics on demand: harmonic 0 is the mean radius, harmonic 1 is about 0 when the origin is
    the centroid (a quality check), and harmonic 2 gives ellipticity and orientation.
  - An **ellipse can be derived** from the shape, for legacy analyses or eye models that assume a
    circular pupil.
  - Shapes are stored in their own file ([15.1](#151-session-folder)), only when the profile asks
    for them.

### 10.3 Glints

"Glint" replaces OpenIris's "CR" (corneal reflection): not every bright reflection comes from the
cornea's front surface (P4 doesn't).

- A glint has a **position** (x, y) and a **size**.
- It has two optional **labels**:
  - **`source`:** which illuminator (LED) produced it;
  - **`purkinje`:** which Purkinje image it is (P1, P2, P3 or P4).
- A glint is identified by **both labels together**: with several LEDs there can be several P1s
  and several P4s, each a distinct glint.
- A stage that doesn't know which spot is which leaves the labels empty.

### 10.4 Iris

The iris is essentially a rigid, flat circle: it doesn't dilate and its shape doesn't change. Seen
at an angle, its image really is an ellipse, so an ellipse is the right model here.

- **Per frame:** the center, and the ellipse's axes and angle as seen in the image (they change with
  gaze direction).
- **Fixed:** the true radius in mm, in the eye model, estimated during calibration.
- Hidden parts: the fit uses only the visible part of the edge, and the quality says how much of it
  was visible.

Ellipse axes are **full lengths**, not half-axes, stated explicitly since libraries disagree.

### 10.5 Eyelids

- **Core:** the upper and lower lid positions (y, in px) at the column of the pupil's center, and the
  **eye opening** (px raw, mm calibrated).
- **Optional extensions**, for stages that compute them:
  - a **lid profile:** the lid's y position at M fixed columns relative to the pupil center, NaN
    where not seen;
  - **landmarks:** the eye corners (inner and outer canthus) and the highest and lowest points of
    the lids.

**[open]** Which optional eyelid representation, if any, becomes standard.

### 10.6 Torsion

- **Raw:** the rotation of the iris pattern relative to the reference image, in degrees, **in image
  coordinates** (positive = clockwise as displayed). The camera may be mirrored, so raw values
  follow the image.
- **Calibrated:** part of the eye's orientation (the quaternion) and the Fick T angle, with the
  subject's-view sign (positive = clockwise for the subject).

### 10.7 Status and quality

- **Status per eye and per measure**, from a fixed list: `good`, `no_pupil`, `blink`,
  `out_of_roi`, `skipped` (a stage running at a lower rate), and a few more.
- **Quality** from 0 to 1, when the stage can estimate it.
- A frame can have a good pupil and a failed torsion.

## 11. Pipelines

### 11.1 Steps

A profile's pipeline is **steps**: each a plugin in use, with its own ID
([PLUGINS-SPEC 18](PLUGINS-SPEC.md#18-steps-and-connections-not-slots)).

```
frame-set steps → eye steps, for each eye → calibrations → analysis
                  (for example: pupil (approx) → glints → pupil (refined) → P4)
```

- **Four lists, run in that order every frame,** with any number of steps in each.
- **Each input is connected to one step that produces an output with its ID** (the pupil center
  from a pupil center), saved in the profile; by default the first step in the profile that
  produces it.
- **Several steps may produce the same output** (the blob finder's glints for the eye model, P1
  for DPI), and a frame-set or eye plugin can be used twice (`glints.blob-2`).
- **The order follows from the connections:** in each list a step runs after the steps it reads,
  otherwise in the profile's order. Loops are refused.
- A refined measure is a different measure from the approximate one (`pupil.approx` vs. `pupil`).
  Nothing is overwritten.

### 11.2 Sharing work

- Each measure is computed once per frame and every later step can read it.
- Intermediate images (thresholded, downsampled, the mask) are computed when a step first asks for
  them, then cached for the rest of the frame.
- Steps read the same read-only frame through ROI views, without copies.

### 11.3 Rates and state

- **Each step can have its own rate**, for example torsion every 5th frame live and every frame
  offline.
- On the live path, each eye's frames go through in order, so a step can keep state across frames
  (for example eyelid filtering).
- **Draft:** steps that declare how much past and future they read, and streams at their own
  rates beside the samples ([PLUGINS-SPEC 23](PLUGINS-SPEC.md#23-time-streams-and-steps-that-read-over-time-draft)).

### 11.4 Overlays and timing

- Each step draws its own overlay (pupil contour, glints, iris ellipse, P4…). Nothing outside a step
  needs to know its settings.
- The core times every step automatically, and the times are saved with each recording.

## 12. Plugins

The plugin contracts are detailed in [PLUGINS-SPEC.md](PLUGINS-SPEC.md), which also lists where it
changes sections 10 to 12.

### 12.1 Types

| Type | Provides | Requires |
|---|---|---|
| **Frame source** | Cameras, the eye mapping, **capabilities**, and outputs of its own its hardware measures with each frame ([PLUGINS-SPEC 9.1](PLUGINS-SPEC.md#91-a-sources-own-outputs)) | — |
| **Pipeline stage** | Measures, as a step of the pipeline | Measures from the steps its inputs are connected to, sometimes capabilities |
| **Calibration** | Eye model, gaze mapping | Measures, sometimes capabilities |
| **Auxiliary sensor** | Timestamped streams (head orientation, triggers…). Draft: a source of its own ([PLUGINS-SPEC 9.2](PLUGINS-SPEC.md#92-sensors-are-sources-draft)) | — |
| **Analysis** | Events and derived signals ([12.5](#125-analysis-plugins)) | Samples |

### 12.2 Capabilities

A short, fixed list:

- **seekable** (video files)
- **movable ROI**
- **exposure control**
- **hardware timestamps**
- **illuminator geometry** known (needed by DPI or a 3D eye model)
- **stimulus channel** connected (needed by remote-driven calibration)

A source that measures something itself says so by declaring those outputs, not by a capability
([22.1](#221-fpgas-and-smart-cameras), [PLUGINS-SPEC 9.1](PLUGINS-SPEC.md#91-a-sources-own-outputs)).

### 12.3 Rules

- **Requirements name measures or capabilities, never another plugin.** Torsion requires an iris,
  not a particular pipeline.
- Requirements are checked when a profile loads, with a clear message (for example *"Torsion needs
  `iris`: add an iris stage"*).
- The UI offers only options that fit, and shows why the others don't.
- The remote API applies the same check.

### 12.4 Building and loading

- **A small core, plugins as modules.** The core keeps the engine, the basic sources (synthetic
  eyes, video files, webcams, recordings), the infrared pupil and glint stages and the basic
  calibrations, so a plain build still tracks. Everything else (webcam face tracking, learned
  models, camera SDKs, analysis) is a plugin in its own folder of `plugins/`, built as a module
  that every program loads when it starts ([PLUGINS-SPEC 17](PLUGINS-SPEC.md#17-loading-plugins)).
- **Or built in,** with one build switch, for tests and packages that want one file. A plugin
  registers its pieces with one function either way.
- **A module must be built for this core,** with the same compiler; otherwise it's refused with a
  message saying why. A missing plugin never stops the program: what needs it says so.
- Plugins with a dependency are **optional build switches**, so people without an SDK can still
  build.
- Each plugin can declare commands and its own UI panel.

### 12.5 Analysis plugins

Analysis plugins work on **samples, not images**. They produce:

- **events:** saccade start and end, fixations, blinks, microsaccades…
- **derived signals:** velocity, filtered position, vergence…

Rules:

- Each plugin declares whether it's **causal** (uses only past samples, so it can run live) or
  **needs future samples** (offline only).
- **Live events are pushed immediately** through the same channels as samples. Online saccade
  detection is then available to stimulus programs, for saccade-contingent experiments.
- Events go to the events file, derived signals to extension columns. The sidecar names the plugin,
  its version and its settings.
- Analysis plugins can be **re-run offline** on any recording, with different settings, without
  re-tracking.
- **Outputs are a special case:** a plugin that consumes samples and sends them somewhere (a custom
  UDP format, a device) is an analysis plugin that produces no events.
- OpenIris 2 ships simple built-in examples: velocity-threshold saccade detection and blink
  detection.

## 13. Profiles and settings

### 13.1 Profiles

Profiles are the unit users choose: the frame source, the pipeline's steps, the calibration, the
analysis plugins and all their settings.

- **Built-in profiles** ship with OpenIris 2, are read-only, and are tested in CI. In milestone 1: synthetic
  eyes and sample videos. Later, for example: desktop binocular pupil-glint at 500 Hz, head-mounted
  with torsion and IMU, DPI, latency test.
- **User profiles** start as a copy of a built-in profile. Updates improve the built-in profiles
  without changing anyone's copy.
- A frame source can name its default profile.
- Profiles are checked when they load (see [12.3](#123-rules)).

### 13.2 Layers

```
defaults → built-in profile → user profile → rig → session changes
```

- **Rig** settings belong to the machine: camera serial numbers, geometry, illuminator positions.
  One profile works on every rig of the same type.
- **Session** changes come from the UI or remote commands while running.
- Each value shows which layer it came from.

### 13.3 Declared settings

Each setting is declared once, with:

- type, default, range or allowed values, units, help text;
- **static** (needs a restart of tracking) or **dynamic** (applies live);
- an optional check that can reject a value with a message.

Each setting has one path (for example `pipeline.pupil.threshold`) used by the UI, profiles, the
remote API and the logs. The UI builds its forms from the declarations. Profiles are saved as JSON,
with a schema version. Until OpenIris 2 is in use, a renamed setting has no old name and nothing
converts older profiles.

### 13.4 Applying and logging changes

- Processing reads a **read-only snapshot** of the settings at the start of each frame. A change
  becomes a new snapshot at the next frame boundary: no locks, no half-applied changes.
- Every sample carries the settings version that produced it.
- **Edits are logged, not individual values.** While a slider is dragged, each value applies live,
  but only *edit started* and *edit finished = value* are logged as events. Analysis can then
  exclude the data recorded while a setting was changing.
- Edits are logged only while recording. Remote changes are always logged. Profiles are saved once
  at the end of an edit.

## 14. Commands and remote control

### 14.1 One command registry

Every action is a command declared once:

- name, typed parameters, result, help text;
- **the states in which it's allowed**;
- whether it finishes immediately or runs long (calibration, processing a video), sending progress
  and completion notifications.

Every front end dispatches through the registry: UI buttons, keyboard shortcuts, remote clients.
Plugins register their own commands (move camera, LED on). Settings are commands too
(`settings.get`, `settings.set`). Every command is logged with a timestamp, except queries, which
change nothing (`pipeline.list`, `status`…), so an interface can ask for them every frame
([ENGINE-SPEC 6.1](ENGINE-SPEC.md#61-what-the-app-sees)).

### 14.2 Protocols

| Channel | Use |
|---|---|
| **JSON-RPC 2.0** over TCP (one message per line) and WebSocket | Commands, replies, and notifications pushed from the server (state changes, settings changes, errors) |
| **Shared memory** | Live samples on the same computer: a named ring of fixed 80-byte records, written by the live thread; readers check a counter before and after copying, so they never block the writer or accept a torn record. Python and C readers. Microseconds of latency. |
| **UDP push** | Live samples and events over the network, one packet per sample |
| **LSL** | Logging and sync with other devices. Not for gaze-contingent control. A separate program, `openiris2-lsl`, reads the shared-memory channel and publishes it: liblsl bundles its own copy of the networking library, and the two copies crashed in one program. |
| **Legacy adapter** | Translates OpenIris's text protocol (`STARTRECORDING`…) so existing scripts keep working |

The stimulus program sometimes runs on the same computer as OpenIris 2 and sometimes on another
one. The client libraries (MATLAB, Python, C) therefore hide the channel: the program connects to
an address, and the library uses shared memory if OpenIris 2 is on the same computer, and UDP if
not. Experiment code is the same in both cases.

The network is rarely the bottleneck: UDP over a direct cable adds about 0.1–0.3 ms, while the
camera and the display take several ms each. The docs recommend two computers on a direct cable
when the stimulus is heavy (so rendering doesn't compete with tracking), and one computer when it's
light.

## 15. Recordings

### 15.1 Session folder

```
session01/
  session01_samples.tsv       one row per frame: core columns + extension columns
  session01_samples.json      sidecar: columns, units, conventions, stages and versions, settings
  session01_events.tsv        messages, commands, settings edits, analysis events
  session01_frames.tsv        timing per frame: hardware timestamp, arrival, drops
  session01_shapes.bin        pupil radial shapes (and optional lid profiles), when enabled
  session01_imu.tsv           auxiliary sensors at their own rate (one file per sensor)
  calibrations/               every calibration procedure run during the recording: a copy of its
                              file, with the frames it used (PLUGINS-SPEC 8.7)
  session01_left.mkv          raw video, one file per camera
  session01_right.mkv
```

**[open]** The format of the shapes file (a simple documented binary layout, or Parquet).

### 15.2 Frame accounting

For every frame number, the session records whether it was delivered by the camera, recorded, and
tracked live. Losses at the camera or USB level are reported separately, because no software can
recover them.

### 15.3 Data files

- **TSV** (tab-separated text) with a **JSON sidecar** describing every column. Text can be appended
  while recording, so a crash doesn't lose data. MATLAB and Python read it directly.
- **Core columns** are always present, NaN if not measured:
  - **frame and timing:** frame number, hardware timestamp, host time;
  - **per eye:** status and quality; pupil centroid, area and equivalent diameter; glints
    (numbered: `left_glint1_x`, `left_glint1_y`, `left_glint1_size`…); iris center; eyelid
    positions and eye opening; raw torsion;
  - **calibrated, per eye:** orientation quaternion, Fick angles H, V, T, gaze vector, gaze on the
    screen;
  - **head**, when a head sensor or head tracking is present.
- **Glint labels:** in the sidecar when they're fixed for the session (glint1 = LED 1, P1), as
  columns (`left_glint1_source`, `left_glint1_purkinje`) when they can change per frame.
- **Extension columns** are declared by stages and analysis plugins, with the plugin as a prefix
  (`dpi.p4_x`). The sidecar gives units, description, and the plugin and version that produced each
  column. They replace OpenIris's general `Int0–7` and `Double0–7` columns.
- **Auxiliary sensors** (IMU…) go to their own files at their own rates, not into the samples.
- Columns are fixed for the whole session.
- **Several producers:** when several steps produce the same output, the first in the order they
  run keeps the plain names; the others' columns end in their step
  (`left_glints_1_position_x__glints_blob_2`,
  [PLUGINS-SPEC 18.8](PLUGINS-SPEC.md#188-files-names-and-commands)).
- **Raw measures are always saved.** Calibrated columns come from the calibration in effect, so a
  session can be re-calibrated offline without re-tracking.
- Follows the **BIDS** conventions (column names, sidecar fields) where they exist, so files are
  BIDS-ready. An optional export arranges sessions into a BIDS study layout. *(To do: check the
  current version of the BIDS eye-tracking specification.)*
- Small reader libraries for MATLAB and Python load a session as a table with units.
- Optional export to Parquet or HDF5 at the end of a session.

### 15.4 Video

- **Record fast, compress later.** During recording, write something cheap enough to never fall
  behind: raw frames, or fast lossless compression per frame (LZ4/zstd). Convert to **FFV1 in
  MKV** (lossless, standard, seekable) after the session or in the background.
- Optional lossy H.264/HEVC (GPU encoding) for long sessions.
- `frames.tsv` holds the frame number and timestamps of every frame. They're never inferred from a
  frame's position in the video.
- **In milestone 1,** raw frames go to an OpenIris frame file (`.oivid`, one per camera): each frame
  compressed on its own with zstd, with its frame number and timestamps. It's lossless, keeps up at
  1000 Hz on one core, can be read from any frame, and survives a crash up to the last complete
  frame. Its layout is documented in [docs/file-formats.md](../file-formats.md).
- **Standard videos** (done 2026-11-09): `openiris2-convert` writes FFV1/MKV and H.264/MP4 from the
  `.oivid` files (and `.oivid` back from them), and `recording.video_format` records straight to
  either. Both run the ffmpeg program rather than linking its libraries: nothing to build or ship,
  and any ffmpeg build works. A video's frame i is its camera's i-th row in `frames.tsv`. MP4
  because MATLAB on macOS and QuickTime can't read FFV1.
- **Frames are recorded in their pixel format** ([8.1](#81-pixels-and-color)): `gray8` as one
  plane, `yuv420` as its three planes, which map directly to the codecs' `gray` and `yuv420p`.

### 15.5 Checks and warnings

- **Before recording:** disk write speed, USB bandwidth, camera buffer count. Warn before the
  session, not after.
- **During recording:** buffer fill levels always visible, and an alarm if the recording backlog
  grows.

## 16. Offline processing

Files can stand in for the cameras, and be run in two ways (decided with the user, 2026-11-09):

| | **Playback** | **Reprocessing** |
|---|---|---|
| How it runs | At the file's rate (or as fast as possible); play, pause, scroll back and forth, step | From start to end, as fast as the machine allows, every frame once: no scrolling, no skipping |
| What for | Looking, and tuning settings on a hard frame | The data: a complete new session |
| What it writes | Only when recording is started, and then everything ([16.4](#164-playback)) | Always a new session folder ([16.5](#165-reprocessing)) |

What stands in for the cameras is either **videos**, one per camera ([16.1](#161-videos-replace-cameras)),
or **an OpenIris recording** ([16.2](#162-replaying-a-recording)). Both run only on the engine's
computer ([16.6](#166-local-only)).

### 16.1 Videos replace cameras

- **One video per camera** of the setup (the profile's source), in camera order. Any other number
  is refused with a message naming the cameras ("this setup has 2 cameras: camera 0 sees the left
  eye, camera 1 the right eye. Choose 2 videos, one per camera, in that order").
- They're **processed as if live**, with the profile in use: its stages and settings, what each
  camera sees, the eye regions, the calibration models in effect.
- **The profile isn't changed.** Its source stays the cameras; closing the videos brings them back.
  Settings tuned on the videos stay, to be saved in the profile like any change.
- **Timing:** a video has no timestamps. Frame numbers count the frames; times come from the
  file's frame rate.
- **The setup's other sensors** (an IMU, a DAQ, a head tracker) are optional: without them their
  outputs are missing, as if unplugged. **[open]** Taking them from a recording, played with the
  videos.
- The eye regions are read in the video's own coordinates: a video of a camera's ROI starts at the
  ROI's corner, so regions set on the whole sensor may need setting again.
- Loading a profile whose source has another number of cameras is refused while videos are open:
  close them first.

### 16.2 Replaying a recording

**The recording describes the source; a profile describes the processing.**

- **From the recording, always:** the raw frames of each camera, with their frame numbers and
  timestamps; what each camera saw; the eye regions; the events; the calibration models in effect
  at each moment; and (later) its other streams, such as auxiliary sensors.
- **From a profile, chosen:** the stages and their settings, the analysis and calibration plugins,
  the record list. By default the **profile in use**; another can be loaded while the recording is
  open. **As recorded** is offered as one more profile while a recording is open: the stages,
  plugins and settings the session was recorded with, from its sidecar. Replaying a session
  exactly as it was is choosing it. It has the settings as they were when recording started;
  changes made during the session are in its events, replayed as events but not applied
  **[open]**.
- While a recording is open, the profile's camera views, eye regions and models are set aside,
  and come back when it closes. Other settings changed meanwhile are the profile's and stay.

**Calibration.** The recording's models are used, as they were (decided with the user,
2026-11-09: the recording may not hold the targets needed to fit again).

- The models in effect when recording started, then each fit made during the session, from the
  frame after the one it was fitted on. A recording logs each model fitted or reset as an event
  (type `model`, the model in its data), so it knows every model it used.
- **Compatibility, by output IDs** like the plugin check (PLUGINS-SPEC 5): the calibrated data
  the recording's calibration made must come from that calibration. A calibration plugin of the
  processing profile that wasn't in the recording, and makes an output that one of the recording's
  calibration plugins (one that fitted models) made, can't run: tracking won't start, and the
  problem names what would work ("gaze.pupil makes oi/gaze/…, which this recording's calibration
  made (oi/model/eye, by gaze.eye_model): use gaze.eye_model, or take gaze.pupil out to reprocess
  without it").
- **Other stages may change** (another pupil stage): the calibration reads the same outputs, by ID,
  and runs. The new session's sidecar notes that the models were fitted on measures from other
  stages, so calibrated data may be biased.
- A recording without models gives what live tracking gives without a calibration: defaults, or
  no calibrated data.
- No calibration procedures while a file plays: a recorded subject can't look at targets.
  **[open]** Fitting again from a recorded procedure, where the recording holds its targets and
  timing. **Built ([16.9](#169-reprocessing-what-plays-from-the-playback-bar-draft)):** one target
  any time, on the next frame; the reference tracker over the whole file. **Draft:** N targets on a
  file that gives its targets.

**Outputs.** The new session has the columns of what the processing profile makes and records,
nothing else. Outputs the recording had that the new stages don't make aren't copied (they're
still in the original session); new outputs get columns as usual. The sidecar lists both
differences. Measures that came from the source itself ([22.1](#221-fpgas-and-smart-cameras)) can't
be made again from video: the recording gives them back, from its samples file by frame number, as
the step `source` ([PLUGINS-SPEC 9.1](PLUGINS-SPEC.md#91-a-sources-own-outputs)); a frame the
live path skipped while recording has no row, and gives *not measured*.

**Views from a face stage.** A recording keeps what each camera sent, and what each camera saw.
The eye views of a camera that saw the face come from the processing profile's face stage, run
again on the recorded frames; a profile without one can't find the eyes, and the plugin check
says so.

**Events.** The recording's messages (from the stimulus program, the interface, commands,
settings edits, calibration) are replayed at their frames: shown as the file plays, and written to
a new session with their original times and frame numbers. Events plugins found (saccades,
blinks) aren't: the processing profile's analysis plugins find them again.

### 16.3 What any file does

- A video or a recording is a **seekable** frame source: play, pause, seek, step.
- A video or a recording is processed as it was live: what the source delivered (after its flips,
  eye split, post-processing) is what was recorded, and is what's replayed.
- A recording plays from its `.oivid` frame files. One recorded as `.mkv` or `.mp4`
  ([15.4](#154-video)) plays after `openiris2-convert --to oivid`; the message says so.
- A jump (a seek, a step other than one frame on, a file starting again) resets the stages that
  keep state, and the sample says so.

### 16.4 Playback

- At the file's frame rate, or as fast as possible; looping or not. A file that played to its end
  starts again from the beginning when tracking starts again.
- **While paused, the current frame is processed again and again** (about 30 times a second), so
  a changed setting shows at once: tune a pipeline on a hard frame. The frame is read again from
  the file each time (decompressing an `.oivid` frame is fast); a cache can come if a codec needs
  one.
- **Recording during playback records everything** (decided with the user, 2026-11-09): every
  processed sample, the repeats of a paused frame included. Each row has its position in the file
  (`source_position`) and the settings version that made it, so analysis can tell the repeats
  apart. The sidecar says what was played (`derived_from`).
- Frame numbers during playback count the frames delivered (they must keep going up for the frame
  sets to be matched); the position in the file links each sample to the recorded frame.

### 16.5 Reprocessing

- Runs the file **from start to end**, as fast as the machine allows. Reading waits for
  processing, so **no frame is skipped**, and nothing scrolls it: pause, seek and step are refused
  until it stops.
- **Always into a new session folder,** never overwriting: in the recordings folder, named as any
  recording (default name `reprocessed`), without raw video (it's in the original). The sidecar's
  `derived_from` says what was reprocessed (the folder, the session, the build that recorded it,
  or the videos), with which profile, and what differs (outputs, stages before the calibration).
- **A recording's timing is kept:** each sample has the recorded frame number, camera timestamp and
  host time, so the new samples line up with the original events and with other data recorded at
  the time. Events the analysis plugins find again are dated on that clock too (decided when the
  sample they were found on arrived); the reprocessing's own messages (started, stopped) are on the
  engine's clock. The live path's latency isn't measured.
- Every recorded frame set is tracked once, so a reprocessed session is complete even where the
  live path skipped frames when it was recorded. Analysis plugins see every sample.
- From the interface, the command `processing.run`, or `openiris2-process` (one session or video
  at a time). When processing fails (a step throws, the engine goes to its error state),
  `openiris2-process` prints the error and exits with status 1; the new session's folder stays,
  its events saying why, with the samples it got (often none).
- **[later]** Analysis plugins run again on recorded samples without tracking again; batches of
  folders.

### 16.6 Local only

Playback and reprocessing run only on the engine's computer (decided with the user, 2026-11-09):
they read its files, and following a video's frames from another computer isn't worth it. The
remote API doesn't list their commands, and refuses them with a message saying they run only on
the engine's computer ([ENGINE-SPEC 7.3](ENGINE-SPEC.md#73-files-and-paths)). `openiris2-process`
runs its own engine, so it isn't remote.

### 16.7 Commands

| Command | Does | Allowed |
|---|---|---|
| `playback.videos {files}` | Videos replace the cameras, one per camera ([16.1](#161-videos-replace-cameras)). | Idle |
| `playback.open {path, as_recorded}` | Opens a recording as the source: an OpenIris session's folder ([16.2](#162-replaying-a-recording)), or another program's a plugin reads ([16.8](#168-files-a-plugin-reads-draft)); with `as_recorded` (OpenIris recordings), also loads the profile *As recorded*. | Idle |
| `playback.close` | Back to the profile's cameras: its camera views, eye regions and models | Idle |
| `playback.play`, `.pause`, `.seek {position}`, `.step {frames}` | Playback controls ([16.4](#164-playback)) | Tracking, Recording; not while reprocessing |
| `processing.run {path} or {files}, name, as_recorded` | Reprocesses into a new session ([16.5](#165-reprocessing)); returns its folder at once, `finished` in the status says when it's done. While a file plays, stops it and reprocesses it with what's in effect ([16.9](#169-reprocessing-what-plays-from-the-playback-bar-draft)) | Idle, Tracking a file |
| `profile.load {"name": "As recorded"}` | The recording's own stages, plugins and settings | Idle, a recording open |

All are local only. The status says what is open: `playback` (`kind` videos, recording or a file
reader's name such as `omlab`, the files or folder, the session, its `title`, `reprocessing`), with `seekable`, `paused`, `position` and
`frame_count` for the playback bar.

- In milestone 1, **sample videos played in a loop** serve as a stand-in for live cameras. They're
  a source of their own (not seekable, frames numbered like a camera's), chosen and recorded like
  cameras, not playback.

### 16.8 Files a plugin reads (draft)

**Status:** draft, 2026-11-11, for OMLab Mobile's recordings ([OMLAB-SPEC](OMLAB-SPEC.md)); the PI
agreed to it the same day. **Built the same day**, with the `omlab` plugin; "As built" below.

- **A plugin may add a kind of file that plays in place of the cameras,** as videos and recordings
  do: a recording another program made. It registers a reader: a name (`omlab`), a title ("OMLab
  Mobile recording"), whether a folder or file is one of its own, and a seekable source made from
  it: its frames and their times, what each camera saw, its own outputs
  ([PLUGINS-SPEC 9.1](PLUGINS-SPEC.md#91-a-sources-own-outputs)) and its messages, replayed as
  events at their frames.
- **Like a recording, it describes the source,** and a profile the processing (16.2). It has no
  calibration models of its own: those in effect are the profile's, as with videos.
- **One command opens any file but videos:** `playback.open {path, as_recorded}`. The engine asks
  each reader, its own recordings' first; a path none knows is refused, naming the kinds it knows.
  It replaces `playback.recording` (no second name kept). Videos stay `playback.videos`: one per
  camera.
- **The rest is as for any file:** playback, reprocessing into a new session with the file's own
  timing, local only. The status's `playback.kind` is the reader's name; the sidecar's
  `derived_from` names it and the path.

**As built:** `FileReaderRegistry` (playback.hpp): a plugin registers a `FileReaderInfo` (name,
title, `recognizes`, `read` giving a `RecordedSession` with `replays_models` false, `open` giving the
seekable source); it's taken out with its plugin (PLUGINS-SPEC 21). `Tracker::open_file` opens an
OpenIris session (`is_recorded_session`: a `<name>_samples.json`) as before, else the first reader
that recognizes the path; what its cameras see is the source's, the profile's eye regions are set
aside, its models stay. `processing.run {path}` reprocesses with the file's own frame numbers and
times (`recorded_timing`); *As recorded* is offered only for OpenIris recordings, and
`playback.open` with `as_recorded` on another file is refused. The status and `playback` carry the
reader's `title`; the app names the file by it ("The OMLab Mobile recording … in place of the
cameras"). `bgr_to_gray` (video_source.hpp) gives plugins the core's gray conversion.

### 16.9 Reprocessing what plays, from the playback bar (draft)

**Status:** draft, 2026-11-11; the PI agreed to it the same day. **Built the same night,** one target
as the PI then asked ("do the single target any time and not show the target when video is playing,
instead just capture the next sample"): "As built" at the end.

**The workflow (the PI):** play a file to adjust the settings; while it's paused, perhaps
calibrate on one target; then reprocess the whole file with those settings and that calibration,
from one button, there.

- **Reprocess on the playback bar,** at its right end, while the file plays or is paused (not while
  recording: stop recording first). One click: tracking stops, and the whole file is reprocessed
  from its first frame into a new session (16.5), with the settings in effect and the calibration
  in effect now. The bar becomes the progress bar. When it's done, the file is open again, paused
  where it was (question 3).
- **The calibration in effect now, for the whole file** (question 1). Models fitted or shifted
  while the file played apply from the first frame.
  - Videos and files a plugin reads: nothing new, their models are the ones in effect.
  - A recording: as recorded (16.2), unless a model was fitted or shifted on it during this
    playback; then the models in effect now apply to every frame, the recording's own changes
    aren't applied, and the new session's sidecar says so.
- **Procedures on a file** (this replaces 16.2's "no calibration procedures while a file plays";
  as built, one target runs any time, below):
  - *Calibrate, 1 target* runs **on a paused frame**: "in this frame the subject looks at the
    target". The target is the center, or where the file says its target is (`oi/target`,
    [OMLAB-SPEC 4](OMLAB-SPEC.md#4-the-apps-data-with-each-frame)) (question 2). The paused frame
    is processed again and again, so the procedure collects as it does live. While the file plays
    it's refused: the subject isn't holding still on the target.
  - *Calibrate, N targets* runs only on a file that gives its targets (`oi/target`: OMLab Mobile's
    demos): no target is shown; it collects while the file plays, at each target the file had,
    from when it appeared plus the settle time, and fits when the targets end or it's stopped.
    Elsewhere it's greyed: "This file has no targets: pause on a frame where the subject looks at
    the center, and calibrate on one target."
  - A calibration taught by another tracker (`oi/gaze/reference`: ARKit's gaze in OMLab Mobile's
    recordings) runs through the whole file, as fast as possible, writing nothing
    ([OMLAB-SPEC 5.1](OMLAB-SPEC.md#51-arkit-as-the-teacher)).
- **The command:** `processing.run` is also allowed while a file plays (it stops tracking first;
  refused while recording), with `"calibration": "now"` (the models in effect, for every frame) or
  `"as recorded"` (16.2). The playback bar sends `"now"`.

**Questions**

1. **The calibration for the whole file:** the one in effect now, from the first frame (draft), and
   for a recording only when it was calibrated on during this playback, its own changes then left
   out?
2. **One target on a paused frame:** the center only; the center or the file's target (draft); or a
   position typed in?
3. **When it's done:** the file open again, paused where it was (draft), or the new session opened
   to look at?
4. **One click (draft), or a small box first** with the new session's name?

**As built (2026-11-11)**

- **One target on a file runs any time, playing or paused; no target is shown;** the next frame
  processed is the subject looking at the center (the PI). The fits take at least three frames
  against noise live: the one chosen counts three times, so the fit is that frame's; the result
  says one frame. Procedures with more targets are refused on a file. The app never opens the
  target window over a file, and Calibrate says so in amber.
- **The calibration for the whole file** (question 1, the draft's answer): once a model is fitted on
  the file (one target, or the reference tracker, [OMLAB-SPEC 5.1](OMLAB-SPEC.md#51-arkit-as-the-teacher)),
  a recording's own models stop being replayed, at jumps and when reprocessing, until another file
  opens or it closes (`calibrated_on_file_`); an event says so; the new session's `derived_from`
  has `calibration` ("fitted on this file while it played"). Videos and files a plugin reads have
  no models of their own: nothing changes for them.
- **Reprocess on the playback bar,** at its right end, greyed while recording. `processing.run` is
  allowed while a file plays (not recording): it stops tracking and reprocesses the file from its
  first frame with the settings and models in effect. When it's done, the app opens the file again,
  paused where it was (question 3, the draft's answer).
- **Every Reprocess asks first** (question 4, answered by the PI: "there should be a dialog warning
  and asking if you want to continue"): a dialog says what will happen (every frame, how many; the
  profile's steps and the settings as they are; which calibration: the recording's own, the one in
  effect now and its models, or none; the folder of the new session, the original unchanged; and,
  from the playback bar, that playback stops and comes back paused where it is), with **Reprocess**
  and **Cancel** (Esc). The keyboard's shortcuts do nothing while it's open.
- **Not built:** the file's own target for one target (question 2: the center only, for now).

## 17. Timing and latency

### 17.1 Timestamps

- Each frame carries the camera's hardware timestamp and the host arrival time. The core fits the
  mapping between the two clocks continuously, including drift.
- Each sample carries per-stage timestamps: arrival, processing start and end, sent.
- LSL, data files and remote clients all take timing from this single source.

### 17.2 Built-in latency test

Based on Anderson, Cooper & Otero-Millan (2026), *A method for measuring closed-loop latency in
gaze-contingent rendering without extra equipment*, Behavior Research Methods 58, 16,
https://doi.org/10.3758/s13428-025-02864-3.

The tracker is pointed at a screen showing two simulated pupils. The first moves along a set path.
The second is drawn at the measured vertical position of the first. The time lag between the two
recorded traces is the latency of the whole loop: camera, processing, transmission, rendering and
display. No extra hardware is needed. It needs a real camera, so it arrives in milestone 2.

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

## 18. User interface

The interface is detailed in its own document, [UI-SPEC.md](UI-SPEC.md): Setup while idle, then
Adjust and Monitor tabs while tracking, per-eye subject parameters, and configurable trace panels.

- **Dear ImGui + ImPlot**, a client of the engine: in the same process (the default), or connected
  to an engine on another computer through the remote API, with the same code. How is in
  [ENGINE-SPEC.md](ENGINE-SPEC.md). Part of milestone 1.
- Camera views with overlays drawn by each step. Live traces at full rate. Settings forms built from
  the declarations. Calibration views. Status: frame rates, drops, buffer levels, latency.
- **Plugins add their own panels** with a single draw function.
- The UI runs every action through the command registry, so everything the UI does can also be done
  remotely, and reads everything it shows from commands and notifications, so everything it sees can
  be seen remotely.
- The core can run without the UI (headless), controlled remotely.

## 19. Technology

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
| Cameras (milestone 2) | Vendor C APIs (Spinnaker C…), each an optional build target |

**[open]** License. OpenIris is AGPL-3.0, which IPIRA (UC Berkeley's technology transfer office)
didn't favor. Options discussed: BSD-3-Clause, MPL-2.0, LGPL-3.0. To be decided with IPIRA.

### 19.1 Log

Every run of the program (and of the long-running tools) writes a **log**: one text file per run,
`<data folder>/logs/<program>_<date>_<time>.log`, the newest 30 kept.

The **data folder** holds recordings, profiles, logs and calibrations (`calibrations/`, every
procedure run, [PLUGINS-SPEC 8.7](PLUGINS-SPEC.md#87-calibration-files)): `~/OpenIris2`
(`%USERPROFILE%\OpenIris2` on Windows), where no cloud service syncs by default; `$OPENIRIS_DATA`,
when set, instead (the tests set it to a temporary folder). Recordings are large, and a synced folder uploads
them and may remove them from the disk until opened (iCloud Drive syncs `~/Documents` on many Macs,
OneDrive on many PCs). A computer whose `~/Documents/OpenIris2` (the default before 2026-11-10)
already holds sessions or profiles keeps using it: nothing is moved. When the recordings folder is
synced, the log says so once and Settings · Recording says so: a warning only, the folder is the
person's to choose (the PI, 2026-11-11: "warning is enough"). The app remembers the folders chosen on its computer. It's separate from
recordings and written whether or not anything is recorded, so what went wrong can be read
afterwards.

- **What goes in:** errors and warnings, state changes, commands (and refused or failed ones, with
  the reason), settings edits, calibration steps, remote connections. Not samples, nor analysis
  events (saccades, blinks): those are data, in recordings.
- **Each line:** local time to the millisecond, the thread, the level, the source, the message.
- **Crashes:** a fatal signal or an uncaught exception adds a crash report (what happened, in which
  thread, and a backtrace) before the program ends; the operating system then writes its own report
  too. Each line is flushed as it's written, so a crash loses nothing logged before it.
- **Never per frame on the live thread:** logging takes a lock and writes a line.
- The command `log.recent` returns where the log is and its last lines, for the interface and
  remote clients.

## 20. Testing

- **Synthetic eyes** with known ground truth (pupil shape, glints, torsion), for the accuracy of each
  stage. Two kinds: flat drawings, fast enough for the headline rates (`source.synthetic`), and
  **rendered eyes**, a physical eye model ray traced with refraction, P1 to P4, a textured iris,
  lids and lashes ([RENDERED-EYE-SPEC](RENDERED-EYE-SPEC.md), `source.rendered`).
- **Regression tests** on sample videos: results must not change unexpectedly.
- **Every built-in profile** runs in CI on synthetic eyes and sample videos.
- **Timing tests:** latency and drop counters under load, at the target rates.
- **Recording integrity tests:** kill the process mid-recording and check what survives.

## 21. Compatibility and code

- **Old data files:** a **converter** turns OpenIris data files into the new format (TSV + sidecar,
  new column names).
- OpenIris 2 doesn't re-process OpenIris videos and doesn't write the old data layout. OpenIris
  itself stays available for old work.
- The legacy remote protocol is supported through an adapter (see [14.2](#142-protocols)).
- **Code is written fresh from this specification.** Specific proven algorithms (for example the
  pupil, glint and torsion tracking of OpenIris) may be ported later, case by case, with the
  agreement of their copyright holders where needed.
- The project keeps the name **OpenIris 2**.

## 22. Doors kept open

These aren't goals for now. The design must not close them off: each one rests on a small decision
taken now that costs little.

### 22.1 FPGAs and smart cameras

Some hardware tracks on the camera itself (an FPGA or an on-sensor processor), at kHz rates.
OpenIris 2 won't target FPGA development, but it can host such devices:

- **A frame source may deliver measures, not just frames.** It declares the outputs it gives (for
  example `pupil` and `glints`), as a step does, and is the step `source` that other steps' inputs
  connect to ([PLUGINS-SPEC 9.1](PLUGINS-SPEC.md#91-a-sources-own-outputs); built for a
  Varjo headset's head pose and gaze). Nothing computes them again unless a profile has a step that
  does; steps that read them (torsion, DPI) can still run, if the source also sends images.
- **Images are optional.** A source may send measures only, measures with images at a lower rate,
  or full images. Recording saves whatever arrives.
- Source-provided measures carry the same timestamps and the same frame accounting as everything
  else, so recordings, streaming, calibration and the latency test work unchanged.

### 22.2 Embedded Linux boards

Small Linux boards (Jetson Orin, Raspberry Pi 5, RK3588 boards) could run the core as a headless
tracker. Constraints from day one:

- The core has no desktop dependencies. The UI is separate and headless mode works.
- No x86-only optimizations without an ARM fallback.
- CMake cross-compiling, and an **arm64 Linux build in CI**, so portability never quietly breaks.

What would decide whether a board works is hardware, not code: camera SDKs available for ARM,
enough CPU for the per-frame budget (slow stages working on fewer frames help), NVMe storage
rather than SD cards, USB bandwidth, thermal throttling, and real-time behavior (PREEMPT_RT is now
in the mainline kernel).

**Microcontrollers** (ESP32, Teensy, STM32, RP2350) are peripherals, not trackers: trigger and
sync, IMU, LED control. They connect as auxiliary sensors or as plugin-controlled devices through a
simple protocol.

### 22.3 Head-mounted and scene cameras

Head-mounted or mobile tracking adds a **scene camera** that films what the person sees. Frames
already say what they are ([8](#8-data-model)), so this needs no special case:

- A scene camera is a frame source whose frames have the `scene` role.
- Scene frames are **recorded** like any other, with their own timestamps and frame accounting,
  synchronized with the eye cameras through the shared clock mapping.
- They're **processed** only if the profile assigns them something to run. That can be added later
  without changing the core:
  - a calibration type that maps eye orientation to scene-camera coordinates (gaze on the world);
  - optional scene processing as plugins (markers, objects).
- Head-mounted rigs usually carry an IMU, which is already an auxiliary sensor.
- Scene video is often large and color ([8.1](#81-pixels-and-color)). Its compression is chosen separately from the eye videos
  (for example H.264/HEVC), since lossless isn't usually needed there.

### 22.4 Retinal images

Some systems track the eye from images of the retina instead of the front of the eye: fundus
cameras, scanning laser ophthalmoscopes (SLO, TSLO, AOSLO). Eye movements are measured by
registering each image against a reference. The design keeps this possible:

- **Frames have a `retina` role** ([8](#8-data-model)), recorded like any other.
- **Retinal steps,** next to those for the front of the eye ([11](#11-pipelines)): reference
  image → registration (translation, rotation) → what reads the registration. They are steps like
  any other, reading the retinal frames (`frame/retina`) as a face stage reads the face camera's;
  a new kind of image needs no fixed list of its own.
- **Retinal measures** join the core list when the first retinal stage is written: retinal
  displacement (x, y, in px and degrees), rotation (torsion), registration quality (for example the
  correlation peak).
- **Faster than the frame rate:** scanning systems build each frame line by line, so registering
  strips of a frame gives several samples per frame (for example 30 Hz frames → 960 Hz
  samples). A stage may therefore produce more than one sample per FrameSet, each with its own
  timestamp. The data model allows it; the recorder writes one row per sample.
- **Calibration** maps retinal displacement to eye rotation from the optics (degrees per pixel),
  usually without a gaze calibration.

## 23. Open questions

1. **Windows and Linux reference machine,** needed by milestone 2. See
   [6.1](#61-reference-machine).
2. **Optional eyelid representation:** lid profile, landmarks, or neither. See
   [10.5](#105-eyelids).
3. **Shapes file format.** See [15.1](#151-session-folder).
4. **License,** with IPIRA. See [19](#19-technology).
5. **More pixel formats** (`gray16`, `bayer8`): whether and when. See [8.1](#81-pixels-and-color).
6. **Playback and reprocessing, later:** applying a recording's settings edits when replaying it
   *As recorded*; a setup's other sensors taken from a recording while videos replace its cameras;
   fitting a calibration again from a recorded procedure; measures that came from the source
   itself, copied from the original samples. See [16](#16-offline-processing).
