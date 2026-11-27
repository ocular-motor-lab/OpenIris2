# D411. Calibrate in the toolbar

- **Date:** 2026-11-22
- **Who:** the PI
- **Spec:** [UI-SPEC 7](../spec/UI-SPEC.md#7-always-visible), [UI-SPEC 12](../spec/UI-SPEC.md#12-calibrate)

**Calibrate in the toolbar** ([7](../spec/UI-SPEC.md#7-always-visible), [12](../spec/UI-SPEC.md#12-calibrate); the PI: *"the normal calibration probably diserve its own button in between start/stop and record"*): between Start/Stop and Record, *Calibrate* runs the first calibration's procedure that shows several targets (*Start calibration*), greyed with why when it can't (not tracking, the cameras not calibrated); *Stop calibrating* while one runs.

From UI-SPEC 7: *Calibrate* is also greyed while recording (with why): since 2026-11-23 calibration runs are refused while recording, and a recording won't start while a procedure runs ([D250](250-nothing-changes-while-a-recording-records.md), commit 817b9e8).

Related: [D410](410-start-calibration-and-drift-correction-procedure.md) (what *Calibrate* runs is *Start calibration*).
