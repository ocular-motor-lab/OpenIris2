# D259. The head is a pose in all six dimensions, a width saying which are fitted

- **Date:** 2026-11-24
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens)

Where the eyes are, in the fit of the 3D eye model: the two eyes' centers are six numbers, and the images show four of them, each eye's left and up. Depth trades with the size (the image fixes their ratio, as the PI said on 2026-11-21, see [D210](210-placing-by-hand-stays-in-2d.md)), the head turned about the line through both eyes (its pitch) moves neither, and its yaw is only the eyes' depths differing. Before this, each eye's place was fitted alone, with the widths `prior.depth` (2 mm) and `prior.across` (10 mm) of the fit as first built ([D205](205-the-eye-model-in-3d-through.md)).

The PI, on how to say which of them are fitted: *"to be generic maybe the head should have all the dimensions, we should just use the width to control which ones are pinned. So you have a prior vector [0 0 0], with width [0 a b] for position and similar for orientation angles where only roll has non-zero width"*.

So the head is a pose, all six dimensions: its position (x forward, y left, z up, mm) and its orientation (yaw, pitch, roll, deg, as a camera's, SPEC 9.3) about the point between the eyes, as a deviation from where the head step puts it (the rig's head when there is none). Each dimension is a parameter with a prior mean 0 and a width; width 0 holds it (what `fit_with_priors` already did), so no dimension is special-cased.

The defaults are the ones the images can tell: position widths [0, a, b] (depth held, left and up free) and orientation widths [0, 0, c] (only the roll free). The PI: *"I would pin the depth, pitch and yaw … Then fit the 2 positions and 1 head roll as those are the ones that really change the position of the eyeballs in the images"*, and *"right now the depth should be pinned and all the variance goes into the size. When we work with multiple cameras and/or lights maybe we'll try to fit both"*: that is a width above 0 for the depth (and the yaw) of a setup that can tell them. A dimension given a width the data can't use stays at the prior mean and the report says so (`from_data` 0: the fit says it is as unknown as before).

The widths are the setup's, not the subject's (a chin rest holds the head to a couple of mm, a headset to ten, a desk tracker less), which led to the rig's settings, [D264](264-head-tolerances-in-the-rig-settings.md). The default width of left and up, 10 mm, is the width across of the fit as first built; the roll's 5° is **[open]**.

What the held dimensions leave in the answer is said where it is reported (no corrections kept out of sight): a head turned against the rig is in kappa while its yaw and pitch widths are 0; the rig's depth error is in `R` while the depth's width is 0; `R` is each eye's own while the depth and the yaw are held (a head yawed 10° puts the eyes about ±5.5 mm in depth apart, which one shared `R` could not fit); with one eye seen, the eyes' distance with `left`, and `roll` with `up`, can't be told apart from one eye's two numbers. The PI's view of those consequences: [D261](261-relative-angles-survive-wrong-absolutes.md).

Part of [D271](271-the-eyes-priors-as-ratios-the.md); the eyes' distance: [D260](260-eyes-distance-is-a-multiple-of-r.md).
