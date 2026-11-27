# D412. The gaze field, one view

- **Date:** 2026-11-22
- **Who:** the PI
- **Spec:** [UI-SPEC 12](../spec/UI-SPEC.md#12-calibrate)

**The gaze field, one view** ([12](../spec/UI-SPEC.md#12-calibrate)): the targets, each eye's gaze now and every frame the last calibration collected as its fit puts them, in degrees; no *Live*/*Calibration* or *Degrees*/*On the screen*, no mean per target (the PI: *"I would like to see all the points that went into the calibration not just the mean"*); the points from `calibration.points`, not the status.

Revises [D248](248-no-typical-iris-setting-the-screen.md) in the gaze field, which showed *Live* or *Calibration*, in *Degrees* or *On the screen*.
