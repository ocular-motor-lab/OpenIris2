# D323. A live camera never ends: a failed read is retried

- **Date:** 2026-11-08
- **Who:** the PI
- **Spec:** [UI-SPEC 4](../spec/UI-SPEC.md#4-setup), [UI-SPEC 5.1](../spec/UI-SPEC.md#51-eyes-view)

A live camera never "ends": a failed read is retried, and only 5 s without frames is an error (a webcam read dropped once used to stop tracking as "all frames processed"). The **Eye regions** settings (each eye's region by hand) are hidden when a step finds the eyes every frame.
