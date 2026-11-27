# D243. Calibration runs

- **Date:** 2026-11-22
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.1.1](../spec/PLUGINS-SPEC.md#811-calibration-runs)

**Calibration runs** ([8.1.1](../spec/PLUGINS-SPEC.md#811-calibration-runs); the PI: *"calibrations in general, are parallel threads that run temporarily. They should be very similar to a tracking pipeline … just in parallel"*, *"this has to be a complexity reducing change"*, *"dont call it procedure call it calibration or calibration procedure"*): a procedure that starts makes a run (`CalibrationRun`, `Calibration::run`), fed the samples on the analysis thread and the cameras' images when it asks (a ring of four frames held on the live thread, copied off it); it asks the core for targets and file playback (`RunControl`), answers its status and commands, and hands the core its tagged samples, which the core fits as before. The core's seven modes (targets, the held frame, teaching, fixations, one target over a stretch, the next frame, refining) and `Refiner`, `TaggedImage` and the procedures' step images went; the library's runs in `calibration_runs.cpp`, the eye model's by hand and From eye movements its own. A procedure's switch (`ProcedureInfo::option`).
