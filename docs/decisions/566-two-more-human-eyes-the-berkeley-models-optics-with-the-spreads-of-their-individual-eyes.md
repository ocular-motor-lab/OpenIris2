# D566. Two more human eyes: the Berkeley models' optics, with the spreads of their individual eyes

- **Date:** 2026-11-30
- **Who:** the PI ("could we use the typical eye from the berkeley eye model as another option for our human eye model?", then "sure, and specially fill in the variability")
- **Spec:** [PLUGINS-SPEC 8.5.4](../spec/PLUGINS-SPEC.md#854-the-eye-population), [docs/eye-population.md](../eye-population.md) section 8
- **Follows:** [D266](266-pupil-range-in-the-eye-population.md), [D273](273-dpi-reads-the-populations-lens-p1.md) (the lens block is read by DPI's P4)
- **Status:** built on a branch; the authors' permission to ship the numbers is to be settled before it is merged (below)

**What was asked.** The `human` entry's lens is Gullstrand's and Le Grand's, with no spread ("not measured populations; no spread known"). The Berkeley wide-field eye models (Hastings, Tiruveedhula, Roorda, *J Vis* 2024: 28 emmetropic and 20 myopic eyes, each reverse-engineered from measured wavefront aberrations, and a typical emmetropic and a typical −2.75 D myopic eye made from them) give a cornea, an anterior chamber and a lens, and a spread for each across their eyes. The PI asked for the typical eye as another human option, with the variability filled in.

**The decision.** `populations/berkeley-eye-models.json` holds `berkeley-emmetropic` and `berkeley-myopic`, made by `scripts/berkeley_populations.py` from the authors' parameter table:
- **Means** are the representative eye's: the cornea's radius (its two meridians' mean), the lens's depth (cornea + aqueous), thickness and two radii. The lens's uniform index is the one that gives the model's lens its power when the eye focuses on its retina (paraxial; 0 D, −2.75 D), 1.4186 and 1.4209; the cortex index is the model's lens-surface index at the d line, 1.371. The pupil's depth is the stop imaged through the cornea, less the limbus's plane for the human's iris width.
- **Spreads** are the sample SD of the individual eyes for each of those numbers (28 emmetropic, 20 myopic), and the axial length's for the globe's radius. Every lens number has a spread now.
- **What the table does not hold** is the `human` entry's, in mm, so the same parts keep their size: the iris's width, the eyes' distance, the reach ratio, kappa, the pupil's range, how far a calibration may move the cornea. The globe's radius follows the cornea's with the apex as far from the eyeball's center as the human's, as for the human.
- The `human` stays first and the default.

**Said plainly (docs/eye-population.md section 8).** The spreads are those of *fitted* models held to literature ranges, not of measured eyes: many sit at a range's end (the aqueous at its largest in 19 of 28 emmetropic and 12 of 20 myopic eyes; the lens's back radius at its smallest in 5 and 10), so the SD of the lens's depth is largely the range's. The widths are independent, as the human's are (the paper says the covariances are not understood). The biconic cornea (averaged), the graded index (a uniform lens of the same power), and the cornea's and lens's tilts and decenters have no place in the format.

**Not taken.**
- **The individual eyes as a list of subjects** to draw from: the format is a mean and a width per part, and the fitted individuals' joint values are not known to be plausible.
- **Replacing `human`'s lens with these numbers:** the `human` entry is a literature population of mixed refraction; these are two fitted cohorts. They are options.
- **A deeper eyeball center for the longer myopic eyes** (the centers sit deeper with the axial length): a number of the entry that nothing here measures.
- **The table in the repository:** the entries are in, the table is not (below); the script reads it from where it is.

**The authors' permission.** The table says: permission is granted to use these data for research purposes only, and publications based on them should cite the paper. The entries cite it (the description, `docs/eye-population.md`, the script), and OpenIris 2's license (D554) has no research-only limit. Before this is merged, the PI asks the authors whether the numbers may ship in the program under its license, or the file stays out of the shipped folder.

**What it checks.** `tests/test_eye_3d.cpp`: both entries load, their means and spreads are the table's (the cornea's, the lens's, the globe's), the borrowed parts equal the human's, the geometry holds as for any entry (the ring on the globe, the pupil behind the limbus's plane), and P4 is a finite point a few mm behind the apex.
