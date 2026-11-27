# D363. Following averages the eye's center over 2 s, the pupil alone over 5 s

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [UI-SPEC 5.6](../spec/UI-SPEC.md#56-the-roi-following-the-eye-draft)
- **Was cited as:** UI-SPEC 5.6 decision 1 (before the log)

Question 1 of the draft of [5.6](../spec/UI-SPEC.md#56-the-roi-following-the-eye-draft): *the averaging*. The draft, once it followed the eye's center ([D362](362-the-roi-follows-a-head-estimate.md)), took the median of the eye's center over the last 1 s (against the noise the glints add), or of the pupil's good samples over 2 s without glints. Longer is steadier; shorter follows a head that moves faster. (The first draft, which followed the pupil alone, had the median of the pupil over 2 s.)

The PI chose longer than drafted: the median of the eye's center over the last **2 s**; without glints (no center), of the pupil over the last **5 s**. The decision gives no reason beyond *longer*; the design's own is that the ROI must follow the head, not the gaze, and must not chase saccades, and the pupil's own average is also moved by a long look to one side. The same averaging time is the time over which following notes its home when it starts ([D364](364-following-dead-zone-from-the-framing.md)) and the time of the 80 % rule (it moves only while its estimate was there for at least 80 % of it). The slip estimator's steady center is the median over its own `window`, 2 s ([D293](293-one-box-for-the-slip-the.md)).
