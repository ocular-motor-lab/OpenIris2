# D150. No iris size in the Eyes tab

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.13](../spec/PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)
- **Was cited as:** PLUGINS-SPEC 8.13 decision 4 (before the log)

Decision 4 of [8.13](../spec/PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand): the typed-in iris size goes (`iris.manual`, the Eyes tab's *Iris diameter* in pixels, and the *iris-diameter* preview it alone used). It gave the pixel size at the eye by matching a circle to the iris, which Calibrate by hand does better, in Calibrate; the rig and the steps that find the iris give it otherwise; no built-in profile used it, and it was one more iris number in another place. What is lost: a one-target regression's average eye takes the rig's pixel size instead of one set per subject. The PI agreed on 2026-11-16 (*"ok"*), unsure whether to keep it.

The circle to match moves to Calibrate by hand: the iris drawn over the eye (an ellipse when the eye is turned), sized by dragging the globe's edge. Matching it sets how big a pixel is, never how wide the iris truly is, so the *Iris width* row has no circle of its own: the true width is measured, or 11.7 mm. On 2026-11-22 the circle became a round one about the pupil's center ([D239](239-iris-circle-stays-on-the-pupil.md)) and the calibrations found the iris's width themselves ([D245](245-the-iris-as-it-looks-in.md)).
