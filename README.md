# OpenIris 2

A cross-platform framework for video-based eye tracking research, by the
[Ocular-Motor Lab @ UC Berkeley](https://omlab.berkeley.edu/). It should make it easier both to
track eyes with existing hardware and to extend it with new cameras, tracking methods and
calibrations.

OpenIris 2 is a redesign of [OpenIris](https://github.com/ocular-motor-lab/OpenIris) in C++. It
targets Windows, Linux and macOS.

## Goals and design principles

1. **Multiplatform:** Windows, Linux and macOS.
2. **Extendable and flexible:** from webcams to headsets to high-speed infrared cameras. Cameras,
   tracking steps, calibrations and analyses are components that plugins give.
3. **Fast enough for gaze-contingent experiments, and never losing a frame:** live samples go out
   at once, with measured latency ([Anderson, Cooper & Otero-Millan, 2026](https://doi.org/10.3758/s13428-025-02864-3)),
   and every frame is recorded.
4. **Standardization:** common terms and data formats across setups, a hard goal still open;
   meanwhile, existing standards wherever there are some.
5. **Remote control:** everything the interface does is a command another program can send
   (JSON-RPC over the network), and the samples stream out as they're made, to MATLAB, Python, C,
   LSL or a stimulus program.
6. **Embeddable:** the engine runs without the interface: inside another program, as a headless
   server, or on a small computer by the setup, controlled from the app on another one.

## Status

**Version 0.2.0**, the first release: its interfaces are frozen ([release notes](docs/releases/0.2.md), [what is
promised](docs/interfaces.md); [version numbers](docs/spec/SPEC.md#51-version-numbers)), in development on `main`. What's next: the [roadmap](docs/roadmap.md). The design: the
[specification](docs/spec/SPEC.md), the [user interface](docs/spec/UI-SPEC.md), the
[plugins](docs/spec/PLUGINS-SPEC.md) and [the engine and its interfaces](docs/spec/ENGINE-SPEC.md).
Most of it has been tested on simulated and ray-traced eyes with exact ground truth; real eyes and
real setups are next.

![The Eyes tab: each eye with its own subject parameters](docs/images/ui-adjust-eyes.png)

![Monitor: horizontal and vertical traces with detected saccades](docs/images/ui-monitor.png)

| | What it does | Not yet |
|---|---|---|
| **Cameras and sources** | Teledyne cameras through Spinnaker (one, or two triggered together: run at 500 Hz), webcams, Varjo headsets (the source gives the head's pose and Varjo's own gaze with each frame), synthetic eyes and ray-traced eyes with exact ground truth (goggles, a headset, a desk, a remote camera for both eyes, DPI, up to three cameras per eye), video files, the OpenIris sample videos, and recordings played back (pause, seek, reprocess). Any number of cameras per eye | A Varjo headset on the headset |
| **Tracking** | The pupil (centroid, radial shape), glints, the iris, torsion from the iris pattern (within 0.2° on ray-traced eyes), P1 and P4 in the eye model (dual Purkinje imaging, on the "DPI" profiles), and for webcams the face, eye regions, irises, eyelids and head pose (MediaPipe) and gaze on the screen (SaccadeJS). Steps connected by what they read and produce, shown as a data flow diagram | Torsion on real eyes, P4 on real images |
| **Calibration** | A 3D eye model, regressions (on the pupil and a glint, on P1 and P4, on a webcam network's numbers), each with one target from an average eye or a grid of targets; each eye's gaze, both eyes together and vergence; how each sample's gaze was made, in the data; the rig (each camera's lens, mirror and place, kept per camera); head and torsion references; the calibration record (models, and the runs behind them, refitted later) | Validation on fresh targets, targets shown by another program and to one eye at a time, the camera calibration tool |
| **Analysis** | Saccades from calibrated gaze, and blinks, live (on their own thread, never delaying tracking) and offline | |
| **Recording and offline** | Every frame recorded: samples, events, the cameras' videos (lossless, converted to and from FFV1/MKV and MP4); reprocessing a recording with other steps or settings, as fast as the computer allows; the closed-loop latency test (validated on a simulated loop) | The latency test on a real camera |
| **Remote control** | JSON-RPC over TCP, samples over UDP and shared memory, Python, MATLAB and C clients, an LSL bridge; the app controls an engine on another computer as well as its own | |
| **Embedding** | The engine as a library, and `openiris2-serve` without a window | A small board by the setup (Raspberry Pi 5, NVIDIA Jetson) |
| **Plugins** | Eight shipped (saccades and blinks, OMLab Mobile recordings, other species' eyes, SAM 2.1, smoothed gaze, Teledyne cameras, Varjo headsets, webcams: MediaPipe and SaccadeJS), each a module loaded at start; turned on and off for each computer in Settings · Plugins; a lab's own built outside OpenIris 2 with its plugin kit and added the same way | |
| **Platforms** | macOS (Apple Silicon); Windows builds and runs (Teledyne cameras, webcams, MediaPipe) | Linux, not built yet |

Reliability: about 590 tests, also run under ThreadSanitizer and AddressSanitizer + UBSan. The
workflow that runs them on Windows, Linux and macOS (`.github/workflows`) is switched off for now:
run `ctest -L quick` before committing, and `ctest` (every test) before a merge (docs/building.md).

## Project layout

| Folder | What's in it |
|---|---|
| `src/core/` | the core: the engine (cameras, tracking, recording, settings, profiles, the rig), the sources that play files and test (synthetic eyes, basic and ray traced, video files, recordings) and webcams, one infrared path (the pupil, glints, the iris, torsion, the 3D eye model, the regression on the pupil, the head and torsion references), and the plugin loader |
| `plugins/` | everything else, one folder per plugin, each with its code, tests and README: `dpi` (dual Purkinje imaging profiles), `events` (saccades and blinks), `experimental` (the profiles that are not the demo's), `eyelink` (EyeLink 3 and Glasses eye images), `omlab` (OMLab Mobile's recordings), `other_eyes` (other species' eyes), `sam` (the iris in videos), `smoothing` (zero-phase smoothed gaze), `standard_cameras` (profiles for infrared cameras of any make), `spinnaker` (Teledyne cameras), `varjo` (Varjo headsets), `webcam` (MediaPipe's face tracking and SaccadeJS's gaze). Each is a module the programs load when they start, if it's on ([plugins/README.md](plugins/README.md)) |
| `src/remote/` | remote control and streaming to other programs |
| `src/client/` | what the interface talks to: the engine in the same program, or one on another computer |
| `src/app/` | the program with the user interface |
| `src/tools/` | command-line programs (benchmark, batch processing, conversion, latency test, webcam check…) |
| `tests/` | the core's tests; a plugin's tests are in its folder |
| `clients/` | code for other programs to talk to OpenIris (MATLAB, Python, C) |
| `models/` | learned models, one folder per model family (`mediapipe` and `saccadejs` for the `webcam` plugin, `sam2` for `sam`), each with its license |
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
**Start**. The sample videos are in [`sample-videos`](sample-videos) (the same as the
[OpenIris](https://github.com/ocular-motor-lab/OpenIris) repository's), with their calibration.

While tracking there are four tabs, in the order a session goes ([UI-SPEC](docs/spec/UI-SPEC.md)):
**Cameras** shows the whole frames, where you drag each eye's region; **Eyes**, where each eye has
its own subject parameters next to its image; **Calibrate**, with the procedures, the models in
effect, the gaze over the targets and the eyes; and **Monitor**, with trace panels you choose,
detected saccades and blinks, and camera thumbnails. Enter starts and stops, R records. **Process** tracks a video or recording from start to end as fast as possible
(about 26× real time for the sample videos). See
[Building](docs/building.md) for each platform, and [File formats](docs/file-formats.md) for what
a recording contains.

Measured on the reference machine (MacBook Pro, M2 Pro), two synthetic cameras at 1000 Hz:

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
Otero-Millan (2026), *Behavior Research Methods* 58, 16. It has run on a simulated loop whose true
latency is known: the analyses recover it within 0.1 ms, and added delays show up as in the
paper's validation. With a real camera, the same analyses measure a real setup.

## License

OpenIris 2 is free software under the GNU Affero General Public License, version 3 or later
([LICENSE](LICENSE); the old OpenIris is AGPL-3.0 too). A plugin that links the core is covered by it:
there is no plugin exception. The parts that differ:

| | License |
|---|---|
| The core, app, tools, plugins, plugin kit and eye populations | AGPL-3.0-or-later ([LICENSE](LICENSE)) |
| [`clients/`](clients) (Python, MATLAB, C, web) | MIT ([clients/LICENSE](clients/LICENSE)): code that copies a client owes nothing |
| [`docs/`](docs) | CC BY 4.0 ([docs/LICENSE](docs/LICENSE)); the manual's code examples are MIT |
| [`sample-videos/`](sample-videos) | CC BY 4.0 ([sample-videos/LICENSE](sample-videos/LICENSE)) |
| [`models/`](models) | each model keeps its own license, in its folder (Apache-2.0 for MediaPipe and SAM 2.1, MIT for SaccadeJS) |
| Third-party libraries | their own; a package carries them in `licenses/` |

The decision is [D554](docs/decisions/554-the-license-is-agpl-3-or-later-clients-mit-docs-cc-by.md).
Outside code is not taken yet ([CONTRIBUTING.md](CONTRIBUTING.md)).

If you use OpenIris, please cite Sadeghi, Ressmeyer, Yates and Otero-Millan (2024), *Open Iris - An
Open Source Framework for Video-Based Eye-Tracking Research and Development*, ETRA '24,
[doi:10.1145/3649902.3653348](https://doi.org/10.1145/3649902.3653348) ([CITATION.cff](CITATION.cff)).
