# D415. The Overlays button: what the eye images draw is chosen, and saved with the profile

- **Date:** 2026-11-23
- **Who:** the PI
- **Spec:** [UI-SPEC 8.2](../spec/UI-SPEC.md#82-subject-parameters)

**The Overlays button** ([8.2](../spec/UI-SPEC.md#82-subject-parameters); the PI, 2026-11-23): the Eyes view has an *Overlays* button whose popup has a check for each step's overlay (the pupil, the glints, the 3D eye model...), to hide what it draws on the eye images, and one for each subject parameter's preview, to keep it drawn and not only while it's adjusted ([D11](011-each-plugin-provides-an-overlay-as.md) had the overlays always drawn and the previews drawn only while their setting is in use). Both choices are settings the interface itself declares, `ui.overlays_hidden` (a list of step IDs) and `ui.previews_pinned` (a list of subject parameters), lists of names, so the profile saves them the way it saves `ui.eye_order`. The spec text was added in commit 817b9e8 (2026-11-23). The PI's own words are not on record. Later choices of the same popup: [D416](416-scale-bar-on-the-eye-images.md) and *Nose side (N)* ([D423](423-n-marks-the-nose.md)).
