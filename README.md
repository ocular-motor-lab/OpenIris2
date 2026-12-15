<div align="center">

<img src="docs/images/logo.svg" alt="OpenIris logo" width="120">

# OpenIris 2

**Open-source video eye tracking for research: any camera, any eye model, any tracking and calibration pipeline.**

[Documentation](https://omlab.berkeley.edu/OpenIris2/) ·
[Get started](https://omlab.berkeley.edu/OpenIris2/manual/user/get-started/) ·
[User manual](https://omlab.berkeley.edu/OpenIris2/manual/user/) ·
[Write a plugin](https://omlab.berkeley.edu/OpenIris2/manual/sdk/) ·
[Issues](https://github.com/ocular-motor-lab/OpenIris2/issues)

[![License: AGPL v3+](https://img.shields.io/badge/license-AGPL--3.0--or--later-blue.svg)](LICENSE)
![Platforms](https://img.shields.io/badge/platforms-macOS%20%7C%20Windows%20%7C%20Linux-lightgrey)
![Version](https://img.shields.io/badge/version-0.2.0-orange)

</div>

![The Eyes tab on the demo video of real eyes: the pupil, the glint and the iris pattern found on each eye](docs/images/ui-adjust-eyes.png)

OpenIris 2 tracks eyes in video, live from cameras or from files, and records what it measures. It
comes from the [Ocular Motor Lab](https://omlab.berkeley.edu/) at UC Berkeley, as a redesign in C++
of [OpenIris](https://github.com/ocular-motor-lab/OpenIris).

## Features

- **Any camera and light setup.** Teledyne infrared cameras (one, or two triggered together, at
  500 Hz), webcams, Varjo headsets, video files, and synthetic and ray-traced eyes with exact
  ground truth. Describe the rig, each camera's lens, mirror and place, and each light.
- **Any eye model.** The eye is data: its size, cornea, lens and the rest, with typical values and
  how far a calibration may move them.
- **Any tracking and calibration pipeline.** Steps connected by what each reads and gives: pupil,
  glints, iris, torsion, dual Purkinje imaging (P1 and P4), and for webcams the face, irises and
  gaze (MediaPipe, SaccadeJS). Add your own as plugins.
- **Fast, and never losing a frame.** On the reference machine (MacBook Pro, M2 Pro), two synthetic
  cameras at 1000 Hz: a sample is published a median 0.18 ms after its frame arrives, and no frame
  is dropped while recording. Latency is measured with a closed-loop test
  ([Anderson, Cooper & Otero-Millan, 2026](https://doi.org/10.3758/s13428-025-02864-3)).
- **Live or from video.** Track live cameras, or play back, seek and reprocess a recording with
  other steps or settings, as fast as the computer allows.
- **Remote control and embedding.** Everything the interface does is a command another program can
  send (JSON-RPC), and samples stream out as they are made, to Python, MATLAB, C, LSL or a stimulus
  program. The engine also runs without a window, as a library or as `openiris2-serve`.
- **Plugins.** Cameras, steps, calibrations and analyses are components that plugins give, built
  with the plugin kit and loaded when the program starts.

Most of it has been tested on simulated and ray-traced eyes with exact ground truth; real eyes and
real setups are next. See the [roadmap](docs/roadmap.md) and the [release notes](docs/releases/0.2.md).

## Install

Packages for macOS (Apple silicon) and Windows (64-bit) are planned; for now, build it from source
(below). The [Get started](https://omlab.berkeley.edu/OpenIris2/manual/user/get-started/) page walks
through a first run with no camera. Linux is not built yet.

## Build from source

You need a C++20 compiler (Visual Studio 2022, Clang 15+ or GCC 12+) and CMake 3.24 or later.
Dependencies are downloaded the first time you configure. OpenCV is optional (video files, webcams).

```bash
git clone https://github.com/ocular-motor-lab/OpenIris2.git
cd OpenIris2
cmake -S . -B build -G Ninja
cmake --build build
open build/bin/OpenIris2.app        # macOS; Windows: build\bin\Release\openiris2.exe
```

Each platform's steps, optional dependencies and packages are in [Building](docs/building.md). Run
`ctest -L quick` before committing a change, and `ctest` for every test.

## Use it

The window opens on **Setup**: choose a profile and a source (synthetic eyes, the
[sample videos](sample-videos), a video file or a recording), then press **Start**.

From Python ([clients/python/openiris2.py](clients/python/openiris2.py), standard library only):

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

The command line tools are in `build/bin/`: `openiris2-serve` (no window), `openiris2-bench`,
`openiris2-latency` and more. [Remote control](docs/remote.md) and
[File formats](docs/file-formats.md) describe the commands and what a recording holds.

## Repository

| Folder | What's in it |
|---|---|
| `src/core/` | the engine: cameras, tracking, recording, settings, profiles, the rig, the plugin loader |
| `src/app/`, `src/tools/` | the program with the user interface; command-line programs |
| `src/remote/`, `src/client/` | remote control and streaming; what the interface talks to |
| `plugins/` | everything else, one folder per plugin ([plugins/README.md](plugins/README.md)) |
| `clients/` | code for other programs to talk to OpenIris 2 (Python, MATLAB, C, web) |
| `models/` | learned models, each with its license |
| `sample-videos/` | real eye videos with their calibration |
| `tests/` | the core's tests; a plugin's tests are in its folder |
| `docs/` | the documentation website's source, the specifications (`docs/spec/`) and the decisions |

## Contributing

OpenIris 2 does not take outside contributions of code yet; see [CONTRIBUTING.md](CONTRIBUTING.md).
Bug reports and questions are welcome in the [issue tracker](https://github.com/ocular-motor-lab/OpenIris2/issues).

## Citing

If you use OpenIris, please cite Sadeghi, Ressmeyer, Yates and Otero-Millan (2024), *Open Iris - An
Open Source Framework for Video-Based Eye-Tracking Research and Development*, ETRA '24,
[doi:10.1145/3649902.3653348](https://doi.org/10.1145/3649902.3653348) ([CITATION.cff](CITATION.cff)).

## License

OpenIris 2 is free software under the GNU Affero General Public License, version 3 or later
([LICENSE](LICENSE)). A plugin that links the core is covered by it: there is no plugin exception.
The parts that differ:

| | License |
|---|---|
| [`clients/`](clients) (Python, MATLAB, C, web) | MIT ([clients/LICENSE](clients/LICENSE)) |
| [`docs/`](docs) | CC BY 4.0 ([docs/LICENSE](docs/LICENSE)); the manual's code examples are MIT |
| [`sample-videos/`](sample-videos) | CC BY 4.0 ([sample-videos/LICENSE](sample-videos/LICENSE)) |
| [`models/`](models) | each model keeps its own license, in its folder |
| Third-party libraries | their own; a package carries them in `licenses/` |
