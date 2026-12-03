# D588: An *Auto* button beside the pupil threshold measures it once from the picture

- **Date:** 2026-12-02
- **Who:** the PI (issue [#77](https://github.com/ocular-motor-lab/OpenIris2/issues/77), rescoped 2026-11-28: no dynamic thresholding, a one-time measure that writes the number into the setting; "should be trivial now that we have done this", 2026-12-02, once Center eyes had its finder, [D583](583-center-eyes-finds-the-pupil-without-the-tracking-threshold.md))
- **Spec:** [UI-SPEC 5.3](../spec/UI-SPEC.md#53-subject-parameters)
- **Revises:** nothing. The thresholds stay manual settings ([#77](https://github.com/ocular-motor-lab/OpenIris2/issues/77), 2026-11-28).

**Decided.**
- **A setting declares how it is measured** (`ParamDesc::measure`, settings.hpp, in the settings' JSON as `measure`): the name of a command. The pupil family's *Pupil threshold* (families.cpp) declares `pupil.measure_threshold`. The interface draws an *Auto* button beside any setting that declares one, whatever it is: the Eyes view's pupil threshold today, no path named in the app.
- **`pupil.measure_threshold`** `{"setting": "pipeline.pupil.threshold.left"}` (the eye's and the view's own): `find_pupil` ([D583](583-center-eyes-finds-the-pupil-without-the-tracking-threshold.md); no size and no setting but `blur` is read) on the picture that eye's camera gives now, over that view's region; writes the level, the middle on a logarithmic scale of the range of levels over which the same pupil is found, into the setting, and answers `{setting, value, level_low, level_high, at_edge}`. With no picture or no pupil in it, it refuses with *why*, and writes nothing. The app says what it wrote ("Pupil threshold, left eye: 54 (the same pupil from 41 to 71)") or why not.
- **Once, one picture.** It is not followed while tracking: the value is a setting, visible, saved in the profile, the same in a recording and its reprocessing ([#77](https://github.com/ocular-motor-lab/OpenIris2/issues/77)). A blink or a closed eye gives *no pupil* and nothing changes; press it again.
- **Per eye, as the threshold is:** each eye has its own button, and a camera's view of an eye with several cameras its own (the view's counting is the settings', PLUGINS-SPEC 19.4). Copy left to right copies the numbers as before.

**Measured** (rendered eyes, not a real camera): goggles, headset and DPI rig, one light and two, at the default exposure, a quarter and four times it, from a threshold written first at 5 and at 250: 36 cases, the value is inside the range the answer gives, and the first pass at it is on the pupil (within 2 px of the truth) in **34**; the first pass at the threshold a person would set (40 at the default brightness, scaled with the exposure) is on it in 26. The two misses are the headset with two lights at the quarter exposure, where another dark disc is wider than the pupil at that level for the first pass (it takes the widest dark disc, the finder only the compact plateau): a hand-set threshold misses there too.

**Not built, and why:** the *Glint threshold* (no finder of the glints' level: the glint stage's blobs would be one; the same declaration will carry it); several frames (one is what the person sees; a median of a few is a later choice if one picture proves noisy); the button in the Settings window (the subject parameters are in the Eyes view, [UI-SPEC 5.3](../spec/UI-SPEC.md#53-subject-parameters)). The finder's limits are Center eyes' (D583): a pupil less than 1.3 times darker than its iris, a gain that clips the iris, an iris with no darker pupil that fills under half the picture's width (its level would be the iris's).

**Not verified:** on a real camera's pictures; the button as drawn on a screen in the app's other layouts (an eye with several cameras draws it in each cell).

Changes UI-SPEC 5.3 and the documentation of `ParamDesc` and of the `pupil.measure_threshold` command.
