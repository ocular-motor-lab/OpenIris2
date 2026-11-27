# D137. The lids' shape is three points each: the two corners and the lid's extreme

- **Date:** 2026-11-15
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 24.2](../spec/PLUGINS-SPEC.md#242-what-it-gives)
- **Was cited as:** PLUGINS-SPEC 24.8 decision 1 (before the log)

The draft asked for the profile: each lid's y at 16 columns across the iris as a standard output of the step (which would have answered the open question of [SPEC 10.5](../spec/SPEC.md#105-eyelids) for it), or only the opening at the pupil's column.

The PI: *"if you are fitting a parabola it should just be the parameters of the parabola. Maybe parameterized in a useful way as the 3 points … two canthi and highest point"*. Decided: the parabola's parameters as three useful points, the two corners (shared) and each lid's highest or lowest point; not the 16 columns. That is `oi/eyelids/landmarks`, and `oi/eyelids/outline` is each lid's parabola through the corners and its extreme. The draft's `oi/eyelids/profile` was never made by any step: it went, with its field type ([D191](191-eyelids-in-the-realistic-goggles-profile.md)).
