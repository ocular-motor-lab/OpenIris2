# D192. A calibration file's steps: only those that feed what it read count

- **Date:** 2026-11-19
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.7](../spec/PLUGINS-SPEC.md#87-the-calibration-record)

**A calibration file's steps: only those that feed what it read count** ([8.7](../spec/PLUGINS-SPEC.md#87-the-calibration-record)): a step it never read from makes no difference, so *Demo video* runs `eyelids.edges` with its calibration file.

From PLUGINS-SPEC 8.7: the PI set the rule on 2026-11-19: of the pipeline's lists, only the steps that feed what the calibration read count (a step that makes one of its models' components' inputs, or one a run lists as read, or feeds a step that does; a step whose component isn't here counts), and *a step it never read from, such as the lids for a gaze calibration, makes no difference*. `calibration_pipeline_differences` compares only those. So *Demo video* gets `eyelids.edges` and still loads its saved calibration; `gaze.smooth` stays, the one step that reads ahead (the PI).
