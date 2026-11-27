# D353. Trace panels plot the output they name

- **Date:** 2026-11-09
- **Who:** the PI
- **Spec:** [UI-SPEC 6.1](../spec/UI-SPEC.md#61-trace-panels), [ENGINE-SPEC 5.10](../spec/ENGINE-SPEC.md#510-history-and-the-rest)

Trace panels plot the output they name, not a fixed set of measures: the engine's trace history keeps the panels' columns, so any output can be traced, and a remote interface gets the same traces (ENGINE-SPEC 5.10). *+ Add panel* also offers every other measure being produced.
