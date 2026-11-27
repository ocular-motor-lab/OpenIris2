# D337. Calibration is plugins too: procedures write models, an every-frame part writes calibrated data

- **Date:** 2026-11-08
- **Who:** the PI
- **Spec:** [UI-SPEC 4](../spec/UI-SPEC.md#4-setup), [UI-SPEC 12](../spec/UI-SPEC.md#12-calibrate), [PLUGINS-SPEC 8.1](../spec/PLUGINS-SPEC.md#81-collect-fit-apply)

Calibration is plugins too: procedures (started and stopped) read tracking outputs and write **models**; the plugin's every-frame part writes **calibrated data**; any stage may read a model (torsion: the eye model and a reference image), always as last fitted. The diagram shows procedures in a second lane, *during calibration*, with dashed model lines going up. Analysis plugins are ordinary steps (no Analysis tab).

Related: [D21](021-calibration-collect-tagged-samples-fit-models.md), [D22](022-models-are-small-and-separate-eye.md).
