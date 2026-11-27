# D36. Calibration works in gaze angles in the head frame

- **Date:** 2026-11-09
- **Who:** the PI

Calibration works in gaze angles in the head frame; what the subject looks at (none, screen, head-fixed display, scene camera) is a model of its own (`oi/model/viewing`), and the projection onto a screen is a separate step, present only when there is a screen.
