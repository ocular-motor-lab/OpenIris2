# D430. LSL is a program of its own, not a part of the engine

- **Date:** 2026-11-08
- **Who:** Claude, building the LSL bridge for the PI
- **Spec:** [SPEC 14.2](../spec/SPEC.md#142-protocols), [SPEC 12.5](../spec/SPEC.md#125-analysis-components)

LSL (Lab Streaming Layer), the channel for logging and syncing with other devices (not for gaze-contingent control), is published by `openiris2-lsl`, a separate program that reads the live samples from the shared-memory channel and the events from the JSON-RPC server and publishes them as LSL streams (Gaze, 9 channels; Markers), timestamped on LSL's clock. The engine does not link liblsl.

It is a separate process on purpose. liblsl bundles an older copy of the networking library (Asio), and in one program with OpenIris 2's own copy the two copies' weak symbols were merged at load time and the program crashed; hidden symbol visibility does not help, because it does not cover template statics. In the first form of the spec (the 2026-11-08 design notes, commit 0cfb964) the bridge "reads the shared-memory channel and publishes it" with that reason beside it ("the two copies crashed in one program"); the review of 2026-11-15 added the events over JSON-RPC. To convert host times across processes the shared-memory header carries the writer's clock origin (commit 333a106, with a test against a real LSL inlet: 300 samples on LSL's clock, and the events). The sanitizer builds are made without LSL, to check OpenIris 2's own code and not liblsl's (commit 477ee95).

SPEC 12.5 says the same of an output that sends samples somewhere: it is an analysis component that produces no events, and none is built, because LSL is a program of its own.
