# D24. Recording, streams and remote clients are consumers

- **Date:** 2026-11-08
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 3.8](../spec/PLUGINS-SPEC.md#38-consumers-recording-streams-remote-clients)

Recording, streams and remote clients are consumers: each chooses outputs from the same catalog by ID (wildcards allowed). Timing, events, settings changes, models and calibration samples are always kept; recording an image turns it on; recording chooses what is kept, not what is computed. Core outputs are always recorded. (Revised the same day: only outputs a step makes are recorded, [3.8](../spec/PLUGINS-SPEC.md#38-consumers-recording-streams-remote-clients); whether core columns are always there is **[open]**.)
