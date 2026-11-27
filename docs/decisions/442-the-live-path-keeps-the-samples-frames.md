# D442. The live path keeps each sample's frames, so overlays are drawn on their own frame

- **Date:** 2026-11-09
- **Who:** the PI, confirming a proposal of Claude's first draft
- **Spec:** [ENGINE-SPEC 5.8](../spec/ENGINE-SPEC.md#58-images-and-samples-for-display), [ENGINE-SPEC 6.2](../spec/ENGINE-SPEC.md#62-local-no-copies)

Proposal 5 of the engine design's first draft (f724c73), confirmed on 2026-11-09 (0def1a6): the live path keeps the frames of each published sample with it, so overlays are drawn on their own frame, locally too.

**The detail found on the way** (section 3 of the draft): the app's images and the sample it draws over them were read separately. The sync thread set the newest frames before processing, the live thread the newest sample after, so overlays were usually drawn one frame late. The eye-image feed already paired a frame with its own sample. At 1000 Hz about a third of the app's reads (1.69 million of 4.6 million in a probe) drew a sample over the next frame.

Built in step 2 (1be448b, 2026-11-09): the live path keeps the frames of each published sample with it (a fixed array of references, set under the lock it already takes: no allocation), and `Tracker::latest_display()` returns them together; the app draws every view from it. The same step added the playback fields, the recorder's counters, `recording_started` and `now` to `status`, so the recording timer counts from the engine's `recording_started` and is right for an interface that sees a recording already running ([D448](448-every-time-in-the-protocol-is-the-engines.md)). A remote interface gets the same pairing: the eye-image notification carries the frame's sample ([5.8](../spec/ENGINE-SPEC.md#58-images-and-samples-for-display)).
