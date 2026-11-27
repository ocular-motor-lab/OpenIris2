# D367. While following, a drawn eye region moves with the ROI

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [UI-SPEC 5.2](../spec/UI-SPEC.md#52-cameras-view), [UI-SPEC 5.6](../spec/UI-SPEC.md#56-the-roi-following-the-eye-draft)
- **Was cited as:** UI-SPEC 5.6 decision 5 (before the log)

Question 5 of the draft of [5.6](../spec/UI-SPEC.md#56-the-roi-following-the-eye-draft): drawn eye regions while following. [5.2](../spec/UI-SPEC.md#52-cameras-view) keeps a drawn region where it was drawn on the sensor when the ROI moves. While following, that would leave the region behind as the eye moves. The draft ignored a drawn region while following and made the whole ROI the eye's (with an ROI cropped around one eye, a region is rarely needed); the alternative was moving it with the ROI.

The PI chose moving it. A drawn region moves with the ROI: each frame's region is the drawn one shifted by how far that frame's ROI has moved since the region was drawn. A shadow or an eyelash moves with the head too, which is what a region leaves out. Since each frame carries its ROI (`FrameInfo::roi`, recorded), processing the recording again shifts the region the same way. When following is switched off, the region stays where it last was. Test: a drawn eye region moves with the ROI, and the same when the recording is processed again.
