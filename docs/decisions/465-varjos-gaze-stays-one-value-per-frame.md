# D465. Varjo's gaze stays one value per camera frame

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [VARJO-SPEC 10](../spec/VARJO-SPEC.md#10-the-head-and-varjos-gaze-from-the-source), [VARJO-SPEC 3](../spec/VARJO-SPEC.md#3-in-openiris-2-one-source-which-also-gives-the-head-and-varjos-gaze), [PLUGINS-SPEC 9.1](../spec/PLUGINS-SPEC.md#91-a-sources-own-outputs), [PLUGINS-SPEC 23](../spec/PLUGINS-SPEC.md#23-time-streams-and-steps-that-read-over-time-draft)
- **Was cited as:** VARJO-SPEC 10.8 decision 3 (before the log)

Question 3 of VARJO-SPEC 10.7 asked: *Varjo's gaze: one value per camera frame, or at its own rate?* Then, and in the design, Varjo's gaze was matched to the camera frames: the sample nearest each one. If Varjo's gaze runs at the cameras' rate (both 200 Hz: question 4 of VARJO-SPEC 9), nothing is lost; if it is faster, or out of step, some gaze samples aren't kept. Its own rate needs a separate stream with its own times beside the samples (the *auxiliary sensors* of [SPEC 12.1](../spec/SPEC.md#121-types)), which OpenIris 2 didn't have. The draft *proposed* one per frame now, its own rate when auxiliary streams come.

**Decision 3** (commit 7096548, 2026-11-11): **Varjo's gaze stays one value per camera frame:** the sample nearest each frame, within half a frame, as before. If Varjo's gaze turns out faster than the cameras, or out of step (question 4), the samples between frames aren't kept. Its own rate waits for streams at their own rate beside the samples (the auxiliary sensors of SPEC 12.1). PLUGINS-SPEC 9.1 says the same ("per frame set only").

Revised by [D129](129-varjo-head-pose-is-its-own-source.md) in intention only: on 2026-11-15 the PI decided that Varjo's gaze would likewise be a source of its own at its own rate, in place of one value per frame; not built, so one value per frame is what stands. On the XR-4 each frame waits for its sample: [D489](489-each-frame-waits-for-varjos-gaze-sample.md). The streams of PLUGINS-SPEC 23 are where data at other rates would go ([D159](159-streams-reach-remote-clients-at-their-rate.md)).
