# D336. Calibrate is a tab of the main window

- **Date:** 2026-11-08
- **Who:** the PI
- **Spec:** [UI-SPEC 3](../spec/UI-SPEC.md#3-screens), [UI-SPEC 12](../spec/UI-SPEC.md#12-calibrate)

**Calibrate** is a third tab of the main window (Adjust · Monitor · Calibrate): the procedures of the calibration plugins in use (Run, progress, Stop, result), the models in effect (source, time, error, reset), the screen the targets go on, and the gaze over the targets. Targets show full screen on a second screen if there is one; Esc stops. The Calibration tab of Settings is gone: calibration plugins are Tracking steps. (Calibration plugins are added in Data pipeline, and their settings are in Tracking, since 2026-11-14; the screens are this computer's: presenters aren't built, 12.)

Revises [D311](311-calibration-is-a-third-tab.md).

Revised by [D387](387-four-tabs-while-tracking-in-the.md).

Revised by [D410](410-start-calibration-and-drift-correction-procedure.md). Each procedure is its own button, named, with no *Run* and no header.
