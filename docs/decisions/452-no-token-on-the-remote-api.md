# D452. No password or token on the remote API

- **Date:** 2026-11-09
- **Who:** the PI
- **Spec:** [ENGINE-SPEC 7.6](../spec/ENGINE-SPEC.md#76-several-interfaces)

Question 8 of the engine design's first draft (f724c73) asked for access over a network: anyone who can connect controls the engine, and listening beyond the computer is an explicit choice (`remote.bind`); is that enough for a remote interface, or does it need a token? The PI's answer (c55727c, 2026-11-09): it is enough. There is no password or token on the remote API: anyone who can connect controls the engine, and listening beyond the computer stays an explicit setting (`remote.bind`), as before. Together with [D352](352-the-tracker-is-an-engine-library.md), where several interfaces control one engine with no lock.
