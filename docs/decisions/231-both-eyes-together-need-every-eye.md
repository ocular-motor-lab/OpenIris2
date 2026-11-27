# D231. Both eyes together need every eye calibrated

- **Date:** 2026-11-21
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 20.3](../spec/PLUGINS-SPEC.md#203-who-gives-what)
- **Was cited as:** PLUGINS-SPEC 20.6 decision 4 (before the log)

**Both eyes together need every eye calibrated** ([20.3](../spec/PLUGINS-SPEC.md#203-who-gives-what), decision 4 revised): conjugate gaze is the mean of the eyes the calibration gives gaze for, on a frame that has them all; none when one of two is lost (the other alone jumped by half the vergence, a spurious saccade for `saccades.velocity`); with one eye calibrated, that eye's.

From the spec: Decision 4 of the 2026-11-10 review of section 20, as first decided: one eye calibrated, or one lost this frame: both together is that eye's gaze. It should almost always be there, in angles or on the screen.

Revised 2026-11-21 (the PI, after the audit): with one eye calibrated, that eye's; with both, none on a frame that lost one, not the other alone (it jumps by half the vergence, which reads as a saccade: about 3° at 60 cm, and a saccade detector reading it would see a saccade; and anything standing in for the lost eye would be a guess). The vergence is left minus right, none when an eye isn't measured; the quality is the lower eye's.

Also decided on 2026-11-21 (the PI): later, a filter giving a running prediction of binocular gaze in 3D, as its own step and output. Not built (20.3).
