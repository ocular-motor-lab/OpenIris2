# D504. The species pages' numbers were re-read by an independent reader and the entries loaded with the real loader

- **Date:** 2026-11-24
- **Who:** Claude, in the species session
- **Spec:** [SPECIES-SPEC 9](../spec/SPECIES-SPEC.md#9-where-each-species-stands), [SPECIES-SPEC 2](../spec/SPECIES-SPEC.md#2-what-the-renderer-takes-from-a-population)

Two checks of 2026-11-24, recorded in the species page and moved here as records, not design:

**The sources.** An independent reader re-opened the sources of each species page's headline numbers. They match, with a few labels corrected and some sources it could not read; each page's second-reading section lists them. (The pages' numbers are still being checked, as the spec's status line says; the reliability letters, A for living animals, ten or more, full text, to D for a stand-in, are on the pages.)

**The loader.** The six species' entries were checked with the real loader on the version 2 file: the limbus fits on each cornea, the cornea's center is in front of the center of rotation, and the pupil's distance is within 0.4 to 1.4 of `R` (the rhesus's 0.83 `R`, the marmoset's 0.82, the cat's 0.71 and the mouse's 0.79), so all load; for the four sourced ones the file was checked with the core's own loader on the rewritten file, with `R` equal to the globe's radius that the cornea and iris make to four decimals. What that check does not cover is what the spec lists under *What the loader does not check*: the iris is in the limbus's plane, and for every species the sphere of the cornea's central radius is deeper at the limbus than the measured chamber allows, so `pupil_offset` comes out negative (a pending question for the core's session, [D270](270-r-is-the-globes-radius-the.md): version 2 made it visible).
