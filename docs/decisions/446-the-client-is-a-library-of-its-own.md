# D446. The client is a library of its own that links the core; the app stops including tracker.hpp

- **Date:** 2026-11-09
- **Who:** the PI, confirming a proposal of Claude's first draft
- **Spec:** [ENGINE-SPEC 6.4](../spec/ENGINE-SPEC.md#64-where-the-code-lives), [ENGINE-SPEC 13](../spec/ENGINE-SPEC.md#13-open-questions)

Proposal 10 of the engine design's first draft (f724c73), confirmed on 2026-11-09 (0def1a6): the client is a library of its own, `openiris::client` (`src/client`: `Client`, `LocalClient`, `RemoteClient`), linking the core for its types and asio for the remote client; the app links the client and no longer includes `tracker.hpp`, a build check holding that line once it is so. The app reached `tracker.hpp` for 118 calls at the start ([D435](435-the-work-goes-in-steps-in-order.md)); the steps took them to the client one by one, and only the simulated latency test still calls the tracker ([D444](444-the-latency-test-command-is-left-for-later.md)).

**The remote-only app.** Question 5 of the first draft asked whether a remote-only build of the app, without OpenCV and FFmpeg, is worth splitting the core's data types (frames, samples, outputs, settings, events) into a small library. The draft noted it as **[open]**; the answer of c55727c (2026-11-09) wrote "Proposed: not now; one app that does both"; then 619df5b the same day changed that to "Kept open: the design doesn't depend on it, and the split can come at any step". So the app stays one program that can do both, containing the whole tracker, OpenCV and FFmpeg included, also when it only connects to an engine elsewhere; a lighter app for that case alone is question 2 of [13](../spec/ENGINE-SPEC.md#13-open-questions).
