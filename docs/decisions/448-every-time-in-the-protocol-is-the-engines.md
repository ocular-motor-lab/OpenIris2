# D448. Every time in the protocol is the engine's; the client estimates the offset for display

- **Date:** 2026-11-09
- **Who:** the PI, confirming a proposal of Claude's first draft
- **Spec:** [ENGINE-SPEC 7.2](../spec/ENGINE-SPEC.md#72-the-clock), [ENGINE-SPEC 5.4](../spec/ENGINE-SPEC.md#54-status)

Proposal 7 of the engine design's first draft (f724c73), confirmed on 2026-11-09 (0def1a6): every time in the protocol is the engine's (`oi::now()`, seconds since the process started, per process); the client estimates the offset from round trips, for display only. Data keep the engine's times. The interface uses `client.now()` when it compares with engine times and its own clock only for itself.

The draft's estimate: the offset from the fastest of the last few round trips, refreshed every 5 s. As built (step 8, 706fa00; the review of 2026-11-15, 2185a6e): the fastest of the last 8 round trips of replies that carry `now` (`remote.hello`, `status`), refreshed every 2 s. The error is at most half the round trip, well under a millisecond on a local network, and the drift (tens of ppm) is negligible at that refresh.

`status` gained `now` and `recording_started` in step 2 (1be448b), so the recording timer counts from the engine's `recording_started` and an interface that connects during a recording shows the right time ([D442](442-the-live-path-keeps-the-samples-frames.md)). A presenter reports its targets' times in engine time too ([D445](445-presenters-register-and-report-in-engine-time.md)).
