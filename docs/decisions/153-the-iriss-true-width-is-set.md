# D153. The iris's true width is set by hand

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.13](../spec/PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)

**The iris's true width is set by hand** ([8.13](../spec/PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)): the PI: "it should be set by hand separate from the model. Because there will be cases where we do iris by hand but rest of the model by fitting". One subject setting per eye, `subject.iris_mm`, that every procedure reads and none fits, locked while a model made with it is in effect.
