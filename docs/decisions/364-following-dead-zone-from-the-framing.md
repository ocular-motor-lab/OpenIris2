# D364. The dead zone comes from the framing: half the room left around the pupil and its glints

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [UI-SPEC 5.6](../spec/UI-SPEC.md#56-the-roi-following-the-eye-draft)
- **Was cited as:** UI-SPEC 5.6 decision 2 (before the log)

Question 2 of the draft of [5.6](../spec/UI-SPEC.md#56-the-roi-following-the-eye-draft): when does the ROI move? The first draft moved it only when the average came nearer an edge than a margin, by default a quarter of the ROI's width or height ("the margin: a quarter of the ROI's width and height, or a number of pixels you set? The ROI must still be big enough for the eye's whole range of movement plus the margin"). The second draft, following the eye's center, kept the estimate near its home within a dead zone of an eighth of the ROI with the eye's center and a quarter with the pupil's average, or a number of pixels set by the PI, with the note that the ROI must still hold the eye's whole range of movement around its home.

The PI: *"It depends how tightly framed the important elements are … The most useful case is for very zoomed in cameras where the pupil barely fits."* So the dead zone is neither a fraction of the ROI nor a number of pixels: it comes from the framing. When following starts (switched on, or after Center eye or the arrows move the ROI), it notes, over its averaging time ([D363](363-following-uses-a-two-second-median.md)), where its estimate is in the ROI (its home) and the room left on each side between what matters in the image (the pupil's outline and its glints; for DPI, P1 and P4) and the ROI's edges. The ROI moves once the estimate has drifted from home by **half the room** on that side. A tight framing moves after a few pixels, a loose one rarely. With no room (the pupil already touching an edge) following doesn't start, and says why: make the ROI bigger, or Center eye.

Two tests replaced the draft's "the estimate stays within the dead zone of its home": with a pupil that barely fits, a slow drift moves the ROI before the pupil reaches its edge; with no room around the pupil, following doesn't start.
