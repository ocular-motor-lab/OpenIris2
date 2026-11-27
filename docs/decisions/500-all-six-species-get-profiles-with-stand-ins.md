# D500. One profile for each of all six species; the ferret's and the rat's rest on named stand-ins

- **Date:** 2026-11-24
- **Who:** the PI
- **Spec:** [SPECIES-SPEC 4](../spec/SPECIES-SPEC.md#4-the-profiles), [SPECIES-SPEC 9](../spec/SPECIES-SPEC.md#9-where-each-species-stands)
- **Was cited as:** SPECIES-SPEC 10 decision 4 (before the log)

Decision 4 of the PI's block of 2026-11-24: **profiles for all six species**, the ferret's and rat's on named stand-ins. The PI: *"all six"*. The pages in `docs/eye-populations` could source the rhesus macaque, the common marmoset, the domestic cat and the mouse (living-eye measurements, reliability A or B), but the ferret and the rat only from one abstract or a review's table each (C), with numbers missing. The PI chose all six, and the numbers the pages could not source are named, not held back (the alternative that wording implies is shipping only the four the pages could source).

So both are in `populations/species.json` with every missing number a **named stand-in** (the file's `stand_ins` says which): the human's fraction or width; the ferret's cornea and iris are the human's fractions of half its axial length; the rat's eyes' distance is the human's fraction of `R`; the rat's kappa is the mouse's, the nearest sourced relative; the ferret's 49.5° is the middle of 45 to 54°, where a target in front of the nose falls from the optic axis (target-based). `EyePopulation::from_json` wants every field a number, so a page's open fields had to become stand-ins for the entry to load ("Loadable" in [SPECIES-SPEC 9](../spec/SPECIES-SPEC.md#9-where-each-species-stands)). Each profile's description says plainly that it is *mostly stand-ins: a scaled human cornea on a ferret's globe*, and Settings is to show each stand-in as one (not built). Profiles are named *Realistic synthetic eyes, <species>*, listed under the plugin's title.
