# D550. A second engine on one computer takes a shared-memory name of its own: `openiris2-serve --shm NAME`

- **Date:** 2026-11-29
- **Who:** the PI (#70: asked which way, chose the flag)
- **Spec:** [ENGINE-SPEC 7.1](../spec/ENGINE-SPEC.md#71-the-engine-object), [remote.md](../remote.md#shared-memory)
- **Follows:** [D507](507-engine-drops-the-old-text-protocol.md) (the old protocol and its port are gone), [D447](447-an-engine-object-owns-the-tracker.md)
- **Status:** built (#70)

**What was asked.** The first headless run (#65) found that a second engine on a computer where another OpenIris 2 already runs cannot take two of its channels: the shared-memory name `openiris2_samples` and the old protocol's port. The old protocol and its port went with D507, and JSON-RPC and UDP already follow `--port`. What was left was the shared-memory name: whether it could be set for each engine, or stay one for the computer. Two engines on one computer is a real case (a test engine beside the app, one engine for each rig), and the second ran without shared memory and said so.

**The decision.** It can be set. `openiris2-serve --shm NAME` names the shared-memory object (`ChannelOptions::shm_name`, which the engine already took). The default stays `openiris2_samples`, so nothing that reads it changes and the stable name only gains a way to be different. A program reading another engine passes the same name: `SharedMemorySamples("rig2_samples")` in Python, `oi2_shm_open(&shm, "rig2_samples")` in C, `openiris2-lsl --shm rig2_samples`; all three already took a name. Two engines with the same name still behave as before: the second runs without shared memory and says so.

**Not taken.**
- **A setting (`remote.shm_name`).** The remote.* settings travel with a profile, and several engines on one computer may load the same profile: each would ask for the same name and the second would lose it, which is the problem again. A name is the process's, as `--port` already takes precedence over `remote.port` for the same reason.
- **A name derived from `--port`** (`openiris2_samples_9011`). A reader would have to know the rule, and the clients take a name already.
- **A flag in the app.** The app is one per computer and takes the default; the engines beside it take the other names.
- **One shared-memory channel for the computer, documented.** Said in docs/remote.md since #65, and enough for one engine; it left the several-rigs case without the fast local path.

**What it checks.** A test opens three engines in one process: the first takes a name, a second with the same name has JSON-RPC and no shared memory, a third with a name of its own has both, and a reader attaches to each by its name (`tests/test_engine.cpp`).
