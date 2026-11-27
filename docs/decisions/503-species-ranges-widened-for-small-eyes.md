# D503. The rendered source's ranges are widened so a mouse's eye and rig exist

- **Date:** 2026-11-24
- **Who:** Claude, in the species work
- **Spec:** [SPECIES-SPEC 6](../spec/SPECIES-SPEC.md#6-what-has-to-change-in-the-core), [SPECIES-SPEC 10](../spec/SPECIES-SPEC.md#10-decisions-and-open-questions)

The rendered source's ranges were the human's, and a mouse's eye, a few millimetres across, did not fit them. Built on 2026-11-24 with the species profiles (item 4 of [SPECIES-SPEC 6](../spec/SPECIES-SPEC.md#6-what-has-to-change-in-the-core), *Human-sized ranges*): the rendered source's `pupil_diameter` limit is **0.2 to 12 mm** (it was 1 to 9), the `kappa` limit **±80°** (it was ±10°: a mouse's is 64°), a custom camera's and LED's distance **5 mm at the least** (it was 20 and 15), so a mouse's rig exists (the scaled `custom` setup of [D501](501-the-species-rig-is-the-goggles-scaled.md)).

What was left, listed then as not built and still so: the pupil finder's smallest radius is 4 px by default (`stages_pupil.cpp`), which the species' profiles do not hit (their pupils are the human's size in pixels at the scaled rig); a vertical kappa (the renderer has the horizontal part only); the fit's kappa prior is 2° (the entry's `kappa_deg.sd` is read, so a species' own width is used).

The same item stood in section 10 as a request to the core's session: *Kappa's range (±10° in the rendered source) and prior (2°) and the rendered source's pupil range (1 to 9 mm): human-sized.* A second item of that list was marked done: the pupil-distance bound is now a share of `R` rather than millimetres ([D267](267-eye-sizes-are-shares-of-the-radius.md)).
