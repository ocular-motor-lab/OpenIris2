# D66. "Conjugate" is the name for both eyes together

- **Date:** 2026-11-10
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 20.2](../spec/PLUGINS-SPEC.md#202-the-outputs)
- **Was cited as:** PLUGINS-SPEC 20.6 decision 1 (before the log)

Decision 1 of the 2026-11-10 review of section 20 (answers in its 20.6): both eyes together is named *conjugate*. `oi/gaze/conjugate_angles` and `oi/gaze/conjugate_screen_point` took the place of the draft's `binocular_angles` and `binocular_screen_point` (the code renamed them with the first build, commit 9c2a803, the same day); the recorded columns are `gaze_conjugate_angles_h`, `_v`, `_basis`. The other way two eyes can be "both" is vergence, how they differ, which has its own output ([D67](067-vergence-left-minus-right-signs.md)).
