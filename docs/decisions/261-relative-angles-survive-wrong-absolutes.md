# D261. Relative angles survive wrong absolutes; who absorbs what is said where it is reported

- **Date:** 2026-11-24
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens)

The consequences of holding some head dimensions and the depth ([D259](259-head-pose-in-six-dimensions-with-widths.md)) were set out as who absorbs what error when an assumption is wrong. The PI: *"I like those consequences, they are all about who absorbs what error when one of the assumptions is wrong. We should make sure we are still able to fit and get good relative angles of eye motion even if some of the absolutes are off"*.

The design that follows: how far an eye turned between two targets comes from the data, the pupil's pixels at the targets (the gain), and never from an assumption that can be off; a wrong absolute shows in the millimeters and in kappa, said so where reported, not in the angles. In the pinhole model the image of an eye is unchanged when the eye, its offset and its distance are scaled together, so with the depth held, a rig depth off by a factor k (or a lens's focal length off by 1/k) is absorbed exactly by scaling `R`, the eye's offsets and the eyes' distance by k. A check on that model (five targets within ±10°, the camera 30, 50 and 70 mm away, the depth −10 % to +20 % off) fitted the size 9.4 to 12.5 mm for 10.4 and got every relative angle within ±25° right to 0.000°. What can spoil it is a prior pulling `R` back toward the population's: it has to stay loose against the gain (about 1 % from a grid), and the report says how far it moved the fit.

The table of assumptions (the rig's depth or a lens's focal length; the head's yaw and pitch, held; the eyes' distance and the head's left, up and roll; a population that isn't the subject's; a camera's elevation or a non-square pixel; a camera's yaw or roll, lens distortion) says for each who absorbs it and whether the relative angles hold; its rows marked **[to measure]** are not measured. Tested, a row each, on the rendered and synthetic eyes with the assumption wrong by a stated amount: the relative angles between targets agree with the truth to within 0.05° **[open: the bound]**, the millimeters move as the table says, and the report names who absorbed it.

Related: [D271](271-the-eyes-priors-as-ratios-the.md) (the report says each part's value, prior, width and spread). What a held dimension leaves in the answer is said where it is reported (no corrections kept out of sight).
