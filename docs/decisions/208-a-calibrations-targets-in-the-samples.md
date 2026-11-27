# D208. A calibration's targets in the samples' own time

- **Date:** 2026-11-20
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8](../spec/PLUGINS-SPEC.md#8-calibration)

**A calibration's targets in the samples' own time** ([8](../spec/PLUGINS-SPEC.md#8-calibration)): settle and collect count `sample_time` (a camera's clock), not the host's arrival, and the synthetic and rendered eyes turn to a target 0.15 s after it shows in their frames' time; live it's the same, and tests on the rendered eyes run as fast as their frames render (`tests/rendered_support.hpp`).
