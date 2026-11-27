# D68. Both together from two eyes: the mean, until the crossing point is shown better

- **Date:** 2026-11-10
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 20.3](../spec/PLUGINS-SPEC.md#203-who-gives-what)
- **Was cited as:** PLUGINS-SPEC 20.6 decision 3 (before the log)

Decision 3 of the 2026-11-10 review of section 20: for both eyes together from two eyes, the calibration's own model gives it when it has one (a joint input fitted directly, `gaze.embedding`; the eye model could give it from where the two lines of sight cross); without one, the mean of the two eyes'. The first draft had the mean in a core step of its own, *Both eyes* (`gaze.both`), in the calibration band after the calibrations; decision 6 made it part of every calibration instead ([D70](070-gaze-outputs-of-the-same-calibration.md)).

Left open, and still open in 20.3: whether the mean or the crossing point is the better default for near targets (now, the mean). Revised for one eye lost by [D231](231-both-eyes-together-need-every-eye.md).
