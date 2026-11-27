# D379. Typed numbers for numbers that are names; sliders stay the default, with − and +

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [UI-SPEC 13.3](../spec/UI-SPEC.md#133-setting-controls)
- **Was cited as:** UI-SPEC 13.7 decision 3 (before the log)

**Sliders stay the default** for a number with a range (the PI, in the review of the Settings window, 2026-11-14), and the review's complaint was that the settings were all numbers, nearly all sliders. The answer 3 of the same day: *"Typed numbers: yes. And sliders get − and + too, for fine control: dragging is sometimes too rough."*

**Typed numbers.** Some numbers aren't amounts but names: the network port (9010), which webcam (0, 1, 2), which monitor, a random seed. Nobody drags a slider to find port 9010, and the number next to one isn't "a bit more" of it. They are declared as typed (`ParamDesc::typed`) and shown as a box to type in. In the second round of the review (also 2026-11-14, the PI) the box got − and + at its ends, as a slider has them. Found: `remote.port` (until then a slider from 1 to 65,535), `source.webcam.camera`, `rig.screen.monitor`, the rendered eyes' `iris_seed`; a component's own are declared the same way as they come. A number without a range was a box already.

**Sliders get − and +**, one at each end. A press moves one step, the smallest change the value shows (one gray level for the pupil threshold); held, it repeats; Shift-click, ten steps. A run of presses is one edit, logged as one change, as the arrow keys are after clicking a slider. On a range, − and + move the end last used, drawn bold. A double-click still types a value.

Part of [D375](375-settings-for-anyone-profiles-plugins-system.md). `settings.describe` carries `"typed": true` ([13.5](../spec/UI-SPEC.md#135-what-the-core-needs)).
