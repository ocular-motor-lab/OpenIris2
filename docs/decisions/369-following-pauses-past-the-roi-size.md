# D369. Following pauses once it has moved the ROI its own size

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [UI-SPEC 5.6](../spec/UI-SPEC.md#56-the-roi-following-the-eye-draft)
- **Was cited as:** UI-SPEC 5.6 decision 7 (before the log)

Question 7 of the draft of [5.6](../spec/UI-SPEC.md#56-the-roi-following-the-eye-draft): the limit on how far it wanders: pause after moving the ROI its own size from where it started (the draft), or no limit?

The PI took the draft's limit: if following has moved the ROI more than its own width or height from where it started (switched on, or the last Center eye), it pauses and says so. It is a guard against following something that isn't the pupil.
