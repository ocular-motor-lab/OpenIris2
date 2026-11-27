# D241. The eyelids' scale from the iris's true size, and which corners

- **Date:** 2026-11-22
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 24.3](../spec/PLUGINS-SPEC.md#243-how-per-frame-and-view), [PLUGINS-SPEC 24.10](../spec/PLUGINS-SPEC.md#2410-the-eyelids-on-the-eye-model-each-lid-on-the-globe-through-the-corners)

**The eyelids' scale from the iris's true size, and which corners** ([24.3](../spec/PLUGINS-SPEC.md#243-how-per-frame-and-view), [24.10](../spec/PLUGINS-SPEC.md#2410-the-eyelids-on-the-eye-model-each-lid-on-the-globe-through-the-corners); the PI: "yes to all six as long as they don't add much code"): without an iris step the eyelid step scales by the iris's width (the subject's, or the eye model's) over the pixel size at the pupil, the pupil step's own (`IrisRadiusOf`), not 2.4 pupil radii; its sizes re-expressed in true iris radii (×0.9, the ratio they were tuned at). The corners carry `placed`, and `oi/eyelids/opening` says whether its degrees rest on typical or placed ones. The webcam's field of view left as a setting of its own: the rig's lens can't describe a webcam that scales its sensor.

From PLUGINS-SPEC 24.3: the band's sizes had been tuned on the sample videos with the iris's radius taken as 2.4 pupil radii (72 px), 0.9 of its true radius there (80 px), and were re-expressed in true radii when the step took the iris's true size (2026-11-22, the PI: *"yes"*). Measured after: the sample videos' lids found as before (upper 100 and 98.2 %, lower 99.9 and 99.7 %); the rendered eyes' within their run-to-run spread (upper 97.5 to 100 %, lower 92.5 to 100 %, against 100 % and 97.5 to 100 % before). In true radii without re-expressing the sizes, the rendered eyes' upper lid fell to 85 %.

From PLUGINS-SPEC 24.10: that `oi/eyelids/opening` says which corners its degrees rest on, *typical* or *placed*, was agreed the same day (2026-11-22, the PI: *"yes"*).
