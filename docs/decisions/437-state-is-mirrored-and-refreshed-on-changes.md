# D437. The client mirrors state and refreshes it on change notices; it does not poll

- **Date:** 2026-11-09
- **Who:** the PI, confirming a proposal of Claude's first draft
- **Spec:** [ENGINE-SPEC 5.1](../spec/ENGINE-SPEC.md#51-rules), [ENGINE-SPEC 5.2](../spec/ENGINE-SPEC.md#52-change-notices), [ENGINE-SPEC 6.2](../spec/ENGINE-SPEC.md#62-local-no-copies)

Proposal 1 of the engine design's first draft (f724c73), confirmed on 2026-11-09 (0def1a6): state is mirrored by the client and refreshed on `changed` notices naming a topic, not polled. The interface draws 60 times a second and must never wait on the network, so the client fetches each piece of state once and keeps it, fetches it again when the engine says it changed, and the interface reads the client's copy; what changes fast (setting values, status, samples, images, events) is pushed.

For the local client the same rule was also the cheaper one. The app used to call `pipeline_config()` and its kin each frame, each taking a lock and copying JSON, several times per frame; the mirrored state, refreshed on change notices, replaces that.

The first draft's topics were `settings.schema`, `profile`, `plugins`, `source`, `recording`, `calibration` and `latency`, with the unsaved-changes list checked at most a few times a second, not on every setting change. Step 5 (c06aaba) added `engine` and the merging over 20 ms; `plugins.on` came with the plugin manager (2026-11-11, 98d1f81); the review of 2026-11-15 (2185a6e) set each topic's list of queries to what the client fetches and marked `latency` as not built; and the `plugins` topic was renamed `steps` with the rename of plugins to components in the code (2026-11-21, 53580f3).
