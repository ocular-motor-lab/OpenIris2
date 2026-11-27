# D405. A calibration's every-frame step is in the top row

- **Date:** 2026-11-19
- **Who:** the PI
- **Spec:** [UI-SPEC 4](../spec/UI-SPEC.md#4-setup)

**A calibration's every-frame step is in the top row** of the Data pipeline, after the eyes, in calibration's color; the calibration row keeps what fits the models and the models the core gives; analysis keeps the third (the PI: "the part of the calibration that calculates the calibrated gaze should move to the top row of the pipeline. It happens every frame"). Settings · Rig draws the rig's frame at the point between the eyes, each axis toward its positive side (the PI: "so we know what's what and what is positive").

From UI-SPEC 4: the Data pipeline has three bands, in the order they run (2026-11-10): *Every frame* on top, *Calibration* under it, *After each sample* (analysis, on its own thread) at the bottom. The PI, 2026-11-19, on the Calibration row: *"the calibration row for things that happen during calibration, the fits. or maybe also the ones that are constant"*.

Revises [D355](355-calibration-gets-a-band-of-its.md).

Revises [D355](355-calibration-gets-a-band-of-its.md) in where a calibration's every-frame step is drawn. Related: [D358](358-one-box-per-calibration-in-the.md) (two boxes per calibration), [D189](189-settings-rig-does-not-draw-a-head.md) (the rig's frame drawn at the point between the eyes), [D190](190-each-cameras-full-pose.md).
