# D70. Both together and vergence are outputs of the same calibration, not a separate step

- **Date:** 2026-11-10
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 20.1](../spec/PLUGINS-SPEC.md#201-whats-there-and-whats-missing), [PLUGINS-SPEC 20.3](../spec/PLUGINS-SPEC.md#203-who-gives-what)
- **Was cited as:** PLUGINS-SPEC 20.6 decision 6 (before the log)

Decision 6 of the 2026-11-10 review of section 20, added the same day as the first build (commit 9c2a803): every calibration that gives each eye's gaze (`gaze.eye_model`, `gaze.pupil`, `gaze.dpi`, `gaze.gain`, later `gaze.iris`) also gives `oi/gaze/conjugate_angles` (and `conjugate_screen_point` with screen points) and `oi/gaze/vergence`, with the same code for all, the core's `BothEyesGaze` (`calibration.hpp`), declared with the calibration's outputs and filled at the end of `apply()`. `gaze.embedding` still fits both together directly. This replaced the draft's core step *Both eyes* (`gaze.both`), a combined step in the calibration band after the calibrations ([D68](068-both-together-mean-of-the-eyes.md)).
