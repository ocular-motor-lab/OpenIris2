# OpenIris 2

A cross-platform framework for video-based eye tracking research, by the
[Ocular-Motor Lab @ UC Berkeley](https://omlab.berkeley.edu/). It should make it easier both to
track eyes with existing hardware and to extend it with new cameras, tracking methods and
calibrations.

OpenIris 2 is a redesign of [OpenIris](https://github.com/ocular-motor-lab/OpenIris) in C++. It
targets Windows, Linux and macOS.

**Status:** v1 in progress, on the `v1-core` branch. See the [specification](SPEC.md).

v1 runs without camera hardware: synthetic eyes with exact ground truth, video files, and its own
recordings. It has the engine, a pupil pipeline, recordings and the user interface. Real cameras
(Spinnaker, webcams) and the remote API come in v2.

## Quick start

```bash
cmake -S . -B build -G Ninja
cmake --build build
build/src/app/openiris2
```

Then pick a profile and press **Start** to track synthetic eyes, or choose video files or a
recording first. **Process** tracks a video or recording from start to end as fast as possible
(about 26× real time for the sample videos). See
[Building](docs/building.md) for each platform, and [File formats](docs/file-formats.md) for what
a recording contains.

Measured on the v1 reference machine (MacBook Pro, M2 Pro), two synthetic cameras at 1000 Hz:

| | |
|---|---|
| Live latency, frame arrival to sample published | median 0.18 ms, 99.9th percentile 0.2–0.5 ms (target < 2 ms) |
| Pupil centroid error vs. ground truth | 0.006 px without noise, 0.007 px with sensor noise |
| Dropped frames while recording | 0 |

`build/src/tools/openiris2-bench` measures these on any machine.

## Goals

- **No dropped frames:** every frame the cameras deliver is recorded and can be tracked offline.
- **Real-time gaze-contingent:** the live path processes the newest frame and pushes each sample
  right away. Latency is measured, using the method in Anderson, Cooper & Otero-Millan (2026),
  *Behavior Research Methods* 58, 16, https://doi.org/10.3758/s13428-025-02864-3.
- **Stackable pipelines:** for example DPI and torsion together.
- **Reproducible:** each recording holds the raw video, all the settings and the software version.
- **Easy to extend:** cameras, pipeline stages, calibrations and sensors are plugins.
