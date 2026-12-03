# D591: A tab is its actions on the tabs' row, a main area and an Advanced drawer; Calibrate and Eyes are on it

- **Date:** 2026-12-02
- **Who:** the PI ("all the tabs may have a similar pattern: buttons on top for common actions, a large panel with the main displays from the left, and then a right optional advanced panel"; then: the actions to the right of the tabs, a different color; Other ways expanding toward the right; "that's looking nice")
- **Spec:** [UI-SPEC 3](../spec/UI-SPEC.md#3-screens), [5.1](../spec/UI-SPEC.md#51-eyes-view), [12](../spec/UI-SPEC.md#12-calibrate)
- **Revises:** the Eyes tab's *Show all settings* switch (D374's list, 2026-11-14), Calibrate's left column of cards (D407, D410, D412 as drawn: what they say stays), the *Calibrating* pill.

**Decided.**
- **One layout, three parts.** The tab's **actions** on the tabs' row to the right of the tabs after a divider (they change with the tab), its **main area**, and an optional **Advanced** drawer on the right that scrolls by itself. A tab supplies three draw functions (`ViewParts`); the layout draws the divider, the one **Advanced** toggle (panel icon) at the row's right end and the drawer. A tab with no drawer has no toggle.
- **Each tab remembers its drawer** in the app's preferences (`advanced_open`, by tab), never in the profile; closed at first. `--drawer` opens every one for a picture without remembering (and opens Calibrate's Other ways).
- **Eyes:** *Auto threshold* in the actions; the drawer is what *Show all settings* was (same content, one column), so the eyes are always in view; the switch and its flag `--adjust-all` are gone.
- **Calibrate:** actions = *Start calibration* and the one target (*Calibrate, 1 target* / *Drift correction*), an arrow *Other ways* that opens the procedures with no targets as buttons to its right; while one runs, its progress and Stop. The main area: what is wrong or done above; the eyes on the left as Monitor draws them (the same function), the per-eye pupil displays under them, the XY gaze display on the right with the results drawn on it as before. The drawer: every setting, the gaze overlay switch, Models in effect with the estimated errors, the head model's lines, save, load, clear. Explanations are hover hints.
- **The "Calibrated … frames" line** is drawn in a caption row of its own above the XY display, clipped to it, not over the display: it ran into the pupil plots beside it. The pupil plots' header lines are clipped to their boxes. "Not calibrated" is at the display's top-left, not over the targets.

**Chose for the PI (not asked).** A divider, not a different color, sets the actions off (the buttons keep their tones: the primary actions are the accent color); the drawer's width is a third of the window (380 to 540 px); the left column of eyes keeps Monitor's width rule (a fifth of the main area, 200 to 300 px), so with the drawer open it is narrower and the pupil displays' header lines are cut; the cameras' notice and the procedures' notes and result sit above the main area, not in the drawer; the notes about files are the top of the drawer; the open state of Other ways is not remembered.

**Special-cased.** None in the drawing. The pupil displays (`draw_raw_pupils`) are shown by the same rule as before (a procedure running with targets shown, or a run's frames); with neither, the eyes take the whole left column.

**Not done.** Cameras and Monitor are not on the layout.
