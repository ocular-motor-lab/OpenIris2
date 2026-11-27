# D164. Each lid's elevation in degrees, and the opening, as fields of the opening

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 24.10](../spec/PLUGINS-SPEC.md#2410-the-eyelids-on-the-eye-model-each-lid-on-the-globe-through-the-corners)
- **Was cited as:** PLUGINS-SPEC 24.10 decision 4 (before the log)

The draft proposed each lid's elevation in degrees as a new output, the same kind of number as the eye's vertical position, for the lids' saccades and how the upper lid follows the eye, and the opening in degrees too. The PI: *"Yes, add it"*. They are new fields of `oi/eyelids/opening`: `upper_deg`, `lower_deg` and `opening_deg`, unmeasured without an eye model.
