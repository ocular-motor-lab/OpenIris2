# Common marmoset (*Callithrix jacchus*): eye population, draft

**Status:** 2026-11-24, draft. A sourced set of eye-model statistics for the adult common marmoset and a draft
**eye population** entry in the schema of PLUGINS-SPEC 8.5.4,
with the conventions, symbols and reliability scale of the [README](README.md). The eye described is the
**right** eye (the left is its mirror), as the README proposes.

> **Version 2 (2026-11-24, later).** In this page `R` means half the axial length `L/2` (5.125 mm), the pages' working scale, and every fraction below is over it. The entry in `populations/species.json` now has the globe's radius for its scale, **R = 4.84 mm** (the sclera's sphere about B through the limbus), `pupil_offset` −0.15 mm in place of the pupil's distance, and every fraction over that R: [README, Version 2](README.md#version-2-the-scale-is-the-globes-radius-2026-11-24-later). The JSON blocks on this page are earlier versions; the measured millimetres do not change.

## 1. In short

Every number below was seen in a text that was read; where I could not read the text, the row says so.

| What | Value (mm unless said) | Reliability |
|---|---|---|
| `L`, axial length, corneal apex to the retina's inner surface, living eye, about 7 months | **10.25** (= 1.74 + 1.93 + 6.58, A-scan ultrasound; n = 17) | B |
| `R = L / 2` | **5.125**; width `sd_rel` 0.03 (derived, an upper estimate) | B / C |
| `Rc`, anterior cornea, mean radius | **3.56 ± 0.05** (n = 17, infrared video keratometer) | B |
| `a`, pupil plane's depth behind the apex | **1.74** if the ultrasound's "anterior chamber depth" starts at the cornea's front, **2.05** if it is the aqueous only (1.74 + central corneal thickness 0.31); **[open]** which | C |
| `e`, entrance pupil's depth | **1.49** (`a` = 1.74) or 1.79 (`a` = 2.05) | C |
| `D`, center of rotation behind the apex | **5.77 = 1.125 `R`, [assumed]**: the human's fraction; no measurement exists | D |
| `W`, limbal (white-to-white) diameter | **[open]**; stand-in 5.0 (the human's 0.49 `R` as a radius) | D |
| `α`, angle alpha | **[open]**; stand-in 5° nasal, 0° vertical (the human's) | D |
| `IED`, distance between the eyes' centers | **13** (one author's passing remark: "average inter pupillary distance of 13 mm"); tight against the globes' size | C |
| `ρ`, vertical-to-horizontal ratio | **[open]**; stand-in 0.91 (the human draft) | D |
| Primary (resting) direction of the optic axis in the head | **[open]**; no source gives it; stand-in straight ahead (0°, 0°) | D |

What is solid: `R` and `Rc` (one group's living-animal measurements, 17 animals, a second study of 5 animals
agrees on `L`), and the ultrasound parts of the front of the eye. What is a stand-in: the center of rotation,
the limbus, alpha, the vertical-to-horizontal ratio, the primary position, and the widths that depend on the center of rotation.
What is in conflict: the axial length (10.25 against a bare "9.62" from the same group; section 6).

**Age.** The eye stops growing in length at about **7 months (about 220 days)**: the A-scan axial length is 10.27
mm at 205 to 268 days and 10.20 mm at 381 to 396 days (5 animals, section 3), and the corneal radius moved only
0.04 mm between 67 and 221 days. The anterior chamber and the lens were still changing at 7 months (the chamber
0.22 mm deeper, the lens 0.17 mm thinner than at 67 days); no measurement beyond 7 months of those two was read.
Sexual maturity is at about 15 months (Ablordeppey et al. 2022, *Sci Rep*) or 18 to 24 months (IMI report), so the
animals measured are young adults by eye size and adolescents by the animal's life history. That is why no row is
rated A.


![The marmoset eye model drawn to scale from its entry](../images/eye-populations/common-marmoset.svg)

*The marmoset eye model to scale (`make_figures.py`, from `populations/species.json`): the right eye from above and the two eyes in the head. Orange: stand-ins, the human's numbers carried over. The lids and the iris's root are the renderer's human ones, scaled by R / 12.33, not this species'.*

## 2. The entry (draft)

*Superseded in part (2026-11-24, later): the fields that depend on the rest center `B` and the human's vertical-to-horizontal ratio are in the last section, **Reconciliation**; this entry is as first drafted, from the spec of that morning.*

```json
{
  "name": "common-marmoset",
  "description": "An adult common marmoset (Callithrix jacchus), right eye. Draft. R, the cornea's radius and the entrance pupil are living-eye measurements at about 7 months; the center of rotation, the limbus, alpha, the vertical-to-horizontal ratio, the primary position and the widths of the fractions that depend on the center of rotation are stand-ins (see the page).",
  "radius":         {"mean_mm": 5.125, "sd_rel": 0.03},
  "pupil_distance": {"mean": 0.835, "sd": 0.083},
  "cornea_offset":  {"mean": 0.430, "sd": 0.083},
  "cornea_radius":  {"mean": 0.695, "sd": 0.023},
  "iris_radius":    {"mean": 0.49},
  "alpha_deg":      {"h": 5.0, "v": 0.0, "sd": 2.0},
  "kappa_deg":      {"h": 5.0, "v": 0.0, "sd": 2.0},
  "vertical_to_horizontal_ratio": {"mean": 0.91, "sd": 0.04},
  "eye_distance":   {"mean": 2.54, "sd": 0.145},
  "primary_position": {"azimuth_deg": 0.0, "elevation_deg": 0.0, "sd": null}
}
```

`primary_position` is the README's proposal (not in 8.5.4 yet); its `sd` is `null` because nothing measures it. `kappa_deg` (the pupil's axis against the line of sight) is not measured either: its stand-in is `alpha_deg`'s, the pupil on the axis.
Fractions are in units of `R` = 5.125 mm. `pupil_distance` 0.835 `R` = 4.28 mm, `cornea_offset` 0.430 `R` = 2.21
mm, `cornea_radius` 0.695 `R` = 3.56 mm, `iris_radius` 0.49 `R` = 2.51 mm (stand-in), `eye_distance` 2.54 `R` =
13 mm. With the other reading of the anterior chamber (`a` = 2.05) `pupil_distance` is 0.775 `R` (3.97 mm), 0.06
`R` below, inside the stand-in width.

## 3. The numbers

Strain, sex, age, colony: for the SUNY colony animals (rows 1, 2, 7 to 12), common marmosets raised in family
groups on a 9 h light / 15 h dark cycle (about 700 lux), measured under cycloplegia (1% cyclopentolate) and
anesthesia (alfaxalone). Their cycloplegic refraction at 7 months is mildly myopic (−1.25 ± 0.60 D, n = 17), as in
other laboratory colonies (Graham and Judge 1999: a slightly myopic plateau): the eyes may be a little longer
than a wild marmoset's. SD is of animals, one randomly chosen eye each, as the papers say. No sex difference was
reported in the rows read; none was tested in them either.

| # | Parameter | Symbol | Mean ± SD | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|---|---|
| 1 | Axial length, apex to retina's inner surface | `L` | **10.25** mm (sum of the means of rows 9, 11, 12; the SD of the sum is not given; the components' SDs are 0.11, 0.10, 0.26) | 17 animals (10 M, 7 F), untreated controls, end of a 22-week protocol that began at 67 d: about 221 d (the paper gives the sample's age range as 92 to 273 d) | 25 MHz A-scan ultrasound, mean of 8 traces; axial length defined in this laboratory as ACD + lens + vitreous chamber, "not including retinal or choroidal thickness" (Coletta et al. 2010) | Ablordeppey et al. 2024 *IOVS* (Results and Table) | full text | B |
| 2 | Axial length, second study, same instrument and laboratory | `L` | 6-month controls **10.27 ± 0.03** (5 eyes of 3 animals, 205 to 268 d); 12-month controls **10.20 ± 0.02** (3 eyes of 2 animals, 381 to 396 d); as printed, SD over eyes (small because eyes of one animal pair). By animal: mean 10.245, **SD 0.047** (my arithmetic from the per-eye values, n = 5) | 5 animals (4 F, 1 M) | 25 MHz A-scan, Panametrics | Lin et al. 2023 *Front Med*, Table 1 | full text | B |
| 3 | Axial length, aged adults, B-mode (cross-check) | `L` | **about 9.9** (SEM about 0.1, read off the bar of Fig. 3e by pixel measurement; the text gives no number; SD would be about 0.6 if n counts animals) | 30 aged marmosets (mean age 11.3 y is that of all 36 aged animals of the paper, not of the 30 in Fig. 3e) | linear-array B-mode (Aplio 300) through gel after a lid speculum; "length between the corneal cap and macula", at the instrument's single sound speed | Noro et al. 2019 *Sci Rep*, Fig. 3e | full text; value read from the figure | C |
| 4 | Axial length, **conflicting** | `L` | **9.62** "the average axial length in millimeters of adult control marmosets in our lab" | not stated | not stated; used as a constant in a retinal-area correction | Ablordeppey et al. 2024 *IJMS* (Methods); the same constant in Ablordeppey et al. 2022 *Sci Rep* | full text | C |
| 5 | Axial length, "about 11 mm" | `L` | about 11 | not stated | the definition (outer or inner) is not stated | Troilo, Howland, Judge 1993 abstract; Solomon and Rosa 2014 ("diameter of about 11 mm"); Cummings et al. 2012 table (adult 7 to 11 mm, ratio newborn/adult 0.64, citing Troilo and Judge 1993) | abstract only; two reviews | C |
| 6 | Globe, transverse and sagittal circumference, post-mortem | outer diameters | transverse 3.6 ± 0.244 cm, **11.5 ± 0.8 mm**; sagittal 3.7 ± 0.164 cm, **11.8 ± 0.5 mm** (diameter = circumference/π, mine). Whole eye volume 0.76 ± 0.073 mL (sphere-equivalent diameter 11.3 mm); vitreous volume 0.54 ± 0.073 mL (sphere-equivalent diameter **10.1 mm**); eye weight 0.70 ± 0.058 g | 7 eyes of 4 adults | necropsy, snap-frozen at −70 °C, thawed, circumference measured, volume by fluid displacement in a 10 mL cylinder; shrinkage or swelling not stated | Korbmacher et al. 2017 *Primate Biol*, Table 1 | full text | C |
| 7 | Anterior cornea, mean radius | `Rc` | **3.56 ± 0.05** mm (3.52 ± 0.05 at 67 d) | 17 animals | custom infrared video keratometer; lenses fitted "0.1 mm flatter than the average K"; the two meridians are not given separately | Ablordeppey et al. 2024 *IOVS* | full text | B |
| 8 | Corneal radius, supporting | `Rc` | fit of keratometry on age, 30 to 122 d: 0.1319 ln(age in d) + 2.807 mm, R² = 0.45 (3.41 mm at 100 d, 3.44 at 122 d; my evaluation of their fit, which is not valid past 122 d). Indirectly: soft lenses of base curve 3.6 or 3.8 mm are "fitted 0.10 mm flatter than the flattest keratometry measurement" (Zhu et al. 2022; Benavente-Perez et al. 2019), a rigid lens of 3.75 mm base curve is worn for OCT (Ablordeppey 2024) and one of 3.5 mm radius for ERG (Korbmacher 2017): all consistent with a radius of 3.5 to 3.7 mm | keratometry in 16 animals (Coletta) | infrared video keratometer | Coletta et al. 2010 *Vision Res*; Zhu et al. 2022 *Sci Rep*; Benavente-Perez et al. 2019 *Sci Rep*; Korbmacher et al. 2017 | full text | B |
| 9 | Anterior chamber depth (the ultrasound's) | ACD | **1.74 ± 0.11** mm (1.52 ± 0.09 at 67 d) | 17 animals | A-scan; whether it starts at the cornea's front or back is not stated | Ablordeppey et al. 2024 *IOVS* | full text | B |
| 10 | Central corneal thickness | | **0.31 ± 0.01** mm, stable from 70 to 224 d | 10 untreated animals | A-scan ultrasound, "mean ± SD" | Azieva et al. 2023 *Exp Eye Res* | abstract only | C |
| 11 | Lens thickness | | **1.93 ± 0.10** mm (2.10 ± 0.10 at 67 d) | 17 animals | A-scan | Ablordeppey et al. 2024 *IOVS* | full text | B |
| 12 | Vitreous chamber depth | | **6.58 ± 0.26** mm (5.83 ± 0.17 at 67 d) | 17 animals | A-scan | Ablordeppey et al. 2024 *IOVS* | full text | B |
| 13 | Pupil plane's depth behind the apex | `a` | **1.74** (ACD from the cornea's front) or **2.05** (1.74 + 0.31, ACD aqueous only); **[open]** which | derived | rows 9, 10 | | | C |
| 14 | Aqueous index | | **[open]**; stand-in 1.336 (the README's) | none | | | | D |
| 15 | Center of rotation, behind the apex | `D` | **[assumed]** 5.77 = 1.125 `R`; no measurement, no scleral-coil or pupil-tracking calibration of the eye's radius found | none | | | | D |
| 16 | Limbal (white-to-white) diameter, horizontal and vertical | `W` | **[open]**. Stand-in 5.0 mm (0.49 `R` as a radius, the human's). Indirect only: soft contact lenses of 6.0 or 6.5 mm total diameter are worn by these eyes, and a rigid lens of 5 mm | none | | Zhu et al. 2022 and Benavente-Perez et al. 2019 (soft lens diameters); Ablordeppey et al. 2024 (rigid lens) | full text | D |
| 17 | Angle alpha | `α` | **[open]**; stand-in 5° nasal, 0° vertical, SD 2° (the human's). Landmarks, not alpha: fovea to optic disc **2.2 ± 0.2** mm (the "normative" value Franco et al. used to judge shrinkage of their flat-mounted retinas, "Gomes et al., unpubl."; method unknown); "the marmoset fovea measures **7.8 ± 0.2°**" (their wording, citing Troilo et al. 1993) | 5 (fovea-disc) | not stated for the normative value; flat-mounted retinas for the paper's own counts | Franco et al. 2000 *Brain Behav Evol* | full text (scanned PDF read by OCR); the primary works are citation only | D (alpha); C (landmarks) |
| 18 | Eyes' distance | `IED` | **13** mm, "average inter pupillary distance of 13 mm": no n, no method, no SD, in a remark on the prism induced by trial lenses 4 to 5 mm before the face | not stated | not stated | Nummela et al. 2017 *Dev Neurobiol* | full text (author's proof) | C |
| 19 | Vertical-to-horizontal ratio | `ρ` | **[open]**; stand-in 0.91 ± 0.04 (the human draft) | none | | | | D |
| 20 | **Primary (resting) direction of the optic axis in the head**: azimuth (+ lateral), elevation (deg) | | **[open]**. No source gives azimuth and elevation of the optic axis at rest in head coordinates. What exists is (a) none; (b) an orbit-aperture convergence of 55° [recalled, unverified; see below]; (c) target-based experiments (below) | | | | | D |
| 21 | Pupil, dilated | | about **3 mm** in the youngest animals (18 to 51 d); adults [open] | 23 animals, 18 to 452 d | Hartmann-Shack aberrometer, cyclopentolate | Coletta et al. 2010 | full text | C |

**Row 20 in full** (the README's question: which of (a) resting or primary position, (b) anatomical orbit axis, (c)
where the eye points at a target; and whether the source gives the optic axis or the line of sight):

- **(a) the eye's resting or primary position: not measured in degrees.** Mitchell et al. (2014, head-fixed, 2
  males, video pupil tracking) write that "the default rest position of the eyes" was aimed at the center of the
  monitor by turning the face toward it, that "it was critical to position the marmoset's head to face to the center
  of the monitor to ensure that the pupil was at the center of the orbit when fixating", and that the pupil sitting
  centered in the orbit keeps the calibration linear (the pupil is otherwise occluded by the orbit's edge and the
  lid). That is a procedure that puts the rest position on the target, so it gives **no azimuth or elevation**; the
  reference plane is the monitor's, not a skull plane. Mohan et al. (2025, 2 adults, head-fixed) describe the range
  as measured "from the central position of rest", and calibrate by adjusting the center and gains on small face
  targets; Singh et al. (2025) likewise adjust scaling and offset on faces. In both the zero is the experimenter's
  calibration, not a measured direction of the eye in the head.
- **(b) anatomical orbit axis: not read.** Heesy (2004, *Anat Rec A*) collected orbit-convergence data for mammals,
  with *Callithrix jacchus* among the taxa (abstract only; its table was not readable). A search-engine summary of
  a table in a secondary paper (Dominant vertical orientation processing in the marmoset, *J Neurosci*, PMC6632579,
  table T1, "mainly derived from Heesy 2004"; **citation only**, the page was blocked) gives marmoset orbital
  convergence **55°** and binocular overlap 90 to 100°, human 79.3° and 140°. **[recalled, unverified]**, not in the
  entry. Heesy's convergence is the dihedral angle between the orbital margin plane and the midsagittal plane; if
  55° is right, the orbital aperture's normal points about 35° lateral of straight ahead. That is the orbit's, not
  the eye's: a primate's lines of sight at rest look ahead whatever the orbit's axis, so it is no resting direction.
- **(c) target-based: yes, and it is not a resting direction.** Singh et al. (2025): in head-restrained animals
  the horizontal and vertical eye position "spanned ±5 visual degrees for 2 SD", about a zero set by calibration
  on small marmoset faces; and the oculomotor range is about 10° head-fixed (about 20° freely moving). Mohan et
  al. (2025): about 70% of fixations within 10° and about 94% within 15° of the screen's center, far and near
  viewing. Mitchell et al. (2014): fixations "largely remained within a 10 degree radius". These are gaze
  relative to the target and the calibration.
- **Optic axis or line of sight:** the marmoset eye trackers use the pupil's center of mass calibrated on where the
  animal looks, so the quantity is the **line of sight with the pupil's own angle against it (kappa) folded into the calibration's offset**. None
  separates the two, so alpha is not measured either (row 17).
- **Laterality of the eyes:** the eyes are frontal ("frontally positioned eyes", Pandey et al. 2020, a head about
  3.5 cm wide, full text), with overlapping fields; so by the README's rule, parallel lines of sight define "straight
  ahead" and the stand-in primary position is (0°, 0°). That is the human's value carried over, **[assumed]**.

## 4. Derivation

Formulas as in the README. Numbers from rows 1, 7, 9, 10.

- **Axial length and `R`.** `L` = ACD + lens + vitreous chamber = 1.74 + 1.93 + 6.58 = **10.25** mm. The second
  study agrees: animals' mean 10.245 (row 2), n-weighted with the first (17 and 5 animals): 10.249 mm, so
  **`L` = 10.25**, **`R` = 5.125 mm**.
- **Width of `R`.** `sd_rel` = the quadrature of the components' relative SDs: √(0.11² + 0.10² + 0.26²) = 0.30 mm,
  0.30/10.25 = **0.029, rounded to 0.03**. This takes the three parts as independent; if the lens and the chamber
  trade off (a thicker lens, a shallower chamber), the true width is smaller. The five animals of row 2 spread by
  only 0.047 mm (0.0045 of the mean), the lower end; a perfect positive correlation of the parts would give
  (0.11 + 0.10 + 0.26)/10.25 = 0.046. So the 0.03 lies inside the range 0.005 to 0.046, and it is the one the README's
  rule gives.
- **Corneal radius.** `Rc` / `R` = 3.56 / 5.125 = **0.695** (human 0.65). Width: the relative SDs of `Rc` (0.05/3.56 =
  0.014) and of `R` (0.029) in quadrature, 0.0324 × 0.695 = **0.023** `R`.
- **Entrance pupil** (`n` = 1.336, one surface), `e = 1 / (n/a − (n−1)/Rc)`. The same formula gives Le Grand's 3.05 mm
  with `a` 3.6 and `Rc` 7.8.
  - `a` = 1.74: n/a = 0.7678; (n−1)/Rc = 0.0944; `e` = 1/0.6734 = **1.485 mm** (0.290 `R`).
  - `a` = 2.05: n/a = 0.6517; `e` = 1/0.5573 = **1.794 mm** (0.350 `R`).
  - Its spread from the ACD's SD (0.11 mm, ∂e/∂a = 0.973) is 0.107 mm, 0.021 `R`; from `Rc` 0.003 mm.
- **`D`, assumed.** `D` = 1.125 `R` = 5.766 mm. **No center of rotation, no two centers, no vertical or horizontal
  reach was measured in this species; the 1.125 is the human's fraction carried over, [assumed], not a
  measurement.** Searches (PubMed: "marmoset" with scleral coil, eye rotation, center of rotation, extraocular;
  the marmoset eye-tracking papers read) found none.
- **`pupil_distance`** = `D` − `e` = 5.766 − 1.485 = 4.281 mm = **0.835 `R`** (0.775 `R` for `a` = 2.05; human 0.87).
  Width **0.083 `R`**: the human draft's, because `D` is assumed. The measured part (`e`: 0.021 `R`, and `R`'s
  0.029 acting on `e/R`: 0.008 `R`) is much smaller and would understate the real uncertainty.
- **`cornea_offset`** = `D` − `Rc` = 5.766 − 3.56 = 2.206 mm = **0.430 `R`** (human 0.475). Width **0.083 `R`**, the same
  stand-in.
- **`cornea_radius`** = **0.695** ± 0.023. **`iris_radius`** = 0.49 `R`, stand-in (`W` = 5.02 mm). **`alpha_deg`**,
  **`vertical_to_horizontal_ratio`**: the human draft's, [assumed]; `kappa_deg` takes alpha's numbers (the pupil on the axis).
- **`eye_distance`** = 13 / 5.125 = **2.54 `R`** (human 5.25). The width is a stand-in: the human draft's relative
  width (0.3/5.25 = 0.057) × 2.54 = **0.145 `R`**; the one number has no spread. **Plausibility check (mine,
  not a source's):** the post-mortem globe's outer diameter is 11.5 to 11.8 mm (row 6), and a living globe's is
  about 10.7 to 10.8 mm (`L` 10.25, plus a retina of about 0.25 mm (overall retinal thickness 245 to 256 µm at 69 d,
  Ablordeppey et al. 2022), a choroid of about 0.1 mm (105 ± 13 µm, Ablordeppey et al. 2024) and a sclera of 0.1 to
  0.2 mm, **which is my assumption, not a measurement**). Centers 13 mm apart then leave about 2 mm (1.2 to 1.5 mm
  by the post-mortem size) between the globes for two orbital walls and the septum, which seems too little. The head
  is about 3.5 cm wide (Pandey et al. 2020) and a museum skull's zygomatic breadth is 29.7 mm (one female, Dokkyo
  Medical University specimen DKY_2545), so the centers lie between about 11 mm (globes touching) and about 21 mm
  (35 mm less two globes and about 1 mm of tissue on each side: my arithmetic). The paper's own prism figure (0.5
  prism diopters for a −3.5 D lens) also does not follow from 13 mm by Prentice's rule if the lens is centered
  between the eyes (that gives about 2.3). I take 13 mm because it is the only published number, and mark it C.
- **Other diameters of the globe**, for the record: the vitreous volume's sphere-equivalent diameter (10.1 mm)
  and the living `L` (10.25) agree; the outer circumference diameters (11.5, 11.8) are the sclera's outside, about
  the "about 11 mm" of Troilo et al. 1993 and the reviews. No equatorial or vertical diameter of the **living** eye was
  found.

## 5. Known, noted only (out of scope for the first plugin)

- **Pupil shape:** none of the papers read describes a slit or any non-round shape; they speak of a pupil
  "diameter" (3 mm dilated in the youngest animals, Coletta et al.). **Size in light and dark:** a bright display
  "constricts" the pupil (Nummela et al.: 115 cd/m²; Mitchell et al.: 90 cd/m², black 4.6) with no diameter given;
  "the marmoset pupil can be so large that it becomes occluded at the edges" of the orbit and the lid (Mitchell et
  al. 2014, full text), unlike the macaque's. Typical diameter under infrared or dim light: **[open]**. The pupil
  is large relative to the lid aperture, so the lids will cut it at the corners in a render.
- **Lid aperture (palpebral fissure, mm):** **[open]**, no source.
- **Resting direction of the eye in the head:** row 20, **[open]**.
- **Accommodation** is large: "more than 20 D" (Troilo et al. 1993, abstract; Troilo et al. 2007: slopes near 1), and
  the numbers above are cycloplegic (relaxed), as Le Grand's eye is. **Depth of focus** at the fovea under 0.2 D
  (Troilo et al. 1993, abstract).
- **Retina:** a well-developed fovea (Franco et al.: "the marmoset fovea measures 7.8 ± 0.2°"); peak foveal cone
  density 200 to 238 × 10³/mm² in adult wholemounts by earlier counts (Troilo et al. 1993; Wilder et al. 1996, as
  cited by Springer et al.) and 400 to 440 × 10³ by Springer et al. 2011; about 128 µm per degree near the fovea
  (Solomon and Rosa 2014); fovea to disc 2.2 ± 0.2 mm, about 25° of arc on a retina of radius `R` (my arithmetic).
- **How it differs from a scaled Le Grand eye** (the renderer's, RENDERED-EYE-SPEC 2
  scaled by `s` = `R`/12 = 0.427; in the renderer's table the cornea is 0.55 thick, the aqueous 3.05, the lens
  4.0 (vertices at 9.90 and 5.90 mm from the center of rotation) and the vitreous 16.4, of 24):

  | | Scaled Le Grand | Marmoset | Difference |
  |---|---|---|---|
  | corneal radius `Rc` | 3.33 | 3.56 | 7% flatter |
  | pupil plane's depth `a` | 1.54 | 1.74 (2.05) | 13% (33%) deeper |
  | lens thickness | 1.71 | 1.93 | 13% thicker |
  | vitreous | 7.00 | 6.58 | 6% shorter |
  | central corneal thickness | 0.23 | 0.31 | 32% thicker |
  | entrance pupil `e` | 1.30 | 1.49 (1.79) | 14% (38%) deeper |

  Said plainly: Troilo et al. (1993, abstract) find by paraxial ray tracing that the marmoset eye "is well
  represented as a scaled-down version of the human eye"; the measured parts differ from a uniform scaling by 6 to
  33% each. The lens is relatively thick (0.19 of `L`, Le Grand 0.17), the vitreous relatively short (0.64, Le Grand 0.68).
  The lens's indices and radii, the cornea's index and the limbus are **[open]** (the renderer's 1.42, 1.3771 and
  5.85 mm are the human's).
- **The eyes nearly touch** (`IED` 2.5 `R`, against 5.25 for the human): a camera that sees both eyes, and the
  head model's eyes' places, are in a different regime from the human's; the eyes' orbits are frontal.

## 6. [open]

1. **The center of rotation** (and so `D`, `pupil_distance`, `cornea_offset`, the widths of both), **two centers or a
   vertical-to-horizontal ratio**: no study. Needs a pupil-tracking calibration of the eye's radius of rotation, or a scleral-coil
   study with the globe's size, in awake adult marmosets. Marmoset oculomotor papers read (Mitchell 2014, Mohan
   2025, Singh 2025, Nummela 2017) calibrate with gains and offsets on face targets and give no radius. A marmoset
   VOR paper (Anzai and Nagao 2014, *Neurosci Res*, "developed an eye movement measuring system") may contain a
   calibration with the eye's radius: **abstract only, its methods not read**.
2. **Which reading of the A-scan's "anterior chamber depth"** (from the cornea's front, or the aqueous only): sets
   `a` at 1.74 or 2.05 mm and `L` at 10.25 or 10.56 mm. The Oxford group (Graham and Judge 1999) names it "anterior
   segment depth", which suggests the cornea is included; **not confirmed**, needs the methods of Troilo and Judge
   1993 or of Ablordeppey et al. 2024.
3. **The axial length's conflict:** 10.25 mm (two studies, 22 animals, at 6 to 13 months) against a bare 9.62 mm
   (the same laboratory's constant for "adult control marmosets", no n, age or method) and about 9.9 mm (aged
   animals, B-mode, different sound-speed assumptions) and about 11 mm (a definition not stated). If 9.62 were
   right, `R` would be 4.81 mm, 6% (two widths) smaller. The entry takes 10.25; 9.62 was left out because it has no
   data behind it.
4. **The adult values of the anterior chamber, lens and cornea** at 12 months and older: only 7-month values were
   read (and 12-month `L`). A search-engine summary of Troilo, Nickla and Wildsoet 2000 (*IOVS* 41:2043, adolescent
   animals 299 to 315 days) gave "anterior chamber depth about 1.86 mm and lens thickness about 1.8 mm, 30 MHz A-scan":
   **[recalled, unverified]** (the page returned 403; the summary is not a text I read), in no mean here. It would
   fit the trend (chamber deeper and lens thinner with age).
5. **`W`, the horizontal and vertical corneal diameter, and the lid aperture:** nothing for *C. jacchus*. The related
   study (Sampaio et al. 2023, *J Zoo Wildl Med*) is on the black-tufted marmoset (*C. penicillata*, a different
   species), n = 19, with ocular dimensions and central corneal thickness: **abstract only, no values in the
   abstract**.
6. **Alpha**, horizontal and vertical: no study; the fovea's place against the optic axis is not given anywhere read.
7. **`IED`:** one number, 13 mm, in a remark (row 18); a measurement of the eyes' centers (CT or MRI of the head,
   or a face-photographed IPD with a scale) is needed. A fetal ultrasound study measured the biorbital and
   interorbital distances of marmoset fetuses (Jang et al. 2023, *Am J Primatol*, abstract only); no adult values.
8. **Primary position (row 20):** an adult head CT with the orbit's axis, or a head-free eye-in-head measurement in
   the dark (eyes at rest), in a skull reference plane.
9. **The orbital convergence 55° and binocular overlap 90 to 100°** [recalled, unverified]; and the skull's length 45 ± 2
   mm and zygomatic breadth 29 ± 1 mm of 10 adults (Casteleyn et al. 2012, *Lab Anim*): **citation only**, from a
   search summary. The one museum skull read (Dokkyo DKY_2545, one female) has maximum length 46.0, zygomatic breadth
   29.7, posterior cranial breadth 27.6, nasion-basion 31.4 mm.
10. **Leads from the brief, checked:** Troilo, Howland and Judge 1993 exists and says "scaled-down version of the human
    eye", axial length "about 11 mm" (abstract only; the schematic eye's table and the corneal radius, chamber
    and lens values of the lead could not be read: paywalled). Graham and Judge 1999 exists: refraction stabilizes
    by 8 weeks, the cornea's radius increases slightly, the anterior segment and vitreous deepen through the 39
    weeks studied, the lens thickens and then thins (abstract only). I did not find or read a paper by "Mitchell,
    Priebe and Miller" on this; the marmoset eye-tracking paper that matches the lead (calibration, the rest
    position) is Mitchell, Reynolds and Miller 2014 (full text), which gives no eye radius or interocular distance.
    I found no marmoset biometry paper by Qiao-Grider, Ma or Smith (their form-deprivation work that I know of is on
    rhesus macaques: from memory, not checked here); the marmoset biometry papers found are from Troilo (the New
    England College of Optometry in the papers read), Judge (Oxford) and Benavente-Perez (SUNY College of
    Optometry). No scleral-coil study of the marmoset eye was found.

## 7. Sources

How each was read: **full text**, **abstract only**, **a table or figure from a secondary source**, **citation only**.

**Primary measurements, read**

1. Ablordeppey RK, Lin CR, Song B, Benavente-Perez A. *Choroidal morphology and photoreceptor activity are related
   and affected by myopia development.* Invest Ophthalmol Vis Sci 2024;65(2):3. doi:10.1167/iovs.65.2.3. PMC10846344.
   **Full text** (open access): methods, the baseline table (corneal curvature, ACD, lens, VCD, mean ± SD) and the
   end-of-treatment values in the Results text; Fig. 2 (box plots) not viewed. Rows 1, 7, 9, 11, 12, and the
   refraction.
2. Lin CR, Toychiev A, Ablordeppey RK, Srinivas M, Benavente-Perez A. *Age exacerbates the effect of myopia on retinal
   capillaries and string vessels.* Front Med 2023;10:1112396. doi:10.3389/fmed.2023.1112396. PMC10438986. **Full
   text**; Table 1 (per-eye axial lengths). Row 2.
3. Korbmacher B, Atorf J, Fridrichs-Gromoll S, Hill M, Korte S, Kremers J, Mansfield K, Mecklenburg L, Pilling A,
   Wiederhold A. *Feasibility of intravitreal injections and ophthalmic safety assessment in marmoset (Callithrix
   jacchus) monkeys.* Primate Biol 2017;4(1):93-100. doi:10.5194/pb-4-93-2017. PMC7041524. **Full text**; Table 1
   (necropsy eyes). Row 6. (The ages and sexes of the four necropsy animals are not given; "adult".)
4. Noro T, Namekata K, Kimura A, et al. *Normal tension glaucoma-like degeneration of the visual system in aged
   marmosets.* Sci Rep 2019;9:14852. doi:10.1038/s41598-019-51281-y. PMC6795850. **Full text** and the **figure**
   (Fig. 3e, the number read by pixel measurement, not stated in the text). Row 3.
5. Coletta NJ, Marcos S, Troilo D. *Ocular wavefront aberrations in the common marmoset Callithrix jacchus: effects of
   age and refractive error.* Vision Res 2010;50(23):2515-2529. doi:10.1016/j.visres.2010.08.027. PMC4169274. **Full
   text**: the definition of axial length; the keratometry and axial-length regressions on age (30 to 122 d); the
   3 mm dilated pupil. Rows 8, 21.
6. Nummela SU, Coop SH, Cloherty SL, Boisvert CJ, Leblanc M, Mitchell JF. *Psychophysical measurement of marmoset
   acuity and myopia.* Dev Neurobiol 2017;77(3):300-313. doi:10.1002/dneu.22467. Read as the **author's proof, full
   text** (marmolab.bcs.rochester.edu/pubs/2016_Nummela_Marmoset_Myopia.pdf); the 13 mm sentence confirmed on the
   rendered page. Row 18.
7. Franco ELA, Finlay BL, Silveira LCL, Yamada ES, Crowley JC. *Conservation of absolute foveal area in New World
   monkeys: a constraint on eye size and conformation.* Brain Behav Evol 2000;56:276-286. PMID 11251320. **Full text**
   (a scanned PDF, text by OCR): fovea-to-disc 2.2 ± 0.2 mm (n = 5, "Gomes et al., unpubl."), foveal region 7.8 ±
   0.2° (Troilo et al. 1993). Row 17.
8. Mitchell JF, Reynolds JH, Miller CT. *Active vision in marmosets: a model system for visual neuroscience.* J
   Neurosci 2014;34(4):1183-1194. PMID 24453311. **Full text** (the laboratory's PDF): calibration, the default rest
   position, the oculomotor range, the pupil occluded at the orbit's edge. Row 20.
9. Singh VP, Li J, Dawson K, Mitchell JF, Miller CT. *Active vision in freely moving marmosets using head-mounted eye
   tracking.* Proc Natl Acad Sci USA 2025;122(6):e2412954122. doi:10.1073/pnas.2412954122. PMC11831172. **Full text**:
   eye-in-head ±5° (2 SD), the range 10° and 20°. Row 20.
10. Mohan O, Nelms A, Bucklaew A, Biro D, Mitchell JF. *Probing the limited oculomotor range of common marmosets
    (Callithrix jacchus).* bioRxiv 2025, doi:10.1101/2025.11.26.690791. PMC12687794. **Full text** (a preprint).
    Row 20.
11. Pandey S, Simhadri S, Zhou Y. *Rapid head movements in common marmoset monkeys.* iScience 2020;23(2):100837.
    doi:10.1016/j.isci.2020.100837. PMC6997856. **Full text**: "frontally positioned eyes", head about 3.5 cm wide.
12. Ablordeppey RK, Lin CR, Srinivas M, Benavente-Perez A. *Experimental myopia results in peripapillary ganglion
    cell and astrocyte reorganization with no functional implications during early development.* Int J Mol Sci
    2024;25(24):13484. doi:10.3390/ijms252413484. PMC11678399; and Ablordeppey RK, Lin C, Benavente-Perez A. *The
    age-related pattern of inner retinal thickening is affected by myopia development and progression.* Sci Rep
    2022;12:22190. doi:10.1038/s41598-022-26598-w. PMC9789149. **Full text** of both: the 9.62 mm constant, the
    baseline retinal thickness (245 to 256 µm), the sexual-maturity age (about 15 months). Row 4.
12b. Zhu X, Kang P, Troilo D, Benavente-Perez A. *Temporal properties of positive and negative defocus on
    emmetropization.* Sci Rep 2022;12:3582. doi:10.1038/s41598-022-07621-6. PMC8897502; and Benavente-Perez A, Nour A,
    Troilo D. *Short interruptions of imposed hyperopic defocus earlier in treatment are more effective at preventing
    myopia development.* Sci Rep 2019;9:11459. doi:10.1038/s41598-019-48009-3. PMC6685965. **Full text** of both:
    soft lens base curves 3.6 or 3.8 mm, diameters 6.0 or 6.5 mm, fitted 0.10 mm flatter than the flattest K. Rows 8, 16.
13. Springer AD, Troilo D, Possin D, Hendrickson AE. *Foveal cone density shows a rapid postnatal maturation in the
    marmoset monkey.* Vis Neurosci 2011;28(6):473-484. PMC4487638. **Full text**: peak cone density 400 to 440 ×
    10³/mm² and the earlier 200 and 238 × 10³ it cites, rod-free zone about 350 µm in adults. (Section 5.)
14. Troilo D, Smith EL 3rd, Nickla DL, et al. *IMI: Report on experimental models of emmetropization and myopia.*
    Invest Ophthalmol Vis Sci 2019;60(3):M31-M88. doi:10.1167/iovs.18-25967. PMC6738517. **Full text**: marmoset axial
    growth t0.5 = 40 d, refraction stable at about 2 months, sexual maturity at 18 to 24 months.
15. Solomon SG, Rosa MGP. *A simpler primate brain: the visual system of the marmoset monkey.* Front Neural Circuits
    2014;8:96. doi:10.3389/fncir.2014.00096. PMC4126041. **Full text** (a review): "diameter of about 11 mm", 128 µm
    per degree. Row 5.
16. Cummings JR, Muchlinski MN, Kirk EC, Rehorek SJ, DeLeon VB, Smith TD. *Eye size at birth in prosimian primates:
    life history correlates and growth patterns.* PLoS ONE 2012;7:e36097. PMC3342331. **Full text**: Table 7,
    *C. jacchus* 7 to 11 mm (newborn to adult), citing Troilo and Judge 1993 (reference 33). Row 5 (a review's table;
    no primary data).

**Abstract only or citation only**

17. Troilo D, Howland HC, Judge SJ. *Visual optics and retinal cone topography in the common marmoset (Callithrix
    jacchus).* Vision Res 1993;33(10):1301-1310. doi:10.1016/0042-6989(93)90038-x. PMID 8333154. **Abstract only** (the
    paywalled text was not fetched).
18. Graham B, Judge SJ. *Normal development of refractive state and ocular component dimensions in the marmoset
    (Callithrix jacchus).* Vision Res 1999;39(2):177-187. doi:10.1016/s0042-6989(98)00188-6. PMID 10326129. **Abstract only**.
19. Troilo D, Judge SJ. *Ocular development and visual deprivation myopia in the common marmoset.* Vision Res
    1993;33(10):1311-1324. PMID 8333155. **Abstract only**.
20. Troilo D, Nickla DL, Wildsoet CF. *Form deprivation myopia in mature common marmosets.* Invest Ophthalmol Vis Sci
    2000;41(8):2043-2049. PMID 10892841. **Abstract only** (the journal page returned 403). The "1.86 and 1.8 mm" of
    section 6 is from a search summary of it: **citation only**, unverified.
21. Troilo D, Nickla DL, Wildsoet CF. *Choroidal thickness changes during altered eye growth and refractive state in
    a primate.* IOVS 2000;41(6):1249-1258. PMID 10798638. **Abstract only**: choroid 88 to 150 µm.
22. Nickla DL, Wildsoet CF, Troilo D. *Diurnal rhythms in intraocular pressure, axial length, and choroidal thickness
    in a primate model of eye growth, the common marmoset.* IOVS 2002;43(8):2519-2528. PMID 12147579. **Abstract only**.
23. Troilo D, Nickla DL. *The response to visual form deprivation differs with age in marmosets.* IOVS
    2005;46(6):1873-1881. PMC1913220. **Abstract only** (the PMC text returned was the abstract).
24. Troilo D, Quinn N, Baker K. *Accommodation and induced myopia in marmosets.* Vision Res 2007;47(9):1228-1244.
    PMID 17360018. **Abstract only**: accommodation slopes.
25. Azieva G, Makrynioti D, Ablordeppey RK, Lin C, Benavente-Perez A. *Development of a novel protocol to evaluate
    contact-lens related ocular surface health on marmosets.* Exp Eye Res 2023;231:109472. doi:10.1016/j.exer.2023.109472.
    PMID 37137437. **Abstract only**: row 10.
26. Heesy CP. *On the relationship between orbit orientation and binocular visual field overlap in mammals.* Anat Rec
    A 2004;281(1):1104-1110. doi:10.1002/ar.a.20116. PMID 15470671. **Abstract only**; marmoset values **citation
    only** (via PMC6632579, a *J Neurosci* paper whose table T1 was seen only in a search summary). **Correction
    (later the same day):** PMC6632579 is a paper on the pigeon visual Wulst (Ng et al. 2010), not a marmoset
    paper, and Heesy's human 79.3° (n = 2) is confirmed through Denion et al. 2015, Table 3 (see the section *The
    orbit's orientation*); the marmoset's 55° is still unverified.
27. Sampaio MOB, Montiani-Ferreira F, Saldanha A, et al. *Selected ophthalmic tests and ocular dimensions in
    relation to activity pattern in three neotropical nonhuman primates.* J Zoo Wildl Med 2023;54(2):244-251.
    doi:10.1638/2022-0065. PMID 37428686. **Abstract only**, *C. penicillata*, no values in the abstract.
28. Anzai M, Nagao S. *Motor learning in common marmosets: vestibulo-ocular reflex adaptation...* Neurosci Res
    2014;83:33-42. doi:10.1016/j.neures.2014.04.002. PMID 24768746. **Abstract only**.
29. Jang HY, Kwak J, Lee SJ. *Ultrasonographic monitoring of fetal eye growth parameters throughout gestation in the
    common marmoset.* Am J Primatol 2023. PMID 37357545. **Abstract only (via a search summary)**; fetal, not used.
30. Casteleyn C, Bakker J, Breugelmans S, et al. *Anatomical description and morphometry of the skeleton of the
    common marmoset (Callithrix jacchus).* Lab Anim 2012. doi:10.1258/la.2012.011167. **Citation only** (the page
    returned 403; the figures come from a search summary).
31. Dokkyo Medical University, Department of Anatomy, *Callithrix jacchus*, specimen DKY_2545, mandible and skull
    page (dept.dokkyomed.ac.jp/dep-m/macro/mammal/en/mandible/callithrix_jacchus.html). **Full text** of a web page;
    one female skull, age not given.
32. Wilder HD, Grünert U, Lee BB, Martin PR. Vis Neurosci 1996;13:335-352 (PMID 8737285), **abstract only**; and the
    cone-density counts of Troilo et al. 1993 and Wilder et al. 1996 are **citation only** (via Springer et al. 2011).

## Iris radius and the limbus

**Status:** 2026-11-24, draft (the iris-radius round: the limbus's size as an anatomical number, and whether it shows in life). `R` = 5.125 mm
(`sd_rel` 0.03) and `Rc` = 3.56 mm (rows 1 and 7). **This section supersedes row 16 (`W` [open], stand-in 5.0 mm), the `iris_radius` 0.49 of section 2 and the
`iris_radius` 0.5 ± 0 of *Reconciliation*:** the stand-in was 1.0 mm (17 %) below the one measurement of the cornea that exists. Those places are not edited.

**In short.** The cornea's (limbal) diameter is **6.0 ± 0.3 mm** (5 animals, post-mortem calipers, Kirk 2004; **B**); `iris_radius` = 3.0 / 5.125 = **0.585 `R`**.
The limbus is **not visible in life as an iris/sclera boundary, and pigment is not the reason**: the conjunctiva is reported unpigmented and the sclera
bright, but the cornea (6.0 mm) fills the lid opening: the opening is about 8 mm long and about 4.6 mm high, the iris spans three quarters of its length
and reaches both corners (almost no sclera shows), and the lids cover the cornea above and below. Nothing was found that measures the horizontal and the
vertical corneal diameter separately, the fissure's height directly, or the marmoset's iris and sclera in infrared.

### The numbers

SD is of animals (or of photographs, said where). Reliability as in the README. "Read": how I read the source.

| # | Parameter | Mean ± SD | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|---|
| L1 | **Corneal diameter**, transverse: the mean of the largest and the smallest corneal diameter, white to white on the enucleated eye | **6.0 ± 0.3 mm** (the table's SD; it does not say between what, taken as between specimens) | 5 *C. jacchus* specimens | Cadaver eyes cleaned of tissue, **re-inflated with 10 % formalin or ethanol** through the optic nerve head to a globose shape, Mitutoyo digital calipers to 0.1 mm. Some specimens of the paper were fresh-frozen and thawed, others fixed for varying times; **which for these 5 is not said**, and shrinkage or swelling is neither discussed nor corrected. Age, sex and strain of the 5 are not stated in the text read | Kirk 2004, *Anat Rec A*, Table 1 | full text (open access) | B |
| L2 | Transverse (equatorial) eye diameter, **outer**, same specimens | 11.6 ± 0.3 mm; the table's ratio cornea : eye **0.52** (6.0 / 11.6 = 0.517) | the same 5 | the same | Kirk 2004, Table 1 | full text | B |
| L3 | The same table, the marmoset's relatives (for scale only) | *Saguinus fuscicollis* 5.9 ± 0.4 (3 specimens); *S. midas* 6.1 (1); *Saguinus* sp. 6.5 (1); *Leontopithecus rosalia* 6.6 (1); ratio 0.48 to 0.56. Diurnal haplorhines in general: ratio 0.51 ± 0.03 (30 species) | | the same | Kirk 2004, Tables 1 and 2 | full text | C |
| L4 | Corneal diameter, **horizontal and vertical separately** | **[open]**: the paper averages the two meridians; no living-eye measurement (calipers, OCT, Scheimpflug, photographs with a scale) of *C. jacchus* was found | | | | | |
| L5 | **Palpebral fissure, length** (canthus to canthus), *C. penicillata*, **a congener, not this species** | **7.83 ± 0.72 mm** | 19 adults, living | method not in the abstract; measured together with blink frequency (20.3 ± 5.9 per 5 min) and tear tests. The authors call the fissure "very small" | Lange, Lima, Montiani-Ferreira 2012, *Vet Ophthalmol* 15:376-382 | **abstract only** | C |
| L6 | Fissure length and height, *C. jacchus*, **directly** | **[open]**: no mm value found for this species (a Sampaio et al. 2023 study of 19 *C. penicillata* reports corneal diameters and the cornea : axial-length ratio; its values are not in the abstract) | | | Sampaio et al. 2023, *J Zoo Wildl Med* 54:244-251 | abstract only | |
| L7 | **Photograph ratios, *C. jacchus*** (one eye per photograph, frontal, neutral face; widths and heights in pixels): outline width / outline height (`WHR`) | **1.78 ± 0.23** | 21 adult photographs (a 22nd, an infant, left out) | internet photographs, frontal, one eye each (the authors aimed at 20 or more different adults per species and avoided repeats "whenever possible"); uncalibrated, no scale; measured with ImageJ (PAT-GEOM) | Perea-García et al. 2022, *Sci Rep*, data in its OSF repository (`individual_measurements.csv`), recomputed by me per photograph | paper full text (Methods); the data file, not a text | C |
| L8 | the same: **iris diameter / outline width** | **0.745 ± 0.061** (range 0.61 to 0.84) | 20 | as L7 | as L7 | as L7 | C |
| L9 | the same: **exposed-eyeball width / iris diameter** (the sclera size index, `SSI`) | **1.055 ± 0.091** (range 0.90 to 1.29) | 20 | as L7 | as L7 | as L7 | C |
| L10 | the same: **outline height / iris diameter** | **0.765 ± 0.091** (range 0.56 to 0.95) | 20 | as L7 | as L7 | as L7 | C |
| L11 | *Check of L7 to L10 on the human, same file:* iris / width 0.371 ± 0.046, height / iris 0.82 ± 0.17, `SSI` 2.09 ± 0.15 | with an iris of 11.8 mm these are a fissure 31.8 mm long and 9.7 mm high, the human's | 20 adult photographs | as L7 | as L7 | as L7 | (a check of the method, not a marmoset number) |
| L12 | **Brightness** (HSB, 0 to 100) of the iris and of the conjunctiva beside it | iris **48.8 ± 20.1** (21); conjunctiva **47.2 ± 20.7** (19); per photograph, conjunctiva minus iris **−1.8 ± 14.0** (19). Human, same method: **+36.0 ± 17.8** (20); rhesus **−6.7 ± 16.7** (22) | | as L7. The conjunctival patch is a strip next to the iris, "1/3 of the iris radius" long when `SSI` < 1.5, so for the marmoset it is a few pixels of the corner | as L7 | as L7 | C |
| L13 | Iris colour as the dataset labels it; a dark ring at the limbus | brown 16 of 21 photographs, yellow, deep yellow, orange or pale orange 5; a limbal ring noted in 4 of 20 | 21 | as L7 | as L7 | as L7 | C |
| L14 | **Conjunctival pigmentation**, macroscopic, adults | **none seen**, "even upon close examination" (a reviewer's words for the finding) | 31 *C. jacchus* (also 8 *C. penicillata*, 31 capuchins) | clinical examination for the conjunctival flora and tear tests | Oriá et al. 2013, *J Med Primatol* 42:287-292, as reported by Perea-García, Teuben, Caspar 2025, *Biol Rev* | **secondary** (the Biol Rev's full text; Oriá's abstract does not state it; its text not read) | C |
| L15 | **Scleral brightness, comparative** | *C. jacchus* is **among the four brightest sclerae of the 15 species** (with Goeldi's marmoset, humans, cotton-top tamarin); the value is in a figure not read | ≥ 6 photographs per species | internet face photographs, greyscale, a rectangle on the visible sclera | Mearing et al. 2022, *Sci Rep* (Discussion, Fig. 5) | full text; the species' number not seen | C |
| L16 | **Iris and sclera in infrared** | **[open]**: no text read shows or measures a marmoset iris/sclera boundary in infrared. The eye-tracking papers read track the **pupil** (Jendritza et al. 2021: "pupil and corneal reflex"; Singh et al. 2025: a segmentation network for the pupil, because thresholding labels "shadows at the edge of the eye rather than the pupil"); none describes an iris edge, a limbus or a sclera | | | Jendritza 2021 *eNeuro*; Singh 2025 *PNAS*; Mitchell 2014 (page's source 8) | full text | D |
| L17 | **Iris width** (the visible ring between the pupil and the limbus) | **[open]**: no source. Derived only: (6.0 − 3.82) / 2 = **1.1 mm** at the page's dilated pupil (3.82 mm as a camera sees it), (6.0 − 1.27) / 2 = **2.4 mm** at the stand-in minimum (this page's pupil section; nothing measured) | | | | | C (derived) |

### Derivation

- **`iris_radius`** = (`W` / 2) / `R` = (6.0 / 2) / 5.125 = **0.585**. Its width: the relative SDs of the diameter (0.3 / 6.0 = 0.050) and of `R` (0.03, the page's) in
  quadrature: 0.0583 × 0.585 = **0.034** `R`. Both the diameter and `R` come from different eyes (6.0 from post-mortem eyes, `R` from living ones), so they are
  independent; the quadrature is exact on that assumption. (The stand-in 0.49 `R` is 2.8 widths below this.)
- **A sensitivity that is not applied.** The post-mortem outer globe (11.6 mm, L2) is about 8 % larger than the living outer globe this page estimates (about 10.7 to 10.8 mm: `L` 10.25
  plus retina, choroid and sclera of about 0.5 mm; the page's own assumption). If the post-mortem cornea is as much too large as the globe, the living diameter is 0.52 × 10.75 = **5.6 mm**, `iris_radius` **0.545**,
  1.2 widths below the entry. **Whether the re-inflated cadaver eyes overstate a living eye is not known**; the entry uses the measured 6.0 mm and does not correct it.
- **Against `Rc` and the globe.** The limbus's radius (3.0 mm) is below `Rc` (3.56 mm), as it must be. Seen from the cornea's own center, the limbus is at an angle
  asin(3.0 / 3.56) = **57°** (53° to 62° for a diameter of 5.7 to 6.3 mm), if the cornea were a sphere of radius `Rc` out to the limbus (a cornea that flattens toward its edge would give a smaller angle; not
  measured here). On that sphere the limbal plane lies 1.64 mm behind the apex, 0.1 to 0.4 mm in front of the pupil plane `a` (1.74 or 2.05 mm): a limbus at 6.0 mm sits where the iris
  root can be. A limbus of 5.0 mm (the old stand-in) would be at 45°, 1.03 mm behind the apex.
- **Against the contact lenses (row 16).** The soft lenses are 6.0 and 6.5 mm in diameter, the rigid one 5 mm: a rigid lens inside a 6.0 mm cornea is as expected. **The soft lenses
  are only 0 to 0.5 mm wider than this cornea** (in human fitting a soft lens is about 2 mm wider than the cornea: **[recalled, unverified]**). Either the living cornea is smaller than the post-mortem one
  (the 5.6 mm sensitivity above), or the lens diameter was set by the lid opening (7.8 mm long): the papers read do not say how it was chosen. **Tension, not resolved.**
- **The opening, in mm** (L5, L7 to L10 with the 6.0 mm limbus; photo ratios, so the SD includes the photograph-to-photograph spread and the SD of 6.0): fissure length = 6.0 / 0.745 = **8.05 ± 0.77 mm**; fissure height = 0.765 × 6.0 =
  **4.6 ± 0.6 mm**. **Cross-check by the other way round:** the measured *C. penicillata* length (7.83 ± 0.72 mm) times this species' 0.745 gives an iris of 5.8 mm, and times *C. penicillata*'s own
  photograph ratio (0.836 ± 0.111, 22 photographs, same file) gives 6.5 mm: both bracket 6.0 mm, and the fissure of 8.05 mm agrees with the measured 7.83 mm within 3 %. Fissure height via the measured length: 7.83 / 1.78 = 4.4 mm (with *C. penicillata*'s ratio, 7.83 / 1.63 = 4.8 mm).
  **These two cross-checks are between two species and two methods (and a photograph file whose measuring method I could not check against a calibrated picture), so they are C, not a measurement of this species.**
  The method does reproduce the human's fissure when run on human photographs (L11).
- **Is a circle a good description?** Nobody separates the horizontal from the vertical corneal diameter (L4): the 6.0 is the mean of the largest and the smallest. The photographs cannot show the vertical limbus (the lids cover it). The
  entry takes a circle of 6.0 mm; if the marmoset's meridians differ as the human's do (about 10 % in the human: **[recalled, unverified]**), the horizontal diameter would be about 5 % above the mean (about 6.3 mm) and the vertical 5 % below; this is a stand-in for the unknown, not a number to use.
- **For the lid angles** (the PI's addition): the inputs in mm are the limbus's diameter 6.0 (radius 3.0), `Rc` 3.56, `R` 5.125, the fissure's length 8.05 (measured 7.83 in the congener) and height 4.6 (4.4 to 4.8). No source gives an angle
  for the marmoset's cornea or for the visual field through the fissure; the 57° above is my arithmetic.

### Visibility

**In life the limbus is not seen as an iris/sclera edge, and the sclera is not what hides it.** (1) *The cornea and iris fill the opening in length.* The sclera size index is **1.055 ± 0.091** (L9): the exposed eyeball is 5 % longer than the
iris, about 0.17 mm of sclera on each side (6.0 × 0.055 / 2, within the SD of 0.09), against the human's 2.09; the iris, at 0.745 of the outline's length, reaches both corners, and what the outline holds beyond the exposed eyeball (about 22 % of its length: presumably the corners' skin and the caruncle; the dataset does not say) is not sclera.
(2) *The lids cover the cornea above and below.* The cornea (6.0 mm) is wider than the opening is high (about 4.6 mm: 0.77 of it, L10): about 1.4 mm of the limbus's diameter is under the lids (how it divides between the upper and
the lower lid is not known), and the dilated pupil (3.8 mm as a camera sees it) is 0.8 of the opening's height, which is consistent with the papers' remark that the marmoset pupil "can be so large that it becomes occluded
at the edges" (Mitchell et al. 2014). The limbus therefore shows only in short arcs near the corners and where the lid margins cross it. (3) *The sclera is probably not pigmented*: the conjunctiva shows no pigment in 31 adults (L14, secondary) and the sclera is
among the brightest of 15 primates (L15), so the marmoset belongs with the species that have a pale eye surface, not with the many primates whose sclera is pigmented (Mearing et al. 2022, abstract: "many other extant primates, including the
closely-related chimpanzee, possess dark scleral pigment"; the capuchin's exposed sclera is "slightly pigmented" with marked pigment at the corneoscleral junction, K8, 3 animals). That the *measured* conjunctival brightness beside the iris equals the iris's (−1.8 ± 14.0, L12) is a few-pixel patch in
uncalibrated internet photographs of an eye with almost no sclera, and I read it as no information on the contrast; for comparison, the human's is +36. **The sclera "is not always white" in primates: in many it is pigmented (conjunctival pigment is higher in species nearer the equator, in 77 species,
Perea-García et al. 2022, abstract; read there as photoprotection), but the marmoset is reported with bright, unpigmented eye surfaces (L14, L15; K5 says small-bodied marmosets and tamarins tend to have bright peri-iridal tissue), so its lack of a visible boundary is geometric.** In infrared nothing was found for the marmoset (L16); **[recalled, unverified]**: a dark brown iris is brighter in near infrared than in visible
light, which would lessen any contrast further. The marmoset trackers read use the pupil (and a corneal reflection), never the limbus. **What it means for OpenIris:** a limbus circle drawn by hand on a marmoset image is constrained
by little visible edge (the corners only), so its radius should come from the anatomical number (0.585 `R`), not be fitted from the picture; and the lids will cover the circle's top and bottom in the renderer's lid angles.

### The entry's line

```json
"iris_radius": {"mean": 0.585, "sd": 0.034}
```

`R` = 5.125 mm; diameter 6.0 mm, **B** for the diameter (5 post-mortem eyes, one study), **C** for the fraction (derived; a post-mortem width over a living `R`). It replaces `iris_radius` 0.5 ± 0 of *Reconciliation*. Stand-ins named: none used for this field now.

### [open] in this section

1. The corneal diameter **in the living eye, horizontal and vertical separately**, and in the colony animals this page's `R` and `Rc` come from (the post-mortem 6.0 mm may be larger, 5.6 mm if it scales with the globe).
2. The fissure's length **and height** of *C. jacchus* measured on animals with a scale (the 8.05 and 4.6 mm are derived from photographs and from a congener).
3. Sampaio et al. 2023 (*C. penicillata*, n = 19): the corneal diameters and ratio are in the paper, not in its abstract (BioOne, ResearchGate and PubMed returned no text).
4. Oriá et al. 2013 (the conjunctival pigmentation of 31 *C. jacchus*) and Kobayashi and Kohshima 2001 (*J Hum Evol* 40:419-435, the comparative sclera study) read in their own text; Mearing's brightness value for the species.
5. An infrared picture of a marmoset eye with a scale, to see whether an iris/sclera boundary appears at 850 nm; and whether a marmoset-trained tracker uses any edge besides the pupil.
6. Troilo, Howland and Judge 1993's schematic eye (page's source 17, paywalled) may give a corneal diameter; not read.

### Sources for this section

How each was read, as in section 7.

- **K1** Kirk EC. *Comparative morphology of the eye in primates.* Anat Rec A Discov Mol Cell Evol Biol 2004;281(1):1095-1103. doi:10.1002/ar.a.20115, PMID 15470670. **Full text** (Free Access, Wiley): Methods (calipers, re-inflation, fixed and unfixed specimens), Table 1 (*C. jacchus* row: 5; 11.6, 0.3; 6.0, 0.3; 0.52) and its footnote (TD, CD, C:E defined), Tables 2 and 3.
- **K2** Lange RR, Lima L, Montiani-Ferreira F. *Measurement of tear production in black-tufted marmosets (Callithrix penicillata) using three different methods...* Vet Ophthalmol 2012;15(6):376-382. doi:10.1111/j.1463-5224.2012.00998.x, PMID 22348283. **Abstract only** (Europe PMC): fissure length 7.83 ± 0.72 mm, 19 animals.
- **K3** Perea-García JO, Ramarajan K, Kret ME, Hobaiter C, Monteiro A. *Ecological factors are likely drivers of eye shape and colour pattern variations across anthropoid primates.* Sci Rep 2022;12:17240. doi:10.1038/s41598-022-20900-6. PMC9569326. **Full text** of the paper (Methods: photographs, `WHR`, `SSI`, the brightness sampling); its **data**, the OSF repository named in the paper (`individual_measurements.csv`, 1,810 rows; `allvarscontrast12-11-21.csv`), read and recomputed by me: the column meanings (`WidthLeft`, `HeightLeft`, `ExposedEyeballLeft`, `IrisDiameterLeft`, `SSIleft`, `ISBleft` as the conjunctival brightness beside the iris) are inferred from the file, its arithmetic (`SSI` = exposed eyeball / iris diameter, `WHR` = width / height reproduce) and the human check (L11); the paper's page does not define them.
- **K4** Mearing AS, Burkart JM, Dunn J, Street SE, Koops K. *The evolutionary drivers of primate scleral coloration.* Sci Rep 2022;12:14119. doi:10.1038/s41598-022-18275-9. PMC9388658. **Full text**: Methods (greyscale, a rectangle on the sclera, at least 6 photographs per species) and the Discussion (the four brightest species); the species' number is in Fig. 5, not read.
- **K5** Perea-García JO, Teuben A, Caspar KR. *Look past the cooperative eye hypothesis: reconsidering the evolution of human eye appearance.* Biol Rev 2025;100(5):2038 ff. doi:10.1111/brv.70033. PMC12407056. **Full text**; the passage on Oriá et al. 2013 and on the small-bodied tamarins and marmosets having bright peri-iridal tissues. **Secondary** for Oriá 2013.
- **K6** Oriá AP, Pinna MH, Almeida DS, da Silva RMM, Pinheiro ACO, Santana FO, Oliveira AVD. *Conjunctival flora, Schirmer's tear test, intraocular pressure, and conjunctival cytology in neotropical primates from Salvador, Brazil.* J Med Primatol 2013;42(6):287-292. doi:10.1111/jmp.12059. **Abstract only** (73 adults, *C. jacchus* n = 31); the pigmentation statement is from K5, not from this abstract.
- **K7** Jendritza P, Klein FJ, Rohenkohl G, Fries P. *Visual neuroscience methods for marmosets: efficient receptive field mapping and head-free eye tracking.* eNeuro 2021;8(3):ENEURO.0489-20.2021 (PMC8143020), and Singh VP et al. 2025, *PNAS* (this page's source 9, PMC11831172): **full text**, the marmoset eye trackers (pupil and corneal reflex; a segmentation network for the pupil, its figure titled "Iris/Pupil detection"); a text search for iris, sclera and limbus in six tracker papers (Jendritza, Singh, Mohan, and the *Anim Cogn* 2018, *eLife* 2023 and *eLife* 2024 papers of the page's pupil section) found nothing else.
- **K8** Silva JC, et al. *Morphological study of the eye and adnexa in capuchin monkeys (Sapajus sp.).* PLoS One 2017;12(12):e0186569 (PMC5716594). **Full text**: "little exposure of the sclera", "slight pigmentation", "marked pigmentation at the sclerocorneal junction" (3 animals; a relative, for contrast only).
- Not read, cited by K3 to K5: Kobayashi H, Kohshima S. 1997 *Nature* 387:767-768 and 2001 *J Hum Evol* 40:419-435 (the source of the width-to-height ratio and sclera size index); Perea-García et al. 2021 *Symmetry* 13:1270 (MDPI returned 403).

## The lens and the posterior surface (for P4)

*Added 2026-11-24 from the lens-optics brief (the PI: "for DPI, we need some geometry relevant to p4"). It touches no other part of the page; it extends rows 9 to 11 of
section 3 and uses the page's `R` = 5.125 mm (`sd_rel` 0.03), `Rc` = 3.56 mm and the *Reconciliation*'s `D`. **Result: the lens's thickness and its depth are measured (one laboratory,
17 animals, A-scan); its two radii, its equatorial diameter, its indices and the marmoset schematic eye's table were not found in any text I could read, and are [open].** The one source
that holds them, Troilo, Howland and Judge (1993, "the fine schematic marmoset eye", as a 2014 review calls it), is paywalled: I read its abstract only. The entry's block holds Le Grand's
fractions for everything with no marmoset source, named as stand-ins (D).*

### In short

- **Measured (B or C):** `lens_thickness` **1.93 ± 0.10 mm** (0.377 `R`; 17 animals, A-scan, cycloplegic, about 7 months), and `lens_depth`, the lens's front vertex behind the apex, **1.74 ± 0.11 mm** (0.340 `R`;
  or 2.05 mm if the A-scan's "anterior chamber depth" leaves out the cornea: the page's open question, which this section does not settle).
- **Stand-ins (D), the human's from Le Grand's eye:** `lens_front_radius` 0.85 `R` (4.36 mm), `lens_back_radius` 0.50 `R` (2.56 mm), `lens_index` 1.42, `cortex_index` 1.386.
  **Nobody measured a marmoset lens's radius or index that I could find.** The nearest measured primate (the rhesus, from its sibling page, **not read by me**) has the front radius at 0.87 `R` (agrees)
  and the back at 0.60 `R` (flatter by about a fifth).
- **Positions** (geometric, uncorrected; `D` = 1.06 `R` = 5.43 mm, assumed): `c1` = **1.87 mm**, `c4` = **4.33 mm**, `c4 − c1` = **2.45 mm** (0.478 `R`) for `a` = 1.74, or 2.14 mm for 2.05;
  Le Grand's eye scaled to this `R` gives 2.65 mm. In millimetres the signal's gain is 0.40 of the human's per degree (43 against 108 µm per degree); in units of the eye's radius it is 0.92 of it.
- **Purkinje images in the marmoset:** none found beyond P1. The marmoset trackers read use the pupil, one of them with the corneal reflection; no text measures P3 or P4 or says how big, bright or where they are.

### The numbers

Reliability per the README. **Read** says how each source was read. `R` = 5.125 mm. SD is of animals unless said.

| # | Parameter | Mean ± SD | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|---|
| O1 | **Lens thickness**, axial (`t`) | **1.93 ± 0.10** mm (0.377 `R`); 19 % of `L`. The treated eyes of the same paper at the end: 1.94 ± 0.09 (no difference, P = 0.64) | 17 animals (controls); 17 treated | 25 MHz A-scan (Panametrics), anesthetized (alfaxalone), **cycloplegic** (1 % cyclopentolate: a relaxed lens); about 221 d, one eye per animal; the sound speeds used are **not stated** | Ablordeppey et al. 2024 *IOVS*, Results text (the page's row 11) | full text | B |
| O2 | Lens thickness at the start of the same protocol (67 d) | 2.10 ± 0.10 (controls), 2.09 ± 0.09 (treated) | 17; 17 | as O1 | the same, baseline table | full text | B |
| O3 | Lens thickness over the first year, other studies | Graham and Judge 1999: the lens thickens and then thins over the 39 weeks followed, no number in the abstract. Troilo, Nickla and Wildsoet 2000: about 1.8 mm at 299 to 315 d, from a search summary **[recalled, unverified]**, in no mean. **No value for animals older than 12 months was read** | | A-scan | Graham and Judge 1999; Troilo et al. 2000 (page's sources 18 and 20) | abstract only; citation only | C |
| O4 | **Lens's front vertex behind the apex** (`lens_depth`): the A-scan's "anterior chamber depth" | **1.74 ± 0.11** (0.340 `R`) if it starts at the cornea's front surface, **2.05** (0.400 `R`; the SD is the same) if it is the aqueous only and the corneal thickness (O5) is added; at 67 d 1.52 ± 0.09 | 17 | as O1. **Which reading is [open]** (page, section 6, item 2). What favors 1.74: the same lab defines axial length as ACD + lens + vitreous chamber (Coletta et al. 2010), which is the apex-to-retina length only if the ACD includes the cornea. Not confirmed | the page's row 9; Coletta et al. 2010 | full text | C (the number is B; the reading is not) |
| O5 | Central corneal thickness | 0.31 ± 0.01 mm (stable 70 to 224 d) | 10 | A-scan ultrasound | Azieva et al. 2023 *Exp Eye Res* (the page's row 10) | abstract only | C |
| O6 | **Lens front (anterior) radius** `R3` | **[open]**: no marmoset lens measured by Scheimpflug, OCT, MRI, shadowgraphy or phakometry was found. **Stand-in 4.36 mm = 0.85 `R`** (Le Grand 10.2 mm over his `R` of 12). Nearest measured primate: rhesus 8.43 mm = 0.87 `R` (4.8 y, N = 4; video phakometry of Purkinje images I, III and IV, paraxial ray tracing) | stand-in | the rhesus value is the sibling page's row for Qiao-Grider et al. 2007 Table 2, **not read here** | | | D |
| O7 | **Lens back (posterior) radius** `R4`: P4's mirror | **[open]**, same. **Stand-in 2.56 mm = 0.50 `R`** (Le Grand 6.0 over 12). Rhesus: 5.87 mm = 0.60 `R` (the posterior radius and the index come from an iterative fit, not a direct reading) | stand-in | as O6 | | | D |
| O8 | Lens equatorial diameter | **[open]**: none found. Two derived orders of magnitude, **neither a measurement**: (a) the stand-in radii and `t` close, as two spherical caps, at an equatorial diameter of **4.47 mm** (a lens 2.3 times wider than thick); (b) the ex vivo lens volume of O9, if the lens were an ellipsoid 1.93 mm thick, gives about **5.2 mm** (4.3 to 6.0 for volume 0.019 to 0.036 mL) | | arithmetic on O6, O7, O9 | | | C (derived; D for the radii inside it) |
| O9 | Ex vivo lens, weight and volume | weight **0.03 ± 0.010 g** (0.019 to 0.051); volume **0.03 ± 0.009 mL** (printed; the six values 0.03, 0.03, 0.03, 0.04, 0.01, 0.025 average 0.0275; one eye n/a) | 7 eyes of 4 adults (volume: 6 eyes) | necropsy eyes snap-frozen at −70 °C and thawed, the lens dissected out, volume by fluid displacement in a 10 mL cylinder (read to 0.01 mL, shrinkage or swelling not discussed, accommodation state of an excised lens not stated) | Korbmacher et al. 2017 (the page's row 6 and source 3), Table 1 | full text | C |
| O10 | **Lens index**, equivalent (uniform) | **[open]**; **stand-in 1.42** (Le Grand). Rhesus 1.447 at 4.8 y and 1.474 at 3 weeks (the same sibling row: a fit, not a measurement) | stand-in | | | | D |
| O11 | **Lens cortex (surface) index**, the gradient's edge: what reflects P3 and P4 | **[open]**; **stand-in 1.386** (Le Grand). No gradient of any primate lens was read here | stand-in | | | | D |
| O12 | Cornea, aqueous, vitreous indices | **[open]**; stand-ins 1.3771, 1.336, 1.336 (the brief's Le Grand values; the page already uses 1.336 for the aqueous) | stand-in | | | | D |
| O13 | Posterior cornea's radius | **[open]**; stand-in 2.97 mm (Le Grand's 6.5 over 7.8, times this `Rc`) | stand-in | | | | D |
| O14 | **A marmoset schematic eye** | **Exists, not read.** Troilo, Howland and Judge 1993: paraxial ray tracing "shows that the marmoset eye is well represented as a scaled-down version of the human eye" (abstract); Coletta et al. 2010 and Solomon and Rosa 2014 (full texts) cite it as the marmoset's schematic eye without its table, and Whatham et al. 2019 used it to compute refraction changes (a citation snippet). Its numbers would be a **model** (the abstract does not say which radii were measured and which fitted, and a gradient lens's radii and index in such a model are "equivalent" values). A search summary of an SPIE page (Li, Zwick, Stuck and Lund 2000, *J Biomed Opt* 5(3)) says it uses a four-surface model for the marmoset among several species: **citation only**, the PDF could not be read, its source is probably Troilo's | | | page's source 17 | abstract only | **[open]** (not a number) |
| O15 | **Purkinje images in the marmoset** | **none found.** The eye trackers read (page's sources 8, 9, K7: pupil center of mass, a corneal reflex with the EyeLink 1000 in Jendritza et al. 2021) use P1 and the pupil. Europe PMC ("marmoset" with Purkinje, corneal reflex or reflection, eye or gaze, track or calibrat: 121 records, the titles of the first 25 read, the Purkinje ones about cerebellar Purkinje cells) and web searches returned no dual-Purkinje tracker, no P3 or P4, and no statement of P4's size, brightness or place | | | | | |
| O16 | Accommodation | "more than 20 D" by infrared photorefraction (Troilo et al. 1993, abstract). The numbers above are cycloplegic, so a relaxed lens; **how much the lens's thickness and radii change with it is [open]** | | | page's sources 17, 24 | abstract only | C |

**What is measured and what is not.** The best lens thickness is **1.93 mm (O1)**: it is the only one read, in a colony of 17 animals at 7 months, when the lens was still thinning (2.10 mm at 67 d, O2), so an older adult's is probably
thinner by an amount that **no text read gives**. The depth is 1.74 mm on the page's reading; with the other it is 2.05. Everything else in the block is the human's.

**Conflicts.** (1) The two readings of the ACD (O4): 0.31 mm in `lens_depth`, 0.06 `R`. (2) Lens thickness with age: 2.10, 1.93, and about 1.8 [unverified]: not a conflict, a trend, but it means "adult" here is 7 months.
(3) Troilo's "scaled-down version of the human eye" against the measured parts: the measured depth and thickness are 13 % above Le Grand's scaled (below), the same as the page's earlier row, so the abstract's phrase holds to within that.
(4) The ex vivo lens volume (O9) is larger than the stand-in radii give (16.5 mm³ for the lens of O8(a)) by 1.2 SD of the measured volume: the stand-in lens may be too small or too narrow, or the excised lens differs from the living one; not resolved.

### Derivation

**The lengths over `R`** (the README's rule: the part's relative SD and `R`'s 0.03 in quadrature; this overstates the width if the part and `R` correlate, which they do, `L` being the sum of the parts):

- `lens_thickness` = 1.93 / 5.125 = **0.377 `R`**; relative SD √(0.0518² + 0.03²) = 0.0599; SD **0.023 `R`**.
- `lens_depth` = 1.74 / 5.125 = **0.340 `R`**; relative SD √(0.0632² + 0.03²) = 0.0700; SD **0.024 `R`**. (For 2.05 mm: 0.400 `R`, SD 0.025.)
- `lens_front_radius` 0.85 `R` = 4.356 mm and `lens_back_radius` 0.50 `R` = 2.5625 mm: **stand-ins (D)**; the SD 0.0 means *none known*, as for the page's `pupil_min`, not a measured spread.
- The indices are unitless, a mean only.

**`lens_depth` against the page's `a`.** `lens_depth` is the lens's front **vertex**, on the axis, which is what the A-scan's echo gives. `a` is the **pupil plane's** depth, and the page takes them equal, as in Le Grand's eye (both 3.6 mm).
They differ where the lens protrudes through the pupil: the iris lies on the lens's front surface at the pupil's edge, deeper than the vertex by the surface's sag there. With the stand-in `R3` = 4.356 mm that is **0.02 to 0.04 mm**
at the small pupils (real diameter 0.87 mm, the file's `pupil_min`, or 1.12 mm, the page's pupil section) and **0.33 mm** at the largest (3.35 mm real): 0.07 `R`, inside the 0.11 width of `pupil_distance`, which would be that much shorter when dilated. It is
derived from a stand-in radius: a size, not a measurement.

**Positions, in mm** (the formulas of the brief; `D` = `cornea_offset` + `cornea_radius` = 0.365 + 0.695 = 1.060 `R` = **5.43 mm**, the *Reconciliation*'s, **assumed**; `Rc` = 3.56):

| | `a` = 1.74 | `a` = 2.05 | Le Grand's eye (12.5, 7.8, 3.6, 4.0, 6.0) | Le Grand scaled by 5.125 / 12 = 0.4271 |
|---|---|---|---|---|
| `c1` = `D` − `Rc` | **1.87** | 1.87 | 4.70 | 2.01 |
| `c4` = `D` − (`a` + `t` − `R4`) | **4.33** | 4.02 | 10.90 | 4.66 |
| **`c4 − c1`** = `Rc` + `R4` − (`a` + `t`) | **2.45** (0.478 `R`) | **2.14** (0.418 `R`) | **6.2** (0.52 of his `R`) | **2.65** |

This is the **geometric, uncorrected** value: the light's refraction through the cornea, the aqueous and the lens's front half moves where P4's image appears, and for an eye of this power and size that shift is large, so it is a number for
comparing eyes, not the signal's gain (the DPI fit finds that). `D` cancels in `c4 − c1`. The measured part carries an SD of √(0.05² + 0.11² + 0.10²) = 0.16 mm (`Rc`, `a`, `t`, taken as independent: they are not given as such); the stand-in `R4` adds an
unknown amount. In degrees, `c4 − c1` is **43 µm per degree** of rotation (2.45 mm × π/180; 37 µm for 2.05), Le Grand's 108 µm.

**Against a uniformly scaled Le Grand lens** (factor 0.4271; the page's section 5 has the same one for the front of the eye):

| | Marmoset | Le Grand scaled | Marmoset / scaled |
|---|---|---|---|
| lens depth `a` | 1.74 (0.340 `R`; measured); 2.05 | 1.54 (0.300 `R`) | 1.13; 1.33 |
| lens thickness `t` | 1.93 (0.377 `R`; measured) | 1.71 (0.333 `R`) | **1.13** |
| back vertex `a` + `t` | 3.67 (0.716 `R`); 3.98 | 3.25 (0.633 `R`) | 1.13; 1.23 |
| `R3`, `R4` | stand-ins 4.36, 2.56 | 4.36, 2.56 | 1 by construction |
| `Rc` | 3.56 (measured) | 3.33 | 1.07 |
| `c4 − c1` | **2.45** (stand-in `R4`); 2.14 | **2.65** | **0.93**; 0.81 |

The misfit is **−0.20 mm** in `c4 − c1` (−0.51 for `a` = 2.05): the flatter cornea gives back +0.23 mm (`Rc` 3.56 against 3.33), and the lens's back vertex lying 0.42 mm deeper than the scaled one's (0.20 mm of it the depth, 0.22 mm the thickness) takes −0.42 mm.
So by the measured parts alone the marmoset's lens sits 13 % deeper and is 13 % thicker than a scaled human's, and with the human's radii the P4 geometry comes out at 93 % of the scaled human's (81 % on the other reading).
**The unknown that matters most is `R4`**: `c4 − c1` moves 1 mm per mm of `R4`.

| `R4` (mm) | 2.0 | **2.56 (stand-in, 0.50 `R`)** | 3.05 to 3.09 (a human-proportioned lens 5.0 mm across, or the rhesus's 0.60 `R`) | 3.5 |
|---|---|---|---|---|
| `c4 − c1`, `a` = 1.74 | 1.89 | **2.45** | 2.94 to 2.97 | 3.39 |
| the same, `a` = 2.05 | 1.58 | 2.14 | 2.63 to 2.66 | 3.08 |

(Arithmetic on assumed values of `R4`, not a measurement; the entry keeps the stand-in. The 3.05 mm line: a lens 1.93 mm thick and 5.0 mm across, with the human's ratio `R3` / `R4` = 1.7, closes at `R4` 3.07 and `R3` 5.21 mm; 5.0 mm
is the rough size of O8(b).)

**Reflectance, by the model's stand-in indices.** P1 (air to cornea, 1.3771): ((1.3771 − 1) / (1.3771 + 1))² = 2.5 %. P4 (lens cortex 1.386 to vitreous 1.336): (0.050 / 2.722)² = 0.034 %. The ratio is **1 / 75** at the surfaces, before the beam's
transmission through the other surfaces (the brief's human figure is "about 100 times dimmer"). It goes as (cortex index − vitreous index)²: 1 / 160 for a cortex of 1.370, 1 / 46 for 1.400. **The marmoset's cortex index is [open]**, so the brightness is known to a factor of 2 to 3 either way, no better.

### The entry's lines (draft)

Lengths over `R` = 5.125 mm, along the axis, the radii positive, the indices unitless:

```json
"optics": {
  "lens_depth":        {"mean": 0.340, "sd": 0.024},
  "lens_thickness":    {"mean": 0.377, "sd": 0.023},
  "lens_front_radius": {"mean": 0.85,  "sd": 0.0},
  "lens_back_radius":  {"mean": 0.50,  "sd": 0.0},
  "lens_index":        {"mean": 1.42},
  "cortex_index":      {"mean": 1.386}
}
```

**Measured:** `lens_depth` (**C**: the number is B, the reading of the ACD is open; 0.400 `R` on the other reading) and `lens_thickness` (**B**: one study, 17 animals, a relaxed lens at about 7 months).
**Stand-ins (D), the human's from Le Grand's eye:** `lens_front_radius`, `lens_back_radius` (SD 0.0 = none known), `lens_index`, `cortex_index`. No number in the block is a measured marmoset radius or index.
Positions with these numbers and the assumed `D`: `c1` 1.87 mm, `c4` 4.33 mm, **`c4 − c1` 2.45 mm** (2.14 with `a` = 2.05).

### Is P4 plausible in the marmoset?

**By the model, yes, with smaller numbers in millimetres and the same ones in eye radii; by measurement, nobody has looked.**

- **The mirror.** P4 is the lens's back surface against the vitreous. The marmoset's lens is clear, thin (1.93 mm) and small, and nothing read says its posterior surface is anything but a smooth concave mirror. Its radius is **[open]**: 2.56 mm if
  the human's fraction holds, probably a little larger (the rhesus's is 20 % flatter). A smaller mirror gives a smaller P4 and a smaller `c4 − c1`.
- **Brightness.** About 1 / 75 of P1 at the surfaces by the stand-in indices (above), so the human DPI's problem, a dynamic range of two orders of magnitude between P1 and P4, is the marmoset's too; the cortex index decides it and is unmeasured.
- **Behind a pupil that opens enough.** The page's pupil range: real 0.87 to 1.12 mm (stand-in minimum) to 3.35 mm (the pharmacological maximum; 3.82 mm as a camera sees it, probably below the physiological one in the dark). P4 is seen through the
  pupil, and in the model its mirror's center lies close to the pupil's: `c4` − `pupil_distance` = `e` − `a` − `t` + `R4` = 1.485 − 1.74 − 1.93 + 2.56 = **0.38 mm** (the human's 1.45; `D` cancels), so P4 moves only about 7 µm per degree against the pupil's center as the eye turns, and within the animal's
  range (±5° for 2 SD head-fixed, about 10° at most, page's row 20) stays inside the pupil if it is inside at rest, even at the smallest pupil. That is the geometry with the stand-in `R4`, not a ray trace.
  At the largest pupil, the lids and orbit cut the pupil's edge (Mitchell et al. 2014), not its center, where P4 is.
- **The signal.** `c4 − c1` = 2.45 mm gives 43 µm of P4 − P1 per degree against the human's 108: over ±10° the vector moves ±0.43 mm. In eye radii it is 0.478 `R` against 0.52, so on a camera that scales the eye to the human's size the gain is nearly the human's (0.92).
- **What a marmoset DPI tracker would need.** (1) A camera scale about 2.5 times finer in mm per pixel than the human's to give the same pixels per degree (at 20 µm per pixel, 2 px per degree, a centroid's sub-pixel precision does the rest);
  (2) P1 and P4 in one frame, a dynamic range of roughly 100 to 300 (a saturated P1 or a separate exposure; the human's solutions apply); (3) a pupil dilated to at least 3 mm real, which in an awake animal means light control or a mydriatic, and the lid
  retracted or the camera's angle chosen so that the central pupil is clear; (4) a per-animal calibration of the P4 − P1 gain (a fit, as for the human), because `R4` and the cortex index are unknown and the lens **accommodates** (more than 20 D: the numbers here are for a relaxed lens, and an awake marmoset
  looking near changes the lens's thickness and curvature, so `c4` moves; by how much is [open]); (5) the eye's head-free motion is a separate matter (the page's row 20).
- **What would settle it:** Troilo, Howland and Judge's table (the radii and index of the schematic eye, with which are measured), a marmoset lens measured by OCT, Scheimpflug or phakometry (P3 and P4 photographed in an awake animal would give `R3` and `R4` directly, as Qiao-Grider et al. did in rhesus),
  a lens gradient (the cortex index), and the lens at an age past 12 months.

### [open] in this section

1. `R3`, `R4`, the lens's equatorial diameter, the equivalent and cortex indices, the cornea's, aqueous's and vitreous's indices, the posterior cornea's radius: no marmoset source read. Troilo, Howland and Judge 1993 (a schematic eye: which numbers are measured?) and Li et al. 2000 (a copy?) not read.
2. Which reading of the ACD (`lens_depth` 1.74 or 2.05 mm), and the sound speeds the A-scan used for the lens (a single speed would misread its thickness by the ratio of the speeds; unstated).
3. The lens's thickness and depth in animals older than 12 months (the lens was thinning at 7 months).
4. Any marmoset Purkinje-image study (P3, P4), and the lens's change with accommodation.
5. Not read for lack of access: the ARVO abstract on LenStar biometry in awake marmosets (HTTP 403, so any optical-biometer lens thickness is missing), Troilo, Nickla and Wildsoet 2000 and Troilo and Nickla 2005 (the NIH manuscripts: a bot check), Troilo, Quinn and Baker 2007 (the same).

### Sources for this section

How each was read, as in section 7. Sources 1, 3, 5, 15, 17, 18, 20, 24 and 25 are the page's.

- **Ablordeppey et al. 2024 *IOVS*** (source 1): **full text**, Europe PMC (PMC10846344): the baseline table (lens 2.09 ± 0.09 and 2.10 ± 0.10 at the start; ACD 1.47 ± 0.07 and 1.52 ± 0.09) and the Results text (lens 1.94 ± 0.09 treated and 1.93 ± 0.10 control at the end; ACD 1.72 ± 0.07 and 1.74 ± 0.11; P = 0.64 and 0.50). The Methods give the instrument (25 MHz) and cycloplegia, no sound speeds, no definition of the ACD.
- **Korbmacher et al. 2017** (source 3): **full text**, Europe PMC (PMC7041524), Table 1: lens weight and volume, the necropsy methods.
- **Coletta et al. 2010** (source 5): **full text** through the PMC page and a fetch tool that answers questions about it (two fetches, 0 to 100,000 characters and the rest): the axial length's definition, the one corneal fit, "schematic models have been described for the marmoset eye" (Troilo et al. 1993), and the lack of knowledge of "surface asphericities, lens shapes and the gradient index of refraction" for animal schematic eyes. No lens number.
- **Troilo, Howland and Judge 1993** (source 17): **abstract only** (Europe PMC record of PMID 8333154); the text is paywalled. **Solomon and Rosa 2014** (source 15): full text, the review that points to it. **Whatham, Lunn and Judge 2019** *IOVS* (PMID 31226711): **citation context only** (a Semantic Scholar snippet: "using the schematic eye described in Troilo et al. we calculated that these changes ... would alter refraction by 0.50 and 0.68 D"); the text is not open.
- **Li G, Zwick H, Stuck B, Lund DJ.** On the use of schematic eye models to estimate retinal image quality. *J Biomed Opt* 2000;5(3). **Citation only** (a search summary of the SPIE page; the PDF fetch returned nothing and I did not look for another copy).
- **Qiao-Grider Y, Hung LF, Kee CS, Ramamirtham R, Smith EL III.** Normal ocular development in young rhesus monkeys (*Macaca mulatta*). *Vision Res* 2007 (PMID 17416396, PMC1995079): **not read**; its lens numbers are quoted from this repository's `rhesus-macaque.md`, which says it read the full text.
- Europe PMC searches (titles and abstracts, and full text) for marmoset with lens, lens power, refractive index, curvature, schematic eye, OCT, MRI, micro-CT, Scheimpflug, Purkinje, corneal reflection: no marmoset lens measurement and no Purkinje study beyond the page's own sources; web searches (the same, with Augusteyn, Kuszak, Pierscionek, Hughes, Qiao-Grider, Ma and Smith): nothing new. A nonhuman-primate isolated-lens study (Augusteyn et al. 2016, PMC4727523) was checked for marmoset: it has none (baboon, cynomolgus, rhesus; it cites Graham and Judge for the marmoset's lens thickening then thinning).

## The orbit's orientation (for orbit_deg)

*Added 2026-11-24 (the orbit-orientation round; the PI: "another parameter of the head across species has to be the orientation of the orbit"). Only this section and the "how read" of source 26 were edited. `orbit_deg` is `{h, v}`: degrees from straight ahead, **h temporal-positive, v up-positive**, 0, 0 for the human. The file's marmoset value today is a named stand-in (alpha minus 5° = 0°, v 0). This section supersedes row 20(b) and open item 9 above, which called the orbit's data "not read".*

**In short.** One study measured the marmoset and the human on skulls with one method: **Shigehara 1996, Table 1** (full text, in Japanese, read as page images). Horizontal, the marmoset's orbit is **31.7° to the side by its margin plane and 25.0° by its axis; the human's, same table, 14.5° and 20.8°**. Marmoset minus human: **+17.2° (margin plane) or +4.2° (axis)**. Proposed `orbit_deg` under (b), margin plane: **`{"h": 17.2, "v": 0.0}`** (axis: `{"h": 4.2, "v": 0.0}`; the stand-in is 0). **This is the species where the two definitions disagree most (13°), and the answer to which one the lids follow is the PI's.** The sample is **16 marmoset skulls (6 male, 10 female), no SD printed**. **Vertical: nothing read, [open]**; 0 stays as a named stand-in.

### 1. What the numbers are (definitions read)

- **Orbital convergence** (Cartmill 1970, Ross 1995, Heesy 2004) is "the dihedral angle between the mid-sagittal plane and the plane of the orbital margin" (Cartmill's definition, as quoted by Denion et al. 2015, full text). Kopania and Clark 2025 (full text) measure it as the angle between the plane through three points of the orbital margin (orbitale superius, anterius and inferius, or posterius) and the sagittal plane, citing Heesy 2004 and Ross 1995; Pilatti and Astúa 2017 (full text) compute the same dihedral. **This confirms what row 20(b) above says, with one addition: in the Ross and Heesy convention the angle is taken to the posterior half of the sagittal plane, so a margin plane facing straight ahead is 90° and a plane whose normal points θ to the side is 90° − θ** (Denion's Table 3 converts the published values to the anterior half-plane as 180° minus the value: Heesy's human 79.3° appears as 100.7°). So **θ = 90° − convergence**, one orbit against the midline: **no halving**.
- **Shigehara's two angles** are between the two orbits, measured on a top-view drawing (his Figure 1): **A, the orbital axis angle**, the angle between the two orbital axes, an axis being the line from the midpoint of the orbit's width to the lowest point of the optic foramen (after Adachi 1899); **B, the bi-orbital entrance-plane angle**, the angle where the two lines through the orbits' widths (the margin plane seen from above) meet in front of the face, his version of Cartmill's convergence (he says it is close to it, not the same). For a symmetric skull each orbit's axis is **α = A / 2** from straight ahead, and B = 180° − 2θ, so **θ = (180° − B) / 2**. The two orbits are taken as mirror images (a symmetric skull); the angles are in the horizontal projection, so they are the horizontal parts only.
- **The skull is not the animal's posture.** Shigehara's front views were photographed with orbitale and porion on a line (the Frankfurt orientation); the orientation of the top views is not stated in the pages read. An angle read from a top view is the angle in the projection onto the plane the skull lay in: it is the horizontal part of the orbit's direction in the head only if that plane is the head's horizontal.

### 2. The numbers

| Quantity | Value | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|
| Orbital axis angle A, **marmoset** (*C. jacchus*) | **♂ 51.0°, ♀ 49.4°** (pooled by n: 50.0°) | 6 ♂, 10 ♀ | skulls (the table marks photographed specimens; these rows are not marked); top-view construction; means by sex, **no SD** | Shigehara 1996, Table 1 (p. 167) | full text (J-STAGE scan, Japanese) | B |
| Bi-orbital entrance-plane angle B, **marmoset** | **♂ 116.4°, ♀ 116.7°** (pooled: 116.6°) | same | same | same | same | B |
| Other callitrichids, same table (context) | *Saguinus oedipus* ♂ (n 2): A 49°, B 117.5°; "*C. leucocephala*" ♀ (n 1, genus abbreviated as printed): A 55°, B 115° | 2; 1 | same | same | same | C (n of 1 and 2) |
| Orbital axis angle A, **human** (*Homo sapiens*), same table | **♂ 41.1°, ♀ 43.6°** (pooled: 41.6°) | 36 ♂, 10 ♀ | same; modern Japanese skulls (acknowledgments: Shinshu University School of Medicine; the age is not stated in the pages read) | same | same | B |
| B, **human**, same table | **♂ 151.1°, ♀ 150.6°** (pooled: 151.0°) | same | same | same | same | B |
| The human's margin plane by other methods (the spread of the offset being subtracted), as θ | Heesy 2004: convergence 79.3° = θ 10.7°; Denion 2015: 98.1° in the anterior convention = θ 8.1°; Denion's "opening angle" 107.1° = 17.1° (the mean printed beside Winckler's values in Denion's text, taken as his human sample's opening angle); Winckler 1939: orbit entry 15 to 17.5° from the frontal plane | Heesy 2 skulls; Denion 100 skulls (± in the table: SEM, 0.28°); Winckler not given | Heesy: orbital margin plane against the sagittal plane; Denion: neuro-ocular plane, by protractor on skulls | Heesy 2004 as printed in Denion et al. 2015, Table 3; Denion's Table 3 and text (Winckler as quoted there) | secondary for Heesy and Winckler; Denion full text | C (Heesy, Winckler); B (Denion) |
| **Convergence of the marmoset, Heesy's table: the lead of row 20(b)** | 55° (binocular overlap 90 to 100°; the human 79.3° and 140°) | not seen | | "Heesy 2004" through a table T1 of record PMC6632579 | **citation only: a search engine's summary of a table the page blocked; not read** | **kept out of every number below**; D |
| Where the face points versus the eye (direct, qualitative) | the head is turned toward the monitor "to ensure that the pupil was at the center of the orbit when fixating"; the pupil, when large or turned, is occluded by the orbit's edge and the lid | 2 ♂ | head-fixed video pupil tracking | Mitchell, Reynolds and Miller 2014 (row 20 above) | full text | C: no angle |
| **Vertical**: frontation or the orbit's elevation | **none read for the marmoset or the human.** Strait and Ross 1999 (29 species filmed): the Frankfurt plane was horizontal in humans and inclined in all non-human primates; nearly all primates, humans included, held their orbits facing "anteriorly and slightly inferiorly"; no angle and no species named in the summary seen | 29 species | filmed locomotion, angles against gravity | Strait and Ross 1999, *Am J Phys Anthropol* 108:205 | **abstract only, through a fetch tool's summary** | D |

**A correction to row 20(b) and source 26.** The record PMC6632579 that the page names "Dominant vertical orientation processing in the marmoset" is **Ng BS, Grabska-Barwińska A, Güntürkün O, Jancke D (2010), "Dominant vertical orientation processing without clustered maps: early visual brain dynamics imaged with voltage-sensitive dye in the pigeon visual Wulst", *J Neurosci* 30(19):6713** (NCBI's record, title and abstract; the publisher withholds the full text). It is about pigeons. Its table T1, which a search summary reported as listing the marmoset at 55° and the human at 79.3° "mainly derived from Heesy 2004", could not be opened, so **the marmoset's 55° has no text I read behind it**. The human's 79.3° does: Denion 2015, Table 3 (n = 2).

### 3. The arithmetic

Shigehara's table gives means by sex, so the pooled value weights them by n (marmoset 6:10, human 36:10); the sex-matched differences are shown because the human sexes differ by 2.5° in A.

| | Marmoset ♂ | Marmoset ♀ | Marmoset pooled | Human ♂ | Human ♀ | Human pooled |
|---|---|---|---|---|---|---|
| A (axis angle) | 51.0 | 49.4 | 50.00 | 41.1 | 43.6 | 41.64 |
| **α = A / 2**, the axis from straight ahead | 25.50° | 24.70° | **25.00°** | 20.55° | 21.80° | **20.82°** |
| B (entrance-plane angle) | 116.4 | 116.7 | 116.59 | 151.1 | 150.6 | 150.99 |
| **θ = (180° − B) / 2**, the margin plane's normal from straight ahead | 31.80° | 31.65° | **31.71°** | 14.45° | 14.70° | **14.50°** |

- **(a), the bony measure from straight ahead, lateral +:** margin plane **+31.7°** (♂ 31.8, ♀ 31.65), axis **+25.0°** (♂ 25.5, ♀ 24.7). The human's, same table: +14.5° and +20.8°.
- **(b), minus the human's from the same table:** margin plane **+17.2°** (pooled; sex-matched ♂ +17.35°, ♀ +16.95°); axis **+4.2°** (pooled; ♂ +4.95°, ♀ +2.90°).
- **Vertical, (a) and (b): [open].** Shigehara measured the horizontal projection only. A skull reference plane is not the animal's habitual head posture (Strait and Ross: the Frankfurt plane is inclined in non-human primates and horizontal in humans), so even a frontation from a source would need that correction, named.
- **The lead's 55° for scale only (kept out):** θ = 90° − 55° = 35°; against Heesy's human 10.7° that is +24.3° (a different human sample, n = 2). It is 3.3° from Shigehara's 31.7°, and the human's two values differ by 3.8°: if 55° is right, the two studies agree to within the human's own method spread, on the margin plane.

### 4. Proposed `orbit_deg`

```json
"orbit_deg": {"h": 17.2, "v": 0.0}
```

- **Under (b), margin plane (proposed): h = +17.2°.** It assumes **the lids face along the bony orbit's margin plane normal offset by the human's offset** (the human's lids face about 0° while its margin plane faces +14.5° and its axis +20.8°; the marmoset's lids are taken to face the same amount less than its margin plane's +31.7°). The same rule as the rhesus page's, so the species are comparable; the margin plane is the nearer skull analog of what the lids and the skin face. **The axis reading is beside it: `{"h": 4.2, "v": 0.0}`.** **v = 0.0 is the stand-in, not a measurement** ([open]).
- **Under (a)**, without the human's offset: `{"h": 31.7, "v": 0.0}` by the plane, `{"h": 25.0, "v": 0.0}` by the axis. Not consistent with the human at 0, 0 by construction; given for the number a reader may want.
- **Against the current stand-in (alpha minus 5° = 0° h; 0° v):** the proposal is **+17.2° h** (plane) or **+4.2° h** (axis), and 0 in v. (a) is +31.7° or +25.0° from it.
- **How firm:** the difference by the plane (+17° in both Shigehara's sexes and about +24° through the unverified Heesy-type value) is well outside the human's own method spread (θ from 8.1° to 14.5°, 17° for the opening angle), so **the marmoset's rim plane faces more to the side than the human's, robustly**. The axis difference (+4.2°, ♀ +2.9°) is inside that spread. **Why the two disagree is not in any text read** (the marmoset's orbit is large and nearly closed behind, "very large conical orbits", Casteleyn 2012 via a search summary; the optic foramen's place against the rim is what the axis uses). Fair summary: **the evidence supports "more lateral than the human" for the rim, not for the axis; which one the lids follow is open.** The only direct hint is qualitative (Mitchell 2014: the face is turned to the target to put the pupil in the middle of the orbit), which says nothing about the lids' angle. The width of the number is **[open]**: no SD in the source, 16 skulls.

### 5. [open], stand-ins and conflicts

- **Vertical (frontation or elevation, reference plane): [open].** Needs Heesy 2004's frontation column (not read), Ross 1995 or Ravosa et al. 2000, or a CT of marmoset skulls with the reference plane named, and the habitual head posture.
- **Heesy 2004, Table 1: not read.** Wiley, ResearchGate and PMC pages refused (HTTP 403 or a browser check); the readable trace is the human 79.3° (n = 2) in Denion 2015's Table 3. **The marmoset's 55° is unverified (above).** Ross 1995: not read. **Kopania and Clark 2025** (full text) measured convergence on museum skulls by a dihedral goniometer, and their tree has *C. jacchus* and *H. sapiens*, but the values are in their Supplementary Table S1, which was not reached (the GitHub repository they name has scripts only): **needed, because it would be one more same-method marmoset and human pair.**
- **Two definitions, two answers; shown, not averaged:** axis +4.2°, margin plane +17.2°. The PI's open question (the bony axis or the direction the palpebral fissure faces) is not settled by any source; no measurement of the marmoset's palpebral fissure's direction was found (the row for the lid aperture above is still open).
- **Samples:** 6 male and 10 female marmoset skulls (one study); colony or wild origin, age and strain not stated. The eye stops growing at about 7 months (section 1); the skulls' ages are unknown.
- **A secondary quote worth keeping:** Johnson (1901), as quoted by Shigehara (p. 176), found the left and right visual axes parallel (0°) in humans and Old World monkeys; no marmoset is named. The orbit's direction and the line of sight are separate numbers.

### 6. The leads, checked

- **Heesy 2004 exists** (*Anat Rec A* 281:1104; 27 taxa, 121 specimens by a search summary of its abstract) and defines convergence as the dihedral angle against the sagittal plane (Cartmill's definition, read through Denion 2015 and the methods of Kopania and Clark 2025, which cite Heesy for the landmarks). **The human 79.3° is real and in Heesy's table with n = 2; the marmoset's 55° is not confirmed.**
- **The page's reading of 55°** (the margin plane's normal 35° to the side) is the right conversion for Heesy's convention: θ = 90° − convergence.
- **A second number for the same convention, found after this section was written (the carnivore round, 2026-11-24):** Heesy's 2008 reanalysis data file (`HeesyData.csv`, github.com/rgriff23/Heesy_2008_reanalysis) has a *Callithrix jacchus* row with **Convergence 63.5**, Frontition 83.5, Verticality 88 (read by a fetch agent that gave the fields one by one; the row boundaries were inferred from the taxon names, **a secondary reading of a dataset, not of Heesy 2004's Table 1**: the same file's *Felis silvestris* row says 65.4 where Heesy 2004's table is quoted as 66.3, so the two tabulations differ by about a degree). By θ = 90° − convergence the marmoset's margin plane faces **26.5° to the side**, not the lead's 35° and not Shigehara's 31.7° (a different method and sample). Against Heesy's human 79.3° (θ = 10.7°, n = 2) the difference is **+15.8°**, within 1.4° of Shigehara's +17.2° (same-table human): two independent skull studies put the marmoset's margin plane about 16° to 17° more lateral than the human's. The same file has **no** *Homo sapiens*, *Macaca*, *Mus*, *Rattus* or *Mustela* row. The 55° lead is therefore contradicted by a dataset that carries Heesy's values, which makes it [recalled, unverified, and probably wrong]; it stays out of every number.
- **Shigehara 1996** was not a lead on this page; it supplies the rows above: callitrichids "even larger" than 50° (English summary, p. 178), here 50.0° pooled for the marmoset.

### 7. Sources for this section

- **Shigehara N (1996).** Metrical study of the direction of the orbits in primates. *Primate Research* 12(2):165-178. doi:10.2354/psj.12.165. **Full text** (a scanned PDF, 14 pages, Japanese with an English summary; read as page images, the table from zoomed crops; Table 1, pp. 166 to 169 and 175 to 176). 222 primate skulls of 38 species and 51 specimens of 18 other mammal species (the prosimians partly from published photographs; the rows used here are measured on specimens); specimens from the Japan Monkey Centre, Dokkyo Medical University, Shinshu University (the human skulls), Kyoto University.
- **Denion E, Hitier M, Guyader V, Dugué AE, Mouriaux F (2015).** Unique human orbital morphology compared with that of apes. *Sci Rep* 5:11528. doi:10.1038/srep11528, PMC4480145. **Full text**: Cartmill's definition, Table 3 (Heesy's 79.3° with n = 2, their own human CA).
- **Kopania EEK, Clark NL (2025).** Mammalian retinal specializations for high acuity vision evolve in response to both foraging strategies and morphological constraints. *Evol Lett*. doi:10.1093/evlett/qrae072, PMC11968189. **Full text** (methods; Supplementary Table S1 not reached).
- **Pilatti P, Astúa D (2017).** Orbit orientation in didelphid marsupials. *Curr Zool*, PMC5804188. **Full text** (the definition only).
- **Ng BS et al. (2010)**, *J Neurosci* 30:6713, PMC6632579: **NCBI record, title and abstract only**; a pigeon paper (above).
- **Strait DS, Ross CF (1999).** Kinematic data on primate head and neck posture. *Am J Phys Anthropol* 108:205-222. **Abstract only**, through a fetch tool's summary.
- **Heesy CP (2004)**, *Anat Rec A* 281:1104, doi:10.1002/ar.a.20116: **citation only** (the human row through Denion; the marmoset row by a search summary of another paper's table). **Ross CF (1995)**, *J Hum Evol* 29:201, **not read**.

## 8. Second reading (2026-11-24)

An independent reader re-opened the sources of the headline rows. **Confirmed:** Ablordeppey 2024 IOVS controls (Rc 3.56 ± 0.05, ACD
1.74 ± 0.11, lens 1.93 ± 0.10, vitreous 6.58 ± 0.26, 17 controls, 10 M and 7 F; L = 10.25 is the sum of the means); Lin 2023 Table 1
(per-animal SD 0.047 recomputed); Korbmacher Table 1; Coletta's fit and its axial-length definition; Nummela's "13 mm", verbatim;
Azieva and Troilo's abstracts. **Corrected:** Noro's mean age (row 3). **Cannot be checked from the text:** Noro's figure value.
**Not read:** Franco 2000 (a scanned PDF).

## Reconciliation with the human page (2026-11-24, later)

The core's `docs/eye-population.md` and its `EyePopulation` (`eye_population.hpp`) moved the entry to the eye's rest center
`B` (12.5 mm behind the apex for the human, 1.06 `R`), `R` 11.8, the vertical-to-horizontal ratio 0.82 ± 0.10 (README, *Reconciled with the human
page*). **This section supersedes the entry above for the fields that depend on them** (`pupil_distance`, `cornea_offset`,
`vertical_to_horizontal_ratio`, the stand-in widths); the measured millimetres and the derivation's measured parts stand. What is below loads
with `EyePopulation::from_json` (every field a number), `D` = 1.06 `R` **[assumed: no species' center is measured]**.

```json
{
  "name": "common-marmoset",
  "description": "An adult common marmoset eye (docs/eye-populations/common-marmoset.md). Measured: the globe, the cornea, the entrance pupil. Stand-ins (the human's): B's depth, the iris, alpha, the vertical-to-horizontal ratio, the widths. The eyes' distance (13 mm) is from one remark and doubtful.",
  "radius": {"mean_mm": 5.125, "sd_rel": 0.03},
  "pupil_distance": {"mean": 0.77, "sd": 0.11},
  "cornea_offset": {"mean": 0.365, "sd": 0.1},
  "cornea_radius": {"mean": 0.695, "sd": 0.023},
  "iris_radius": {"mean": 0.5, "sd": 0.0},
  "alpha_deg": {"h": 5.0, "v": 0.0, "sd": 2.0},
  "kappa_deg": {"h": 5.0, "v": 0.0, "sd": 2.0},
  "vertical_to_horizontal_ratio": {"mean": 0.82, "sd": 0.1},
  "eye_distance": {"mean": 2.54, "sd": 0.145}
}
```

Measured here: `radius` (B), `cornea_radius` (B), the `e` inside `pupil_distance` (C; with the other reading of the anterior chamber, `a` = 2.05, `e` is 1.79 mm and `pupil_distance` 0.71). **Stand-ins (D), the human's:** `B`'s depth (1.06 `R`), the two widths, `iris_radius`, `alpha_deg`, `vertical_to_horizontal_ratio`. `kappa_deg` (the pupil's axis against the line of sight) is not measured: its stand-in is `alpha_deg`'s, the pupil on the axis. **Doubtful:** `eye_distance` 13 mm, one passing remark with no n (2.54 `R`: the eyes would nearly touch).

## Pupil size: minimum and maximum

**Status:** 2026-11-24, draft (the pupil-size round: `pupil_min`, `pupil_max`, README, *The pupil's range*). Every number below was seen in a text
read in this session (the "Read" column says how: full text, abstract only), except those marked **[recalled, unverified]**, which are in no mean. This
section extends row 21 and section 5 of this page ("Pupil, dilated", "Pupil shape", "Size in light and dark"), which stand as written. `R` = 5.125 mm,
`sd_rel` 0.03.

**In short.**
- **No text read gives a marmoset pupil in millimetres in bright light or in darkness.** The video-tracking papers read (head-fixed or free: Mitchell,
  Nummela, Jendritza, Singh and others, below) give the pupil only in words, in arbitrary units, as a z-score or as a percent of the mean, and two say
  the marmoset pupil is large for the orbit (its edges are occluded in dim light).
- **`pupil_max` is pharmacological, and measured:** a dilated pupil of **3.82 mm** (as an instrument sees it) at the age of the page's `R` (7 months),
  from one laboratory's wavefront study (Coletta et al. 2010, 23 animals, 1% cyclopentolate, awake), **3.0 mm at 18 days and 4.06 mm at 452 days**
  by the same fit. It is probably **below** the physiological maximum in darkness, which is **[open]**.
- **`pupil_min` is [open].** The entry's number is a **stand-in, D: the rhesus macaque's fraction of `R`** (the nearest relative with a sourced minimum, and
  that one is itself derived and weak: see the rhesus page). Nothing marmoset constrains it, except one abstract of juvenile pupils of 2.26 to 2.76 mm
  whose light is not stated.
- Every instrument source sees the **entrance pupil** (through the cornea); the entry holds the **real** pupil, `P_real = P_measured / M`, with this
  page's own `M` = 1.140 (README). Shape: no text describes it; a circle is taken.

### The numbers

How read: **full text** (the paper's own words and tables, checked in the downloaded text), **abstract only**. SD, not SEM, unless said. "Light" is what
the paper states; none states the lux or luminance in which the aberrometer measured.

| Parameter | Mean ± SD | n | Method and light | Source | Read | Rel. |
|---|---|---|---|---|---|---|
| **Maximum, pharmacological**: the dilated pupil's diameter at 220 d (the age of this page's `R`), as the instrument sees it (the entrance pupil) | **3.82 mm** (**calc**: the paper's fit, 0.331 ln(220) + 2.035). The paper gives **no SD** of the pupil between animals; **0.21 mm is my estimate** (see the derivation) | **23 animals, 46 eyes, 96 sessions**, 18 to 452 d; the fit's own sample (all eyes or the untreated) is not stated; 21 of the 23 were in emmetropization or accommodation studies (diffusers or lenses on one or both eyes), 2 untreated normals; sex and strain not stated; reared at the New England College of Optometry | infrared Hartmann-Shack aberrometer (COAS, AMO), **awake**, the eye watched on video; **2 drops of 1 % cyclopentolate 5 min apart, measurement from 30 min after the second drop**; the room light is not stated; the quantity is "the **minimum** pupil diameter in the selected COAS images", i.e. the smallest of about 5 images per session, chosen for a circular margin "unobstructed by the eyelid" | Coletta et al. 2010, Results (fit: y = 0.331 Ln(x) + 2.035, R² = 0.687, x in days, y in mm) | full text | C |
| the same, youngest and oldest, as printed | "about **3 mm** in the youngest animals to about **3.8 mm** in the oldest animals" (the fit: 2.99 mm at 18 d, **4.06 mm at 452 d**: the text's 3.8 is below its own fit at the oldest age; the fit's 3.82 is at 220 d) | 23 | as above | Coletta et al. 2010, Results | full text | C |
| the same, as the authors used it | a **3 mm** pupil up to 42 d, **3.5 mm** at 69 to 122 d, **4 mm** "at ages near 320 days" (the last from **two eyes**): "the approximate dilated pupil diameter for those age ranges" | | as above | Coletta et al. 2010, Fig. 4c text | full text | C |
| **Stability of the dilated pupil** (not hippus) | relative SD of the diameter across the ~5 images of one eye in one session: mean **2.27 %**, range 0.68 to 7.67 % (78 sessions) | 78 sessions | as above, images within about 5 min | Coletta et al. 2010, Methods | full text | C |
| **Juvenile pupil, state not stated** | "pupil diameters ranged from **2.26 to 2.76 mm**" during treatment; the contact-lens zones were designed for an "average pupil of **2.80 mm**" | 10 animals; juveniles: "from 10 to 12 weeks" (the abstract's words) | multizone contact lens on the right eye; **how and in what light the pupil was measured is not in the abstract**; cycloplegic or natural: **unknown** | Benavente-Pérez et al. 2012 *IOVS* (authors recalled; title: *The effect of simultaneous negative and positive defocus...*), PMID 22918633 | **abstract only** (full text: a bot check blocked it) | D (not usable as a size in light or dark) |
| a second paper of the same group: "pupil diameter (PD)" measured in 30 juvenile marmosets | **no value in the abstract** | 30 | as above | Benavente-Pérez, Nour, Troilo 2014 *IOVS* 55:6765-6773, PMC4209715 | **abstract only** | |
| **Minimum, bright light** | **[open]**. In words only: a bright display is used "to constrict the marmoset pupil": a background of 90 cd/m² (Mitchell et al. 2014, 2015; the monitor's black is 4.6 cd/m²) and 115 cd/m² (Nummela et al. 2017: "this level of brightness shrinks the marmoset pupil diameter"); no diameter | | video, head-fixed | Mitchell, Reynolds, Miller 2014; Mitchell, Priebe, Miller 2015; Nummela et al. 2017 | full text (each) | D |
| **Maximum, darkness, physiological** | **[open]**. In words only: "the marmoset pupil is large relative to the orbits of the eyes, and its edges can be easily occluded under the orbits in dim lighting" (a black background is avoided for that reason); "the marmoset pupil can be so large that it becomes occluded at the edges" | | | Mitchell, Priebe, Miller 2015; Mitchell, Reynolds, Miller 2014 | full text | D |
| **Range in a dim-room tracker** | **[open]** in mm. The tracker papers give: a ViewPoint (Arrington) pupil "in arbitrary units that were normalized with respect to the width of the window that displayed the video image", median 0.1026 ± 0.0054 (the paper's data are "mean ± SEM") of that width; EyeLink pupil as a z-score (a foraging study), as a "% of the mean size" (running: "∼8% larger"), as a normalized area from DeepLabCut (an auditory-cortex study), or only that it grew 10 to 15 min after ketamine | 7 animals (the first); the others not tallied | head-fixed or free; infrared | *Anim Cogn* 2018 (PMID 29488110); *eLife* 2023 (PMC10715725); *eLife* 2024 (PMC11575896); *Nat Commun* 2025 (PMC11926104); *Front Neurosci* 2022 (PMC9530575) | full text (each) | D |
| **5-HT1A miosis**: "both buspirone and 8-OH-DPAT significantly decrease pupil size in a dose-dependent manner" | **no size** in the abstract; an infrared eye-tracking camera | not in the abstract | | Kotani et al. 2017 *Behav Pharmacol* 28(4):313-317, PMID 27922541 | **abstract only** (paywalled, HTTP 402) | not used |
| **Pupil/iris ratio in conscious marmosets** ("measured on digital photographs", as the index of miosis in sarin) | **no value** in the abstract | | photographs | van Helden et al. 2004 *J Appl Toxicol*, PMID 14745848 | **abstract only** | not used |
| **Mydriatic regimes used in this species** | 1 to 2 drops of 1 % cyclopentolate ("cycloplegia and pupillary mydriasis", Ablordeppey et al. 2024); 1 % tropicamide + 2.5 % phenylephrine, twice, 5 min apart, 30 min before (Nummela et al. 2017); 1 % tropicamide (Korbmacher et al. 2017); 0.5 % phenylephrine + 0.5 % tropicamide (Noro et al. 2019); 1 % tropicamide + 0.5 % atropine for ERG (Korbmacher). **None reports the size reached** | | | as named | full text (each) | not used |
| Pupil **shape** and **both axes** | **No text read describes a slit or a non-round pupil, or gives a width and a height.** One selection rule: Coletta et al. kept images with a **circular** margin and "avoided using images with **elliptical pupil margins** that may have been taken during peripheral fixation" (an oblique view of a round pupil, as they say). A round marmoset pupil is **[recalled, unverified]** | | | Coletta et al. 2010, Methods | full text | D |
| **Hippus**, the spontaneous spread as a fraction | **[open]**; nothing for the marmoset. (The 2.27 % above is a dilated pupil's stability across images, not hippus.) | | | none | | D |
| Pupil **in relation to the eye** | **[open]**: nothing measured. Against this page's own numbers only: the dilated pupil 3.82 mm = **0.37 of `L`** (10.25); 3.82 mm over the stand-in limbal diameter 5.0 mm (`W`, row 16) = 0.76; the real pupil 3.35 mm = 0.67 of it (**calc**, not a measurement) | | | rows 1, 16 | | D |
| **Growth** | yes: the dilated pupil grows **3.0 mm (18 d) → 3.8 (about 7 months) → 4.06 (452 d, about 15 months)** by the fit, while the axial length goes 9.45 mm at 67 d to 10.25 at about 7 months (rows 1 and the page's 67-day parts: 1.52 + 2.10 + 5.83); beyond 452 d the fit is not valid | 23 | as above | Coletta et al. 2010 | full text | C |
| **Stand-in for the minimum: the rhesus macaque** | real **0.218 `R` ± 0.048** (apparent 0.252 ± 0.055; 2.48 mm of 9.85 mm, from a 1 s, 500 cd/m² flash on anesthetized 9-month-old animals' dark pupil 4.67 ± 0.71 mm, Lou et al. 2021, Table 4: **flash-limited, so probably above the true minimum**) | 8 rhesus | this repository's rhesus page, section *Pupil size: minimum and maximum* | `rhesus-macaque.md`; its primary: Lou et al. 2021 *Front Physiol* | **a sibling page, not the paper** | D |

### Derivation

**Shape.** No axes exist. The area-equivalent diameter `d_eq = sqrt(width × height)` is **taken equal to the measured diameter** (width = height): the source reports one
diameter of a circular margin, so `d_eq` is an equivalent of a circle assumed, **not** a measured one.

**Measured to real.** The aberrometer sees the pupil through the cornea (the entrance pupil, magnified). With this page's `a` = 1.74 mm and `Rc` = 3.56 mm,
`n` = 1.336: `n/a` = 0.7678, `(n-1)/Rc` = 0.0944, `e` = 1.485 mm (section 4), and `M = (n/a) / (n/a - (n-1)/Rc)` = 0.7678 / 0.6734 = **1.140**. With the other
reading of the chamber (`a` = 2.05, `e` = 1.794): `M` = 0.6517 / 0.5573 = **1.169**. `M` moves by 0.0918 per mm of `a`, so the ACD's SD (0.11 mm) is 0.010 in `M`, 0.9 %.

**The width of the pupil measurement (my estimate: the paper gives none).** The fit has R² = 0.687 and slope 0.331 mm per ln(day). If the 96 sessions' ln(ages)
were spread evenly from ln 18 to ln 452 (variance 0.866; the real ages are surely uneven, so this is approximate), the fit explains 0.331² × 0.866 = 0.0949 mm²,
the total variance is 0.0949 / 0.687 = 0.138, the residual 0.138 × (1 - 0.687) = 0.0432 mm²: **SD 0.21 mm, 0.054 of 3.82**. It is the scatter of sessions about the fit,
all ages together, with both eyes of an animal and treated animals included; the scatter between animals at one age is not given. A figure I could not read ("a mean pupil
diameter of the 12 eyes was 2.96 mm, s.d. 0.23 mm", from a search summary of an ARVO abstract on the marmoset's wavefront aberrations; page 403, **citation
only**, **[recalled, unverified]**, in no mean) is of the same size (0.078 of its mean).

**`pupil_max`** (pharmacological, 3.82 mm at 220 d):
- real: 3.82 / 1.140 = **3.35 mm**; over `R`: 3.35 / 5.125 = **0.654**.
- width: 0.654 × sqrt(0.054² + 0.029²) = 0.654 × 0.0613 = **0.040** (the pupil measurement's and `R`'s relative SD in quadrature, as the README says; this
  overstates the width if the pupil and `R` correlate, which they do with age).
- other readings: `a` = 2.05: 3.82 / 1.169 = 3.27 mm = **0.637** (0.017 below, inside the width). At 452 d (the oldest): 4.06 / 1.140 = 3.56 mm = **0.695**.
  Why 220 d: the page's `R` is the 7-month eye; a pupil from the same age keeps the fraction consistent. Older adults (15 months and more) are probably at 4 mm or more
  by the fit's trend: not measured.

**`pupil_min`** (a stand-in, D): the rhesus fraction **0.218 ± 0.048** of `R`, carried over with its width, named as a stand-in, not widened (the README's way of
carrying a number a species lacks). In this eye: 0.218 × 5.125 = **1.12 mm real, 1.27 mm as a camera sees it**. **The README's default is the human's** value, `pupil_min`
0.169 (2 mm, "from the literature the human page does not yet cite"), which would give 0.87 mm real; this round asks for the nearest relative's sourced number, so I use the
rhesus's (a sibling page's, derived from Lou et al.), and the choice is the caller's to reverse. **The two differ by 0.05 `R` (0.25 mm), less than the width.** What the marmoset's own data say of the minimum: **nothing sourced**; the juvenile
2.26 to 2.76 mm (abstract, state unknown) would be 0.39 to 0.47 `R` real (2.26 / 1.140 / 5.125 = 0.387; 2.76: 0.472) if they were natural pupils in room light,
and then the true minimum is at or below them; and the marmoset's pupil is "large relative to the orbits", so a fraction carried from a macaque may be **too small**.

**What the entry's two ends make:** the real range 1.12 to 3.35 mm (a ratio of 3.0 in diameter; the rhesus 7.26 / 2.14 = 3.4); both lie inside the page's stand-in iris
(`iris_radius` 0.50, a diameter of 1.00 `R`).

### The lines of the entry

```json
"pupil_min": {"mean": 0.218, "sd": 0.048},
"pupil_max": {"mean": 0.654, "sd": 0.040}
```

(diameters over `R` = 5.125 mm, **the real pupil's**; as the camera sees them, 1.27 and 3.82 mm = 0.249 and 0.745 `R`. The pupil finder's limits in pixels come from
the apparent diameters.)

**What these are, plainly:**
- `pupil_max` = **3.82 mm is pharmacological** (1 % cyclopentolate, which is not a strong mydriatic; whether it dilates the marmoset pupil fully is not shown) and an age-fit
  value of **one laboratory's** animals, **no SD in the paper**. It is probably **below** the physiological maximum in darkness: (i) Mitchell et al. say the pupil in dim
  light gets occluded at the orbit's edges, (ii) the quantity is the smallest of the session's images, (iii) images with the lid over the margin were excluded, which may drop
  the largest pupils (my inference). The physiological maximum is **[open]**; a pupil finder's upper limit made from 3.82 mm may cut a dark pupil; the only physical bound on this
  page is the limbus, **a stand-in** (5.0 mm).
- `pupil_min` = **a stand-in from the rhesus** (D), a flash-limited derived number from anesthetized juveniles, **not a marmoset measurement**. A search limit made from it is
  safely low (it can only widen the search); a drawn pupil at that size is not a sourced marmoset size.
- **No source read is a head-fixed or freely moving marmoset's pupil in mm.** That the marmoset pupil is large relative to the lid aperture is in the sources in words only.
- **Conflicts and doubts:** (1) Coletta's text ("about 3.8 mm in the oldest") against its own fit (4.06 mm at 452 d) and its "4-mm pupil near 320 days" (the fit gives 3.94): the
  fit and the 4 mm agree, the 3.8 is the lowest; this page's 3.82 is the fit at 220 d. (2) Benavente-Pérez's juvenile 2.26 to 2.76 mm against Coletta's fit at 70 to 150 days
  (3.4 to 3.7 mm): about 1 mm lower; the first's state is unknown (if it was natural and the second cyclopentolate-dilated, they do not conflict): **not decided**. No other conflict.
  (3) Every number is of the entrance pupil; the entry's conversion to the real pupil rests on `a` (two readings, 0.017 `R` apart).

### Searched and not usable

- **Full text read, no pupil size** (a text search for "pupil"): Mitchell et al. 2014 and 2015, Nummela et al. 2017 (words only, above); Jendritza et al. 2021 *eNeuro*
  (head-free, EyeLink 1000: no size); Singh et al. 2025 *PNAS* (head-mounted; pupil by a segmentation network: no size); the five tracker papers in the table;
  Ablordeppey et al. 2024 (*IOVS*: "cycloplegia and pupillary mydriasis", no size), Zhu et al. 2022, Benavente-Pérez et al. 2019, Ablordeppey et al. 2022 and 2024
  (*IJMS*), Noro et al. 2019, Korbmacher et al. 2017 (mydriatics named, no size). **Not searched for the pupil in this round:** Mohan et al. 2025 (read earlier for row 20;
  the fetch for this round was refused) and Pandey et al. 2020.
- **Abstract only, no size in it:** Kotani et al. 2017 (the pupil's measure by infrared camera; the baseline and the unit are in the paywalled text), van Helden et al. 2004
  (the pupil/iris ratio: the control values are in the paywalled text), Benavente-Pérez et al. 2014, Troilo et al. 2007 (accommodation), Sampaio et al. 2023 (*C. penicillata*,
  a different species: ocular dimensions, no pupil), Clarke et al. 1985 (anatomy of the pupil's motoneurons).
- **Leads for a reader with the papers:** (a) Benavente-Pérez et al. 2012 and 2014: how "PD" was measured and its values by age; (b) Kotani et al. 2017: the baseline size and
  unit; (c) van Helden et al. 2004: pupil/iris ratio of control marmosets (a pupil in relation to the eye, by photograph); (d) Coletta et al. 2010: the figure of the
  pupil against age, whose points would give the animals' spread.
- **Searched, nothing:** marmoset pupillary light reflex curves, dark-adapted pupils, hippus, pupil shape or slit, a pupil in mm with a lux or cd/m² in an adult (Europe PMC
  full-text and title/abstract queries on marmoset with pupil, pupillometry, mydriasis, miosis, pupillary light reflex; web searches).

### Sources for this section

- **Q1** Coletta NJ, Marcos S, Troilo D (2010). Ocular wavefront aberrations in the common marmoset *Callithrix jacchus*: effects of age and refractive error. *Vision Res*
  50(23):2515-2529. PMC4169274. **Full text** (read from the PMC page: Methods, Results, the Fig. 4c text; the figures not seen). The page's source 5.
- **Q2** Benavente-Pérez A, Nour A, Troilo D (2012; authors from memory, not from the text read). The effect of simultaneous negative and positive defocus on eye growth and
  development of refractive state in marmosets. *Invest Ophthalmol Vis Sci*, PMID 22918633, PMC3450918. **Abstract only**, read from NCBI's abstract record (the full-text page
  returned a bot check, which was not worked around).
- **Q3** Benavente-Pérez A, Nour A, Troilo D (2014). Axial eye growth and refractive error development can be modified by exposing the peripheral retina to relative myopic or
  hyperopic defocus. *Invest Ophthalmol Vis Sci* 55(10):6765-6773, PMC4209715. **Abstract only** (same).
- **Q4** Mitchell JF, Priebe NJ, Miller CT (2015). Motion dependence of smooth pursuit eye movements in the marmoset. *J Neurophysiol* 113:3954-3960, PMC4485767. **Full text**
  (the author's PDF, text extracted by a script): ISCAN ETL-200, "high background luminance to constrict the marmoset pupil", 90 cd/m². (A paper by Mitchell, Priebe and Miller:
  the names section 6, item 10 of this page did not find.)
- **Q5** Mitchell et al. 2014 (the page's source 8) and Nummela et al. 2017 (source 6): **full text** re-read for the pupil: the words quoted above.
- **Q6** Kotani M, Urushino N, Natsutani I, Ogi Y, Ikeda K (2017). Effects of the 5-HT1A receptor agonists buspirone and 8-OH-DPAT on pupil size in common marmosets. *Behav
  Pharmacol* 28(4):313-317, PMID 27922541. **Abstract only**.
- **Q7** van Helden HP, Trap HC, Kuijpers WC, Oostdijk JP, Benschop HP, Langenberg JP (2004). Low-level exposure of guinea pigs and marmosets to sarin vapour in air: lowest-observable-adverse-effect
  level (LOAEL) for miosis. *J Appl Toxicol* 2004, PMID 14745848. **Abstract only**.
- **Q8** Lou L, Arumugam B, Hung L-F, She Z, Beach KM, Smith EL III, Ostrin LA (2021), *Front Physiol* 12:711525, via this repository's `rhesus-macaque.md`: **not read here**; the rhesus numbers are the sibling page's.
- Marmoset tracker papers read, **full text**, pupil in no millimetres: Jendritza et al. 2021 *eNeuro* (PMC8143020); Singh et al. 2025 *PNAS* (PMC11831172); *Anim Cogn* 2018 (PMC5908821, PMID 29488110,
  authors not noted); the marmoset foraging study, *eLife* 2023 (PMC10715725); the running study, *eLife* 2024 (PMC11575896); the auditory-cortex study, *Nat Commun* 2025
  (PMC11926104); the ketamine free-viewing study, *Front Neurosci* 2022 (PMC9530575).

**Since this section:** the file `populations/species.json` is the source and has the limbus from the *Iris radius and the limbus* section, the pupil range (*Pupil size*), and a `stand_ins` list; read it, not the JSON above.
