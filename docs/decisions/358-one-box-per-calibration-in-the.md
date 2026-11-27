# D358. Two boxes per calibration, its procedures together in one

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [UI-SPEC 4](../spec/UI-SPEC.md#4-setup)

**One box per calibration in the Data pipeline** (the PI): its procedures (*1 target*, *grid*) are named inside it, not boxes of their own; they read the same signals and write the same model, so separate boxes only drew the same lines twice. Calibrate keeps a Run for each. Revised the same day (the PI): the procedures together, but apart from what gives calibrated data, which runs every frame: **two boxes per calibration**, the every-frame step and, dashed under it, one box that fits its model (its procedures named in it, the models it makes among its outputs with their state, the targets from *Target display*).
