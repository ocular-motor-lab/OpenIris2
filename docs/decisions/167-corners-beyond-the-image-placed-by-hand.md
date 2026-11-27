# D167. Corners a video does not show are placed by hand, beyond the image's edge

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 24.10](../spec/PLUGINS-SPEC.md#2410-the-eyelids-on-the-eye-model-each-lid-on-the-globe-through-the-corners)
- **Was cited as:** PLUGINS-SPEC 24.10 decision 7 (before the log)

A decision from building it. The PI: *"Corners by hand"*: where a video does not show the corners, they are placed by hand, beyond the image's edge, because the step's own search puts them where nobody can check them, differently from run to run. *Calibrate by hand* opens zoomed out to show corners beyond the image. The corners the step found itself held each lid's fullness at 0.7. Revised by [D207](207-the-eyes-corners-are-typical-until.md), which made the corners typical until moved, so that the step does not look for them at all.
