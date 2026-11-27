# D161. The eye's corners: found by the step, moved by hand if wrong

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 24.10](../spec/PLUGINS-SPEC.md#2410-the-eyelids-on-the-eye-model-each-lid-on-the-globe-through-the-corners)
- **Was cited as:** PLUGINS-SPEC 24.10 decision 1 (before the log)

The draft asked where the corners come from: placed by hand with the eye model (two more points per eye on the held frame of 8.8.1); or found by the step over the first seconds, as the two points on the lid sphere that best explain the free arcs over many frames, which narrows the parabolas' crossings; or both, found and then moved by hand if wrong. Fixed on the head means fixed with the eye model: if the model's center moves in the camera ([UI-SPEC 5.6](../spec/UI-SPEC.md#56-the-roi-following-the-eye-draft)), they move with it.

The PI: *"Yes, both"*: found by the step, moved by hand if wrong. The search went with [D207](207-the-eyes-corners-are-typical-until.md), which made the corners typical until a person moves them; see also [D167](167-corners-beyond-the-image-placed-by-hand.md). Revised by [D207](207-the-eyes-corners-are-typical-until.md).
