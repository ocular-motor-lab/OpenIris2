# D24. Recording, streams and remote clients are consumers

- **Date:** 2026-11-08
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 3.8](../spec/PLUGINS-SPEC.md#38-consumers-recording-streams-remote-clients)

Recording, streams and remote clients are consumers: each chooses outputs from the same catalog by ID (wildcards allowed). Timing, events, settings changes, models and calibration samples are always kept; recording an image turns it on; recording chooses what is kept, not what is computed. Core outputs are always recorded. (Revised the same day: only outputs a step makes are recorded, [3.8](../spec/PLUGINS-SPEC.md#38-consumers-recording-streams-remote-clients); whether core columns are always there is **[open]**.)

From UI-SPEC 10 (2026-11-08, the day of the revision above): the interface and the file side of it. *The samples file has columns only for outputs the pipeline produces and the record list keeps* (no columns of NaN for what nothing measures); the recorder writes a column when its output is on the record list and a plugin in use produces it, from the plugins' contracts. The default synthetic profile's samples file went from 91 columns, most of them NaN, to the pupil, glints and gaze, and the Samples file box in the Data pipeline counts the same (commit df1e8fc; [4](../spec/UI-SPEC.md#4-setup)).
