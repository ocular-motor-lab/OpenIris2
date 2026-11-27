# D145. A saved calibration is matched to the steps in use, with a choice when they differ

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.7](../spec/PLUGINS-SPEC.md#87-the-calibration-record)

The PI asked to save and load a calibration from a file, the same thing a recording keeps, matched to the pipeline with a choice when it isn't; and that the *Demo video* profile load a good torsion reference.

As first built (2026-11-16): `calibration.save` wrote every model in effect with the steps in use, the block a recording's sidecar keeps (pipeline, calibration, models), from the same function (`Tracker::calibration_in_effect()`); `calibration.load` took a run's file, a saved calibration, or a recording (its folder or sidecar: the models in effect at its end); every calibration file said its steps (version 2, kind run or saved), and version 1 files were refused. **The steps must match:** `calibration.check` says how they differ, and loading one made with other steps needs `"pipeline": "use"` (its steps first) or `"keep"`; the app asks *Use its steps*, *Load anyway* or *Cancel*. The Calibrate tab got *Save the calibration…* (the system's dialog) and a Browse button in *Load a calibration…*. A profile can name a calibration file, loaded with it: the *Demo video* profile loads `JorgeCalibration.json` beside the demo videos, the torsion reference from frames 190 to 240, so torsion is measured from the first frame (a hidden test, `[.demo-calibration]`, makes it again).

What the pipeline comparison counts was narrowed on 2026-11-19, [D192](192-a-calibration-files-steps-only-those.md). The three kinds of file became one record, [D222](222-one-kind-of-calibration-file-a.md) and [D268](268-the-calibration-record.md); the rules above stay, now on the record.
