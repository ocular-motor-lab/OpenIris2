# D352. The tracker is an engine library; the interface is its client

- **Date:** 2026-11-09
- **Who:** the PI
- **Spec:** [ENGINE-SPEC 4](../spec/ENGINE-SPEC.md#4-the-shape), [ENGINE-SPEC 7.6](../spec/ENGINE-SPEC.md#76-several-interfaces), [UI-SPEC 1](../spec/UI-SPEC.md#1-goals)

The tracker runs as a library independent of the interface (the engine); the interface is a client that controls it in the same process or over the remote API, through one interface, and never reaches into the tracker: everything it shows is a command or a notification (the design: [ENGINE-SPEC](../spec/ENGINE-SPEC.md)). Several interfaces can control one engine at once, often one on the tracking computer and one remote.
