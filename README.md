# OpenIris 2

A cross-platform framework for video-based eye tracking research, by the
[Ocular-Motor Lab @ UC Berkeley](https://omlab.berkeley.edu/). It should make it easier both to
track eyes with existing hardware and to extend it with new cameras, tracking methods and
calibrations.

OpenIris 2 is a redesign of [OpenIris](https://github.com/ocular-motor-lab/OpenIris) in C++. It
targets Windows, Linux and macOS.

## Goals and design principles

Five ideas settle most design questions ([SPEC 2](docs/spec/SPEC.md#2-principles)):

1. **Never lose a frame.** The recording comes first: every frame the cameras deliver is recorded,
   with a timestamp from the camera's own clock, whatever happens to tracking. A frame that can't
   be tracked live can always be tracked again offline.
2. **Fast enough for gaze-contingent experiments, and measured.** The live path processes the
   newest frame and sends each sample out at once, and nothing is added to it per frame without a
   reason. Latency isn't assumed: it's measured, with the closed-loop method of Anderson, Cooper &
   Otero-Millan (2026), *Behavior Research Methods* 58, 16
   ([doi](https://doi.org/10.3758/s13428-025-02864-3)).
3. **Reproducible.** A recording keeps the raw video, every setting, every calibration model in
   effect and the exact build that made it, so reprocessing it gives the same numbers. Live and
   offline are the same code: a recording is tracked the way it was tracked live.
4. **Everything is a plugin that says what it reads and what it makes.** Cameras, tracking steps,
   calibrations and analyses each declare their inputs and outputs, so they can be stacked (DPI and
   torsion together), swapped (a network instead of a pupil threshold), and checked: a step that's
   missing an input says so when the profile loads, never in the middle of a recording. The simple
   case (one camera per eye, a pupil) stays simple; more complex setups add pieces.
5. **Physical units, and every convention written down.** Settings are in mm and degrees, not
   pixels; gaze is in degrees from straight ahead, relative to the head; axes, signs and frames
   follow the field's conventions (Fick angles, the head frame of 3D oculomotor research) and are
   stated in the docs and in every recording. Files are standard formats wherever possible, and
   each gaze sample says how it was made (a fitted model, or an average eye from one target).

## Status

**Version 0.1.0**, before a first release ([version numbers](docs/spec/SPEC.md#51-version-numbers)), in development on `main`: milestone 1 in progress, with parts of milestones 2 and 3. What's next: the [roadmap](docs/roadmap.md). See the [specification](docs/spec/SPEC.md), the [user interface specification](docs/spec/UI-SPEC.md), the [plugin contracts](docs/spec/PLUGINS-SPEC.md) and [the engine and its interfaces](docs/spec/ENGINE-SPEC.md).

Milestone 1 runs without camera hardware: synthetic eyes with exact ground truth, the OpenIris sample videos
looping like live cameras, video files, and its own recordings. It has the engine, a pupil pipeline, recordings, profiles, offline processing and the
user interface. From milestone 2, already started: the remote API (JSON-RPC over TCP, samples over UDP, a
Python client), the latency test, validated on a simulated loop, and webcams: face, eyes, irises
and head pose with MediaPipe's networks (the "Webcam (MediaPipe)" profile), and Teledyne cameras through the Spinnaker SDK, one or two triggered together ([docs/hardware.md](docs/hardware.md)).

![Adjust · Eyes: each eye with its own subject parameters](docs/images/ui-adjust-eyes.png)

![Monitor: horizontal and vertical traces with detected saccades](docs/images/ui-monitor.png)

| | Implemented | Not yet |
|---|---|---|
| **Milestone 1** | Engine (frame pool, live and recording paths, state machine), synthetic eyes with ground truth, ray-traced eyes with exact ground truth (four camera rigs: one per eye, one eye, one for both, three per eye), sample videos looping as live cameras, video files, recordings and playback (pause, seek, re-process), offline processing, conversion to and from standard videos (FFV1/MKV, MP4), pupil pipeline (centroid, radial shape), steps and connections, any number of cameras per eye, declared settings, profiles, command registry, user interface, benchmark | — |
| **Milestone 2** | Remote API (JSON-RPC over TCP, UDP push, shared memory), OpenIris text protocol, Python, MATLAB and C clients, LSL bridge, headless server, Teledyne cameras through Spinnaker (one, or two triggered together: tested at 500 Hz), latency test analyses (validated on a simulated loop), webcams with face tracking (face, eye regions, irises, eyelids, head pose) and SaccadeJS gaze on the screen | The latency test on a real camera |
| **Milestone 3** | Glint detection, analysis plugins (saccades from calibrated gaze and blinks, live and offline, the `events` plugin), calibration (3D eye model, pupil and pupil–glint regression) giving each eye's gaze, both eyes together and vergence, torsion from the iris (within 0.2° on ray-traced eyes), DPI (P1, P4 and a calibration from both, tried on ray-traced eyes) | Torsion on real eyes, DPI on real images, calibrating one eye at a time, validation |

What's next: the [roadmap](docs/roadmap.md).

Reliability: about 290 tests, also run under ThreadSanitizer and AddressSanitizer + UBSan. The workflow
that runs them on Windows, Linux and macOS (`.github/workflows`) is switched off for now: run
`ctest` before committing.

## Project layout

| Folder | What's in it |
|---|---|
| `src/core/` | the core: the engine (cameras, tracking, recording, settings, profiles), the basic sources (synthetic eyes, video files, webcams, recordings), the infrared pupil and glint stages, the basic calibrations and analysis, and the plugin loader |
| `plugins/` | everything else, one folder per plugin, each with its code, tests and README: `dpi` (dual Purkinje imaging), `mediapipe` (webcam face tracking), `saccadejs` (webcam gaze), `spinnaker` (Teledyne cameras), `varjo` (Varjo headsets: eye cameras and head pose). Each is a module the programs load when they start ([plugins/README.md](plugins/README.md)) |
| `src/remote/` | remote control and streaming to other programs |
| `src/client/` | what the interface talks to: the engine in the same program, or one on another computer |
| `src/app/` | the program with the user interface |
| `src/tools/` | command-line programs (benchmark, batch processing, conversion, latency test, webcam check…) |
| `tests/` | the core's tests; a plugin's tests are in its folder |
| `clients/` | code for other programs to talk to OpenIris (MATLAB, Python, C) |
| `models/` | learned models, one folder per plugin that uses them (`mediapipe`, `saccadejs`), each with its license |
| `docs/` | user documentation; `docs/spec/` the specifications; `docs/outputs/` the definitions of outputs (`oi/`, the core library) |
| `cmake/`, `scripts/`, `.github/` | building, checks (`scripts/check-links.py`), and the CI workflow (switched off) |

Building creates `build/` (not in git, safe to delete): every program ends up in `build/bin/`, the
plugins in `build/bin/plugins/`.

## Quick start

```bash
cmake -S . -B build -G Ninja
cmake --build build
open build/bin/OpenIris2.app        # macOS; or double-click it in Finder
```

On Windows the program is `build\bin\Release\openiris2.exe`, on Linux `build/bin/openiris2`.
To run it on another computer without building it there, make a self-contained copy with
`cmake --install build --component OpenIris2 --prefix DIR` ([Building](docs/building.md),
"Packages").

The window opens on **Setup**: choose a profile and a source (synthetic eyes, **Sample videos**
for real eyes, video files or a recording; you can also drop them on the window), then press
**Start**. The sample videos come from the [OpenIris](https://github.com/ocular-motor-lab/OpenIris)
repository, found next to this one or through `OPENIRIS_SAMPLE_VIDEOS`.

While tracking there are three tabs ([UI-SPEC](docs/spec/UI-SPEC.md)): **Adjust**, where each eye has its own
subject parameters next to its image (and **Cameras** shows the whole frames, where you drag each
eye's region); **Monitor**, with trace panels you choose, detected saccades and blinks, and
camera thumbnails; and **Calibrate**, with the procedures, the models in effect, the gaze over the
targets and the eyes. Enter starts and stops, R records. **Process** tracks a video or recording from start to end as fast as possible
(about 26× real time for the sample videos). See
[Building](docs/building.md) for each platform, and [File formats](docs/file-formats.md) for what
a recording contains.

Measured on the milestone 1 reference machine (MacBook Pro, M2 Pro), two synthetic cameras at 1000 Hz:

| | |
|---|---|
| Live latency, frame arrival to sample published | median 0.18 ms, 99.9th percentile 0.2–0.5 ms (target < 2 ms) |
| Pupil centroid error vs. ground truth | 0.006 px without noise, 0.007 px with sensor noise |
| Dropped frames while recording | 0 |

`build/bin/openiris2-bench` measures these on any machine.

## Remote control

The app (and `openiris2-serve`, without a user interface) listens on `127.0.0.1:9010` for
JSON-RPC 2.0, one message per line. The app can also control an engine on another computer, or in
another program, instead of running its own: `openiris2 --connect host:port` (ENGINE-SPEC); the
engine must listen beyond its computer for that (`remote.bind` = `0.0.0.0`, or `openiris2-serve
--bind 0.0.0.0`). From Python, with
[clients/python/openiris2.py](clients/python/openiris2.py) (standard library only):

```python
from openiris2 import OpenIris

with OpenIris() as oi:
    oi.call("tracking.start")
    oi.call("recording.start", name="subject01")
    oi.event("stimulus on")
    with oi.samples() as stream:      # UDP, one datagram per sample
        s = stream.latest()           # the newest sample, for gaze-contingent use
        print(s["left"]["x"], s["left"]["y"])
    oi.call("recording.stop")
```

The commands are the same as in the user interface (`oi.commands()` lists them).

## Latency test

`build/bin/openiris2-latency` runs the closed-loop latency test of Anderson, Cooper &
Otero-Millan (2026), *Behavior Research Methods* 58, 16. In milestone 1 it runs on a simulated loop whose
true latency is known: the analyses recover it within 0.1 ms, and added delays show up as in the
paper's validation. With a real camera, the same analyses measure a real setup.
