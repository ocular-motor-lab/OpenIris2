# D148. The iris width was locked while calibrated, then not

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.13](../spec/PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)
- **Was cited as:** PLUGINS-SPEC 8.13 decision 2 (before the log)

Decision 2 of [8.13](../spec/PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand). The draft asked what changing the width after calibrating does: count from the next model made anew, the model in effect keeping its own width (recommended), or rescale the model in effect at once (its pixel size and the pupil's distance by the ratio); rescaling keeps the gaze from the pupil alone the same but not the gaze with glints, whose cornea is in millimeters. The PI: *"How about being locked and only unlock if calibration is cleared or reset. Which is an option that maybe we should have."*

Decided 2026-11-16: the width can't change while a model made with it is in effect (the eye model, `gaze.iris`'s, an average eye's that took its scale from the iris); clearing the calibration, or resetting that model, unlocks it. `iris_locks` found the model per eye; `settings.set` refused another value with "Locked: the eye model was made with it. Clear the calibration, or reset that model, to change it." (another model's name when it was the one); the tracker set the setting to the models' width whenever a command changed them (a fit, a calibration loaded, a recording opened or closed, a profile or settings loaded). *Clear the calibration*, beside *Save the calibration…* and *Load a calibration…*, was `models.reset {}`, which existed: every model in effect forgotten at once. Loading a calibration brought back its width, locked, and a model still in effect made with another width was forgotten, with an event. So the width shown was always the one the models in effect were made with, and there was nothing to reconcile.

Gone 2026-11-22 ([D245](245-the-iris-as-it-looks-in.md)): the width set is the pixels (how the iris looks), each eye model holds the millimeters that show them, and the typical width only says what to expect; `subject.iris_mm` is never locked and `IrisLock`, `iris_locks`, `follow_iris_locks` and the refusal in `settings.set` went. Commit 2bc0771 (2026-11-16) and 0b64ceb.
