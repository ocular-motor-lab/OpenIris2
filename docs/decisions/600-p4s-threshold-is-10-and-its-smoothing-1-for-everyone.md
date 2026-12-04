# D600: P4's threshold is 10 and its smoothing 1 px, for everyone

- **Date:** 2026-12-03
- **Who:** the PI ("p4 in the first file is quite faint. the threshold value is critical has to be quite low" · "just make it 10 default for everyone" · "and then the blur as you said probably needs to be less")
- **Spec:** [P4-SPEC 7](../spec/P4-SPEC.md#7-differences-from-ryans-plugin)
- **Revises:** [D294](294-p4-has-its-own-level-relative.md) (its default level, 20 gray levels above the pupil's average)

**Decided.**
- **`pipeline.p4.blob.threshold` defaults to 10** (was 20) and **`pipeline.p4.blob.blur` to 1 px** (was 2), in the core, for every profile and every rig: the settings are declared from `P4Params`' own defaults, so the stage, the setting and the tests read one number. No profile carries its own value any more (the two synthetic rigs no longer set the blur).
- **Why:** the real P4 of Ryan Ressmeyer's rig is faint and 1-2 px across. On the first recorded session (2026-12-03, tracking against his CR4) a level of 20 with smoothing 2 missed it in about 4 % of the frames; 10 with smoothing 1 found it as he does (median 0.00 px, 95th percentile 0.03-0.3 px). The PI found the same by hand in the app: the threshold is critical and has to be low. The 20 had been made for the rendered P4 eyes, the only P4 images there were.
- **Not done:** a scan of lower levels (the recorded data was off the machine); smoothing 0 and thresholds under 10 are for the PI to try in the app. The P4 stage's blur is its own (`pipeline.glints.blob.blur`, P1's, is unchanged).
- **One test's margin widened (the PI, "Widen to 0.07°"):** the rendered-eye test that holds the eye model's worst error between the targets within a margin of the regression's (`plugins/dpi/tests/test_dpi_rendered.cpp`) went from 0.05° to 0.07°. With the new defaults both improved (medians 0.108° and 0.129°) but the regression's worst of 20 points more (0.20° against 0.25-0.26°), and it failed about half the runs by up to 0.01°; it passed 6 of 6 after.
