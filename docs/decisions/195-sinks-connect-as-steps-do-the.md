# D195. Sinks connect as steps do; the Data pipeline still draws them apart, with no lines

- **Date:** 2026-11-19
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 3.8](../spec/PLUGINS-SPEC.md#38-consumers-recording-streams-remote-clients)

**Sinks connect as steps do; the Data pipeline still draws them apart, with no lines** ([3.8](../spec/PLUGINS-SPEC.md#38-consumers-recording-streams-remote-clients), draft).

From PLUGINS-SPEC 3.8 ("Draft (2026-11-19, the PI)"): a consumer's inputs are connected as a step's are ([18.3](../spec/PLUGINS-SPEC.md#183-connections)), so one rule covers what a step and a sink read (the PI: *"for sinks. I think they should use the input/output structure"*); the Data pipeline still draws the sinks apart, as then: a box each listing what it takes, with no lines (the PI: *"We don't need arrows for them"*). Not built: it was part 3, (c), of the inputs and outputs between steps (3.2, see [D186](186-images-between-steps.md)), whose parts (a) and (b) were built on 2026-11-19.
