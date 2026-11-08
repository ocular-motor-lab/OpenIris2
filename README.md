# OpenIris 2

A cross-platform framework for video-based eye tracking research, by the
[Ocular-Motor Lab @ UC Berkeley](https://omlab.berkeley.edu/). It should make it easier both to
track eyes with existing hardware and to extend it with new cameras, tracking methods and
calibrations.

OpenIris 2 is a redesign of [OpenIris](https://github.com/ocular-motor-lab/OpenIris) in C++. It
targets Windows, Linux and macOS.

**Status:** in design. There's no code yet. See the [specification](SPEC.md).

## Goals

- **No dropped frames:** every frame the cameras deliver is recorded and can be tracked offline.
- **Real-time gaze-contingent:** the live path processes the newest frame and pushes each sample
  right away. Latency is measured, using the method in Anderson, Cooper & Otero-Millan (2026),
  *Behavior Research Methods* 58, 16, https://doi.org/10.3758/s13428-025-02864-3.
- **Stackable pipelines:** for example DPI and torsion together.
- **Reproducible:** each recording holds the raw video, all the settings and the software version.
- **Easy to extend:** cameras, pipeline stages, calibrations and sensors are plugins.
