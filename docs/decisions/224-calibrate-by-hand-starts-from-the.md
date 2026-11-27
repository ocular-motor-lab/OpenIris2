# D224. Calibrate by hand starts from the first glint and the nearest light

- **Date:** 2026-11-21
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.8.1](../spec/PLUGINS-SPEC.md#881-the-eye-model-placed-by-hand)

**Calibrate by hand starts from the first glint and the nearest light** ([8.8.1](../spec/PLUGINS-SPEC.md#881-the-eye-model-placed-by-hand)): `globe_from_glint`, as everywhere in the eye model, not every spot found matched to every light of the rig (the realistic profile's rig lists both goggles' LEDs, each eye sees its own, and a second spot made two of each: 3 to 7 mm off, now 0.4 mm).
