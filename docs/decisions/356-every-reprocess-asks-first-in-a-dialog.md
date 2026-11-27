# D356. Reprocess sits on the playback bar, and every Reprocess asks first in a dialog

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [UI-SPEC 9](../spec/UI-SPEC.md#9-look-and-interaction)

**Reprocess at the right end of the playback bar** ([9](../spec/UI-SPEC.md#9-look-and-interaction), [SPEC 16.9](../spec/SPEC.md#169-reprocessing-what-plays-from-the-playback-bar), decided and built 2026-11-11): the PI's workflow was to play a file to adjust the settings, perhaps calibrate on one target while it is paused, then reprocess the whole file with those settings and that calibration from one button, there. The button reprocesses the whole file again with the settings and the calibration in effect now, then goes back to the frame it was on, paused; it is greyed while recording (commit a13b559).

**Every Reprocess asks first** (the PI, the same day, on SPEC 16.9's question 4: *"if reprocess is hit there should be a dialog warning and asking if you want to continue"*; commit e21848b): the playback bar's Reprocess, Setup's, the source's card's and the Play/Process box's all open a dialog that says what it will do: every frame (how many), the profile's steps and the settings as they are, which calibration (the recording's own, the one in effect now and its models, or none), where the new session goes and that the original is not changed, and, from the playback bar, that playback stops and comes back paused where it was. It has **Reprocess** and **Cancel** (Esc cancels); the keyboard's shortcuts do nothing while it is open. The status gives `calibrated_on_file` (`playback_calibrated`). `--reprocess-dialog` opens the dialog for screenshots.
