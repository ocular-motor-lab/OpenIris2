# D368. Following does not search for a lost eye

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [UI-SPEC 5.6](../spec/UI-SPEC.md#56-the-roi-following-the-eye-draft)
- **Was cited as:** UI-SPEC 5.6 decision 6 (before the log)

Question 6 of the draft of [5.6](../spec/UI-SPEC.md#56-the-roi-following-the-eye-draft): searching for a lost eye: none (the draft), or later one of two ways: stepping the ROI around where the eye was lost (no gap in the stream, but frames without the eye); or one full-sensor frame (on the FLIR cameras a short gap in the stream, since the ROI's size can't change while streaming).

The PI took none. With a small ROI nothing says which way the eye went; following pauses ([D366](366-lost-eye-pauses-following-and-resumes.md)) and resumes by itself when the eye is back in that ROI (the head usually comes back), or after Center eye ([5.2](../spec/UI-SPEC.md#52-cameras-view), which a person asks for and which takes a full-sensor frame where the source can).
