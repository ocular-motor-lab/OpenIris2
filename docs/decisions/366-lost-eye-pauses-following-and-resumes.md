# D366. A lost eye pauses following after 1 s, and it resumes by itself

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [UI-SPEC 5.6](../spec/UI-SPEC.md#56-the-roi-following-the-eye-draft)
- **Was cited as:** UI-SPEC 5.6 decision 4 (before the log)

Question 4 of the draft of [5.6](../spec/UI-SPEC.md#56-the-roi-following-the-eye-draft): *eye lost*: pause after 1 s without a good pupil (the draft; later, without the estimate) and resume by itself when the eye is back in the same ROI, or switch following off until it is switched on again?

The PI took the draft's first form: following **pauses after 1 s** without its estimate and **resumes by itself** when the estimate is back in that ROI (the head usually comes back), or after Center eye. While paused the ROI stays where it is, the camera's tile and the status bar say *Following paused: eye lost*, and an event goes in the recording. Not taken: switching following off until a person switches it on again. With [D368](368-no-search-for-a-lost-eye.md) (no search) this is the whole of what happens to a lost eye. A test: a drift faster than following pauses it, and it resumes when the eye comes back.
