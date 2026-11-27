# D505. The species' numbers follow the core's eye model: the rest center B, version 2, R as typed

- **Date:** 2026-11-24
- **Who:** Claude, in the species session, with the core session
- **Spec:** [SPECIES-SPEC 9](../spec/SPECIES-SPEC.md#9-where-each-species-stands), [SPECIES-SPEC 2](../spec/SPECIES-SPEC.md#2-what-the-renderer-takes-from-a-population), [PLUGINS-SPEC 8.5.4](../spec/PLUGINS-SPEC.md#854-the-eye-population)

The species page, section 9, had a paragraph *What the core's changes do to a species' eye here*. What it said, as the core's eye model changed under the species' numbers on 2026-11-24:

**The rest center moved** from Le Grand's 13.5 mm to `B`, 12.5 mm (1.06 `L/2`) for the human ([D271](271-the-eyes-priors-as-ratios-the.md)). So every stand-in `D` (the apex's distance from `B`) became 1.06 `L/2` (it was 1.125), and the reach-ratio stand-in 0.82 ± 0.10 (it was 0.91 ± 0.04: the 0.91 is what a 1 mm distance between the two centers gives for a pupil 10.4 mm from `B`, the 0.82 is the human's measured centers; [D256](256-two-centers-as-one-reach-ratio.md)).

**Version 2 of the database** ([D270](270-r-is-the-globes-radius-the.md)): the scale is the globe's radius, and the entrance pupil is a `pupil_offset` behind the limbus's plane. Later the same day the PI: *"R should not change"*, so the scale is the globe's radius **as typed**; the core's cornea center follows `R`, the cornea's radius and the iris's width (`derive_cornea_center()`, so `cornea_offset` has a width only in the file; [D274](274-r-changes-only-when-r-is.md)).

The numbers in `populations/species.json` were worked out once from `D` assumed 1.06 `L/2`, so they inherit `D`'s stand-in (a 10 % error in `D` is 9 % in `R` for the primates, 6 % for the cat and mouse); they were derived from it once and are no longer derived from it. The list for the core's session in section 10 kept one item on this: a measured center of rotation, or a different rule for `D`, would mean recomputing every species' `R` once (the cornea's center then follows).

Also in the section 10 list, marked answered *since the first draft* and removed from the spec: the registry (`EyePopulations::add`), the setting (`subject.population`, [D428](428-the-source-is-not-changed-in.md)), the fractions measured from `B`, the scale as the globe's radius and `pupil_offset` (version 2); the pages and the file were reconciled to them.
