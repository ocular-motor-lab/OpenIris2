# D83. Each calibration has its own list of the signals it can use

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.10](../spec/PLUGINS-SPEC.md#810-what-a-calibration-reads)
- **Was cited as:** PLUGINS-SPEC 8.10 decision 5 (before the log)

Each calibration has its own list of the signals it can use, fixed in its `declare()` (`require`, `can_use`) as it was, and uses each one the pipeline gives. No switches beyond disconnecting an optional input in its card, as for any step ([18.3](../spec/PLUGINS-SPEC.md#183-connections)). The thin regressions stay (8.6).

The PI started from the idea that the eye model's fit and a regression could have any number of inputs, chosen as Recording chooses among the signals. The first draft (2026-11-11) had a card per calibration listing the signals it can use, with a switch each: on (used), off (left out), greyed with the reason (nothing in the pipeline gives it); the choice saved in the profile and in each calibration file, so a refit could try another. Question 5 offered two ways to make that list:

(a) Each calibration lists what it knows how to use, in its `declare()` as now, each signal with its role (optional inputs, 5); a switch connects or disconnects it (18.3). A new kind of signal is a change to the calibration or a new thin plugin (8.6).

(b) Any measured signal: the list is every point, number and vector the pipeline produces. That was `gaze.regression` on 2026-11-10, with the inputs typed in a setting; the PI found it too complicated and it became thin plugins ([D53](053-one-calibration-plugin-for-gaze-by.md), [D59](059-thin-regression-plugins.md)). Switches would replace the typing, but the engine side comes back: inputs chosen at run time, read through the layout's field table, the calibration declared again whenever the choice changes.

(a) was chosen, first still with a switch per signal as Recording's card has; then, the same day, the PI: *"Let's not try to make the calibration so configurable"*, and the switches went: only disconnecting an optional input. Built with the rig (checked 2026-11-15).

Related: the eye model keeps one switch, `use_glints` (an open question in 8.10 whether it should go); [D57](057-a-missing-optional-input-uses-a.md).
