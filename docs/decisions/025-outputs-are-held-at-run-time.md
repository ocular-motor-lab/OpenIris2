# D25. Outputs are held at run time in a sample laid out when the profile loads

- **Date:** 2026-11-08
- **Who:** the PI

Outputs are held at run time in a sample laid out when the profile loads: one slot per output instance, written and read through typed handles, so a plugin can write only what it declared. Samples are pooled and shared by reference. Consumers (recording, remote, shared memory, LSL) work from the layout's field table.
