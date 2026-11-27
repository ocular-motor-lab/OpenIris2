# D222. One kind of calibration file, a run's: its models and the data they were fitted on

- **Date:** 2026-11-21
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.7](../spec/PLUGINS-SPEC.md#87-the-calibration-record)

**One kind of calibration file, a run's: its models and the data they were fitted on** ([8.7](../spec/PLUGINS-SPEC.md#87-the-calibration-record), decision 1; the PI: "make sure there is only one type of calibration recording including models and data. Then there can be things added to the log. But not other types of files."): saving the models in effect alone and loading a recording as a calibration went; a recording copies in the runs behind the models in effect as it starts. Format version 3, without `kind`.
