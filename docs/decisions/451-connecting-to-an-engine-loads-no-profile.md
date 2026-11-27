# D451. Connecting to a running engine loads no profile

- **Date:** 2026-11-09
- **Who:** the PI, confirming a proposal of Claude's first draft
- **Spec:** [ENGINE-SPEC 7.5](../spec/ENGINE-SPEC.md#75-preferences-the-last-profile-logs)

Proposal 9 of the engine design's first draft (f724c73), confirmed on 2026-11-09 (0def1a6): the last profile is loaded only when the app starts its own engine; connecting to a running engine shows the engine as it is, since it may be recording. The app's preferences (the last profile, windows) stay on the interface's computer ([D318](318-the-last-profile-loaded-is-remembered.md)). Built in step 8 (706fa00): `--connect HOST:PORT` runs no engine of its own and loads no profile into an engine it connects to; `--profile` waits for the connection.
