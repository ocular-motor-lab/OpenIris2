# D1. Any plugin can publish outputs that later plugins require

- **Date:** 2026-11-08
- **Who:** the PI

Any plugin can publish outputs that later plugins require. Every plugin, sources and calibration included, declares its inputs and outputs. Per-frame outputs flow forward only; feedback goes through models fitted from past frames, applied from the next frame on.
