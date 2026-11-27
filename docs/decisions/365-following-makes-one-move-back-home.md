# D365. Following makes one move back home, then waits at least 1 s

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [UI-SPEC 5.6](../spec/UI-SPEC.md#56-the-roi-following-the-eye-draft)
- **Was cited as:** UI-SPEC 5.6 decision 3 (before the log)

Question 3 of the draft of [5.6](../spec/UI-SPEC.md#56-the-roi-following-the-eye-draft): the pace. The draft stepped the ROI toward the eye 8 px at a time, at most every 200 ms, up to 40 px/s, until the estimate was back within half the dead zone; faster follows a head that moves more, but moves the ROI more often during eye movements.

The PI decided the pace should be **one move back home, then at least 1 s before another**: when the estimate has drifted from home by half the room ([D364](364-following-dead-zone-from-the-framing.md)), the ROI moves once, so that the estimate is back at its home (rounded to the camera's own step). Not 8 px steps, which could be bigger than the room (a tightly framed pupil has room of a few pixels). The result is the fewest moves and no overshoot.
