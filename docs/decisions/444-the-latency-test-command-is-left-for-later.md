# D444. The simulated latency test as an engine command is left for later

- **Date:** 2026-11-09
- **Who:** the PI
- **Spec:** [ENGINE-SPEC 5.10](../spec/ENGINE-SPEC.md#510-history-and-the-rest), [ENGINE-SPEC 5.2](../spec/ENGINE-SPEC.md#52-change-notices), [ENGINE-SPEC 6.3](../spec/ENGINE-SPEC.md#63-remote-json-rpc), [ENGINE-SPEC 9](../spec/ENGINE-SPEC.md#9-steps)

The first draft of the engine design (f724c73) made the simulated latency test a command on the engine, `latency.simulate {display_hz, added_ms, seconds}`: it runs the engine's own tracker, returns when started, and `latency.status` gives progress and the result (a `changed` notice of the topic `latency` when it ends), so a remote interface could run it. It was step 6's last item (with `traces.recent` and `events.recent`).

When step 6 was built (3f55af5, 2026-11-09) the command was left out, at the user's request: the app still calls `run_latency_simulation` on its tracker from its own thread, the one place it reaches into the tracker, and a remote interface has no latency test until it moves. Step 6 was built without it, the `latency` topic and the two commands are marked not built, and the remote client (step 8, 706fa00) runs the simulated latency test only with the app's own engine.

Related: on 2026-11-26 the latency test became a tool in the main menu, not a profile, and plugins can add tools; whether it moves out of the core stays open ([D297](297-latency-test-is-a-tool-not-a-profile.md)). The latency test's own window is a screen the camera faces, the same kind of thing as the calibration targets' screen ([5.11](../spec/ENGINE-SPEC.md#511-calibration-targets-three-places)).
