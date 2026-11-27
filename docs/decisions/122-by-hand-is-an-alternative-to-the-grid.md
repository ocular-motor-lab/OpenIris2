# D122. By hand is an alternative to the 9-target calibration, not something that works with it

- **Date:** 2026-11-15
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.8.1](../spec/PLUGINS-SPEC.md#881-the-eye-model-placed-by-hand)
- **Was cited as:** PLUGINS-SPEC 8.8.1 decision 6 (before the log)

The draft's question 6: a grid afterwards starts from the placement, its center a prior a few pixels wide (the draft's proposal); only starts from it, the priors as before; or ignores it? (The draft's picture was a grid starting from the placement's size as its pixel size, with what the grid fits replacing what the hand set; and by hand after a grid opening on the grid's model drawn on the frame, *Cancel* keeping it, a change making a model by hand and the correction going.)

The PI's answer, in the PI's words: *an alternative to the 9-target calibration, not something that works with it*. So the model is made by hand or by a grid of targets, not by both together: a grid ignores a placement (it starts from typical values, whatever was placed), and a placement replaces a grid's model and its correction (`FitResult::cleared`). One target works after either ([D121](121-one-target-after-by-hand-moves-the-globe.md)). Related: [D146](146-calibrate-by-hand-as-third-procedure.md), [D236](236-a-grids-correction-deleted.md).
