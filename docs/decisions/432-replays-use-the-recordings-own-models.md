# D432. A replayed recording uses its own calibration models, as they were

- **Date:** 2026-11-09
- **Who:** the PI
- **Spec:** [SPEC 16.2](../spec/SPEC.md#162-replaying-a-recording), [PLUGINS-SPEC 8.7](../spec/PLUGINS-SPEC.md#87-the-calibration-record)

Decided with the user on 2026-11-09, when playback and reprocessing were first specified (SPEC 16, commit 9c5a363): the calibration models used when a recording is replayed or reprocessed are the recording's own, as they were, because the recording may not hold the targets needed to fit again. The calibration of the recording is not fitted anew from it.

The first wording said which models: the ones in effect when recording started, then each fit made during the session, from the frame after the one it was fitted on. A recording logged each model fitted or reset as an event (type `model`, the model in its data), so it knew every model it used. In the same text: the compatibility check by output IDs, like the component check (a calibration of the processing profile that makes an output one of the recording's fitting calibrations made can't run), other stages may change (the sidecar notes it), and a recording without models gives what live tracking gives without a calibration. And "No calibration procedures while a file plays: a recorded subject can't look at targets", with fitting again from a recorded procedure left open; what runs on a file today is in [D460](460-one-target-on-a-file-any-time-no-window.md).

Revised by [D250](250-nothing-changes-while-a-recording-records.md) (2026-11-23): nothing that defines a recording's data changes while it records, so its models are the ones in effect when it started, for every frame, and playback no longer replays model changes.
