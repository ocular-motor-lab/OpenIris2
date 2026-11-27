# D280. A correction keeps a sample of the head's displacement

- **Date:** 2026-11-25
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.11](../spec/PLUGINS-SPEC.md#811-frames-and-references), [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)

Each correction adds a sample to the head model's `corrections`, each `{time, since_calibration, since_last, slip}` (left, up, roll), with the slip step's reading over the same frames in `slip` (null without the step). The slip step predicts the move since the last reference; it re-takes its reference (the eye's center as seen then, `center_seen_px`) at each correction, because the correction fits the whole displacement from the raw image, so it must start from zero slip or the move is counted twice. What the slip missed is said in the message ("the slip step had predicted it to within 0.02 mm and 0.0°"). On the rendered eyes (`tests/test_drift_correction.cpp`) the correction finds the head within 0.01 mm and 0.06°, and the slip had it within 0.03 mm and 0.1° (the commit's figure for the slip: 0.03 mm and 0.1°; runs three corrections in a row).

The first wording said the slip "re-records its baseline" at each correction; a527a2e the same day made it "the slip's reference". *Not built*, stated with it: a tracker's `at_calibration` (how far its heading has drifted since the calibration); the head pose as its own record of six dimensions; a correction's `error_deg` is the model's without the slip step's following (a correction does not read the slip), so with the slip on it reads larger than the gaze people saw.

Related: [D278](278-a-correction-keeps-the-model.md), [D56](056-drift-checks-one-target-between-blocks.md), [D179](179-the-head-is-fixed-or-measured.md) (the slip is the one thing predicted), [D293](293-one-box-for-the-slip-the.md).
