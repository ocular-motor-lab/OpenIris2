# OpenIris 2: specification

**Status:** draft. Reviewed against the code on 2026-11-15 (commit `f1cb375`): where the code
differs from the design, the section says so (*as built*, *not built*). Items marked **[open]**
still need a decision; [23](#23-open-questions) gathers them, with the other specifications'
open questions.

This document says what OpenIris 2 is for and the main design decisions behind it. It describes
requirements and architecture, not code. It builds on the experience of
[OpenIris](https://github.com/ocular-motor-lab/OpenIris): its overall design was right (grab →
process → record, real-time vs. offline, plugins, a library separate from the user interface), so
OpenIris 2 keeps those ideas and changes how they're built.

**The other specifications** detail parts of it, and replace it where they differ:

| | |
|---|---|
| [PLUGINS-SPEC](PLUGINS-SPEC.md) | What a component declares and can count on: outputs, steps and their connections, sources, calibration, learned models, loading plugins and turning them on and off. Replaces sections 10 to 12 where they differ |
| [UI-SPEC](UI-SPEC.md) | The app: Setup, Cameras, Eyes, Calibrate, Monitor and Settings |
| [ENGINE-SPEC](ENGINE-SPEC.md) | The engine without an interface, and the app as its client, in the same program or on another computer |
| [P4-SPEC](P4-SPEC.md), [VARJO-SPEC](VARJO-SPEC.md), [OMLAB-SPEC](OMLAB-SPEC.md), [RENDERED-EYE-SPEC](RENDERED-EYE-SPEC.md) | Single plugins: dual Purkinje imaging, Varjo headsets, OMLab Mobile's recordings, ray-traced eyes |

What's built is summed up in the [README](../../README.md#status); what's next is in the
[roadmap](../roadmap.md).

## Contents

1. [Mission and goals](#1-mission-and-goals)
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

## 1. Mission and goals

A cross-platform framework for video-based eye tracking research, by the
[Ocular-Motor Lab @ UC Berkeley](https://omlab.berkeley.edu/), that makes it easier both to:

- **track eyes** with existing hardware, reliably and with precise timing;
- **extend it** with new cameras, tracking methods, calibrations, sensors and analyses.

**The goals** are the README's ([Goals and design principles](../../README.md#goals-and-design-principles)),
in the same order. Under each: what it asks of the design, and where this specification answers
it.

1. **Multiplatform:** Windows, Linux and macOS.
   One code base and one build for all three ([19](#19-technology)), nothing x86-only
   ([22.2](#222-embedded-linux-boards)), and the performance targets measured on each
   ([6](#6-performance-targets)).
2. **Extendable and flexible:** from webcams to headsets to high-speed infrared cameras. Cameras,
   tracking steps, calibrations and analyses are components that plugins give
   ([PLUGINS-SPEC 18.1](PLUGINS-SPEC.md#181-the-words)).
   Every component declares what it reads and what it makes, and a profile connects them
   ([11](#11-pipelines), [12](#12-plugins), [PLUGINS-SPEC](PLUGINS-SPEC.md)); a lab's own plugin
   is built outside OpenIris 2 and added the same way.
3. **Fast enough for gaze-contingent experiments, and never losing a frame:** live samples go out
   at once, with measured latency
   ([Anderson, Cooper & Otero-Millan, 2026](https://doi.org/10.3758/s13428-025-02864-3)), and
   every frame is recorded.
   A live path and a recording path fed by one frame pool ([7](#7-architecture)), targets that are
   measured ([6](#6-performance-targets)), every frame accounted for ([15.2](#152-frame-accounting)),
   and the closed-loop latency test built in ([17.2](#172-built-in-latency-test)).
4. **Standardization:** common terms and data formats across setups, a hard goal still open;
   meanwhile, existing standards wherever there are some.
   Outputs defined once, with IDs, fields and units, apart from the components that make them
   ([10](#10-measures), [PLUGINS-SPEC 3](PLUGINS-SPEC.md#3-outputs-measures-images-models-events));
   conventions stated in every recording ([9](#9-coordinate-conventions)); data as text tables with
   a JSON sidecar after BIDS, and videos in standard codecs ([15](#15-recordings)). **[open]**
   Which outputs become the common terms, and the BIDS check ([23](#23-open-questions)).
5. **Remote control:** everything the interface does is a command another program can send
   (JSON-RPC over the network), and the samples stream out as they're made, to MATLAB, Python, C,
   LSL or a stimulus program.
   One command registry for the app, scripts and other programs ([14](#14-commands-and-remote-control));
   the app is itself a client of the engine and sees nothing a script couldn't
   ([18](#18-user-interface), [ENGINE-SPEC](ENGINE-SPEC.md)).
6. **Embeddable:** the engine runs without the interface: inside another program, as a headless
   server, or on a small computer by the setup, controlled from the app on another one.
   The core is a library with no global state ([7.5](#75-no-global-state)) and no desktop
   dependency; `openiris2-serve` runs it alone; small boards are in
   [22.2](#222-embedded-linux-boards).

## 2. Principles

These settle most design arguments.

1. **The recording comes first.** Tracking can fail on a frame. The recording must never be lost
   or corrupted.
2. **Every frame is recorded, live tracking is as fresh as possible, and both are measured.**
3. **Timing is an output, not a detail.** Every sample has a timestamp traceable to the camera's
   hardware clock.
4. **Reproducible.** A recording holds the raw video, the full settings, the plugins and model
   files that ran, and the exact build that made it ([5.1](#51-version-numbers)). Reprocessing it
   with that build gives the same results.
5. **Live and offline are the same path.** Offline adds seek, pause, re-processing the paused
   frame while tuning, and running a whole file as fast as the machine allows
   ([16](#16-offline-processing)).
6. **Components depend on what, not on who.** Every component declares the outputs it reads and makes, by
   ID: torsion needs an iris, not a particular iris step. Extending OpenIris 2 never means editing
   the core ([12](#12-plugins)).
7. **The interface follows the declarations.** Settings forms, overlays, the data pipeline and the
   calibration procedures come from what the core and the components declare, through general rules.
   The app names no plugin ([PLUGINS-SPEC 21](PLUGINS-SPEC.md#21-turning-plugins-on-and-off)).
8. **Mistakes show up when a profile loads,** with a message that says what would work, never in
   the middle of a recording ([12.3](#123-rules)).
9. **Simple over general.** Choose fixed structures (outputs with fixed fields, a sample laid out
   once when the profile loads, steps in an order fixed when tracking starts) over general ones.
   Generalize only when a real case needs it.
10. **Standard and explicit.** Use standard formats and conventions wherever possible, and state
    every convention (units, axes, signs) explicitly, in the docs and in every recording.
11. **Speed before binary stability.** Plugins use the core's C++ classes directly and are rebuilt
    for each version of the core; a module built for another core is refused, never adapted
    ([12.4](#124-building-and-loading)). [D116](../decisions/116-plugin-interface-favors-performance.md)
12. **No backward compatibility until OpenIris 2 is in use.** While it's being built, a renamed
    setting, command or output keeps no old name, and older profiles and recordings aren't
    converted; a change that breaks them says so. Compatibility with the old OpenIris (a converter
    for its data files) is another matter, and stays ([21](#21-compatibility-and-code)). [D63](../decisions/063-no-backward-compatibility.md)

## 3. Users

| User | Needs |
|---|---|
| **Experimenter** | Pick a profile, check the images, calibrate, record, controlled by a stimulus program |
| **Stimulus program** (MATLAB, Python, PsychoPy…) | Start/stop, events, live gaze with low latency, sync |
| **Pipeline developer** | Write a tracking stage, tune it on videos, compare against ground truth |
| **Analysis developer** | Write event detection or derived signals that run live or offline |
| **Hardware integrator** | Add a camera, illuminator, head sensor or trigger I/O |
| **Video analyst** | Track eyes in videos made elsewhere (a phone, OMLab Mobile, clinical clips), offline, and calibrate them as well as the video allows |
| **Another lab's developer** | Build a plugin in its own repository, with the plugin SDK, and add it to a copy of OpenIris 2 without rebuilding that ([PLUGINS-SPEC 22](PLUGINS-SPEC.md#22-plugins-built-outside-openiris-2)) |

## 4. Scope

### In scope

- **Acquisition:** 1 to N cameras, any number of them on each eye. Each frame has a frame number
  and a timestamp, from the camera's clock when it has one. Dropped frames are detected. Hardware
  sync and triggers. Sensors at their own rates (a headset's head pose, an IMU): drafted in
  [PLUGINS-SPEC 9.2](PLUGINS-SPEC.md#92-sensors-are-sources-draft).
- **Tracking:** for infrared cameras the pupil, glints, the iris and torsion; for webcams the face,
  the eye regions, the irises, the eyelids and the head's pose. Plugins add more (dual Purkinje
  imaging, learned models such as SaccadeJS's gaze and SAM's iris).
- **Calibration:** the rig (each camera's lens, mirror and place), the 3D eye model, gaze
  calibrations (one target from an average eye, or a grid of targets, shown on the tracking
  computer, on a remote app's screen or by another program), head and torsion references, with
  quality and accuracy reports.
- **Analysis:** event detection (saccades, fixations, blinks…) and derived signals, live or
  offline, as components (see [12.5](#125-analysis-components)).
- **Recording:** raw video, data, events, the calibrations run, sensors, and a full description of
  the session.
- **Offline:** play, pause, seek, re-process with new settings; recordings made by other programs,
  through a plugin; batch-process folders.
- **Remote control and streaming:** commands, low-latency live data, LSL, and the app controlling
  an engine on another computer.
- **Configuration:** profiles, settings per computer or rig, the plugins turned on on each
  computer, settings changed live.
- **User interface:** camera views with overlays, live traces, settings, calibration, status.
- **Latency measurement:** built in (see [17.2](#172-built-in-latency-test)).
- **Embedding:** the engine without the interface, in another program, as a headless server, or on
  a small computer by the setup (see [22.2](#222-embedded-linux-boards)).

### Out of scope

- Showing stimuli. That's the stimulus program's job (PsychoPy, Psychtoolbox…); OpenIris 2 shows
  only its own calibration targets.
- Training ML models. Running them is fine, through a plugin (ONNX Runtime).
- Head-mounted or mobile tracking with a scene camera, and FPGA or smart cameras, aren't goals for
  now, but the design keeps them possible (see [22](#22-doors-kept-open)).

## 5. Milestones and version numbers

The work was first planned in three **milestones**, groups of features, separate from the
**version numbers** of releases ([5.1](#51-version-numbers)). Milestone 1 deliberately proved the
architecture before any SDK got in the way: synthetic eyes and videos are enough to build and test
everything except camera drivers.

| Milestone | Contents | Where it stands (2026-11-15) |
|---|---|---|
| **Milestone 1** | **No camera hardware.** Frame sources are **synthetic eyes** (known ground truth) and **sample videos played in a loop**. Includes the core (frame pool, live and recording paths, state machine, settings, command registry), a simple pupil pipeline, **recordings**, offline processing, and the **user interface**. Runs on **Windows, Linux and macOS**. | Built on macOS; Windows builds and runs; Linux isn't built yet |
| **Milestone 2** | **Spinnaker and webcams.** The remote API (JSON-RPC, shared memory, UDP, LSL) with MATLAB and Python clients. The latency test, which needs a real camera. | Built, with a C client and the app controlling a remote engine. The latency test's analyses run on a simulated loop, not yet on a real camera |
| **Milestone 3** | Calibration (3D eye model), glints, torsion, P4, analysis components. | Built in a first form and tested on simulated and ray-traced eyes, not yet on real eyes |

Much came on top: webcams with face tracking and gaze from learned models, the rig, ray-traced
eyes, Varjo headsets, OMLab Mobile's recordings, plugins as modules turned on and off for each
computer, and plugins built outside OpenIris 2. Since then the work is planned one feature at a
time in the [roadmap](../roadmap.md), towards 1.0: the lab running real experiments with it
([5.1](#51-version-numbers)).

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
- **File formats and protocols have their own integer versions** (the recording's text files, one
  number between them, `openiris2_recording` in the sidecar; the `.oivid` frame file; the remote
  protocol, which the app checks), raised only when an older reader couldn't read the new one.
  Readers check them and refuse versions they don't know, naming both numbers; later builds still
  open the older ones ([15.3](#153-data-files), [docs/interfaces.md](../interfaces.md)). A file of each format from each release is
  kept in `tests/fixtures/<tag>` and every build opens it in its tests ([D567](../decisions/567-the-fixtures-a-file-of-each-format-from-each-release-made-by-the-engine-opened-by-a-test-never-edited.md)); what each release's engine sent over the scripts' API, UDP and shared memory is kept in `tests/fixtures/channels/<tag>` and replayed against every build, so a reply only grows
  ([D570](../decisions/570-the-live-channels-fixtures-what-a-release-sent-replayed-against-every-build-a-reply-only-grows.md)).
- **Releases** get a git tag (`v0.2.0`) and a short note of what changed ([docs/releases](../releases/0.2.md)). Milestones aren't
  releases: a release can come in the middle of one.

## 6. Performance targets

| | Target |
|---|---|
| Headline rate | **1000 Hz with 2 cameras and the simplest pupil pipeline** (centroid), recorded and tracked live without drops. That's about 1 ms per eye per frame. |
| Other setups | Up to 4 cameras. Heavier pipelines (glints, torsion) and more cameras may run at lower rates. |
| Recording drops | 0 at the rated frame rate, sustained for 1 hour+ |
| Live latency, frame arrival → sample pushed | **< 2 ms, worst case (99.9th percentile)**, at 1000 Hz with the simple pipeline. Set by the hardest use case: **retinal stabilization**. |
| Platforms | Windows, Linux and macOS (Apple Silicon), from milestone 1 |

The targets are measured with synthetic eyes fed at the target rate (`openiris2-bench`). On the
reference machine, two cameras at 1000 Hz: live latency median 0.18 ms, 99.9th percentile 0.2 to
0.5 ms, no frame dropped while recording. With real cameras, two Teledyne cameras have run at
500 Hz; the targets aren't yet verified on real cameras at 1000 Hz.

### 6.1 Reference machine

The targets are measured on a defined machine for every release. Cloud CI machines are shared and
noisy: CI checks that the timing tests run, but doesn't judge the targets (and the CI workflow is
switched off for now: the tests run on a developer's machine before each commit).

**For now:** a MacBook Pro 14" (Mac14,9), Apple M2 Pro, 10 cores (6 performance + 4
efficiency), 16 GB RAM, 512 GB internal SSD, macOS 27. Measured plugged in to power.

Notes:

- macOS doesn't let programs pin threads to specific cores on Apple Silicon. OpenIris 2 gives the
  camera and live threads the highest quality-of-service class there instead (time-constraint
  policies aren't used yet), so latency results on macOS may differ from Windows and Linux.
- What matters most in a reference machine: single-core speed (it drives live latency), about 8 or
  more cores (camera, live, recording and UI threads each get their own), NVMe storage with enough
  sustained write speed for raw video, and from milestone 2 on, a separate USB3 controller per camera.

**[open]** A Windows and Linux reference machine (a current mid-range desktop, dual-booting both
systems), needed now that real cameras run.

## 7. Architecture

### 7.1 Overview

```
                          ┌─► RECORDING path: every frame, big buffer, never blocked → raw video
camera ─► frame pool ─────┤
(hw timestamp)            └─► LIVE path: the newest frames, a short line → sample pushed at once
                                    │
                                    └─► everything else reads the published sample asynchronously:
                                        data file, UI, traces, calibration, analysis, LSL

OFFLINE path (after a session, or for any video): re-process the recorded video → complete data
```

"No dropped frames" means: **every frame the camera delivers is recorded, and can be tracked
offline.** The live path may skip frames under load. It should rarely need to, and it reports every
skip.

The live path is fed from a **short line of the newest frame sets**, never one that makes the cameras
wait: a live path that is late (a thread that wakes a few ms after the next frame) finds the sets it
missed and processes them in order, each late by the time it waited (the latency shows how late) and
with its own time. It skips, the oldest first, only when it has fallen behind by more than
`engine.live_lag` (200 ms by default, up to 0.25 s; the line holds the newest set and as many older
ones as fit in the lag at the cameras' rate, at most a quarter of the pool). With a lag of 0 the line
is one set, the newest: no late sample, the least delay, for gaze-contingent work. Offline, the line
is 8 sets and waits for room: no set is skipped. [D616](../decisions/616-the-live-path-is-fed-from-a-short-line-of-the-newest-sets-engine-live-lag.md)

### 7.2 Frame pool

- All frame memory comes from a pool allocated before tracking starts. No memory is allocated per
  frame.
- Frames have reference counts. A frame returns to the pool when its last user releases it. Who
  owns a frame is never ambiguous.
- Frames are **read-only** once captured: the source fills a frame, nothing after it writes to one
  (a rule of the code: the type still lets a holder write). Results are separate objects. This
  allows the same frame to be processed again and again with different settings (re-processing a
  paused frame).
- The pool holds `engine.buffer_seconds` of frames from every camera (1 s by default, up to 10; at
  least 64 frames, at most 1 GB), so the recording path can absorb disk hiccups. A new pool is
  made at every Start.
- Offline, nothing paces the cameras: each runs at most a few frames ahead of the slowest, so the
  frames waiting in sync for the slowest camera's partners hold at most half the pool (up to 16
  frames ahead; 6 for six cameras and the smallest pool). The other half is for the slowest camera
  and the frame sets on their way. Otherwise the faster cameras could take every frame while one
  starts late, and it would wait for a free frame for ever. [D474](../decisions/474-offline-lead-is-half-the-pool.md)

### 7.3 Paths and threads

| Thread | Job | Priority |
|---|---|---|
| One per camera | Get frames from the SDK into the pool | Highest |
| Sync | Group the frames of all synchronized cameras that belong to the same moment into a FrameSet (by frame number or timestamp) | High |
| Live processing | Run the pipeline on the oldest FrameSet of the live line ([7.1](#71-overview); the newest, with no lag allowed), eyes in parallel (a helper thread takes the second eye), and publish the sample | Highest |
| Recording | Write raw frames (compressed on a pool of threads), then samples, events and auxiliary data | High for the frames, normal for the data; never blocks the cameras |
| Analysis | Analysis components and calibration procedures, from one queue | High |
| Consumers | The UI and traces (reading the latest sample and fixed histories), remote clients (each with its own queue); LSL runs in a program of its own | Normal |

Offline, every thread runs at normal priority.

**Three layers, and the live side made again:** a run is *hardware* (the source and its acquisition), *threads*
and *data*. The data is what the steps run on: the steps and their state, the sample layout and its pool, the queues after the
sync thread, the window of the past. Changing the steps, or a camera's mounting (`rotation`), while tracking makes the data again
without a gap in the samples: the camera threads and the sync thread never stop. The live, helper, lookahead and analysis threads
stop (the live thread first processes what is queued, as a stop does), the data is made again from the steps as they are, and the
threads start; meanwhile sync **holds** each frame set it makes (it sets `holding_` under the lock it puts sets under, so a set is
either the old live thread's or held, never lost), and the new live thread begins with the held sets in order, then takes what sync
delivers. **Changing the steps again while it still replays** (as a change a moment after another does) stops the replay where it
is: the sets it hasn't taken go back in front of those held since, in order, to the next live thread. Offline, with cameras faster
than the steps, a replay would otherwise never find none held, and the change would wait for it for as long as the run lasts. Every frame set becomes a sample, in order, with its sequence number; the rebuild only delays them by the time it takes
(milliseconds on the synthetic source; a step that loads a network takes what loading takes, and the cameras' frames wait in the
ingest queue and the held sets meanwhile). A frame says by which rotation it was turned; a set with a frame of another mounting is
dropped (a rotation change is the one change that drops, by what the images are). Not while recording or while a calibration runs
(they keep what they run on; refused with why), nor when a step's use of color changes what the cameras send, nor when the steps don't
fit together (the run goes on as it was). Every step's state starts again. A camera's
mounting or mirror (the frames' turn and flip, one pass) changed by a person forgets the models (what was fitted to the other image), and the eyes' regions
move with the image; frames record how they were corrected, and a recording stores the corrected frames and plays back with no turn and no flip. [D506](../decisions/506-live-side-made-again-sync-never-stops.md), [D425](../decisions/425-steps-and-a-cameras-rotation-change.md)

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
  so analyses that need it (vergence) can interpolate. **As built:** matching by frame number
  only (triggered and synthetic cameras): frames the numbers don't pair are dropped from the live
  path and counted as unpaired. Not built: matching by time, the clock fit, a source or profile
  saying the cameras are triggered, and the check of their timestamps; they come with the first
  camera pair without a trigger.
- **Nothing slow sits on the live path.** The sample is published first. Recording, the UI and
  calibration read it afterwards. On the live thread after the pipeline there are only the live
  listeners (shared memory, the UDP push: microseconds each, never waiting) and hand-offs: a copy
  of the sample into the recorder's queue and the analysis components' queue, and into fixed-size
  histories for the UI. Analysis components run on their own thread. In real time a full queue drops
  the sample (counted, `analysis_dropped`) instead of making the live thread wait; offline it waits,
  so every sample is analysed.
- **No allocation while running.** Frames come from the pool; every queue and history (ingest,
  sync, live, recording, analysis, traces, latency windows) is a ring allocated when tracking
  starts. Components that make images (masks, eye crops) allocate their buffers when the pipeline is
  built.
- **Parallelize within a frame, not across frames.** The live path makes each frame as fast as
  possible (both eyes in parallel) and doesn't put frames back in order.
- **Offline mode** may process several frames at once for throughput, with a single thread that puts
  results back in order and is the only one to hand them on. *Not built:* reprocessing runs one
  frame set at a time, both eyes in parallel, as live.
- **Operating system tuning:** Windows MMCSS, Linux `SCHED_FIFO` with isolated cores, macOS
  time-constraint threads, and the camera and live threads pinned to cores where the system allows
  it. The UI redraws at about 60 Hz on other cores. **As built:** macOS quality-of-service classes
  (user-interactive for the highest, user-initiated for high); Windows above-normal priority for
  the highest (high stays normal: spinning threads strictly first starved the others) and a 1 ms
  timer; Linux names the threads and nothing more. Nothing is pinned; MMCSS, `SCHED_FIFO` and
  time-constraint threads aren't built.
- **Spinning before sleeping:** while waiting for a frame, the live threads spin for a short time
  (setting `engine.live_spin`, 2 ms by default) before sleeping. Waking a sleeping thread can take
  milliseconds when its core has gone idle; with spinning the 99.9th-percentile latency is under
  0.5 ms. Offline processing doesn't spin, nor do machines with fewer than 6 cores, and spin loops
  yield the core regularly, so that spinning high-priority threads don't starve the others.
  [D429](../decisions/429-live-threads-spin-before-sleeping.md)

### 7.4 State machine

OpenIris is always in one explicit state. State is never inferred from which objects are null.

```
Idle ─► Starting ─► Tracking ◄─► Recording
any ─► Stopping ─► Idle            any ─► Error ─► Idle
```

- All transitions happen in one place.
- Each command declares in which states it's allowed (see [14](#14-commands-and-remote-control));
  one that declares nothing is allowed in all.
- **Calibration isn't a state of its own:** its procedures run while tracking or recording, on the
  analysis thread, so a calibration can be recorded ([PLUGINS-SPEC 8](PLUGINS-SPEC.md#8-calibration)).
  The code's list of states still has a `Calibrating` that nothing enters.
- Video playback uses the same states, plus play, pause and seek controls (see
  [16](#16-offline-processing)).

### 7.5 No global state

There are no singletons or static mutable state. The core is a library object. Several instances
can run in one process (for example in tests, or batch processing next to a live session). The
exceptions are what belongs to the process: the plugins loaded and which are turned on, what they
registered (the kinds of step, source, calibration, analysis and file reader, their profiles,
output definitions and camera views), and the log.

## 8. Data model

| Type | Contents |
|---|---|
| **Frame** | Pixels (read-only, from the pool) in a **pixel format** ([8.1](#81-pixels-and-color)), camera ID, **role**, frame number, hardware timestamp, host arrival timestamp, ROI, its position in a file that plays, the camera's digital input lines |
| **FrameSet** | The frames that belong to the same moment (up to 8 cameras), plus their **views**: each eye in each camera that sees it, as four corners in that camera's image (up to 8; [PLUGINS-SPEC 4.1](PLUGINS-SPEC.md#41-views)) |
| **Sample** | The outputs of the profile's steps ([10](#10-measures)): per view, per eye, for both eyes and per frame set, each with its status; laid out when the profile loads ([PLUGINS-SPEC 3.10](PLUGINS-SPEC.md#310-at-run-time-the-sample)). With its timing (arrival, processing start and end, published) and the settings version. Outputs come from the steps or **directly from the source** (see [22.1](#221-fpgas-and-smart-cameras)). |
| **Event** | A timestamped message from the stimulus program, the UI, a plugin, an analysis component (saccade, blink…) or the core (for example a settings edit) |
| **Aux sample** | Data from an auxiliary sensor (IMU, DAQ…) at its own rate, with its own timestamps. *Not built;* drafted as sensors that are sources ([PLUGINS-SPEC 9.2](PLUGINS-SPEC.md#92-sensors-are-sources-draft)) |

**Every frame says what it is.** What each camera sees (`rig.camera<N>.sees`: left eye, right eye,
both eyes, face, scene, retina, nothing) gives its frames' role: `eye`, `face`, `scene`, `retina`
or `other`. Frames of any role can be recorded. They're processed only if a step of the profile
reads them: an eye camera's views as `oi/image/eye`, the others' frames as `oi/image/face`, `oi/image/scene` or
`oi/image/retina`. A scene camera is therefore just another camera whose frames are recorded and,
later, maybe processed (see [22.3](#223-head-mounted-and-scene-cameras)).

Views replace OpenIris's "one camera = one eye" model. They support:

- one camera seeing both eyes (a region for each, or one image of both);
- two cameras, one per eye;
- several cameras on one eye;
- a webcam whose face step finds the eyes, frame by frame;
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
  color camera in gray to save space. *Not built* (as built, below: luminance only).
- **The interface** shows color frames in color.

**As built:** frames are `gray8` or `yuv420` (`Frame::format()`), and `data()`,
`row()` and `at()` give the luminance in either. A step says it reads color as any input
(`can_use<out::ImageColor>()`, or `require`): [`oi/image/color`](../outputs/oi/image/color.json) is one of the images
sources give, like `oi/image/eye` (PLUGINS-SPEC 3.2). When a step of the profile uses it, the engine tells the source at Start
(`FrameSource::set_color`), and the cameras that give color (`CameraInfo::color`: video files and
webcams so far) fill yuv420 frames, converted once from what OpenCV decodes, with U and V from
each 2 × 2 block's mean color (full-range BT.601) and the luminance exactly the gray conversion's;
the pool's frames then hold 1.5 bytes a pixel (`pool.format` in the stats). Without such a step
nothing changes: gray frames, a gray pool, no conversion. A step reads a region as RGB
(`Frame::rgb()`, `EyeImage::rgb()`: each pixel's luminance with its block's color); on a gray
frame it gets the luminance in all three, so a step that can use color reads any camera the same
way. A step that needs color (`required`) refuses, when the profile loads, a source whose cameras
give only luminance. `sam.iris.segment` is the first to use it. Not yet: recording color (recordings keep
the luminance), showing it in the interface, color from cameras added by plugins, from recordings
or from the sample videos. [D19](../decisions/019-stages-declare-which-pixels-they-read.md)

## 9. Coordinate conventions

There's no universal standard for coordinate systems: software disagrees on handedness, on which
axis points up, and even on the order of quaternion components. OpenIris 2 picks the conventions of
its field, uses them everywhere, states them in every recording's sidecar, and offers converters
for other conventions. Some users will prefer other conventions. The converters are for them.

### 9.1 Image coordinates (raw data)

The OpenCV convention, of the frame the pipeline sees:

- **Units:** pixels, with sub-pixel precision.
- **Axes:** **x to the right, y down,** from the top-left of the image.
- **Pixel centers at integer coordinates:** the center of the top-left pixel is (0, 0), so integers are
  pixel centers and an image `w` × `h` has its center at ((w − 1) / 2, (h − 1) / 2). Every step and plugin
  uses it, the face's head pose included. [D521](../decisions/521-pixels-one-convention-in-the-frame-the-pipeline-sees.md)
- **The frame the pipeline sees is the camera's, turned and flipped by its mounting:** clockwise by
  `rig.camera<N>.rotation`, then left to right when `rig.camera<N>.mirror` (a camera behind a hot mirror), in
  one pass at the grab ([D519](../decisions/519-the-pipeline-never-sees-a-mirror.md)). A step, a view, a model
  and a recording never see the sensor's own axes or a mirror. The sidecar's `source.cameras[]` records each
  camera's `rotation` and `mirror`, so a position maps back to the sensor by undoing the flip, then the turn;
  a session made from a recording has rotation 0 and no mirror, and the recording's sidecar has them.
- **Full-sensor coordinates, never relative to an ROI:** a position is on the whole sensor's image as
  turned and flipped, whatever window the camera sent. The ROI itself is saved per frame, in the same
  coordinates (`roi_x`, `roi_y` of `_frames.tsv`: the turned frame); the hardware ROI settings of a
  camera (`source.spinnaker.cameras.camera<N>.roi.*`) are in the sensor's own axes.
- **Per camera:** raw data always names the camera it came from.
- **Angles** in the image are measured from +x toward +y, which is clockwise as the image is shown
  on screen.

### 9.2 3D frames (calibrated data)

**Right-handed, x forward, y to the subject's right, z down:** the aerospace body frame
([D516](../decisions/516-frame-is-x-forward-y-right-z-down.md)). The right-hand rule is then the subject's rule (see [9.3](#93-rotations)): a turn
about z (down) is to the right, about y (right) is up, about x (forward) is clockwise as the subject sees.
Up is −z and the subject's left is −y.

| Frame | Axes | Units | Where it appears |
|---|---|---|---|
| **Camera** | OpenCV: x right, y down, z forward (out of the lens). A camera that faces forward has its x = the head's y, its y = z, its z = x: a relabeling, no signs | mm | Only in calibration files (intrinsics, extrinsics) and the eye model's camera (`oi/eye/model`) |
| **Head** | x forward, y right, z down. Origin between the eyes. | mm | All calibrated eye data: **each eye's orientation** (`oi/eye/orientation`, `oi/eye/angles`), both eyes' angles (`oi/gaze/conjugate_angles`, `oi/gaze/vergence`) |
| **World/rig** | Same axes as the head at its reference position (z down is gravity's) | mm | Head position and orientation, and the display a line of sight meets (no output is gaze in the world) |
| **Screen** | Origin at screen center, x right, y up (like gaze's h and v) | mm | Gaze on the screen (`oi/gaze/screen_point`, `oi/gaze/conjugate_screen_point`), where a line of sight (in the world, worked out inside) meets it. No degrees: the head frame's angles are the degrees ([PLUGINS-SPEC 8.12](PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)). No pixels in an output: a screen's pixels are the stimulus program's (the app may show the pixel under the gaze from the display's resolution it knows). |

Typed numbers follow the frame: `rig.camera<N>.x`, `.y`, `.z` and `rig.light<N>.x`, `.y`, `.z` are in it (a camera 30 mm
below the eye is z = +30; to the subject's right of it, y = +); the angles people type (`yaw`, `pitch`,
`roll`, an azimuth, an elevation) are the subject's own and are the same numbers as the Euler angles.

### 9.3 Rotations

- **Quaternions** are the primary representation of eye and head orientation: **(w, x, y, z)**,
  **w first**, in the named frame. They're unambiguous and have no gimbal lock. A rotation is a
  quaternion everywhere inside; angles exist only at the edges (settings, columns, plots), through one
  conversion ([`euler.hpp`](../../src/core/include/interface/openiris/euler.hpp)).
- **Euler angles** in degrees are provided as well, because they're what labs analyze: **Fick**, always
  (sequence `ZYX`: horizontal, vertical, torsion), no setting, no other system (the quaternion is always
  recorded, so anyone can convert). Each angle is named by the axis it rotates about (z, y, x), never by its
  place in the order. They are the **plain conversion of the quaternion**, for eyes, head, cameras and
  trackers alike, with no negation: **positive = rightward, upward and clockwise, from the subject's point
  of view** (z: yaw, horizontal; y: pitch, vertical; x: roll, torsion). See
  [outputs/README.md](../outputs/README.md#euler-angles).
  [D517](../decisions/517-angles-from-the-quaternion-one-module.md)
- **An eye's orientation** is a quaternion in the head frame (`oi/eye/orientation`), its **line of sight** the forward axis it
  turns (the unit vector (cos v cos h, cos v sin h, −sin v) of its Fick angles), its angles `oi/eye/angles`: horizontal `h`,
  vertical `v`, torsion `t` and the **Listing torsion** (the deviation about the line of sight from Listing's law's orientation
  there). The same four angles describe both eyes together (the half-way rotation, `oi/gaze/conjugate_angles`) and the
  vergence (the relative rotation, `oi/gaze/vergence`), all in the head frame; **no output is gaze in the world** (the head's
  orientation times the eye's is worked out inside where a screen needs it). There's no separate "up" vector: it follows
  from the quaternion. [D529](../decisions/529-the-eye-position-outputs-simplified-before-the-first-batch-is-promoted.md)
- **The head's orientation** is a quaternion in the world frame (`oi/head/orientation`; the identity is the head at its reference),
  its angles `oi/head/angles`, as the eye's are of the eye's: the same field names, `h` (yaw: + to the subject's right), `v` (pitch: + up)
  and `t` (roll: + clockwise as the subject sees, the right ear down), in degrees, the plain conversion of the quaternion and nothing
  else (no Listing torsion: Listing's law is the eye's). A tracker's and a camera's pose (`oi/head/tracker_pose`,
  `oi/head/camera_pose`) change with the rig and the headsets, and keep an `euler` beside their quaternion.
  [D530](../decisions/530-the-head-outputs-follow-the-eyes-quaternion-and-angles-apart.md)
- **Transforms** between frames are 4×4 matrices in calibration files, named by direction, for
  example `camera_left_to_head` and `head_to_world`.

### 9.4 Converters

The client and reader libraries convert to common other conventions, for example `to_unity()`
(left-handed, y up), `to_opengl()` (right-handed, y up), and screen coordinates for PsychoPy and
Psychtoolbox. *Built:* the Python and MATLAB clients convert a calibration target's Fick angles to a
flat screen's millimeters (`fick_to_screen`, `OpenIris.fickToScreen`, [PLUGINS-SPEC 8.3](PLUGINS-SPEC.md#83-targets-and-who-shows-them)).
*Not built:* the other converters, and there are no reader libraries ([15.3](#153-data-files)).

### 9.5 Clocks

Each camera has a clock of its own, and the data's time is one the engine defines from them: the set time
([D544](../decisions/544-the-frame-sets-time-is-the-mean-of-its-cameras-times.md),
[D560](../decisions/560-the-set-time-is-on-the-computers-clock.md)):

- **`hw_timestamp`** is a camera's own clock, in seconds, and what it measures differs by source; each camera's `clock` in the
  sidecar's `source.cameras[]` says which: `hardware` (the camera's own counter, free-running on its own epoch: a Teledyne camera's),
  `simulated` (a simulation's time from 0: the rendered and synthetic eyes), `file` (a frame's place in a video file over its frame
  rate), `arrival` (when the frame reached the program: a camera with no clock of its own, a webcam; it has no physical time, so it is
  kept as it is, not zeroed), `arkit` (ARKit's: an OMLab Mobile recording), `varjo` (a headset's), `capture` (the system's capture clock: when a standard camera took the frame, on an epoch of its own: macOS's host time, Windows' sample time from Media Foundation, the performance counter; [D610](../decisions/610-standard-cameras-are-a-core-source-on-the-systems-own-camera-api.md), [D614](../decisions/614-standard-cameras-on-windows-are-media-foundations-at-a-rate-the-camera-keeps.md)). A played recording has the clock of the
  camera that was recorded. Every camera keeps its own raw `hw_timestamp` and the `host_time` its frame arrived at, per frame, in
  `_frames.tsv` and in the frame headers.
- **Live cameras' clocks are mapped onto the computer's** ([D560](../decisions/560-the-set-time-is-on-the-computers-clock.md)): for a
  live source whose cameras have `hardware`, `varjo` or `capture` clocks, the engine fits each camera a line from its `hw_timestamp` to the
  engine's clock (`CameraClockMap`): on the camera's clock latches when its source gives them (`FrameSource::clock_latch`: the
  camera's clock read at a known moment of the computer's, free of the transfer delay; Teledyne cameras do, once a second), else on
  the earliest arrivals (the lower envelope over the last 30 s, which stays late by the frames' shortest transfer). A frame's mapped
  time is its own `hw_timestamp` through the line, so it has the camera's precision at the computer's pace. Once a second the mapping
  turns toward the newest fit, closing the gap over about 10 s and never by more than 1000 ppm, so it never jumps or goes back.
- **A frame's time** (`time` in `_frames.tsv`, `FrameInfo::time`) is its time from set time 0: its mapped time less set time 0's
  moment on the engine's clock (the sidecar's `source.set_time_zero_host`); for a camera whose clock isn't mapped (a simulation, a
  file, a webcam), its own `hw_timestamp` less its value at the source's first set; for a recording played again, the recorded `time`
  (a recording from before D560 has none, and gets its own time less the recorded zero).
- **The set time (`time`)** is the time of a frame set: the mean of its frames' times, in seconds. The engine defines it where it
  pairs the cameras' frames; a source delivers its frames (and, if it can, says how its cameras are triggered and gives its clock
  latches). With mapped clocks it runs at the computer's pace, and other programs convert by one constant (`clock` in `status`:
  set time 0's moment, at rate 0); otherwise the cameras' epochs cancel and one camera's set time is its own zeroed time. It is the
  real time of the measurement, and what the Monitor, the samples file (`time`), the events and every analysis count in. A set time of
  NaN means no camera gave a time.
- **Zero is the source's first set,** never the first set processed after a seek. A `file` or `simulated` clock starts at 0 and is
  used as given; `hardware`, `varjo` and `arkit` clocks start at their camera's first frame of the run. The sidecar keeps each
  camera's raw `hw_timestamp` at zero (`source.cameras[].hw_timestamp_zero`) and each mapped camera's line
  (`source.cameras[].clock_map`), and `_frames.tsv` each frame's `time`, so a recording played again, and a seek in it, give the
  same set times as the recording's samples file.
- **The frames of a set must have been taken within one frame interval of each other:** the source's part of the bargain. The engine
  watches the cameras' times in each set and, when a frame is more than the longest camera period from its partners beyond the
  cameras' clocks' slow drift (each camera's lag behind the first camera's clock, followed over about a second), says so (a `cameras`
  entry in the log, at most once a second, counting the sets); it corrects nothing.
- **Cameras not triggered together** ([D560](../decisions/560-the-set-time-is-on-the-computers-clock.md)): a source says whether its
  cameras are triggered together (`FrameSource::cameras_triggered_together`, yes unless it says not; the Spinnaker plugin's `trigger`
  setting). When they aren't, a set is made by time, not by frame number: each frame of the first camera takes from each other camera
  the frame nearest in time within half a period. The faster camera's extra frame, every few minutes at a few ppm, is in no set. The
  spread of such a set is expected, not warned of. Rates are not locked in software (no phase-locked loop on the cameras' rates).
- **A frame in no set** (the faster camera's extra frame, or a frame whose partner was lost) is counted as unpaired and still
  recorded: it is in its camera's video, and its row in `_frames.tsv` has an empty `set`. A replay never gives it as another camera's
  partner.
- **`host_time`** is the engine's own clock: seconds since the program started, not since the recording began and not the time of
  day. It is when something *arrived* or was *done* by the program, never the time of a measurement: it is for debugging
  (latency, drops), and is in `_frames.tsv`, the log and the events' `host_time`. A frame set's arrival is also `latency`'s start.
- **The time of day** at set time 0 is the sidecar's `time_zero` (`2026-11-27T14:32:07.250-08:00`), so a sample's time of day is
  `time_zero` plus its `time`; `host_time_zero` is the time of day at `host_time` 0, for `host_time`. `started` and `finished` are
  written the same way.
- **The frame numbers:** `frame_number` in `_samples.tsv` and `_events.tsv`, and `frame` in the log, are the frame set's number, from 0
  at the recording's first set: the rows of each camera's `_frames.tsv` whose `set` is it are its frames (a row's place is not its set's
  number: the recorder can drop a set, and a gap is left), so an event or a log line finds its sample, and a sample its frames, by it;
  a set the live path skipped leaves a gap too. A camera's own count of its frames is
  `frame_number` in `_frames.tsv` (a hardware counter where it has one: a gap is frames lost), and `source_position` there is where
  the frame is in the file that plays (-1 live).
- **An event's `time` is its moment in the set time** (a saccade's onset, dated back once the detector was sure; a message or a
  mark from another program, the newest sample's time when it was made), and its `host_time` is when the engine logged or decided
  it, on its own clock, for debugging.
- **After a frame set exists, the set time is the only time anything is lined up by** ([D544](../decisions/544-the-frame-sets-time-is-the-mean-of-its-cameras-times.md)):
  the analyses, events, the windows of past and lookahead, the Monitor and the files. Each camera's raw `hw_timestamp` and the
  `host_time` and arrival are saved for debugging (`_frames.tsv`, the frame headers, `times.arrival`) and for `latency`, a duration,
  and are never read to line things up. The one exception is the boundary to another program's clock: the engine's clock against the set time
  (`clock` in `status` and in each event notification: a line fitted through the least delayed of the recent sets' arrival against their
  time, so it follows a camera clock that drifts) is the one conversion, kept in one place in the engine, and the LSL bridge converts by it.

## 10. Measures

Measures are the contract between components. Each is an **output** defined once, with an ID, its
fields and their units, apart from the components that make it; a step reads an output by its ID,
whoever makes it ([PLUGINS-SPEC 3](PLUGINS-SPEC.md#3-outputs-measures-images-models-events)).
Raw measures are in image coordinates ([9.1](#91-image-coordinates-raw-data)). Calibrated ones are
in the head frame ([9.2](#92-3d-frames-calibrated-data)).

### 10.1 Core measures

The core outputs are defined by OpenIris 2 itself, in the `oi/` library
([docs/outputs/oi](../outputs/README.md)), each family split into small **facets** with IDs of
their own (`oi/pupil/center`), so a step reads exactly what it uses
([PLUGINS-SPEC 3.5](PLUGINS-SPEC.md#35-small-outputs-facets)).

| Family | Facets, per frame | Fixed (in a model) |
|---|---|---|
| `oi/pupil_approx` | `center`, `size`: a quick first pass, for the steps after it | — |
| `oi/pupil` | `center` (area centroid), `size` (area), `contour` (radial shape), `ellipse` ([10.2](#102-pupil)) | — |
| `oi/glints` | A list: position, size (area), one for each light that reaches the eye ([10.3](#103-glints)) | — |
| `oi/iris` | `center`, `size`, `ellipse`, `contour` ([10.4](#104-iris)) | — (the true width is set by hand, [10.4](#104-iris)) |
| `oi/eyelids` | `opening`, `outline`, `profile`, `landmarks` ([10.5](#105-eyelids)) | — |
| `oi/torsion` | `angle`: raw, the camera's, clockwise as the subject sees ([10.6](#106-torsion)) | Reference pattern |
| `oi/head` | `orientation` (a quaternion) and `angles` (yaw, pitch, roll as `h`, `v`, `t`), `position` (the head in the world), `slip` (moved against its cameras), `tracker_pose`, `camera_pose` (as a tracker or a camera gives it) | Head model (each eye's place), head reference (a tracker's rest) |
| `oi/eye` | Each eye's `angles` (h, v, t and the Listing torsion) and `orientation` (a quaternion) in the head; `model_angles` (h, v of the eye model alone, before its optional second stage, [PLUGINS-SPEC 8.5.3](PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens)); `reference` (another tracker's angles, in the head); `center`: where the eye's center of rotation is in the image | Eye model, gaze maps |
| `oi/gaze` | Each eye's `screen_point`; both eyes' `conjugate_angles` (in the head), `conjugate_screen_point`, `vergence` | Eye model, gaze maps |
| `oi/eyes` | `embedding`: a network's numbers for both eyes | — |
| `oi/target` | Where a file says the subject's target was | — |

Models are outputs too, each in the family it serves (`oi/eye/model`, `oi/head/model`,
`oi/head/reference`, `oi/torsion/reference`, `oi/gaze/regression_model`: the eye, the head and its
reference, the torsion reference, the gaze maps; [PLUGINS-SPEC 3.3](PLUGINS-SPEC.md#33-models)).
What an output is is its definition's kind, never its ID
([PLUGINS-SPEC 25.2](PLUGINS-SPEC.md#252-the-form-of-an-id)).

Each output also has a **status**, and a **quality** when its definition says what that means
([10.7](#107-status-and-quality)).

**Any component can publish outputs, and any step can read them by ID:** a plugin defines
`smoothing/gaze`, and a step reads it. Core outputs promise more: standard columns in every
recording, built-in support in the interface, and changes only with a new version
([PLUGINS-SPEC 3.6](PLUGINS-SPEC.md#36-core-outputs)). **[open]** The review of the proposed core
facets. The face's outputs (`mediapipe/face/detection`, `mediapipe/face/landmarks`) are not core: they are MediaPipe's,
in a library of their own, compiled into the core ([D508](../decisions/508-face-outputs-are-not-core.md)).

### 10.2 Pupil

The pupil isn't assumed to be an ellipse. Eyelids cut it off, glints overlap its edge, the cornea
distorts it, and in patients it can be irregular. So:

- **Position:** the **area centroid** of the pupil region, defined for any shape.
- **Size:** the **area**, in px² of the original image (a step that measures a resampled image gives the
  area in the original's pixels). Only the area is recorded: the diameter of a circle with the same area is
  arithmetic on it, 2·√(area/π), in mm through the rig's pixel size at the eye. It is the area of the region the
  picture shows dark: its edge is where the levels are halfway between the pupil's and the iris's just beyond it, so a
  dark rim at the pupil's edge (the pupillary ruff) counts as pupil. On the rendered eyes, whose iris has one 1 to 3 px
  wide, the radius reads 0.3 to 0.5 px more than the hole's; with a flat iris the difference is under 0.02 px
  ([D613](../decisions/613-the-pupils-size-is-the-dark-regions-its-levels-are-read-between-pixels-and-noise-is-not-an-edge.md)).
- **Shape: a radial function.** The radius r(θ) at **N equally spaced angles** (default **32**,
  `pipeline.pupil.centroid.angles`, 4 to 128), in px.
  - The origin is where the rays start, stored with the radii: the centroid of the pixels darker than
    the threshold, near the area centroid, which the rays then give
    ([D596](../decisions/596-the-pupils-rays-are-cast-once-and-its-area-measured-once.md)). θ follows
    the image convention (from +x toward +y).
  - **NaN where the edge wasn't seen** (hidden by an eyelid or a glint, or outside the image). The
    data says what was seen and what wasn't.
  - The radii themselves are stored, not a fitted model. Reader libraries compute Fourier
    harmonics on demand: harmonic 0 is the mean radius, harmonic 1 is the origin's offset from the
    shape's center, and harmonic 2 gives ellipticity and orientation.
  - An **ellipse can be derived** from the shape, for legacy analyses or eye models that assume a
    circular pupil, by a step of its own ([PLUGINS-SPEC 3.5](PLUGINS-SPEC.md#35-small-outputs-facets));
    the pupil step (`oi.pupil.centroid`) gives one too: the ellipse with its area's first
    and second moments (`oi/pupil/ellipse`).
- **Shape: a fit, a few harmonics of the radius** (`oi/pupil/shape`, [D534](../decisions/534-the-pupil-shape-is-fitted-harmonics-of-the-radius-in-a-new-output.md)).
  The edge as r(θ) = r0 + Σ (a_k cos kθ + b_k sin kθ) about a fitted center, orders 2 to `pipeline.pupil.centroid.harmonics` + 1 (3 by default),
  fitted to the radii above by least squares with robust weights and a prior on orders 2 and up (a Gaussian about round, tighter the higher the order: `pipeline.pupil.centroid.harmonics_spread`, in mm at the eye, and `harmonics_decay`), none on the center and the size; the center is fitted
  with the shape, one loss for all of them (Huber's on each edge point's radial residual, and the prior), so there is no order 1 (a shifted
  circle) to store. Order 0 is the size, 2 the ellipse (amplitude about half the difference of
  its axes, long axis at atan2(b, a) / 2), 3 an egg shape, and so on. It fills where the edge was not seen: that part is the fit's, not a
  measurement, so the output says the longest gap (deg) and its quality is the share of the edge seen. Not measured when fewer than 6 rays saw
  the edge. The ellipse a reader needs is arithmetic on it. `oi/pupil/center` and `oi/pupil/size` stay the area's, as measured.
- **Convex:** a pupil is convex, so a ray stopped well inside the convex hull of the others met a
  reflection over the pupil, not its edge, and that edge counts as unseen. The largest pupil is the
  iris (the subject's iris width over the pixel size).
  - The contour is recorded as numbered columns (origin, count, one radius per angle) when the record
    list names `oi/pupil/contour` ([15.3](#153-data-files)); a wildcard doesn't carry it.

### 10.3 Glints

"Glint" replaces OpenIris's "CR" (corneal reflection): not every bright reflection comes from the
cornea's front surface (P4 doesn't).

- A glint has a **position** (x, y) and a **size**: the **area** of the reflection in px² of the sensor's frame (after the camera's rotation and
  flip), the same unit and meaning as the pupil's area; measured in a resampled image, the number is multiplied by the square of the resampling factor.
- It has **no labels**: they are all the cornea's reflections of the lights (P1; P4 is `oi/p4`'s own
  output). **Slot k is light k** when the stage knows the lights (the eye model's arrangement laid on the
  spots); a light whose glint isn't found leaves its slot NaN, and the slots are not packed. A stage that
  doesn't know which spot is which (`oi.glints.blob` around the pupil) gives the spots nearest the pupil first,
  carrying no light number. [D520](../decisions/520-the-columns-beside-the-values-record-only-what-needs-the-images.md)
- **An eye has a glint for each light that reaches it, and no other:** a light reaches an eye when the eye is within its beam (the angle about its axis where its
  intensity is half). A light that doesn't is not looked for and not recorded, so an eye's columns keep the lights' own numbers and may begin with light 3.
  The number of glints is the number of lights, however many (the rig has at most 32), not a fixed capacity; where no light is known the stage keeps
  `pipeline.glints.blob.max_count` bright spots (2 by default).
  Which lights reach an eye belongs to the rig, not to a frame: it is worked out when the rig changes, from the typical head's eye centers, and a recording keeps the one set it started with ([D531](../decisions/531-the-lights-that-reach-an-eye-are-the-rigs-and-fixed-for-a-recording.md)).

### 10.4 Iris

The iris is essentially a rigid, flat circle: it doesn't dilate and its shape doesn't change. Seen
at an angle, its image really is an ellipse, so an ellipse is the right model here.

- **Per frame:** the center, and the ellipse's axes and angle as seen in the image (they change with
  gaze direction).
- **Found at calibration, or set by hand:** how wide the iris looks in the image, white to white, in
  pixels: each calibration of the 3D eye model looks for the limbus on its frames, and Calibrate by
  hand's circle about the pupil sets it by eye. Its
  true width in mm is what shows it through the eye model, never typed; the typical width
  (11.7 mm, a constant: no setting) is only what's expected
  ([PLUGINS-SPEC 8.13](PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)).
- Hidden parts: the fit uses only the visible part of the edge, and the quality says how much of it
  was visible.

Ellipse axes are **full lengths**, not half-axes, stated explicitly since libraries disagree.

**As built:** no infrared iris step yet. The iris's ellipse comes from the webcam's iris step
(`webcam.iris.mediapipe`) and from SAM in videos (`sam.iris.segment`).

### 10.5 Eyelids

- **Core:** the upper and lower lid positions (y, in px) at the column of the pupil's center, and the
  **eye opening** (px raw, mm calibrated) (`oi/eyelids/opening`); the eye's **outline**
  (`oi/eyelids/outline`).
- **Optional extensions**, for stages that compute them:
  - a **lid profile:** the lid's y position at M fixed columns relative to the pupil center, NaN
    where not seen;
  - **landmarks:** the eye corners (inner and outer canthus) and the highest and lowest points of
    the lids.

**As built:** only the webcam's iris step (`webcam.iris.mediapipe`) gives the eyelids, the opening and
the outline; and, for infrared cameras, `oi.eyelids.edges`: the opening, the landmarks
(the eye's corners and the lids' extremes) and the outline, through lashes and blinks, 0.17 ms a frame
and eye, the first step to read its past through the core's window
([PLUGINS-SPEC 24](PLUGINS-SPEC.md#24-infrared-eyelids-the-first-step-that-reads-over-time), 24.9).
[D136](../decisions/136-an-eyelid-step-under-a-millisecond.md)

**[open]** Which optional eyelid representation, if any, becomes standard.

### 10.6 Torsion

- **Raw:** the rotation of the iris pattern relative to the reference image, in degrees, about the line of sight, **positive
  clockwise as the subject sees** (the top of the eye toward the subject's right shoulder: the right-hand rule about the forward axis),
  the sense every torsion has. It does not depend on how an image is displayed: the image is as a camera facing the eye sees it (a
  mirror's flip is undone in the frames), where that turn shows counterclockwise, and the step reads the iris in the eye's own frame.
- **Calibrated:** part of the eye's orientation (the quaternion, `oi/eye/orientation`), as the Fick T angle and the Listing
  torsion of `oi/eye/angles` (T has the false torsion Listing's law has at oblique gaze, the Listing torsion has not), with the
  same sign (positive = clockwise for the subject). Without a torsion measurement they are NaN: the quaternion keeps Listing's law's orientation, an assumption and not a measure.
- **As built:** `oi.torsion.iris`, against a reference pattern every procedure of the 3D eye model takes
  with the model (1 target when there's none, or by its switch): on the
  ray-traced eyes a median error of 0.02° to 0.07° (95 % within 0.04° to 0.22°, the eyes far off
  the camera's axis or the lids over the iris); on the OpenIris demo videos the two eyes agree
  within 0.7° ([PLUGINS-SPEC 8.5.1](PLUGINS-SPEC.md#851-torsion-from-the-iris-pattern)).

### 10.7 Status and quality

- **Status per eye and per output**, from a fixed list, each with its code (the calibration record's
  `statuses`, shared memory): 0 `not_measured`, 1 `good`, 2 `no_pupil`, 3 `blink`, 4 `out_of_roi`,
  5 `failed`, 6 `no_face`, 7 `cut_short`; and in the recorded data 100 `not_tracked` (the eye's camera
  had no frame), which the table makes and no step does. Every word is one a step produces: a word
  nothing produces is not promised. [D520](../decisions/520-the-columns-beside-the-values-record-only-what-needs-the-images.md)
- **Quality** from 0 to 1, when the stage can estimate it and the output's definition says what
  it means. Recorded as a column only when the definition says so: the pupil's center (how much of
  its edge was seen), the embedding's, the skin's, and both eyes' angles together (1, or less when a reduced model
  stood in for a missing input: the lowest of the eyes').
- **What a recording carries beside the values** (the columns that are not measurements: status,
  quality, labels, counts) follows one rule. **Recorded:** only what needs the frame's images or the
  live run, so a reader cannot rebuild it: status and the qualities above. **Once, not in every row:** what
  is fixed per calibration or session goes into the calibration record or the sidecar (how a gaze model
  was made, `basis`, is on the model in the calibration record). **Not recorded:** arithmetic on recorded
  columns, the sidecar, the record or a constant (a list's count is its items that are not NaN; whether
  a gaze is outside its model's range follows from h, v, the range and 1°). Data columns, even one that is
  arithmetic on others, stay: the record list chooses them by output.
- A frame can have a good pupil and a failed torsion.

## 11. Pipelines

### 11.1 Steps

A profile's pipeline is **steps**: each a component in use (a plugin's or the core's), with its
own ID ([PLUGINS-SPEC 18](PLUGINS-SPEC.md#18-steps-and-connections)).

```
source → frame-set steps → eye steps, for each view → calibrations → analysis
                           (for example: pupil (approx) → glints → pupil (refined) → P4)
```

- **Lists run in that order every frame,** with any number of steps in each: the source's own
  outputs (the step `source`, [22.1](#221-fpgas-and-smart-cameras)), the frame-set steps, the eye
  steps for each view, and the calibrations, on the live thread; the analysis components after the
  sample is published, on their own thread ([7.3](#73-paths-and-threads)).
- **Each input is connected to one step that produces an output with its ID** (the pupil center
  from a pupil center), saved in the profile; by default the first step that produces it, in the
  same list or an earlier one.
- **Several steps may produce the same output** (the blob finder's glints for the eye model, P1
  for P4), and a frame-set or eye stage can be used twice (`oi.glints.blob-2`); a calibration or an
  analysis only once.
- **The order follows from the connections:** in each list a step runs after the steps it reads,
  otherwise in the profile's order. Loops are refused.
- A refined measure is a different measure from the approximate one (`oi/pupil_approx/center` vs.
  `oi/pupil/center`). Nothing is overwritten.
- **Draft:** one list of steps, each component saying what it runs on (a view, an eye, both eyes, the
  frame set), in place of the separate lists
  ([PLUGINS-SPEC 19](PLUGINS-SPEC.md#19-eyes-views-and-where-steps-run-draft)).

### 11.2 Sharing work

- Each measure is computed once per frame and every later step can read it.
- Intermediate images (thresholded, downsampled, a mask, an eye cut out of a face) are outputs of
  the step that makes them, made every frame or not at all, read by later steps, recordable and
  shown in a Debug tab ([PLUGINS-SPEC 3.2](PLUGINS-SPEC.md#32-images)). Debug images, which a
  step makes only for people, in debug mode and only while someone looks, are shown there
  ([UI-SPEC 14](UI-SPEC.md#14-debug)). *Not built:* the images steps hand on in the Debug tab,
  and recording them.
- Steps read the same read-only frame through their views, without copies: a view that is an
  upright rectangle is read in place; any other is resampled by the step that reads it.

### 11.3 Rates and state

- **A step's rate is its own:** the core runs every step on every frame set; a step too slow for
  every frame decides by itself when to work ([PLUGINS-SPEC 6.3](PLUGINS-SPEC.md#63-rates-are-internal)).
  As built, no step does yet, and what the other frames carry is decided when one needs it.
  A slow step runs inline like any other: when the pipeline is slower than the camera, the live
  path skips frame sets (counted) and the recording keeps every frame.
- On the live path, each eye's frames go through in order, so a step can keep state across frames
  (for example eyelid filtering). A jump in a file that plays resets it
  ([16.3](#163-what-any-file-does)).
- **Draft:** steps that declare how much past and future they read, and streams at their own
  rates beside the samples ([PLUGINS-SPEC 23](PLUGINS-SPEC.md#23-time-streams-and-steps-that-read-over-time-draft)).
  *Built:* the window of the past for eye steps (23.8, *As built*): a step declares how far back it
  reads, and the core keeps those samples and hands them over.

### 11.4 Overlays and timing

- **Each step declares its overlay** as marks on its outputs (a spot, a cross, a contour, an
  ellipse, an outline, a square), and the interface draws them from the sample, in the order the
  steps run. The app draws nothing of its own about what was found, and a remote interface draws
  the same ([PLUGINS-SPEC 10](PLUGINS-SPEC.md#10-what-every-component-can-declare)).
- The core times every step automatically ([17.3](#173-how-long-each-step-takes)): the mean of each over the last seconds
  is a command (`pipeline.timing`) and a tab of the app's Details, and over a recording it is in the recording's sidecar. The
  samples file has each frame set's latency; the steps' own times are not saved per frame
  ([D564](../decisions/564-each-steps-time-is-a-mean-always-on-from-clock-reads-in-the-threads-that-run-it.md)).

## 12. Plugins

The plugin contracts are detailed in [PLUGINS-SPEC.md](PLUGINS-SPEC.md). **One rule:** every
plugin declares its inputs and its outputs, by ID, in one `declare()`; that is the whole contract
between plugins, and the types below differ only in what they typically take and give
([PLUGINS-SPEC 2](PLUGINS-SPEC.md#2-one-rule-inputs-and-outputs)). Feedback (an eye model that
helps find the pupil, a torsion reference) goes through **models**, fitted from past frames and
applied from the next one, so outputs only flow forward within a frame.

### 12.1 Types

| Type | Provides | Requires |
|---|---|---|
| **Frame source** | Cameras, what each sees (its views), **capabilities**, and outputs of its own, measured by its hardware with each frame ([PLUGINS-SPEC 9.1](PLUGINS-SPEC.md#91-a-sources-own-outputs)) | — |
| **Pipeline stage** | Outputs, as a step of the pipeline: measures, and the views of the eyes it finds (a face stage) | Outputs from the steps its inputs are connected to, sometimes capabilities |
| **Calibration** | Procedures, the models they fit (eye model, gaze maps, references) and the calibrated outputs (gaze) | Outputs, sometimes capabilities |
| **Analysis** | Events and derived signals ([12.5](#125-analysis-components)) | Samples |
| **File reader** | Another program's recordings, played in place of the cameras ([16.8](#168-files-a-plugin-reads)) | — |
| **Auxiliary sensor** | Timestamped streams (head orientation, triggers…). *Not built;* drafted as a source of its own ([PLUGINS-SPEC 9.2](PLUGINS-SPEC.md#92-sensors-are-sources-draft)) | — |

A plugin may also bring its own output definitions, profiles that use it, and learned model files
([12.4](#124-building-and-loading)).

### 12.2 Capabilities

A short, fixed list:

- **seekable** (video files, recordings)
- **movable ROI**
- **exposure control**
- **hardware timestamps**
- **illuminator geometry** known (needed by P4 or a 3D eye model)

A source that measures something itself says so by declaring those outputs, not by a capability
([22.1](#221-fpgas-and-smart-cameras), [PLUGINS-SPEC 9.1](PLUGINS-SPEC.md#91-a-sources-own-outputs)).
Calibration targets a program shows follow the run's events
([PLUGINS-SPEC 8.3](PLUGINS-SPEC.md#83-targets-and-who-shows-them)). [D473](../decisions/473-stimulus-channel-is-not-a-capability.md)

### 12.3 Rules

- **Requirements name measures or capabilities, never another component.** Torsion requires an iris,
  not a particular pipeline.
- Requirements are checked when a profile loads, with a clear message (for example *"Torsion needs
  `iris`: add an iris stage"*).
- The UI offers only options that fit, and shows why the others don't.
- The remote API applies the same check.

### 12.4 Building and loading

- **A small core, plugins as modules.** The core keeps the engine, the basic sources (synthetic
  eyes, basic and ray traced, the sample videos, video files, webcams, recordings) and one infrared path: its steps
  (`oi.pupil.centroid` and its first pass, `oi.glints.blob`, `oi.torsion.iris`)
  and calibrations (`oi.gaze.eye_model`, with *Calibrate by hand* and *From eye movements*, which also
  sets torsion's reference, `oi.gaze.regression`, `oi.head.reference_fit`), and the head's steps (`oi.head.fixed`, `oi.head.sensor`), so the
  core alone tracks and calibrates. Everything else is a plugin in its own folder of `plugins/`,
  built as a module that every program loads when it starts
  ([PLUGINS-SPEC 17](PLUGINS-SPEC.md#17-loading-plugins)). Eight ship with OpenIris 2:
  `dpi` (dual Purkinje imaging profiles), `events` (saccades and blinks), `eyelink` (EyeLink eye images), `omlab` (OMLab Mobile's recordings), `other_eyes` (profiles of other species' eyes), `sam` (the iris in videos), `smoothing` (zero-phase smoothed gaze), `spinnaker` (Teledyne cameras), `varjo`
  (Varjo headsets) and `webcam` (MediaPipe's face, eyes and irises, and SaccadeJS's gaze).
  [D105](../decisions/105-spinnaker-on-sam-and-smoothing-off.md)
- **Turned on and off for each computer** (Settings · Plugins, `plugins.set`): an off plugin isn't
  loaded, and the profiles that need it are hidden
  ([PLUGINS-SPEC 21](PLUGINS-SPEC.md#21-turning-plugins-on-and-off)).
- **Or built in,** with one build switch (`OPENIRIS_BUILTIN_PLUGINS`), for tests and packages that
  want one file. A plugin registers its pieces with one function (`OI_PLUGIN`) either way.
- **A module must be built for this core:** the same plugin API, the same core headers (a
  fingerprint) and the same compiler and standard library; otherwise it's refused with a message
  saying why ([2](#2-principles), principle 11). A missing plugin never stops the program: what
  needs it says so.
- Plugins with a dependency are **optional build switches** (`OPENIRIS_PLUGIN_<NAME>`), left out
  by themselves when the dependency isn't found, so people without an SDK can still build.
- **A plugin brings what is its own:** the definitions of outputs only it uses, the profiles that
  use it (its `profiles/` folder; the core keeps only those that use the core alone), and its
  learned models (`models/<plugin>/`).
- **Built outside OpenIris 2:** a lab's own plugin is built in its own repository with the plugin
  kit (`find_package(OpenIris2)`) and added to the user's plugins folder
  ([PLUGINS-SPEC 22](PLUGINS-SPEC.md#22-plugins-built-outside-openiris-2)).
- **Design, not built:** a plugin declaring commands of its own (today the core makes the commands
  of a plugin's source) and one optional panel of its own in the interface
  ([PLUGINS-SPEC 10](PLUGINS-SPEC.md#10-what-every-component-can-declare)).

### 12.5 Analysis components

Analysis components work on **samples, not images**. They produce:

- **events:** saccade start and end, fixations, blinks, microsaccades…
- **derived signals:** velocity, filtered position, vergence…

Rules:

- Each component declares whether it's **causal** (uses only past samples, so it can run live) or
  **needs future samples** (offline only).
  A component that isn't causal is refused live.
- **Live events are pushed immediately** to remote clients. Online saccade detection is then
  available to stimulus programs, for saccade-contingent experiments. *As built:* as JSON-RPC
  notifications (and through them to LSL); not yet over UDP or shared memory.
- Analysis components run on their own thread, after the sample is published, so they never delay
  tracking ([7.3](#73-paths-and-threads)).
- Events go to the log (lines of kind `event`), derived signals to extension columns. The sidecar names the component,
  its version and its settings.
- Analysis components can be **re-run offline** on any recording, with different settings, without
  re-tracking. *Not built* ([16.5](#165-reprocessing)): today a recording is tracked again to
  find its events again.
- **Outputs are a special case:** a component that consumes samples and sends them somewhere (a custom
  UDP format, a device) is an analysis component that produces no events. None is built: LSL is a
  program of its own ([14.2](#142-protocols)).
- OpenIris 2 ships simple examples, in the `events` plugin: velocity-threshold saccade detection
  (`events.saccades.velocity`) and blink detection (`events.blinks.status`), both causal.
- **Draft:** analysis components as steps that declare how much past and future they read
  ([PLUGINS-SPEC 23](PLUGINS-SPEC.md#23-time-streams-and-steps-that-read-over-time-draft)).

## 13. Profiles and settings

### 13.1 Profiles

Profiles are the unit users choose: the frame source, the pipeline's steps, the calibration, the
analysis components and all their settings.

- **Built-in profiles** ship with OpenIris 2, are read-only, and are tested (every one loads, in
  the tests). The core's own use the core alone: the basic synthetic eyes, the demo video, the
  latency test. The others come with the plugin they're for, in its `profiles/` folder, and are
  listed only when it's on: the realistic synthetic eyes' rigs, Teledyne (FLIR)
  cameras, Varjo headsets, webcams (MediaPipe, SaccadeJS), videos with SAM
  ([PLUGINS-SPEC 22.4](PLUGINS-SPEC.md#224-profiles-from-plugins)). The start screen groups them
  by plugin ([UI-SPEC 4](UI-SPEC.md#4-setup)).
- **User profiles** start as a copy of another profile, saved whole under a new name. Updates
  improve the built-in profiles without changing anyone's copy.
- **A profile can load a calibration** with it (`"calibration_files"`: calibration records,
  loaded in order, [PLUGINS-SPEC 8.7](PLUGINS-SPEC.md#87-the-calibration-record)). Otherwise loading
  a profile starts uncalibrated. The *Torsion video* profile loads the demo videos' eye models, then
  their torsion reference. Saving a profile doesn't write one: models belong to the subject.
  [D145](../decisions/145-saved-calibrations-match-the-steps-in-use.md), [D228](../decisions/228-torsion-only-with-an-eye-model.md)
- **A profile moves as one JSON file**: Export writes the profile in use to a file, Load adds one to yours
  (`profile.export`, `profile.import`); nothing is bundled, because a saved profile names no calibration
  file. [D581](../decisions/581-profiles-export-to-one-json-file-and-load-from-one.md)
- **A video-only profile** (`"video_only": true`, optional) has no live camera: its pictures exist only as files, so it
  plays files and never starts live tracking. `tracking.start` is refused for it with the reason, while no file is open;
  with a file open (Play, Process) it works as any profile. It is the profile's own declaration, not a plugin's or a source's:
  any profile can say it, a copy keeps it, and loading another profile leaves it. The `eyelink` plugin's two profiles say it
  ([PLUGINS-SPEC 22.4](PLUGINS-SPEC.md#224-profiles-from-plugins)). [D617](../decisions/617-a-video-only-profile-plays-files-and-never-starts-live-tracking.md)
- A frame source can name its default profile. *Not built.*
- Profiles are checked when they load (see [12.3](#123-rules)).

### 13.2 Layers

```
defaults (declared) → profile → changes in this session
the computer's own, beside them: the rig, the folders, the plugins turned on, debug mode
```

- **A profile holds every value it sets.** A user profile is a whole copy, not a layer over a
  built-in one.
- **Rig** settings belong to the computer and its cameras, never to a profile: each camera's lens,
  mirror, place and lights, kept for each camera on this computer (Teledyne cameras by serial),
  from the declared defaults until set
  ([PLUGINS-SPEC 8.9](PLUGINS-SPEC.md#89-the-camera-calibration)). One profile works on every rig
  of the same type. So do the recordings and profiles folders, and which plugins are on.
- **Debug mode** (`debug.enabled`, off), a system setting of this computer's: while it's on, the
  steps' debug images can be shown, each made only while someone on this computer looks at it,
  never recorded or sent ([PLUGINS-SPEC 10](PLUGINS-SPEC.md#10-what-every-component-can-declare),
  [UI-SPEC 14](UI-SPEC.md#14-debug)).
- **Session** changes come from the UI or remote commands while running, and stay unsaved until
  the profile is saved.
- Each value shows which layer it came from. *As built:* only the rig, which says for each camera
  whether its numbers are the defaults, the source's or kept on this computer.

### 13.3 Declared settings

Each setting is declared once, with:

- type, default, range or allowed values, units, help text;
- **static** (needs a restart of tracking) or **dynamic** (applies live);
- an optional check that can reject a value with a message;
- optionally, a **preview** drawn on the eye's image while it changes (a tint, a circle, a range),
  which makes it a subject parameter shown in the Eyes tab; and **groups** of settings that are one
  thing (a rectangle, a size, a point, a place, angles, a range), shown as one row and changed as
  one change ([PLUGINS-SPEC 10](PLUGINS-SPEC.md#10-what-every-component-can-declare)).

Each setting has one path (for example `pipeline.pupil.threshold`) used by the UI, profiles, the
remote API and the logs; a step's own settings are at its address, its ID without the core's `oi`
(`pipeline.pupil.centroid.` for the step `oi.pupil.centroid`,
[PLUGINS-SPEC 25.4](PLUGINS-SPEC.md#254-settings-addresses)). The UI builds its forms from the declarations. Profiles are saved as JSON,
with a schema version (`"openiris2_profile": 6`). Until OpenIris 2 is in use, a renamed setting
has no old name and nothing converts older profiles ([2](#2-principles), principle 12).

### 13.4 Applying and logging changes

- Processing reads a **read-only snapshot** of the settings at the start of each frame. A change
  becomes a new snapshot at the next frame boundary: no locks, no half-applied changes.
- Every sample carries the settings version that produced it.
- **Edits are logged, not individual values.** While a slider is dragged, each value applies live,
  but only *edit started* and *edit finished = value* are logged as events. Analysis can then
  exclude the data recorded while a setting was changing.
- **A person's edits are always logged,** recording or not (the interface's, a remote client's; the
  `settings` category of the log). What the program changes itself, a profile loading or a
  calibration setting the rig, isn't: it has its own entries. Profiles are saved once at the end of
  an edit.
- **A setting says the busiest state it can change in** (`live`): only while idle (it is read when
  tracking starts), while tracking but not while recording (the rig's: a recording's cameras are
  the ones it started with, [PLUGINS-SPEC 8.7](PLUGINS-SPEC.md#87-the-calibration-record)), or any time
  (most). A change in a state it can't be made in is refused, with why, whoever asks.

## 14. Commands and remote control

### 14.1 One command registry

Every action is a command declared once:

- name, typed parameters, result, help text;
- **the states in which it's allowed**;
- whether it's a query (changes nothing) and whether it runs only on the engine's computer
  ([16.6](#166-local-only));
- whether it finishes immediately or runs long (calibration, processing a video), sending progress
  and completion notifications.

*As built:* parameters and results are JSON, checked by each command (no typed schema yet); a long
command returns at once and its progress is read from the status (`calibration.status`,
`finished` in `status`), not pushed.

Every front end dispatches through the registry: UI buttons, keyboard shortcuts, remote clients.
Components register their own commands (move camera, LED on); *not built:* no component adds a
command, and one command chooses any source, the core's or a plugin's (`source.set`,
[PLUGINS-SPEC 25.6](PLUGINS-SPEC.md#256-sources)). Settings are
commands too (`settings.get`, `settings.set`). Every command is logged with a timestamp, except
queries, which change nothing (`pipeline.list`, `status`…), so an interface can ask for them every
frame ([ENGINE-SPEC 6.1](ENGINE-SPEC.md#61-what-the-app-sees)), and a few that log their own way or
come often (settings changes, [13.4](#134-applying-and-logging-changes); playback controls;
reading traces, events and the log).

### 14.2 Protocols

| Channel | Use |
|---|---|
| **JSON-RPC 2.0** over TCP (one message per line; `127.0.0.1:9010` by default) and WebSocket | Commands, replies, and notifications pushed from the server (state changes, settings changes, events, errors); eye images, a few a second (at most 15), for an interface on another computer. *WebSocket isn't built.* |
| **Shared memory** | Live samples on the same computer, written by the live thread: self-describing (the field names in its header, a record of 64-bit numbers per sample, a counter that says when the fields change); readers check a counter before and after copying, so they never block the writer or accept a torn record. Python and C readers. Microseconds of latency. |
| **UDP push** | Live samples over the network, one datagram per sample, as flat JSON keyed like the samples file's columns. Events too: *not built*, they go as JSON-RPC notifications |
| **LSL** | Logging and sync with other devices. Not for gaze-contingent control. A separate program, `openiris2-lsl`, reads the shared-memory channel (and the events over JSON-RPC) and publishes them: liblsl bundles its own copy of the networking library, and the two copies crash in one program. [D430](../decisions/430-lsl-is-a-program-of-its-own.md) |

The details of each channel as built are in [docs/remote.md](../remote.md).

The stimulus program sometimes runs on the same computer as OpenIris 2 and sometimes on another
one. The client libraries (MATLAB, Python, C) therefore hide the channel: the program connects to
an address, and the library uses shared memory if OpenIris 2 is on the same computer, and UDP if
not. Experiment code is the same in both cases. *Not built:* the Python client has both, chosen by
the program (UDP, or a shared-memory reader of its own); the MATLAB client has UDP only, the C
client shared memory only.

The network is rarely the bottleneck: UDP over a direct cable adds about 0.1–0.3 ms, while the
camera and the display take several ms each. The docs recommend two computers on a direct cable
when the stimulus is heavy (so rendering doesn't compete with tracking), and one computer when it's
light.

## 15. Recordings

### 15.1 Session folder

```
subject01_20261115-104207/
  subject01_samples.tsv     one row per tracked frame set: timing, then the recorded outputs
  subject01_samples.json    sidecar: the build, plugins and model files; columns, units, the
                            outputs' definitions, conventions, settings, the source, the steps,
                            a summary
  subject01_events.tsv      what the pipeline found (saccades, blinks…): the types the record list has
  subject01_log.jsonl       the log while recording: marks, settings edits, calibration, models, the program's own lines
  subject01_frames.tsv      timing of every recorded frame, per camera
  subject01_cam0.avi        raw frames, one file per camera (or .oivid, .mkv or .mp4, 15.4)
  subject01_cam1.avi
  subject01_calibration.json  the calibration record in effect when it started: its models, the runs
                            behind them with the frames they were fitted on, and the steps
                            (PLUGINS-SPEC 8.7)
```

Each file's layout is in [docs/file-formats.md](../file-formats.md). *Not built:* a file for each
auxiliary sensor at its own rate (`subject01_imu.tsv`): there are no sensors yet
([PLUGINS-SPEC 9.2](PLUGINS-SPEC.md#92-sensors-are-sources-draft)).

### 15.2 Frame accounting

For every frame number, the session records whether it was delivered by the camera, recorded, and
tracked live. Losses at the camera or USB level are reported separately, because no software can
recover them. *As built,* it follows from the files rather than one table: `frames.tsv` has every
recorded frame of each camera (a gap in its frame numbers is a frame the camera dropped); a frame
set the live path skipped has no row in the samples; each loss is a log entry (`frames`: at
the camera, the recording behind, no free frame in the pool, unpaired, not recorded), and the
sidecar's summary counts them. A live camera that sends nothing at all (unplugged, a headset taken
off or turned off) loses no frame numbers, so it's watched apart: after 2 s without a frame, a
`cameras` entry (`camera`, `seconds`; with the source's reason, `FrameSource::when_no_frames`),
and `frames_again` when it's back; the status bar says it after 1 s (`no_frames_s` in the stats).

### 15.3 Data files

- **TSV** (tab-separated text) with a **JSON sidecar** describing every column. Text can be appended
  while recording, so a crash doesn't lose data. MATLAB and Python read it directly.
- **One version integer for the text files** (`_samples.tsv`, the sidecar, `_events.tsv`, `_frames.tsv`, `_log.jsonl`), written once,
  in the sidecar, as `openiris2_recording`: 1 for the format of the 0.2 conventions. A reader checks it first and refuses a number newer
  than it knows, naming both. As long as the format only grows (a column, a key, a file) it stays; a break raises it and later builds
  still open the older one: the tests open a recording from each release, kept in `tests/fixtures/<tag>`
  ([D567](../decisions/567-the-fixtures-a-file-of-each-format-from-each-release-made-by-the-engine-opened-by-a-test-never-edited.md)). The binary files keep their own versions ([docs/interfaces.md](../interfaces.md)).
  [D526](../decisions/526-one-version-integer-for-the-recordings-text-files.md), [docs/file-formats.md](../file-formats.md)
- **Timing columns,** always: `frame_number` (the frame set's number, from 0: the rows of each camera's `_frames.tsv` whose `set` is it), `time` (the
  set's time, [9.5](#95-clocks)), and `latency` (arrival to published).
- **A column for each field of each recorded output,** named after the output's ID: the eye, the
  ID without `oi/`, the field, list items numbered from 1 (`left_pupil_center_x`,
  `left_pupil_size_area`, `left_glints_2_position_x`, `left_eye_angles_h`,
  `head_angles_h`), and for each output a `…_status` column, and a `…_quality` column
  when its definition says what quality means
  ([PLUGINS-SPEC 3.8](PLUGINS-SPEC.md#38-consumers-recording-streams-remote-clients)). Outputs
  defined by a plugin (`smoothing/gaze`) are recorded the same way. The sidecar gives each column's units,
  description, output, field and the step that made it. They replace OpenIris's general `Int0–7`
  and `Double0–7` columns.
- **Which outputs are recorded:** the profile's record list (`record.outputs`, IDs with
  wildcards). Core outputs were to be always present, NaN when not measured
  ([PLUGINS-SPEC 3.6](PLUGINS-SPEC.md#36-core-outputs)); *as built,* an output has columns only
  when a step makes it and the record list names it. **[open]** Which of the two.
- **Geometry** (the pupil's contour, an outline, a network's embedding) is numbered columns of its
  declared length, with a count of those in use and `NaN` beyond it, when the record list names its
  output by its ID; a wildcard gives the output's status and numbers, not its geometry. What the
  list doesn't name isn't recorded: reprocessing the recording makes it again
  ([PLUGINS-SPEC 3.7](PLUGINS-SPEC.md#37-geometry-types)).
  [D512](../decisions/512-no-shapes-file-geometry-is-columns.md)
- **Glint labels** (`left_glints_1_source`, `left_glints_1_purkinje`) are text columns, empty when
  unknown.
- **Auxiliary sensors** (IMU…) go to their own files at their own rates, not into the samples.
  The Varjo headset's head pose and gaze, given with each frame, are columns like any output.
- Columns are fixed for the whole session.
- **Several producers:** when several steps produce the same output, the first in the order they
  run keeps the plain names; the others' columns end in their step
  (`left_glints_1_position_x__glints_blob_2`,
  [PLUGINS-SPEC 18.8](PLUGINS-SPEC.md#188-files-names-and-commands)).
- **Raw measures are always saved.** Calibrated columns come from the calibration in effect, so a
  session can be re-calibrated offline without re-tracking. *Not built:* today a recording is
  reprocessed, tracked again, to apply another calibration ([16.5](#165-reprocessing)).
- Follows the **BIDS** conventions (column names, sidecar fields) where they exist, so files are
  BIDS-ready. An optional export arranges sessions into a BIDS study layout. **[open]** Not
  checked yet against the current BIDS eye-tracking specification, and the export isn't built:
  the column names follow OpenIris 2's output IDs.
- Small reader libraries for MATLAB and Python load a session as a table with units. *Not built:*
  MATLAB's `readtable` and pandas' `read_csv` read the files directly
  ([docs/file-formats.md](../file-formats.md)).
- Optional export to Parquet or HDF5 at the end of a session. *Not built.*

### 15.4 Video

- **Record fast, compress later.** During recording, write something cheap enough to never fall
  behind: raw frames, or fast lossless compression per frame (LZ4/zstd). Convert to **FFV1 in
  MKV** (lossless, standard, seekable) after the session or in the background.
- Optional lossy H.264/HEVC (GPU encoding) for long sessions. *As built:* H.264 on the CPU
  (`libx264`); no HEVC or GPU encoding. Lossy compression costs torsion: at the default CRF 18 its
  noise from frame to frame nearly doubles ([PLUGINS-SPEC 8.5.1](PLUGINS-SPEC.md#851-torsion-from-the-iris-pattern));
  record lossless when torsion matters.
- `frames.tsv` holds the frame number and timestamps of every frame. They're never inferred from a
  frame's position in the video.
- **As built,** raw frames go to an uncompressed AVI, one per camera (`recording.video_format`
  `avi`, the default): lossless, written by OpenIris itself with no compression to wait for, and
  opened by every video player, MATLAB, Fiji and Python. It is as large as the pixels (720 × 540
  at 500 Hz is 195 MB/s a camera), so it keeps up as far as the disk does; a built-in profile
  whose cameras need more than a normal drive takes keeps `.oivid` in its own settings
  ([the profiles](../../src/core/profiles/README.md)). [D513](../decisions/513-avi-is-the-default-camera-video.md)
- **`.oivid`** is a choice for capture at rates an uncompressed AVI cannot keep up with: an
  OpenIris frame file, each frame compressed on its own with zstd, on a pool of threads (two per
  camera, at most half the cores), with its frame number and timestamps. It's lossless, keeps up at
  1000 Hz, can be read from any frame, and survives a crash up to the last complete frame. **It is
  marked changing: not promised** (no later build owes it a reader, it has no pixel-format field),
  and a recording meant to be kept is converted afterwards. Its layout is documented in
  [docs/file-formats.md](../file-formats.md).
- **Standard videos:** `openiris2-convert` writes FFV1/MKV and H.264/MP4 from the camera videos
  (and `.avi` or `.oivid` back from them), and `recording.video_format` records straight to
  either. Both run the ffmpeg program rather than linking its libraries: nothing to build or ship,
  and any ffmpeg build works. A video's frame i is its camera's i-th row in `frames.tsv`. MP4
  because MATLAB on macOS and QuickTime can't read FFV1. [D431](../decisions/431-standard-videos-by-running-ffmpeg.md)
- **Frames are recorded in their pixel format** ([8.1](#81-pixels-and-color)): `gray8` as one
  plane, `yuv420` as its three planes, which map directly to the codecs' `gray` and `yuv420p`.
  *Not built:* every format is recorded as its luminance, `gray8`.

### 15.5 Checks and warnings

- **Before recording:** disk write speed, USB bandwidth, camera buffer count. Warn before the
  session, not after. *As built* (`recording.check`, shown on the Record button): the free space
  as minutes of recording at the current rate, a measured write speed, and warnings for a
  recordings folder on a USB drive or synced by a cloud service. Not built: USB bandwidth and the
  cameras' buffer counts.
- **During recording:** buffer fill levels always visible, and an alarm if the recording backlog
  grows (the status bar's "recording falling behind"). The free space and the bytes written each
  second are watched, and the recording stops before the disk is full (`recording.keep_free_mb`,
  a `disk` entry).

## 16. Offline processing

Files can stand in for the cameras, and be run in two ways [D354](../decisions/354-videos-and-recordings-play-in-place.md):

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
- **From a profile, chosen:** the stages and their settings, the analysis and calibrations,
  the record list. By default the **profile in use**; another can be loaded while the recording is
  open. **As recorded** is offered as one more profile while a recording is open: the stages,
  components and settings the session was recorded with, from its sidecar. Replaying a session
  exactly as it was is choosing it. It has the settings as they were when recording started;
  changes made during the session are in its log (the `settings` category), not applied
  **[open]**.
- While a recording is open, the profile's camera views, eye regions and models are set aside,
  and come back when it closes. Other settings changed meanwhile are the profile's and stay.
- **A file with no profile of its own** (videos, 16.1; a recording with no steps, such as a
  conversion of another software's files) sets only what the files themselves say: how many
  cameras, what each sees, how the frames are turned. The rest of the rig is the profile in
  use: a change made to it while the file plays, a camera calibrated on it by the iris, is the
  profile's, listed as an unsaved change, saved with it, and kept when the file closes.
  A recording with steps of its own keeps its rig as above (what a recording with a profile should
  do with the changes made while it plays is **[open]**).
  [D601](../decisions/601-a-file-with-no-profile-of-its-own-plays-under-the-current-one-and-its-rig-changes-are-the-profiles.md)

**Calibration.** The recording's models are used, as they were: the recording may not hold the
targets needed to fit again [D432](../decisions/432-replays-use-the-recordings-own-models.md).

- The models in effect when recording started, for every frame: no model changes during a
  recording (nothing runs, loads or resets one while it records,
  [PLUGINS-SPEC 8.7](PLUGINS-SPEC.md#87-the-calibration-record)). The session's calibration record
  (`<name>_calibration.json`, named in the sidecar with its hash) keeps them, the runs they were
  fitted in, frames and all, and the pipeline and calibration steps: it loads as any calibration
  record. [D250](../decisions/250-nothing-changes-while-a-recording-records.md)
- **Compatibility, by output IDs** like the component check (PLUGINS-SPEC 5): the calibrated data
  the recording's calibration made must come from that calibration. A calibration of the
  processing profile that wasn't in the recording, and makes an output that one of the recording's
  calibrations (one that fitted models) made, can't run: tracking won't start, and the
  problem names what would work ("oi.gaze.regression makes oi/eye/angles, which this recording's calibration
  made (oi/eye/model, by oi.gaze.eye_model): use oi.gaze.eye_model, or take oi.gaze.regression out to reprocess
  without it").
- **Other stages may change** (another pupil stage): the calibration reads the same outputs, by ID,
  and runs. The new session's sidecar notes that the models were fitted on measures from other
  stages, so calibrated data may be biased.
- A recording without models gives what live tracking gives without a calibration: defaults, or
  no calibrated data.
- No target is shown while a file plays: a recorded subject can't look at targets.
  **[open]** Fitting again from a recorded procedure, where the recording holds its targets and
  timing. **On a file, as [16.9](#169-reprocessing-what-plays-from-the-playback-bar) says:** one
  target any time, on the next frame; the reference tracker over the whole file; N targets on the
  targets the file gives (its own, or a targets file) or on the subject's fixations in a stretch of
  the file, the targets typed in ([PLUGINS-SPEC 8.8.3](PLUGINS-SPEC.md#883-n-targets-on-a-file)).

**Outputs.** The new session has the columns of what the processing profile makes and records,
nothing else. Outputs the recording had that the new stages don't make aren't copied (they're
still in the original session); new outputs get columns as usual. The sidecar lists both
differences. Measures that came from the source itself ([22.1](#221-fpgas-and-smart-cameras)) can't
be made again from video: the recording gives them back, from its samples file by frame number, as
the step `source` ([PLUGINS-SPEC 9.1](PLUGINS-SPEC.md#91-a-sources-own-outputs)); a frame the
live path skipped while recording has no row, and gives *not measured*.

**Views from a face stage.** A recording keeps what each camera sent, and what each camera saw.
The eye views of a camera that saw the face come from the processing profile's face stage, run
again on the recorded frames; a profile without one can't find the eyes, and the component check
says so.

**Marks.** The recording's marks (from the stimulus program, the interface) are replayed at their
frames: shown as the file plays, and written to a new session with their frame numbers. The rest of
its log (commands, settings edits, calibration) stays with the original, and so do the events the
analysis found (saccades, blinks): the processing profile's analysis components find them again.

### 16.3 What any file does

- A video or a recording is a **seekable** frame source: play, pause, seek, step.
- A video or a recording is processed as it was live: what the source delivered (after its flips,
  eye split, post-processing) is what was recorded, and is what's replayed.
- A recording plays from its `.avi` or `.oivid` frame files. One recorded as `.mkv` or `.mp4`
  ([15.4](#154-video)) plays after `openiris2-convert --to avi`; the message says so.
- A jump (a seek, a step other than one frame on, a file starting again) resets the stages that
  keep state, and the sample says so.

### 16.4 Playback

- At the file's frame rate, or as fast as possible; looping or not. A file that played to its end
  starts again from the beginning when tracking starts again.
- **While paused, the current frame is processed again and again** (about 30 times a second), so
  a changed setting shows at once: tune a pipeline on a hard frame. The frame is read again from
  the file each time (decompressing an `.oivid` frame is fast); a cache can come if a codec needs
  one.
- **Recording during playback records everything:** every processed sample, the repeats of a
  paused frame included. Each row has its position in the file (`source_position`) and the
  settings version that made it, so analysis can tell the repeats apart. The sidecar says what was
  played (`derived_from`). [D433](../decisions/433-recording-during-playback-records-everything.md)
- Frame numbers during playback count the frames delivered (they must keep going up for the frame
  sets to be matched); the position in the file links each sample to the recorded frame.
- **Several cameras play together:** each camera's file is read on its own thread and the frame
  sets pair the cameras' n-th frames, so what the n-th frame shows is decided by n, the same for
  every camera (`PlayTogether`): a seek, a pause or a resume applies from the next frame none has
  delivered, tracking starting again starts every camera from the same frame, and the n-th frame
  is due at the same time for all, so a camera behind catches up (a video's first read after a
  seek can take half a second or more on a busy computer). A video's seek lands on the frame
  itself, not a key frame near it. [D399](../decisions/399-playing-several-cameras-files-they-seek.md)

### 16.5 Reprocessing

- Runs the file **from start to end**, as fast as the machine allows. Reading waits for
  processing, so **no frame is skipped**, and nothing scrolls it: pause, seek and step are refused
  until it stops.
- **Always into a new session folder,** never overwriting: in the recordings folder, named as any
  recording (default name `reprocessed`), without raw video (it's in the original). The sidecar's
  `derived_from` says what was reprocessed (the folder, the session, the build that recorded it,
  or the videos), with which profile, and what differs (outputs, stages before the calibration).
- **A recording's timing is kept:** each sample has the recorded frame number and set time (the sidecar keeps each camera's raw time at
  zero, so a replay has the same times), so the new samples line up with the original events and with other data recorded at
  the time. Events the analysis components find again are dated on that clock too (decided when the
  sample they were found on arrived); the reprocessing's own messages (started, stopped) are on the
  engine's clock. The live path's latency isn't measured.
- Every recorded frame set is tracked once, so a reprocessed session is complete even where the
  live path skipped frames when it was recorded. Analysis components see every sample.
- From the interface, the command `processing.run`, or `openiris2-process` (one session or video
  at a time). When processing fails (a step throws, the engine goes to its error state),
  `openiris2-process` prints the error and exits with status 1; the new session's folder stays,
  its events saying why, with the samples it got (often none).
- **[later]** Analysis components run again on recorded samples without tracking again; batches of
  folders.

### 16.6 Local only

Playback and reprocessing run only on the engine's computer: they read its files, and following a
video's frames from another computer isn't worth it
[D434](../decisions/434-playback-and-reprocessing-run-locally-only.md). The
remote API doesn't list their commands, and refuses them with a message saying they run only on
the engine's computer ([ENGINE-SPEC 7.3](ENGINE-SPEC.md#73-files-and-paths)). `openiris2-process`
runs its own engine, so it isn't remote.

### 16.7 Commands

| Command | Does | Allowed |
|---|---|---|
| `playback.videos {files, loop}` | Videos replace the cameras, one per camera ([16.1](#161-videos-replace-cameras)). | Idle (or Error) |
| `playback.open {path, as_recorded, loop}` | Opens a recording as the source: an OpenIris session's folder ([16.2](#162-replaying-a-recording)), or another program's a plugin reads ([16.8](#168-files-a-plugin-reads)); with `as_recorded` (OpenIris recordings), also loads the profile *As recorded*. | Idle (or Error) |
| `playback.close` | Back to the profile's cameras: its camera views, eye regions and models | Idle (or Error) |
| `playback.play`, `.pause`, `.seek {position}`, `.step {frames}` | Playback controls ([16.4](#164-playback)) | Tracking, Recording; not while reprocessing |
| `processing.run {path} or {files}, name, profile, as_recorded` | Reprocesses into a new session ([16.5](#165-reprocessing)), with the profile in use or the one named; returns its folder at once, `finished` in the status says when it's done. While a file plays, stops it and reprocesses it with what's in effect ([16.9](#169-reprocessing-what-plays-from-the-playback-bar)) | Idle (or Error), Tracking a file |
| `profile.load {"name": "As recorded"}` | The recording's own stages, components and settings | Idle, a recording open |

All are local only. The status says what is open: `playback` (`kind`, the ID of the source that plays: `oi.cameras.video`,
`oi.cameras.recording` or a file reader's such as `omlab.cameras`; the files or folder, the session, its `title`, `reprocessing`), with `seekable`, `paused`, `position` and
`frame_count` for the playback bar.

- **The sample videos** (the source `oi.cameras.samples`), played in a loop, stand in for live cameras. They're
  a source of their own (not seekable, frames numbered like a camera's), chosen and recorded like
  cameras, not playback.

### 16.8 Files a plugin reads

The first reader is the `omlab` plugin's, for OMLab Mobile's recordings ([OMLAB-SPEC](OMLAB-SPEC.md)); the `eyelink` plugin's two
are for the eye images of an EyeLink 3 and of an EyeLink Glasses saved as folders of JPEGs (`eyelink.cameras.eyelink3`,
`eyelink.cameras.glasses`, [D612](../decisions/612-the-eyelink-plugin-reads-eye-images-saved-as-folders-of-jpegs.md)): one camera
that sees both eyes, the device's own times and numbers, the rig the pictures say (the EyeLink 3's arrive mirrored). Its two profiles to process them with
([D615](../decisions/615-the-eyelink-profiles-are-on-the-standard-cameras-with-the-pictures-own-size-and-one-assumed-scale.md)) are on the standard cameras that
stand in for the file, since a profile cannot name a reader.

- **A plugin may add a kind of file that plays in place of the cameras,** as videos and recordings
  do: a recording another program made. It registers a reader: its family and method, from which the
  engine composes its ID (`omlab.cameras`, [PLUGINS-SPEC 25.6](PLUGINS-SPEC.md#256-sources)), a title ("OMLab
  Mobile recording"), whether a folder or file is one of its own, and a seekable source made from
  it: its frames and their times, what each camera saw, its own outputs
  ([PLUGINS-SPEC 9.1](PLUGINS-SPEC.md#91-a-sources-own-outputs)) and its messages, replayed as
  events at their frames. [D458](../decisions/458-plugins-add-kinds-of-file-that-play.md)
- **Like a recording, it describes the source,** and a profile the processing (16.2). It has no
  calibration models of its own: those in effect are the profile's, as with videos.
- **One command opens any file but videos:** `playback.open {path, as_recorded}`. The engine asks
  each reader, its own recordings' first; a path none knows is refused, naming the kinds it knows.
  Videos are opened by `playback.videos`: one per camera.
- **The rest is as for any file:** playback, reprocessing into a new session with the file's own
  timing, local only. The status's `playback.kind` is the reader's name; the sidecar's
  `derived_from` names it and the path.

**As built:** `FileReaderRegistry` (playback.hpp): a plugin registers a `FileReaderInfo` (name,
title, `recognizes`, `read` giving a `RecordedSession` with `replays_models` false, `open` giving the
seekable source); it's taken out with its plugin (PLUGINS-SPEC 21). `Tracker::open_file` opens an
OpenIris session (`is_recorded_session`: a `<name>_samples.json`), else the first reader
that recognizes the path; what its cameras see is the source's, the profile's eye regions are set
aside, its models stay. `processing.run {path}` reprocesses with the file's own frame numbers and
times (`recorded_timing`); *As recorded* is offered only for OpenIris recordings, and
`playback.open` with `as_recorded` on another file is refused. The status and `playback` carry the
reader's `title`; the app names the file by it ("The OMLab Mobile recording … in place of the
cameras"). `bgr_to_gray` (video_source.hpp) gives components the core's gray conversion.

### 16.9 Reprocessing what plays, from the playback bar

**Status:** *Not built:* the file's own target for one target.

**The workflow:** play a file to adjust the settings; while it's paused, perhaps calibrate on one
target; then reprocess the whole file with those settings and that calibration, from one button,
there.

- **Reprocess on the playback bar,** at its right end, while the file plays or is paused (greyed
  while recording: stop recording first). **Every Reprocess asks first:** a dialog says what will
  happen (every frame, how many; the profile's steps and the settings as they are; which
  calibration: the recording's own, the one in effect now and its models, or none; the folder of
  the new session, the original unchanged; and, from the playback bar, that playback stops and
  comes back paused where it is), with **Reprocess** and **Cancel** (Esc). The keyboard's shortcuts
  do nothing while it's open. Then tracking stops, and the whole file is reprocessed from its first
  frame into a new session (16.5), with the settings in effect and the calibration in effect now.
  The bar becomes the progress bar. When it's done, the app opens the file again, paused where it
  was. [D356](../decisions/356-every-reprocess-asks-first-in-a-dialog.md)
- **The command:** `processing.run` is also allowed while a file plays (it stops tracking first;
  refused while recording). It has no parameter for which models apply: that follows from whether
  one was fitted on the file while it played (next).
- **The calibration in effect now, for the whole file.** Models fitted or shifted while the file
  played apply from the first frame.
  - Videos and files a plugin reads have no models of their own: the models in effect are the
    profile's, and nothing changes for them.
  - A recording: as recorded (16.2), until a model is fitted, shifted, reset or loaded on it while
    it plays (one target, N targets on a file, the reference tracker,
    [OMLAB-SPEC 5.1](OMLAB-SPEC.md#51-arkit-as-the-teacher), or *Load a calibration…*: a
    calibration made on one file calibrates the others). From then on the models in effect now
    apply to every frame, and the recording's own models stop being put back, when it plays again,
    when it jumps (a reset model stays reset) and when reprocessing, until another file opens or it
    closes (`calibrated_on_file_`). An event says so, and the new session's `derived_from` has
    `calibration` ("fitted on this file while it played").
    [D459](../decisions/459-models-in-effect-now-apply-to-the-whole-file.md)
- **Procedures on a file:**
  - **One target runs any time, playing or paused; no target is shown;** the next frame processed
    is the subject looking at the center. The fits take at least three frames against noise live:
    the one chosen counts three times, so the fit is that frame's; the result says one frame. The
    app never opens the target window over a file, and Calibrate says so.
    [D460](../decisions/460-one-target-on-a-file-any-time-no-window.md)
  - **One target over a stretch of the file:** `calibration.start {component, procedure,
    "window": [first, last]}` with a procedure of one target runs those frames through as fast as
    possible (ten seconds of the file at most, 500 frames), each the subject looking at the target,
    every one kept with the images its component reads; the component fits them as live, the result
    says the window, and the file plays again paused where it starts. The torsion reference then
    takes the best of them (PLUGINS-SPEC 8.5.1): the *Torsion video* profile's, of frames 190 to 240,
    the steadiest look. Without a window, the next frame. *Not built:* choosing the stretch in the
    app (its progress shows there). [D488](../decisions/488-one-target-over-a-stretch-of-a-file.md)
  - **N targets on a file** ([PLUGINS-SPEC 8.8.3](PLUGINS-SPEC.md#883-n-targets-on-a-file)): on
    any file, *Start calibration* of a grid asks where the targets were, unless the file gives its
    own (`oi/target`).
    - **A targets file** (*Load targets file…*, or `targets_file` in the command): the whole file
      runs through as fast as possible, collecting at each target from when it appeared plus the
      settle time to when it ended, and the grid's fit runs. The playback bar says "Calibrating on
      the file's targets"; then the file plays again, paused where it was.
    - **The file's own `oi/target`** (OMLab Mobile's demos): the same, with nothing asked.
    - **I don't have it:** a stretch of the file (from the frame shown, a minute at most) as fast
      as possible; the subject's fixations are found and grouped by target; the person types in
      each target's angles (the grid's suggested), discards what isn't a target, and the grid's
      fit runs. The playback bar says "Finding the subject's fixations"; then the file plays again,
      paused where the stretch starts.

    Once fitted, the models hold for every frame, as one target's.
    [D194](../decisions/194-n-targets-on-a-files-fixations.md),
    [D608](../decisions/608-a-grid-on-a-file-asks-where-its-targets-were-a-targets-file-is-one-answer.md)
  - A calibration taught by another tracker (`oi/eye/reference`: ARKit's gaze in OMLab Mobile's
    recordings) runs through the whole file, as fast as possible, writing nothing
    ([OMLAB-SPEC 5.1](OMLAB-SPEC.md#51-arkit-as-the-teacher)).
  - *Not built:* the file's own target for one target (where the file says its target is:
    `oi/target`, [OMLAB-SPEC 4](OMLAB-SPEC.md#4-the-apps-data-with-each-frame)).

**Questions**

2. **One target on a paused frame:** the center only; the center or the file's target; or a
   position typed in? *As built:* the center only, for now, on the next frame, playing or paused.

## 17. Timing and latency

### 17.1 Timestamps

- Each frame carries the camera's hardware timestamp and the host arrival time. The core fits the
  mapping between the two clocks continuously, including drift. *Not built* (with matching by
  time, [7.3](#73-paths-and-threads)): both times are recorded, unfitted.
- Each sample carries per-stage timestamps: arrival, processing start and end, published. The
  files and streams carry the latency (published minus arrival).
- LSL, data files and remote clients all take timing from this single source.

### 17.2 Built-in latency test

Based on Anderson, Cooper & Otero-Millan (2026), *A method for measuring closed-loop latency in
gaze-contingent rendering without extra equipment*, Behavior Research Methods 58, 16,
https://doi.org/10.3758/s13428-025-02864-3.

The tracker is pointed at a screen showing two simulated pupils. The first moves along a set path.
The second is drawn at the measured vertical position of the first. The time lag between the two
recorded traces is the latency of the whole loop: camera, processing, transmission, rendering and
display. No extra hardware is needed, but a real camera is.

**As built:** the paper's three analyses, run on a simulated loop whose true latency is known
(`openiris2-latency`, and the Latency test tool in the app's main menu): they recover it within
0.1 ms, and added delays show up as in the paper's validation
[D297](../decisions/297-latency-test-is-a-tool-not-a-profile.md). Not built: the test on a
real camera, either mode below, the breakdown, saving the result with recordings, and a command
for it ([ENGINE-SPEC 9](ENGINE-SPEC.md#9-steps): the app runs it directly, on its own engine
only).

- **Two modes:**
  - **OpenIris alone:** OpenIris 2 draws the pupils in its own full-screen window. This measures
    OpenIris and the display.
  - **The real experimental loop:** reference clients (a port of the
    [MATLAB/Psychtoolbox script](https://github.com/mattanderson94/Measure-Gaze-Contingent-Latency),
    and a Python/PsychoPy version) use the same push channel as real experiments.
- **The paper's analyses, built in:** matching each display update (gives the distribution),
  cross-correlation (one robust number), and the velocity-based estimate for tracker rates close to
  the display rate.
- **The breakdown:** the end-to-end result minus OpenIris's internal stage times gives the part
  outside OpenIris (exposure, transfer, rendering, display).
- The last result is saved with each recording, for methods sections.
- Docs note: displays emit little infrared, so trackers with an IR filter may need it removed.

### 17.3 How long each step takes

The core times every step, always, with the steady clock the timestamps use: the thread that runs a step reads the clock when the
step before it ends and when it ends, and writes what each took into a ring of its own, which anyone reads without a lock and
without stopping it. A frame set's record (the live thread's, written after its sample is published, so it adds nothing to its
latency) holds the time of each part of the live loop; the threads off the live path write their own. The rings keep about ten
seconds of frame sets. What is read is a **mean**, over the last ten seconds by default, per step and per eye where a step runs
per eye: its time when it ran, the fraction of frame sets it ran on, and its **share** of the frame period (the cameras' rate's:
its time times how often it ran, over the period). [D564](../decisions/564-each-steps-time-is-a-mean-always-on-from-clock-reads-in-the-threads-that-run-it.md)

- **The live path adds up.** A frame set's process time is the sum of the source's own outputs, each frame-set step, the eyes, each
  calibration's `apply`, and *everything else* (what the live thread does besides the steps: waking the right eye's thread and
  waiting for it, locks, the views of a camera that sees both eyes). The eyes run at the same time, the left on the live thread
  and the right on a helper, so the eyes' part is the steps of the **slower eye**, frame by frame; each eye step is listed for each
  eye. Means add up, medians and percentiles do not: the mean is the figure the parts share, and the only one kept.
- **Off the live path,** each on its own thread and listed apart, never added to the process time: the steps that read ahead
  ([PLUGINS-SPEC 23.3](PLUGINS-SPEC.md#233-the-direction)), the analysis steps, and what a calibration's procedure does
  with each sample while it runs. Their share is of the frame period too (a step that runs on every sample takes its time from each
  frame); a sample the thread had no time for is a run it did not make.
- **What it cannot tell.** The time is wall-clock, from a step's start to its end: a step that waits for another thread, a lock or
  the operating system counts the wait, and the figure cannot say working from waiting; a step descheduled for a millisecond looks a
  millisecond slower. What a step does for the pipeline (its window of the past, its debug images) is in its time. Fits and other
  one-off work of a calibration are not steps of a frame and are not timed.
- **Its own cost** is measured by a test, not assumed (`tests/test_step_timing.cpp`): about 35 ns a step and 30 ns a record, about
  0.5 µs a frame set for a profile of eight eye steps, against a frame of 1000 µs at 1000 Hz. It is always on.
- **Where it is.** `pipeline.timing` ([ENGINE-SPEC 5.4](ENGINE-SPEC.md#54-status), [remote.md](../remote.md)); the Timing tab of the
  app's Details ([UI-SPEC 7](UI-SPEC.md#7-always-visible)); and, over the whole recording, `summary.step_timing`
  in the sidecar ([file-formats.md](../file-formats.md)). The command and the key are *changing*
  ([interfaces.md](../interfaces.md)). Per-frame step times are not recorded.

## 18. User interface

The interface is detailed in its own document, [UI-SPEC.md](UI-SPEC.md): **Setup** while idle
(a profile, a source, Start, Play or Process); while tracking, four tabs in the order a session
goes: **Cameras** (the whole frames), **Eyes** (each eye with its own subject parameters),
**Calibrate** (the procedures, the models in effect, the gaze over the targets) and **Monitor**
(trace panels the profile chooses, saccades and blinks, camera thumbnails); and the **Settings** window (Profile, with its views Settings,
Rig and Data pipeline; Plugins; System).

- **Dear ImGui + ImPlot**, a client of the engine: in the same process (the default), or connected
  to an engine on another computer through the remote API, with the same code
  (`openiris2 --connect host:port`). How is in [ENGINE-SPEC.md](ENGINE-SPEC.md).
- Camera views with the overlays each step declares ([11.4](#114-overlays-and-timing)). Live
  traces at full rate. Settings forms built from the declarations. Calibration views. Status:
  latency, lost and skipped frames, the recording falling behind; the frame rates, the pool and
  the recorder's queue in a Details window.
- **Plugins add their own panels** with a single draw function. *Not built:* everything a plugin
  shows comes from its declarations (settings, previews, overlays, outputs as trace panels).
- **A Debug tab,** in debug mode, shows the steps' debug images ([11.2](#112-sharing-work),
  [UI-SPEC 14](UI-SPEC.md#14-debug)); not yet the images steps hand on.
- The UI runs every action through the command registry, so everything the UI does can also be done
  remotely, and reads everything it shows from commands and notifications, so everything it sees can
  be seen remotely. *The exception:* the latency test, run directly on the app's own engine.
- The core can run without the UI (headless, `openiris2-serve`), controlled remotely.

## 19. Technology

| Area | Choice |
|---|---|
| Language | C++20 |
| Build | CMake; dependencies fetched at pinned versions with their SHA-256 (`FetchContent`, `cmake/deps.txt`), OpenCV and ffmpeg from the system. A CI workflow for Windows, Linux and macOS, with ThreadSanitizer and AddressSanitizer + UBSan on Linux, switched off for now |
| Image processing | OpenCV (Apache-2.0), only the modules needed (core, imgproc, imgcodecs, videoio; dnn and calib3d for MediaPipe) |
| Video | The ffmpeg program, run rather than linked (FFV1/MKV, H.264/MP4, [15.4](#154-video)); frame files compressed with zstd |
| Learned models | ONNX Runtime, prebuilt per platform; MediaPipe's networks through OpenCV's DNN module ([PLUGINS-SPEC 16](PLUGINS-SPEC.md#16-learned-models)) |
| Sync and streaming | liblsl, in its own program (`openiris2-lsl`); asio for the network |
| Settings and JSON | nlohmann/json |
| UI | Dear ImGui + ImPlot, on GLFW; native file dialogs (nfd) |
| Documentation | Markdown in `docs/`; the manual (`docs/manual/`) is checked against the code by `scripts/manual.py`. The website, `https://omlab.berkeley.edu/OpenIris2/`, is MkDocs with the Material theme, made from the files `mkdocs.yml` lists (a file not on the list is not published) and published on GitHub Pages by `.github/workflows/docs.yml` ([D555](../decisions/555-the-website-is-mkdocs-material-built-from-docs-by-a-workflow.md)). Its pictures and short movies are made by recipes (`docs/manual/media`), the app's screens by the app itself (`--frames`, [D556](../decisions/556-the-app-saves-frames-and-the-home-page-shows-it-on-the-demo-video.md)). The user manual is two guides, one for recording sessions and one for setting up profiles ([D557](../decisions/557-the-user-manual-is-two-guides-recording-and-profiles.md)); the front page and the menu are OpenIris's: Get started, User manual, SDK manual, Report a bug ([D558](../decisions/558-the-sites-front-page-and-menu-follow-openiris-get-started-user-manual-sdk-manual.md)); the pages do not talk about promises: what the reference lists is what is promised, and the ledger is not on the site ([D559](../decisions/559-the-website-does-not-talk-about-promises-the-reference-is-what-is-promised.md)); the home page shows the two eyes in a movie, then a thumbnail for each goal in a grid of three, the rig, the eye model and the pipeline first, each leading to the page that explains it ([D561](../decisions/561-the-home-page-shows-the-two-eyes-then-the-rig-eye-model-and-pipeline-large-then-a-picture-for-each-other-goal.md), [D562](../decisions/562-the-goals-on-the-home-page-are-thumbnails-in-a-grid-of-three-the-rig-the-eye-model-and-the-pipeline-first.md)) |
| Logging | OpenIris 2's own ([19.1](#191-log)) |
| Tests | Catch2 |
| Cameras | The makers' SDKs, each in its own plugin and an optional build target: Spinnaker's C++ API (Teledyne cameras), Varjo's Native SDK |

**License.** AGPL-3.0-or-later (the old OpenIris is AGPL-3.0) for the core, the app, the tools, the
plugins and the SDK: a plugin that links the core is covered, and there is no plugin exception. MIT
for the clients (`clients/`); CC BY 4.0 for the documentation and the sample videos; each learned
model under its own license, in its folder. Outside code is taken only under a contributor agreement
(a CLA or an assignment), which does not exist yet
([D554](../decisions/554-the-license-is-agpl-3-or-later-clients-mit-docs-cc-by.md)).

### 19.1 Log

Every run of the program (and of the long-running tools) writes a **log**: one file per run,
`<data folder>/logs/<program>_<date>_<time>.jsonl`, the newest 30 kept.

**One log, with categories.** The log has everything the program says that isn't the pipeline's
output, one JSON object a line (JSON Lines): `time`, `level`, `category`, `thread`, `message`, and
when the line is on the data's timeline (made while tracking) `frame` and `host_time`, and `data` when
it has fields. The `category` says what it is: `mark` (a message from a stimulus program or an
interface), `settings` (an edit, always logged), `command`, `calibration`, `model` (fitted, loaded,
reset: the model in `data`), `state`, `frames` (frames lost), `disk`, `cameras`, `plugins`,
`remote`, `core`… so a program that wants some filters on it. What the pipeline finds (saccades,
blinks: [PLUGINS-SPEC 3.9](PLUGINS-SPEC.md#39-events)) is an output, not a log line: a recording keeps
it in its events file, the types the record list has. While recording, every line also goes to the
session's own copy, `<name>_log.jsonl`, in the same form. A crash report's lines are not in this form.

The **data folder** holds recordings, profiles and logs (a calibration is saved where the person
chooses, [PLUGINS-SPEC 8.7](PLUGINS-SPEC.md#87-the-calibration-record)): `~/OpenIris2`
(`%USERPROFILE%\OpenIris2` on Windows), where no cloud service syncs by default; `$OPENIRIS_DATA`,
when set, instead (the tests set it to a temporary folder). Recordings are large, and a synced folder uploads
them and may remove them from the disk until opened (iCloud Drive syncs `~/Documents` on many Macs,
OneDrive on many PCs). A computer whose `~/Documents/OpenIris2`
already holds sessions or profiles keeps using it: nothing is moved (*to remove*: a compatibility
with an older OpenIris 2, against [principle 12](#2-principles)). When the recordings folder is
synced, or on a USB drive, the log says so once and the app says so beside the recordings
folder: a warning only, the folder is the person's to choose
[D454](../decisions/454-data-folder-outside-cloud-sync-warning-only.md). The app remembers the folders chosen on its
computer. It's separate from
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
  stage. Two kinds: flat drawings, fast enough for the headline rates (the source `oi.cameras.synthetic`), and
  **rendered eyes**, a physical eye model ray traced with refraction, P1 to P4, a textured iris,
  lids and lashes ([RENDERED-EYE-SPEC](RENDERED-EYE-SPEC.md), `oi.cameras.rendered`).
- **Regression tests** on sample videos: results must not change unexpectedly. *As built:* a
  synthetic recording reprocessed and compared with stored results (`tests/test_golden.cpp`); not
  yet on the sample videos.
- **Every built-in profile** runs in CI on synthetic eyes and sample videos. *As built:* every
  built-in profile loads, in the tests; the CI workflow is switched off, so the tests (`ctest`)
  run before each commit on a developer's machine, and under the sanitizers when the CI runs.
- **Timing tests:** latency and drop counters under load, at the target rates (the `[realtime]`
  tests, run alone).
- **Recording integrity tests:** kill the process mid-recording and check what survives. *As
  built:* a frame file cut short reads up to its last complete frame; killing the process isn't
  tested yet.
- **Each plugin's tests** are in its folder, built and run with the core's.

## 21. Compatibility and code

This is compatibility with the **old OpenIris**. Within OpenIris 2 there is none until it's in
use ([2](#2-principles), principle 12).

- **Old data files:** a **converter** turns OpenIris data files into the new format (TSV + sidecar,
  new column names). *Not built.*
- OpenIris 2 doesn't re-process OpenIris videos and doesn't write the old data layout. OpenIris
  itself stays available for old work. (The OpenIris sample videos play as a source of their own,
  [16.7](#167-commands).)
- The engine doesn't speak the old OpenIris's text protocol (TCP 9002, UDP 9003). No client speaks it either: Arume's eye tracker class (`VOG`) has a version for OpenIris 2 in `clients/matlab/arume` ([D507](../decisions/507-engine-drops-the-old-text-protocol.md), [D532](../decisions/532-arume-gets-a-vog-class-for-openiris-2-not-a-text-protocol-translator.md)).
- **Code is written fresh from this specification.** Specific proven algorithms (for example the
  pupil, glint and torsion tracking of OpenIris) may be ported later, case by case, with the
  agreement of their copyright holders where needed. Plugins that redo another lab's or program's
  method (P4 after Ryan Ressmeyer's OpenIrisDPI, the Varjo headsets after the lab's VarjoOpenIris)
  are new implementations from a reading of it, and say so ([P4-SPEC](P4-SPEC.md),
  [VARJO-SPEC](VARJO-SPEC.md)).
- The project keeps the name **OpenIris 2**.

## 22. Doors kept open

Smart cameras (22.1), scene cameras (22.3) and retinal images (22.4) aren't goals for now. Small
boards (22.2) are goal 6 ([1](#1-mission-and-goals)), not yet built
[D461](../decisions/461-embedding-on-a-small-board-is-a-goal.md). The design must not close any of them off: each one
rests on a small decision taken now that costs little.

### 22.1 FPGAs and smart cameras

Some hardware tracks on the camera itself (an FPGA or an on-sensor processor), at kHz rates.
OpenIris 2 won't target FPGA development, but it can host such devices:

- **A frame source may deliver measures, not just frames.** It declares the outputs it gives (for
  example `pupil` and `glints`), as a step does, and is the step `source` that other steps' inputs
  connect to ([PLUGINS-SPEC 9.1](PLUGINS-SPEC.md#91-a-sources-own-outputs); a Varjo headset's
  source gives its head pose and gaze this way). Nothing computes them again unless a profile has a
  step that does; steps that read them (torsion, P4) can still run, if the source also sends
  images.
- **Images are optional.** A source may send measures only, measures with images at a lower rate,
  or full images. Recording saves whatever arrives.
- Source-provided measures carry the same timestamps and the same frame accounting as everything
  else, so recordings, streaming, calibration and the latency test work unchanged.

### 22.2 Embedded Linux boards

Small Linux boards (Jetson Orin, Raspberry Pi 5, RK3588 boards) could run the core as a headless
tracker by the setup, controlled from the app on another computer (goal 6). Constraints from day
one:

- The core has no desktop dependencies. The UI is separate and headless mode works
  (`openiris2-serve`).
- No x86-only optimizations without an ARM fallback.
- CMake cross-compiling, and an **arm64 Linux build in CI**, so portability never quietly breaks.

**Where it stands:** nothing in the code is x86-only, and ONNX Runtime's ARM Linux build is wired
in. Missing: a Linux build that has ever run, cross-compiling, the arm64 build in CI (the CI is
off), real-time priority on Linux ([7.3](#73-paths-and-threads)), and a board's measured rate
([roadmap](../roadmap.md), Platforms). No camera videos are recorded on a board: the samples are,
and the app on the other computer sees the eyes through the images it already streams
([14.2](#142-protocols)).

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
  - optional scene processing as components (markers, objects).
- Head-mounted rigs usually carry an IMU, which is already an auxiliary sensor.
- Scene video is often large and color ([8.1](#81-pixels-and-color)). Its compression is chosen separately from the eye videos
  (for example H.264/HEVC), since lossless isn't usually needed there.

**As built:** a camera can say it sees the scene, and its frames are handed on as `oi/image/scene`
for a step to read; but every camera is in the synchronized group, at one rate, so a scene camera
at another rate is refused until free cameras and the clock mapping exist
([7.3](#73-paths-and-threads)).

### 22.4 Retinal images

Some systems track the eye from images of the retina instead of the front of the eye: fundus
cameras, scanning laser ophthalmoscopes (SLO, TSLO, AOSLO). Eye movements are measured by
registering each image against a reference. The design keeps this possible:

- **Frames have a `retina` role** ([8](#8-data-model)), recorded like any other.
- **Retinal steps,** next to those for the front of the eye ([11](#11-pipelines)): reference
  image → registration (translation, rotation) → what reads the registration. They are steps like
  any other, reading the retinal frames (`oi/image/retina`) as a face stage reads the face camera's;
  a new kind of image needs no fixed list of its own.
- **Retinal measures** join the core list when the first retinal stage is written: retinal
  displacement (x, y, in px and degrees), rotation (torsion), registration quality (for example the
  correlation peak).
- **Faster than the frame rate:** scanning systems build each frame line by line, so registering
  strips of a frame gives several samples per frame (for example 30 Hz frames → 960 Hz
  samples). A stage may therefore produce more than one sample per FrameSet, each with its own
  timestamp, and the recorder writes one row per sample. *Not yet:* a step writes one sample per
  frame set; steps that write streams, several values per frame set, are drafted in
  [PLUGINS-SPEC 23](PLUGINS-SPEC.md#23-time-streams-and-steps-that-read-over-time-draft), with
  the first retinal step.
- **As built:** a camera can say it sees the retina, and its frames are handed on as
  `oi/image/retina`; no retinal step exists.
- **Calibration** maps retinal displacement to eye rotation from the optics (degrees per pixel),
  usually without a gaze calibration.

## 23. Open questions

Questions that need a decision, not work that is decided and not yet built (that is marked *not
built* where it's described, and planned in the [roadmap](../roadmap.md)). Gathered 2026-11-15.

### 23.1 In this specification

1. **Windows and Linux reference machine,** needed now that real cameras run. See
   [6.1](#61-reference-machine).
2. **Optional eyelid representation:** lid profile, landmarks, or neither. See
   [10.5](#105-eyelids).
3. **License,** decided ([D554](../decisions/554-the-license-is-agpl-3-or-later-clients-mit-docs-cc-by.md)).
   See [19](#19-technology), and
   [PLUGINS-SPEC 22.8](PLUGINS-SPEC.md#228-open-questions) (question 3) for plugins under the GPL.
4. **More pixel formats** (`gray16`, `bayer8`): whether and when. See [8.1](#81-pixels-and-color).
5. **Playback and reprocessing, later:** applying a recording's settings edits when replaying it
   *As recorded*; a setup's other sensors taken from a recording while videos replace its cameras;
   fitting a calibration again from a recorded procedure. See [16](#16-offline-processing).
6. **One target on a file that gives its targets:** the center only (as built), the file's own
   target, or a position typed in. See [16.9](#169-reprocessing-what-plays-from-the-playback-bar),
   question 2.
7. **The head's angles:** the right-hand signs as built, or the subject's signs like the eyes'.
   See [9.3](#93-rotations).
8. **Core columns:** always present, NaN when nothing makes them, or only when a step makes them
   and the record list names them (as built). See [15.3](#153-data-files).
9. **Common terms (goal 4):** the review of the proposed core outputs in
    [docs/outputs](../outputs/README.md), and the check
    against the current BIDS eye-tracking specification. See [10.1](#101-core-measures),
    [15.3](#153-data-files).

### 23.2 In the other specifications

Each list is the source; this is an index, as of 2026-11-15.

- **Plugins** ([PLUGINS-SPEC](PLUGINS-SPEC.md)):
  - [15](PLUGINS-SPEC.md#15-open-questions): calibration details (how a target is accepted, and
    the error on fresh targets); combining an eye's views when no joint step does; column names
    with several views of an eye; lists in samples beyond numbered columns; image outputs and plugin panels in the Debug tab;
    binocular gaze on the screen; an eye model backtracked from a regression's fit.
  - [8.5.1](PLUGINS-SPEC.md#851-torsion-from-the-iris-pattern): the torsion reference in
    the calibration record, the wedges' jitter on soft irises, torsion's subject parameters per eye.
  - [8.12](PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head), question 5: the head's
    roll and the head's frame.
  - [9.2](PLUGINS-SPEC.md#92-sensors-are-sources-draft), questions 1 and 3: devices and sources (a
    profile with a sensor and no camera); a sensor's values in the samples file.
  - [10](PLUGINS-SPEC.md#10-what-every-component-can-declare): a step that keeps state in pixels when
    its view's scale changes.
  - [16.6](PLUGINS-SPEC.md#166-a-segmentation-network-for-videos): SAM's lid clicks in
    color, strong side gaze, CoreML processes stopping each other, how its model files ship.
  - [18.12](PLUGINS-SPEC.md#1812-not-built-yet-open): a step that needs both eyes' results,
    a second copy with its own subject parameters, consumers choosing a step.
  - [19.7](PLUGINS-SPEC.md#197-not-in-this-draft-open): more than two processing threads, the rig's
    geometry as a model for a 3D pupil, a joint step on two views' images, the eye regions step's
    settings, batching a network over views.
  - [22.8](PLUGINS-SPEC.md#228-open-questions): the license's open items (issue 139), a runnable
    plugin SDK, OpenCV for an outside plugin.
- **The interface** ([UI-SPEC 11](UI-SPEC.md#11-open-questions)): several cameras in the Cameras
  view; validation, and accepting a fit after seeing it.
- **The engine** ([ENGINE-SPEC 13](ENGINE-SPEC.md#13-open-questions)): interface choices per
  computer rather than in profiles.
- **P4** ([P4-SPEC 10](P4-SPEC.md#10-open-questions)): a monocular profile with P4; drawing P4's
  search regions.
- **OMLab Mobile** ([OMLAB-SPEC 6](OMLAB-SPEC.md#6-questions)), questions 2 to 5: the app's zip,
  which of its data with each frame, rows whose picture the phone dropped, targets from a
  computer's messages.
- **Varjo headsets** ([VARJO-SPEC 9](VARJO-SPEC.md#9-open-questions)), questions 1 to 8 and 12: to
  check on a real headset (which eye is which, the pose's timing, the rate, the gaze's frames and
  axes, the images' orientation, the LEDs, access to the eye cameras).
