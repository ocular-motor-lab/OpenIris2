# D436. On one computer the engine runs in the app's process by default

- **Date:** 2026-11-09
- **Who:** the PI
- **Spec:** [ENGINE-SPEC 4](../spec/ENGINE-SPEC.md#4-the-shape)

Question 7 of the first draft of the engine design (commit f724c73) asked for the default on one computer: the engine in the app's process (simplest, fastest), or in a process of its own that survives an interface crash, with shared memory for images? The PI's answer (c55727c, 2026-11-09): the app's process, by default; another process, the app connecting to the engine on `127.0.0.1`, stays possible. The third way to run, then, is "possible, not the default: on one computer the engine runs in the app's process".

The reasons are the draft's two: it is the simplest and the fastest. In the same process the client hands out frames, samples and settings as shared references, with no copies and no more work on the live path than before ([6.2](../spec/ENGINE-SPEC.md#62-local-no-copies); the goal "Local costs nothing"). What an engine in a process of its own would give, an interface crash that leaves the engine and the recording running, a remote interface already has, since the engine outlives its interface ([4](../spec/ENGINE-SPEC.md#4-the-shape)).
