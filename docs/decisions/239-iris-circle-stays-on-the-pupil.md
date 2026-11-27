# D239. The iris circle in Calibrate by hand is round and stays on the pupil

- **Date:** 2026-11-22
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.13](../spec/PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)

Calibrate by hand shows how the iris looks as a circle about the pupil's center, as wide as the calibration found on its frame or as the eye model in effect has it, with its edge dragged or its width typed (*Iris width in the image, px*), sent with the placement (`iris_px`). The PI, on its shape: *"iris size adjustment should be based only pupil center I think. No distortion"*, so a circle and not the ellipse a turned eye would show; and on where it sits when dragged: *"keep it fixed"*. The circle stays on the pupil, so on a frame where the eye looks away, where the pupil isn't the iris's center, the circle sits off the iris's center; the width is what the hand sets, not the position.

This is the form the by-hand setting took when the *Iris size* procedure, built first, was folded into the calibrations (found) and Calibrate by hand (set) ([D240](240-an-iris-size-procedure-replaced.md)); the iris drawn as an ellipse over the eye, sized by dragging the globe's edge, was the first form of the circle to match ([D150](150-no-iris-size-in-eyes-tab.md)). See [D245](245-the-iris-as-it-looks-in.md).
