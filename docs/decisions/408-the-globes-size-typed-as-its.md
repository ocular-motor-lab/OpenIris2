# D408. The globe's size typed as its width in the image

- **Date:** 2026-11-22
- **Who:** the PI
- **Spec:** [UI-SPEC 12](../spec/UI-SPEC.md#12-calibrate), [PLUGINS-SPEC 8.8.1](../spec/PLUGINS-SPEC.md#881-the-eye-model-placed-by-hand)

**The globe's size typed as its width in the image** ([12](../spec/UI-SPEC.md#12-calibrate); the PI: *"this pixel size at the pupil is a very weird way to give scale"*, *"what you actually change is the globe size, that's what should be editable"*): Calibrate by hand's *Pixel size at the pupil, mm* gave way to *Globe's width in the image, px*, the width drawn, what the outline drags; a width typed sizes it as dragging the outline there would (the pixel size in proportion), the drawn globe following partway, its depth also the rig's. The pixel size at the pupil is in its tooltip.

Revised by [D286](286-calibrate-by-hand-the-globes-size.md) in what the width sets: the globe's radius, not the pixel size at the pupil. Related: [D237](237-shape-and-kappa-not-set-by-hand.md) (the globe's growing with the cornea's center).
