# D447. An oi::Engine owns the tracker and its channels; an app connected to another engine starts none

- **Date:** 2026-11-09
- **Who:** the PI, confirming a proposal of Claude's first draft
- **Spec:** [ENGINE-SPEC 7.1](../spec/ENGINE-SPEC.md#71-the-engine-object), [ENGINE-SPEC 3](../spec/ENGINE-SPEC.md#3-where-things-stand)

Proposal 6 of the engine design's first draft (f724c73), confirmed on 2026-11-09 (0def1a6): an `oi::Engine` owns the tracker and its channels; an app connected to another engine starts none.

**Before** (section 3 of the draft): the app's constructor declared `ui.eye_order` and the remote settings, and created the `RemoteServer`, `ShmWriter` and `LegacyServer` (main.cpp:349-385); `openiris2-serve` created its own and didn't declare the remote settings, so a profile's `remote.*` values were reported as unknown there. Times were `oi::now()`, seconds since the process started.

Built in step 1 (cab780f, 2026-11-09): `oi::Engine` (in `openiris::remote`) holds a `Tracker`, declares the `remote.*` settings and opens the channels they turn on (JSON-RPC, shared memory, the OpenIris protocol), with the command line's options taking precedence; a channel that can't open is listed as unavailable and the others open. The app creates one instead of its three servers and reads the endpoints and the client count from it. `openiris2-serve` became `main()`, an `Engine` and a wait: it declares the remote settings, so a profile's `remote.*` values apply and its channels follow them; `--port` and `--bind` take precedence, JSON-RPC is always on, and only JSON-RPC failing to open stops it (a stale shared-memory segment no longer does). The channels read their settings when the engine opens them. Tests: `test_engine.cpp`, five cases.

The draft had the engine own the log too; as built the log stays the program's, one per process however many engines it runs ([SPEC 19.1](../spec/SPEC.md#191-log)).
