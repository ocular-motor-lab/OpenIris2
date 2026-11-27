# D59. Thin regression plugins

- **Date:** 2026-11-10
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.6](../spec/PLUGINS-SPEC.md#86-one-regression-for-gaze)

**Thin regression plugins** (the user: one plugin with inputs named in settings was too complicated): `gaze.pupil` in the core, `gaze.embedding` in `webcam`, `gaze.dpi` in `dpi`, each with fixed, typed inputs in `declare()`, over a shared base (`gaze_regression.hpp`) and the regression library, each with its own model. A new combination of inputs is a new thin plugin ([8.6](../spec/PLUGINS-SPEC.md#86-one-regression-for-gaze)). The regressions they replace are deleted without aliases (the user): a profile naming them fails as for any missing plugin; a recording made with them reprocesses at its own commit.
