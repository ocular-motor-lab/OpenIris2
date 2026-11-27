# D20. Settings are in physical units (mm, mm², deg/s), never pixels

- **Date:** 2026-11-08
- **Who:** the PI

Settings are in physical units (mm, mm², deg/s), never pixels. The scale belongs to the view, frame by frame, given by whoever defines the view (a source for eye cameras, a face stage for a webcam, from the distance or the iris); a per-camera value (from the source, or a default by role, corrected or measured by the user) is only the starting value until something measures it. Stages convert their settings with it; measures stay in image pixels.
