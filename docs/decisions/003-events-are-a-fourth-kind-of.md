# D3. Events are a fourth kind of output, only for consumers

- **Date:** 2026-11-08
- **Who:** the PI

Events are a fourth kind of output: sparse, with the time it happened and the time it was decided, recorded in the log. They go only to consumers (recording, remote clients, streams, the interface), never to plugins; how a plugin decides to emit one is up to it.
