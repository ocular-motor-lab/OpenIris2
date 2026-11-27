# D60. Calibrations are saved: every procedure run writes a file

- **Date:** 2026-11-10
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.7](../spec/PLUGINS-SPEC.md#87-the-calibration-record)

Calibrations are saved (the user): every procedure run writes a file, recording or not, failed or not, with its settings, models and every collected frame's inputs; a file can be loaded, fitted again with other settings (a new file naming the first), and a drift check of a loaded calibration names its file ([8.7](../spec/PLUGINS-SPEC.md#87-the-calibration-record)).
