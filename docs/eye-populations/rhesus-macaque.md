# Rhesus macaque (*Macaca mulatta*), adult

**Status:** 2026-11-24, draft. Follows the conventions, symbols, derivation formulas and reliability scale of
[README.md](README.md) exactly; the entry is in the schema of
PLUGINS-SPEC 8.5.4. Every number below was
**seen in a text that was read**, except those marked **[recalled, unverified]** or **[assumed]**; how each
source was read is in section 7. Only rhesus data are used: where a result exists only for the cynomolgus
macaque (*M. fascicularis*, a different species with a smaller eye), it is named as such and kept out.

> **Version 2 (2026-11-24, later).** In this page `R` means half the axial length `L/2` (9.85 mm), the pages' working scale, and every fraction below is over it. The entry in `populations/species.json` now has the globe's radius for its scale, **R = 9.03 mm** (the sclera's sphere about B through the limbus), `pupil_offset` −0.44 mm in place of the pupil's distance, and every fraction over that R: [README, Version 2](README.md#version-2-the-scale-is-the-globes-radius-2026-11-24-later). The JSON blocks on this page are earlier versions; the measured millimetres do not change.

## 1. In short

The rhesus eye is a smaller, relatively deeper-chambered human-like eye. Its **adult axial length is 19.7 mm**
(R = 9.85 mm), 0.82 of the human's. Millimetres, from the corneal apex unless said otherwise:

| | mm | Solid? |
|---|---|---|
| `L` axial length | 19.7 (two colonies: 19.46 and 19.9; animal SD 0.56 to 1.0) | **A** |
| `R` = L / 2 | 9.85, `sd_rel` 0.042 | A |
| `Rc` anterior corneal radius | 6.44 (SD 0.34; flat 6.59, steep 6.34) | B (n of the animals not stated) |
| `a` pupil plane's depth | 3.45 (SD 0.24) | B |
| `e` entrance pupil's depth | 2.98 (derived) | C |
| `D` center of rotation | **[assumed]** 11.08 = 1.125 R, the human's fraction: **not measured in any macaque** | D |
| `D - e` pupil distance | 8.10 (0.822 R) | D (rests on D) |
| `W` corneal (limbal) diameter, horizontal | **[open]**; stand-in 9.65 = the human fraction (iris radius 0.49 R) | D |
| `α` alpha | **[open]**; stand-in the human's 5° (optic axis temporal of the line of sight), 0° vertical | D |
| `IED` | 32.5 (pupillary distance of 4 animals in 2 papers; SD 1.7) | C |
| `ρ` | **[open]**; the human draft's 0.91, carried | D |

What does not fit the model, each in a sentence:
- **The human fraction for the eyes' distance is wrong by 60 %.** The macaque's eyes are 3.3 R apart where
  the human's are 5.25 R; carrying the human fraction would give 51.7 mm for a measured 31 to 34 mm. The entry
  therefore has its own.
- **The anterior chamber is deeper than a scaled Le Grand eye's by about 0.5 mm** (3.45 against 2.96 mm), and the
  lens is optically denser (equivalent index 1.447 at 4.8 years against Le Grand's 1.42): see section 5.
- **No center of rotation, no alpha, no corneal diameter and no pupil size in light or dark could be sourced
  for the rhesus**: `D`, `W`, `α` and `ρ` are stand-ins and say so.
- The adult eye is not a fixed size: the axial length keeps growing to about 12 years (section 3, row `L`),
  which is part of the animals' spread.


![The rhesus macaque eye model drawn to scale from its entry](../images/eye-populations/rhesus-macaque.svg)

*The rhesus macaque eye model to scale (`make_figures.py`, from `populations/species.json`): the right eye from above and the two eyes in the head. Orange: stand-ins, the human's numbers carried over. The lids and the iris's root are the renderer's human ones, scaled by R / 12.33, not this species'.*

## 2. The entry (draft)

*Superseded in part (2026-11-24, later): the fields that depend on the rest center `B` and the human's vertical-to-horizontal ratio are in the last section, **Reconciliation**; this entry is as first drafted, from the spec of that morning.*

```json
{
  "name": "rhesus_macaque",
  "description": "An adult rhesus macaque eye (Macaca mulatta): colony animals, mean age 12 to 16 years.",
  "radius":         {"mean_mm": 9.85, "sd_rel": 0.042},
  "pupil_distance": {"mean": 0.822, "sd": 0.087},
  "cornea_offset":  {"mean": 0.471, "sd": 0.094},
  "cornea_radius":  {"mean": 0.654, "sd": 0.044},
  "iris_radius":    {"mean": 0.49},
  "alpha_deg":      {"h": 5.0, "v": 0.0, "sd": 2.0},
  "kappa_deg":      {"h": 5.0, "v": 0.0, "sd": 2.0},
  "vertical_to_horizontal_ratio": {"mean": 0.91, "sd": 0.04},
  "eye_distance":   {"mean": 3.30, "sd": 0.18}
}
```

Which of these are measured (arithmetic in section 4):
- **Measured:** `radius` (A); `cornea_radius` (B); the `e` inside `pupil_distance` (C).
- **[assumed], the human's numbers carried over, not rhesus data:** the `D` inside `pupil_distance` and
  `cornea_offset` (1.125 R) and its width (0.083 R, the human draft's); `iris_radius` (0.49 R: **[open]**, see row `W`);
  `alpha_deg` (**[open]**); `vertical_to_horizontal_ratio` (**[open]**). `kappa_deg` (the pupil's axis against the line of sight) is not measured either: its stand-in is `alpha_deg`'s, the pupil on the axis.
- **Measured on four animals in two papers:** `eye_distance`: the width is the spread of those four, which is
  surely too narrow (the authors of one paper state "typically 25 to 35 mm", no data).
- The alpha sign is the human entry's: `h` positive = the optic axis temporal of the line of sight
  (README, "How lateral the eye looks: alpha").

## 3. The numbers

Ages: nonhuman primates reach sexual maturity at 4 to 5 years (Augusteyn et al. 2016, text) and the rhesus
"growth phase which lasts 5-6 years" is followed by "the adult phase (greater than 5-6 years)" (Koretz et al.
1987, abstract), so **adult = 5 years and older**. The cohorts below are mixed-age colonies (means of 12.6 to
16.4 years, ranges from 0.2 or 0.7 to 29 years): a few juveniles are in them, unseparated, and the lowest
axial length printed (17.48 mm) is about a one-year-old's (17.14 ± 0.35 mm, Qiao-Grider 2007).
The globe and the cornea do not stop at once: corneal dimensions stop at about 20 months (Augusteyn 2016,
text); corneal power reaches its asymptote at about 800 days (Qiao-Grider et al. 2007, text); the axial length
reaches 90 % of its 4-year value after about 800 days (Qiao-Grider 2007) and goes on growing slowly to about 12
years, then shortens after 20 (Fernandes et al. 2003, abstract), by 0.03 mm per year in free-ranging animals
(Fernandes et al. 2023), 0.053 mm per year (Lin et al. 2021b, abstract) or 1 mm in 24 years (Casanova et al.
2022). The adult spread below contains that. Sex: males have longer eyes by about 0.4 mm (Fernandes 2023:
+0.43 mm; Lin 2021: 20.1 against 19.7 mm).

"Per eye" means the paper's descriptive statistics may pool the two eyes of each animal; none says which. A
paper's SD is used as printed, and where a standard error would change a number the row says so. Strain:
Cayo Santiago animals descend from 409 founders imported from India (Fernandes 2023); the CNPRC animals' origin
and the Houston animals' are not stated in the text read.

Reliability letters are the README's. `n` is animals / eyes where both are known.

| Parameter | Symbol | Mean ± SD (mm or deg) | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|---|
| Axial length, free-ranging colony | `L` | **19.46 ± 0.56** (range 18.11 to 20.81). The abstract prints **19.49 ± 1.24** for the same variable: a conflict, unexplained (its IOP and pachymetry also differ from the table's) | up to 120 animals, both eyes; **n of the A-scan not stated** (see note 1) | A-scan ultrasound, Sonomed VuPad, ketamine and xylazine; apex to the retina (sum of the four echoes, see `a`) | Fernandes et al. 2023, Table 2 | full text | B |
| Axial length, captive colony (CNPRC) | `L` | **males 20.1 ± 1.0, females 19.7 ± 1.0** (P = 0.051) | **114 animals, 228 eyes**; ages 0.7 to 29 y, mean 16.4 ± 7.5 y (142 animals in all) | A-scan, Sonomed Pacscan Plus | Lin et al. 2021, Table 1 | full text | A |
| Axial length, same colony | `L` | **median 19.95** (IQR 19.51 to 20.49; range 17.48 to 22.36). A mean and SD are not printed | 142 animals (a 26.24 / 25.20 mm, −17 D animal was excluded as an outlier); 98 F, 46 M of 144; mean age 13.8 ± 7.1 y | A-scan, Sonomed Pacscan Plus | Casanova et al. 2022, Results | full text | A |
| Axial length, young adults | `L` | 18.67 (the schematic eye of the animals at 1745 days = 4.8 y); the LOESS curve is 18.58 at 4 y. At 1 y: 17.14 ± 0.35 | **N = 4** (schematic eye); 10 (longitudinal); n = 10 at 1 y | A-scan, 30 MHz focused transducer, anesthetized (ketamine, acepromazine), cycloplegia; **human ultrasound velocities used** | Qiao-Grider et al. 2007, Table 2, Table 1, Results | full text | B |
| Axial length, derived | `L` | birth 13.2 (SD 0.4) + a rise "by 6 mm" at the asymptote near 5 y = about 19.2 | 237 animals, birth to 5 y | A-scan; **abstract only**: the sum is mine | Bradley et al. 1999 | abstract only | C |
| Globe's outer radius, dissected | none (`R` of the sclera, not `L / 2`) | **9.3 ± 0.5** (an outer diameter of 18.6) | 4 eyes: 1 *M. radiata* + 3 *M. mulatta*, **juvenile**; saline-injected to hold the shape, in the orbit | stereotaxic pointer on the dissected orbit; **not used for `L`** | Miller and Robins 1987, Table I | full text | B |
| Globe's other diameters | | **vertical / horizontal = 0.98** (an oblate globe, all three primates: P < 0.001); the horizontal and antero-posterior maxima "very similar" in the three species; the values themselves are in a table not read | 112 rhesus eyes, 9 to 210 months, both sexes (the vertical differs by sex, P = 0.033; the horizontal and antero-posterior do not) | excised globes, digital calipers, within 2 h of death (no shrinkage correction said); logistic fit to the asymptote: at 4 to 5 y the dimensions are still "0.5 mm below the asymptotic maxima" | Augusteyn et al. 2016, text | **text read; the Table (an image) not read** | B (ratio), [open] (mm) |
| Anterior corneal radius, mean of the meridians | `Rc` | **6.44 ± 0.34** from the mean keratometry KM 52.41 ± 2.74 D (range 47.12 to 63.75 D). Flat K1 51.21 ± 2.76 D = 6.59 mm; steep K2 53.21 ± 2.46 D = 6.34 mm (an astigmatism of 2.0 D); the mean of the two radii is 6.47 | **not stated**: A-scan and refraction only from animals older than 7 y (Methods) or 3 and 7 y (Limitations: the two statements differ); both eyes | Topcon KR-7000S autorefractor-keratometer, after dilation. The index is not stated: **r = 337.5 / D, index 1.3375 assumed** (a 1.336 gives 6.41); the SD is the D-SD scaled | Fernandes et al. 2023, Table 2 | full text | B |
| Anterior corneal radius, young adults | `Rc` | 6.29 (4.8 y, N = 4). Corneal power "an asymptote of about +53.75 D at about 800 days" = 6.28 | 4; 10 | hand-held keratometer (Alcon) and / or EyeSys videotopographer; the cornea one spherical surface, image index 1.3375 | Qiao-Grider et al. 2007, Table 2, Results | full text | B |
| Anterior corneal radius, derived | `Rc` | corneal power 58 D at birth, "declined by 7 D" to the asymptote near 5 y: about 51 D = 6.6 mm with 1.3375 (mine) | 237 | keratometry; **abstract only** | Bradley et al. 1999 | abstract only | C |
| Corneal thickness, central | | **483 ± 39 µm** (ultrasound pachymetry; the Table: 484 ± 39) and 463 ± 33 µm (specular microscopy), P < 0.001 between the methods | 143 to 144 animals; 0.2 to 29.4 y | DGH Pachette 4; Topcon SP-2000P | Casanova et al. 2022, Abstract, Table 1 | full text | A |
| Corneal thickness, central | | **473.06 ± 32.16 µm** (the abstract: 474.43 ± 32.21); falls 1.20 µm per year | 120 animals, 0 to 29 y | Pachmate 2 ultrasonic pachymeter | Fernandes et al. 2023, Table 2 | full text | A |
| Corneal diameter, horizontal and vertical (white to white) | `W` | **[open]**: the values are in Augusteyn's Table, an image I could not fetch. In the text: they stop growing at about 20 months; horizontal and vertical differ in all three primates (P < 0.0001; the vertical / horizontal ratio, 0.93 to 0.95, is stated for the cynomolgus eyes checked before enucleation); no sex difference (horizontal P = 0.87, vertical P = 0.93); the rhesus corneas are "over 10 % larger than what might be expected from the allometric relationship" of baboon, cynomolgus and human | 112 rhesus eyes | excised globes, calipers, within 2 h | Augusteyn et al. 2016, text | **text read; Table not read** | D (stand-in) |
| Anterior chamber depth, **from the corneal apex** (so it includes the cornea) | `a` | **3.45 ± 0.24** (range 2.59 to 4.06); falls 0.01 mm per year of age | as `L` | A-scan; the four values sum to the axial length: 3.45 + 3.31 + 12.71 = 19.47 against 19.46, so the cornea is inside the anterior chamber's depth (my reading, not stated) | Fernandes et al. 2023, Table 2 | full text | B (C for "includes the cornea") |
| Anterior chamber depth, same definition | `a` | **3.40** (4.8 y, N = 4: 3.40 + 3.35 + 11.93 = 18.68); 3.06 ± 0.13 at 1 y (n = 10); 2.58 ± 0.28 at 3 weeks (n = 204) | 4; 10; 204 | A-scan, cycloplegia | Qiao-Grider et al. 2007, Tables 1 and 2 | full text | B |
| Lens thickness | | **3.31 ± 0.25** (range 2.81 to 4.05). Against it: **4.2 ± 0.2 (M), 4.3 ± 0.5 (F)**, a difference of 0.9 to 1.0 mm that nothing in the text explains | as `L`; 114 animals | A-scan (Sonomed VuPad; Pacscan Plus) | Fernandes 2023, Table 2; Lin 2021, Table 1 | full text | B (conflict kept, neither used in the entry) |
| Lens thickness | | 3.35 (4.8 y, N = 4); 3.59 ± 0.09 at 1 y; the curve "0.15 mm thinner" at 1500 days than at 21 days (not significant, P = 0.11). Isolated lenses (ex vivo, so accommodated): 3.6 to 3.8 mm in the oldest animals of the three primates; maximum lens diameter about 9.2 mm for rhesus | 4; 10; ex vivo mixed | A-scan; shadowphotogrammetry | Qiao-Grider 2007; Augusteyn 2016, text | full text | B |
| Lens radii and equivalent index | | anterior **8.43**, posterior **−5.87**, equivalent index **1.4470** (4.8 y, N = 4); the longitudinal curve at 1500 days: 8.96 and 6.50. At 21 days: 5.19 / −4.24 / 1.4742 | 4; 10 | video phakometry (Purkinje images I, III, IV), paraxial ray tracing; the posterior radius and the index from an iterative fit | Qiao-Grider 2007, Table 2, Results | full text | B |
| Aqueous's and cornea's refractive indices | | **not measured**: 1.336 for the aqueous and 1.3375 as the cornea's image index are **assumed** in every source | | | Qiao-Grider 2007, Methods | full text | D |
| Center of rotation | `D` | **none**: no study measured the macaque's center of rotation. Miller and Robins took a sphere "that rotated about its center" (a model assumption, not a result); their SQUINT model predicts a globe translation "when the muscles are innervated" of 0.27 mm nasally and 0.19 mm inferiorly (the human: 0.41 mm nasally and 0.43 mm posteriorly): a model, not a measurement | | | Miller and Robins 1987, text | full text | D ([assumed] 1.125 R = 11.08) |
| Two centers; vertical-to-horizontal reach | `ρ` | **none found**. The only vertical-to-horizontal number is the globe's shape, 0.98 (above), which is a shape, not a reach | | | | | D |
| Angle alpha: the fovea against the optic axis | `α` | **none found.** The landmark that was measured: fovea center to the optic nerve's center **4110.8 ± 287.0 µm** (right eye 4068.0 ± 287.9, left 4153.1 ± 282.4); fovea center to the nerve's edge 3441.8 ± 281.2 µm; the foveal level is 595.6 ± 218.0 µm up the nerve height of 1810.4 ± 143.7 µm (32.9 %) | **78 animals, 155 eyes** | "Fundus measurements" (Table 2's title: fundus photographs, OCT); the scale of the images not stated | Lin et al. 2021, Table 2 | full text | D (stand-in) |
| Interocular (pupillary) distance | `IED` | **31 mm** for both animals; **"approximately 34 mm"** for two others, one normal and one a male with a vergence impairment (the distances "were not the same for the two animals"). Pooled: **32.5 ± 1.7** (the SD treats each paper's value as the same for both of its animals, so it is a guess at the spread). A statement, no data: "typically 25 to 35 mm" | 2 + 2 animals: the first two adult males, 7 y, 9.2 kg and 9 y, 9.5 kg; the second two's ages and weights not stated | pupillary distance (the way it was measured is not stated); not the eyeballs' centers | Caziot et al. 2025 (Methods: study participant details); Walton et al. 2019 (Results, Methods) | full text | C |
| Pupil diameter, light, dark, infrared | | **none found** for the natural pupil. After phenylephrine, the maximum dilated pupil: **8.39 ± 0.23 mm** at 15 minutes (SD or standard error not stated in the abstract) | 10 normal animals | videographic pupillography; **abstract only** | Ostrin and Glasser 2004 | abstract only | C (dilated) |
| Primary (resting) direction of the optic axis in the head | | **[open]**: see section 5. Two things exist, neither an azimuth or elevation I read: the rhesus's eye positions have been measured in three dimensions and lie in Listing's plane, whose pitch angle changes with the head's pitch (Haslwanter et al. 1992, abstract; Hess and Angelaki 2003, abstract); the orbits' axes of Old World monkeys are "between 40° and 50°" (Shigehara 1996, abstract; the angle is not defined there) | | | | abstract only | D |
| Palpebral fissure, length and height | | **none found** | | | | | |
| Body weight (for the eyes' distance) | | males 9.84 ± 3.20 kg, females 5.97 ± 2.72 kg (all 8.33 ± 3.56) | 120 | scale | Fernandes 2023, Table 1 | full text | |

Notes. **1.** The Methods say the A-scan and the autorefraction were not performed under 7 years; the Limitations
say axial length was not assessed under 3 years and refraction not under 7: the two statements differ and the
number of animals measured is in Figure 1, which was not seen. **2.** The lens-thickness conflict between the
Cayo Santiago A-scan and the CNPRC one is unexplained in the texts read; possible causes (the lens's
accommodative state, the device's assumed ultrasound velocities) were not tested. The entry has no lens field
and uses neither.

## 4. Derivation

All as the README's formulas; `n` = 1.336.

**Axial length and radius.** Two colonies, whose means are not from the same animals: Cayo Santiago 19.46 mm
(Fernandes 2023), and the CNPRC 19.9 mm (Lin 2021: the mean of the sexes 20.1 and 19.7, **assuming** equal
numbers, which the paper does not say, so the colony mean lies between 19.7 and 20.1; Casanova 2022's median,
19.95, agrees and is the same colony, so it is not counted twice). Equal weight per colony, because the A-scan n
of the first is not stated:

`L = (19.46 + 19.9) / 2 = 19.68`, taken as **19.7 mm**; `R = 19.7 / 2 = 9.85 mm`.

Width: the animals' SD in each study is 0.56 (Fernandes's table), 1.0 (Lin) and 0.73 (Casanova's IQR / 1.349,
**assuming a normal distribution**); their root mean square is 0.785. The difference between the colonies adds
0.22 (half of 19.9 − 19.46) in quadrature: `sqrt(0.785² + 0.22²) = 0.815 mm`, so **`sd_rel` = 0.815 / 19.7 =
0.042`** (the human draft's is 0.05). With Fernandes's abstract SD 1.24 in place of its table's 0.56 the root
mean square is 0.99 and `sd_rel` 0.051. The numbers differ by a millimetre in the mean between sexes and by
more than that in age: the width is the spread of a mixed colony population, not of one age and sex.

**Corneal radius.** `Rc = 337.5 / 52.41 = 6.44 mm` (Fernandes's KM, index 1.3375 assumed); the SD 2.74 D is
5.2 % of the mean, so 0.337 mm. Fernandes's value carries the weight of its n (not stated; the largest sample here); the
4-animal 4.8-year value, 6.29 mm, differs by 0.15 mm (2 %), within the spread, and with n = 4 gets no weight
in the entry. The fraction: `cornea_radius = 6.44 / 9.85 = 0.654 R`; its width is the relative SDs of `Rc`
(0.052) and of `R` (0.042) in quadrature, 0.067, times 0.654 = **0.044 R** (this overstates the width of a
fraction whose part and radius correlate: said once, as the README says).

**Pupil plane and entrance pupil.** `a` = the A-scan depth to the front of the lens, with the cornea inside it
(the four-echo sum): **3.45 mm**, the pupil at the lens's front as in Le Grand's eye (the iris lies on the
lens: not measured in the rhesus). `e = 1 / (n / a − (n − 1) / Rc) = 1 / (1.336 / 3.45 − 0.336 / 6.44) =
1 / (0.38725 − 0.05217) = 2.984 mm` (Le Grand's numbers give 3.048). Its width, by partial derivatives:
`de/da = e² n / a² = 1.000`; `de/dRc = −e² (n − 1) / Rc² = −0.072`; `σe = sqrt(0.24² + (0.072 × 0.337)²) =
0.241 mm = 0.0245 R`. With the 4.8-year numbers (3.40 and 6.29) `e` = 2.945: the two sources agree to 0.04 mm.

**Center of rotation [assumed].** None was measured, so `D = 1.125 R = 1.125 × 9.85 = 11.08 mm`, the human's
fraction, with the human draft's width 0.083 R. Then
- `cornea_offset = D − Rc = 11.08 − 6.44 = 4.64 mm = 0.471 R`; width `sqrt(0.083² + 0.044²) = 0.094 R`;
- `pupil_distance = D − e = 11.08 − 2.98 = 8.10 mm = 0.822 R`; width `sqrt(0.083² + 0.0245²) = 0.087 R`.

The numbers that rest on a measurement are `Rc`, `R` and `e`; the rest of the two entries is the human's
fraction of `R`, and a measured center of rotation would move it (a center 1 mm farther back is 0.10 R).

**Corneal diameter [open].** `iris_radius` is the human fraction, **0.49 R = 4.83 mm** (`W` = 9.65 mm), **not a
rhesus measurement**. Two things say it is likely a little small: the rhesus corneas are "over 10 % larger
than" the allometric expectation (Augusteyn 2016), and one cynomolgus study (a smaller eye, a different
species; **abstract-level citation only, from a search summary**, a 1981 study, 8 animals) is quoted at a
horizontal diameter of 9.79 ± 0.47 mm. Neither is a rhesus number. A rhesus measurement is the one thing the
entry needs most from a reader with access to Augusteyn's Table (section 6).

**Alpha [open].** No rhesus measurement: the human's `h` 5°, `v` 0°, SD 2° is carried over, with the sign
convention of the human entry (positive = the optic axis temporal of the line of sight). Nothing in the rhesus
data supports it or contradicts it; the one retinal number (fovea to disc 4.11 mm) cannot give an angle against
the optic axis without the optic axis's position on the retina.

**Eyes' distance.** `eye_distance = 32.5 / 9.85 = 3.30 R`; width `1.73 / 9.85 = 0.176 R`. The measured value is
the **pupillary** distance. The eyeballs' center distance differs from it by `2 × 8.1 mm × sin δ` if each optic
axis diverges by δ from the straight-ahead direction: 1.4 mm at 5° each, 0 if parallel; δ is [open] (section 5).
The human fraction 5.25 R would give 51.7 mm, 19 mm too far.

**Vertical-to-horizontal ratio [open].** `ρ` = 0.91, 0.04, the human draft's, carried.

## 5. Known, noted only (out of scope for the first plugin)

- **Pupil shape and orientation.** Round in light and dark: **[recalled, unverified]**; no text read says
  otherwise or shows a slit's axis. Pupil diameter in light, dark or infrared: not found for the awake or
  anesthetized rhesus. The one number is the maximum after phenylephrine, 8.39 ± 0.23 mm (Ostrin and Glasser
  2004, abstract), a drug-dilated pupil. The CNPRC paper (Lin et al. 2021) tested the pupillary light reflex
  but prints no pupil size in the text read.
- **Lid aperture.** The palpebral fissure's length and height in the rhesus: no source found.
- **Resting direction of the eye in the head: the row the PI asked for.** Per the README's current section,
  laterality is alpha, so this is a note, and the rhesus has a fovea. What exists, by the three kinds the
  coordinator named:
  (a) *the eye's resting or primary position*: three-dimensional eye positions of rhesus were measured with
  the head in different roll and pitch positions, and they lie in Listing's plane, whose pitch angle follows the
  head's pitch (Haslwanter et al. 1992, three rhesus, dual search coils; Hess and Angelaki 2003): **only the
  abstracts were read; the plane's orientation in degrees and its reference plane are not in them**, so no
  azimuth or elevation is sourced;
  (b) *the anatomical orbit axis*: "the orbital axes of Old World monkeys are between 40° and 50°" (Shigehara 1996,
  abstract; the angle's definition is not in the abstract); a table listing *M. mulatta* at 73.9° orbital
  convergence (attributed to Vakkur and Bishop 1963 and Ross 1995) was seen **only in a search engine's summary,
  not read: unverified, kept out**;
  (c) *where the eye points at a target*: none of the sources read gives it for the rhesus.
  Whether any figure is the optic axis or the line of sight: none read. The rhesus's eyes face forward, so a
  resting direction near straight ahead is the expectation, but it is **not sourced here: [open]**.
- **How the rhesus eye differs from a scaled Le Grand eye** (the renderer's, RENDERED-EYE-SPEC section 2), by
  the ratio `s = 19.7 / 24 = 0.821`:

  | | Le Grand in the renderer | × 0.821 | Rhesus, measured | |
  |---|---|---|---|---|
  | Anterior corneal radius | 7.8 | 6.40 | 6.44 (Fernandes), 6.29 (4.8 y) | agrees |
  | Anterior chamber, apex to lens front | 3.6 | 2.96 | **3.45**, 3.40 | **deeper by 0.5 mm (+17 %)**: the pupil plane is 0.350 R behind the apex, the human's 0.300 R |
  | Lens thickness | 4.0 | 3.28 | 3.31 (Fernandes), 3.35 (4.8 y) | agrees (Lin's 4.2 to 4.3 does not) |
  | Anterior lens radius | 10.2 | 8.37 | 8.43 | agrees |
  | Posterior lens radius | −6.0 | −4.92 | −5.87 | flatter by 19 % |
  | Lens refractive index (uniform equivalent) | 1.42 | | **1.447** at 4.8 y, 1.474 at 3 weeks | denser; the eye's power is 78.3 D against 60 D |
  | Cornea's central thickness | 0.55 | 0.45 | 0.47 to 0.48 | agrees |
  | Entrance pupil's depth | 3.05 | 2.50 | 2.98 | deeper (the chamber) |

  The posterior cornea's radius, the aqueous's index, the cornea's index and the lens's cortical index (the one
  the renderer uses for the Purkinje images, 1.386) are **not measured in the rhesus**.
- **Other.** Isolated rhesus lenses grow wider and thinner with age (Borja et al. 2010 and Augusteyn 2016);
  the rhesus's lens accommodates (6 to 8 D at 19 to 20 years, Augusteyn 2016, citing a source not read), so
  the pupil plane's depth in a living animal looking near is shallower than the cycloplegic 3.45 mm.

## 6. [open]

- **The center of rotation of the rhesus, a second center, a vertical-to-horizontal reach, the translation of
  the globe during a saccade: no measurement found.** Searched: scleral-coil, video-tracking, pulley and MRI
  papers. What exists is indirect: Miller and Robins 1987 (muscle sideslip and a model's globe translation);
  rectus-muscle pulleys in macaques (Demer, Oh and Poukens 2000; Narasimhan et al. 2007: found only in search
  summaries and **citation only**: no center of rotation in millimetres seen). **Needs:** a coil or video calibration of a
  rhesus, or an orbital MRI with the globe's center and its displacement over gaze.
- **The horizontal and vertical corneal diameters** (Augusteyn et al. 2016, Table: an image): **needs the
  numbers from that Table**; the full paper is open access.
- **Alpha (and kappa).** **Needs:** the fovea's position on the retina against the optic axis, which is alpha (OCT of the
  posterior pole with the pupil's axis; or a pupil camera and a fixation task; or a schematic-eye paper for the
  rhesus); kappa, against the pupil's axis, is not separately measured here and takes alpha's numbers. The macaque schematic eye of Lapuerta and Schein (1995, Vision Research, "a four-surface schematic
  eye of macaque monkey") exists, but it is of four *M. fascicularis*: not rhesus, and not read beyond a record.
- **The eyes' distance (center to center), its dependence on body weight, sex and age** (the four animals are
  adult males of 9 to 10 kg; the authors' "25 to 35 mm" is a range with no data and no citation), and how the
  pupillary distance was measured. A CT or MRI of the orbit's eyeball centers would settle it.
- **Pupil sizes in light, dark and under infrared.** **Needs:** a pupillometry paper in millimetres.
- **The palpebral fissure** and **the resting direction (azimuth, elevation, reference plane)**: section 5.
- **Which number of animals measured what.** Fernandes 2023's A-scan and keratometry (the Methods and
  Limitations differ on the age cut); Lin 2021's and Fernandes's SD, per eye or per animal; the abstract's SD of
  axial length (1.24) against the table's (0.56) in Fernandes 2023.
- **Lens thickness: 3.3 mm (Fernandes, Qiao-Grider) against 4.2 mm (Lin, CNPRC).** Not resolved; both are shown.
- **The A-scan's velocity.** Qiao-Grider used the human eye's ultrasound velocities; the others do not say.
  Rhesus values (aqueous, lens, vitreous) were not found, so the lengths carry that bias, probably about 1 %.
- **Strain.** An Indian-derived and a Chinese-derived rhesus were compared at birth (Qiao-Grider et al.
  2007b: **abstract-level, the purpose only; the result was not read**); the adults' strains are mostly not
  stated.
- **The first lead was wrong in its details:** "Qiao-Grider 2007, IOVS, *Normative ocular growth in rhesus
  monkeys*" is *Vision Research* 47:1424, "Normal ocular development in young rhesus monkeys (*Macaca
  mulatta*)", animals to 5 years (the adult data above are from other studies).

## 7. Sources

How read: **full text**, **abstract only**, **table or figure from a secondary source**, **citation only**.

1. Fernandes AG, Alexopoulos P, Burgos-Rodriguez A, Martinez MI, Ghassibi M, Leskov I, Brent LJN,
   Snyder-Mackler N, Danias J, Wollstein G, Higham JP, Melin AD (2023). Age-related differences in ocular
   features of a naturalistic free-ranging population of rhesus macaques. *Invest Ophthalmol Vis Sci*
   64(7):3. doi:10.1167/iovs.64.7.3, PMC10241312, PMID 37261386. **Full text** (methods, Table 1 to 3, Results).
2. Lin KH, Tran T, Kim S, Park S, Stout JT, Chen R, Rogers J, Yiu G, Thomasy S, Moshiri A (2021). Advanced
   retinal imaging and ocular parameters of the rhesus macaque eye. *Transl Vis Sci Technol* 10(6):7.
   doi:10.1167/tvst.10.6.7, PMC8107642, PMID 34111251. **Full text** (Table 1, Table 2).
3. Casanova MI, Young LJ, Park S, Kim S, Roszak K, Leonard BC, Blandino A, Motta MJ, Yiu G, Li JY, Moshiri A,
   Thomasy SM (2022). Normal corneal thickness and endothelial cell density in rhesus macaques (*Macaca
   mulatta*). *Transl Vis Sci Technol* 11(9):23. doi:10.1167/tvst.11.9.23, PMC9526363, PMID 36156731.
   **Full text.**
4. Lin KH, Tran T, Kim S, Park S, Chen J, Stout JT, Chen R, Rogers J, Yiu G, Thomasy S, Moshiri A (2021b).
   Age-related changes in the rhesus macaque eye. *Exp Eye Res* 212:108754. doi:10.1016/j.exer.2021.108754,
   PMID 34506802. **Abstract only** (the 52.8 µm per year of axial length).
5. Qiao-Grider Y, Hung LF, Kee CS, Ramamirtham R, Smith EL (2007). Normal ocular development in young rhesus
   monkeys (*Macaca mulatta*). *Vision Res* 47(11):1424-1444. doi:10.1016/j.visres.2007.01.025, PMC1995079,
   PMID 17416396. **Full text** (an author manuscript: Tables 1 and 2, Results, Methods).
6. Qiao-Grider Y, Hung LF, Kee CS, Ramamirtham R, Smith EL (2007b). A comparison of refractive development
   between two subspecies of infant rhesus monkeys (*Macaca mulatta*). *Vision Res* 47(12):1668-1681.
   doi:10.1016/j.visres.2007.03.002, PMC1950249, PMID 17442365. **Abstract only, and only its purpose**.
7. Bradley DV, Fernandes A, Lynn M, Tigges M, Boothe RG (1999). Emmetropization in the rhesus monkey
   (*Macaca mulatta*): birth to young adulthood. *Invest Ophthalmol Vis Sci* 40(1):214-229, PMID 9888446.
   **Abstract only.**
8. Fernandes A, Bradley DV, Tigges M, Tigges J, Herndon JG (2003). Ocular measurements throughout the adult
   life span of rhesus monkeys. *Invest Ophthalmol Vis Sci* 44(6):2373-2380. doi:10.1167/iovs.02-0944,
   PMID 12766033. **Abstract only** (the journal's full text could not be fetched; 111 monkeys, 5 to 31 years,
   with keratometry and A-scan: its tables would be the best adult numbers and are **[open]**).
9. Koretz JF, Neider MW, Kaufman PL, Bertasso AM, DeRousseau CJ, Bito LZ (1987). Slit-lamp studies of the
   rhesus monkey eye. I. Survey of the anterior segment. *Exp Eye Res* 44(2):307-318.
   doi:10.1016/S0014-4835(87)80014-3, PMID 3582515. **Abstract only** (144 monkeys; the growth phase lasts 5
   to 6 years).
10. Augusteyn RC, Maceo Heilman B, Ho A, Parel JM (2016). Nonhuman primate ocular biometry. *Invest
    Ophthalmol Vis Sci* 57(1):105-114. doi:10.1167/iovs.15-18169, PMC4727523, PMID 26780314. **Full text of the
    article's words; its Table (globe and cornea dimensions) is an image and was not read.**
11. Miller JM, Robins D (1987). Extraocular muscle sideslip and orbital geometry in monkeys. *Vision Res*
    27(3):381-392. DOI inferred from the publisher's page address, 10.1016/0042-6989(87)90087-3. **Full text** (a
    scanned PDF from the author's site, read through its OCR text layer; Table I and the Methods).
12. Ostrin LA, Glasser A (2004). The effects of phenylephrine on pupil diameter and accommodation in rhesus
    monkeys. *Invest Ophthalmol Vis Sci* 45(1):215-221. doi:10.1167/iovs.03-0704, PMC2913435, PMID 14691176.
    **Abstract only.**
13. Caziot B, Fathkhani S, Bremmer F (2025). Coding of egocentric distance in the macaque ventral intraparietal
    area. *iScience* 28(3):111993. doi:10.1016/j.isci.2025.111993, PMC11889739. **Full text** (the pupillary
    distance of 31 mm, the animals).
14. Walton MMG, Pallus A, Mustari M (2019). A rhesus monkey with a naturally occurring impairment of disparity
    vergence. I. Behavioral comparisons to vergence in a normal animal. *Invest Ophthalmol Vis Sci*
    60(5):1657-1669. doi:10.1167/iovs.18-26438, PMC6738515, PMID 30999321. **Full text** (the 34 mm and the
    25 to 35 mm).
15. Haslwanter T, Straumann D, Hess BJ, Henn V (1992). Static roll and pitch in the monkey: shift and rotation
    of Listing's plane. *Vision Res* 32(7):1341-1348. doi:10.1016/0042-6989(92)90226-9, PMID 1455706.
    **Abstract only.**
16. Hess BJ, Angelaki DE (2003). Gravity modulates Listing's plane orientation during both pursuit and
    saccades. *J Neurophysiol* 90(2):1340-1345. doi:10.1152/jn.00167.2003, PMID 12904513. **Abstract only**
    (the journal's full text could not be fetched).
17. Shigehara N (1996). Metrical study of the direction of the orbits in primates. *Primate Research*
    12(2):165-178. doi:10.2354/psj.12.165. **Abstract only** when this page was written; **full text read later the same day** (the scanned J-STAGE PDF; see the section *The orbit's orientation*).
18. Borja D, Manns F, Ho A, Ziebarth NM, Acosta AC, Arrieta-Quintera E, Augusteyn RC, Parel JM (2010).
    Refractive power and biometric properties of the nonhuman primate isolated crystalline lens. *Invest
    Ophthalmol Vis Sci* 51(4):2118-2125. doi:10.1167/iovs.09-3905, PMC2868391, PMID 20107174. **Abstract only**
    (no values in it).
19. Murphy AP, Leopold DA (2019). A parameterized digital 3D model of the Rhesus macaque face for investigating
    the visual processing of social cues. *J Neurosci Methods*, PMID 31229584. **Citation only**, from a
    search summary: a model that sets the eyeball's axial length to 20 mm, citing Augusteyn, Hughes 1977,
    Qiao-Grider 2007 and Vakkur 1967 (a modeller's choice, not a measurement; not read).
20. Lapuerta P, Schein SJ (1995). A four-surface schematic eye of macaque monkey obtained by an optical method.
    *Vision Res* 1995 (volume and pages **[recalled, unverified]**). **Citation only** (a database record: four
    *Macaca fascicularis*; excluded).
21. Cynomolgus macaque (*M. fascicularis*) biometry, **excluded as another species**: Kaufman's 1981 horizontal
    corneal diameter 9.79 ± 0.47 mm, n = 8 (a search summary of a university page, **citation only**); Choi et
    al. 2021, *Transl Vis Sci Technol* 10(13):14 (11 adult cynomolgus; its axial length 18.41 and anterior
    chamber 3.09 mm, **from a search summary, not read**); a 2023 IOVS growth-and-aging study of *M.
    fascicularis* (title only).
22. Rectus-muscle pulleys in macaques: Demer JL, Oh SY, Poukens V (2000), Evidence for active control of
    rectus extraocular muscle pulleys, *Invest Ophthalmol Vis Sci* (PMID 10798641); Narasimhan A et al. (2007),
    Horizontal rectus muscle anatomy in naturally and artificially strabismic monkeys, *Invest Ophthalmol Vis
    Sci* (PMC1975407). **Citation only**, from search summaries (the pulley paper's species mix is not
    checked); they contain no center of rotation in millimetres that I saw.

**Re-checked** (2026-11-24): every number in the table of section 3 was compared with the text fetched in this
session (the PMC and Europe PMC full texts of sources 1, 2, 3, 5, 10, 13, 14, the text layer of 11, the abstracts
of 4, 7, 8, 9, 12, 15, 16, 17, 18).

## Iris radius and the limbus

*Added 2026-11-24, from the iris-radius brief: the limbus's size as an anatomical number, whether it shows in life, and why it does or
does not. Nothing else on this page was edited. Three rows written earlier are **superseded by this section**: the `W` row and section 4's
"Corneal diameter [open]" (now measured: R1, R2 below), the "globe's other diameters" row whose values were "in a table not read" (R4),
and "palpebral fissure: none found" (R6). The `W` stand-in of the entries above, 0.49 `R` (4.83 mm) and 0.50 `R` (4.93 mm), **was too small by 0.77 to 0.86 mm of
radius** (14 to 15 %), as section 4 guessed; the line at the end of this section replaces it.*

**In short.** The limbus is a slightly horizontal oval, **11.38 mm across horizontally and 10.84 mm vertically** (excised globes,
calipers, 112 and 110 eyes), radius **5.69 mm = 0.578 `R`**; reliability **B**. **One conflict inside that paper is not resolved**: its
Figure 4C plots horizontal diameters near 10.5 mm, not 11.38 (R3; the floor the data allow is the vertical, 10.84 mm, 0.550 `R`). The
palpebral fissure is **16.87 ± 1.52 mm long** (adults, 21 animals, calipers under anaesthesia); its **height was not measured**
(9.3 to 11.5 mm derived, R9). **In life the limbus is partly visible**: about 2 mm of sclera shows at each corner, but the top and bottom
of the limbus are at or under the lids, and the sclera and conjunctiva next to the iris are **pigmented** (not white), so iris and
sclera differ little in brightness in visible light (7 to 14 of 100, the human's 36). **Infrared: [open]**, nothing measured was found.

### The numbers

Mean ± SD of animals unless said. "n" is eyes, animals or photographs as said. Reliability is the README's scale. "Read": how I read it.

| # | Parameter | Mean ± SD | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|---|
| R1 | Corneal (limbal) diameter, **horizontal**, white to white (`W`) | **11.38 ± 0.36 mm** (the ± is the table's SER, standard error of regression: the spread of the animals about the fitted age curve, an SD; the human row of the same table prints SD) | **112 eyes** (animals not stated); 9 to 210 months since conception, both sexes (no sex difference, P = 0.87) | excised globes, enucleated within 5 min of death, measured within 2 h with self-calibrating digital Vernier calipers (Mitutoyo), fresh, not fixed; the table is the average adult value (the cornea stops growing near 20 months, logistic fit with zero slope after) | Augusteyn et al. 2016, Table 1 (CH) and text | **full text; Table 1 read** (see the note below the table) | **B** (one study, ex vivo; **conflict R3**) |
| R2 | same, **vertical** (CV), and the ratio | **10.84 ± 0.35 mm**; CV/CH **0.95 ± 0.02** (marked P < 0.01 in the table) | 110 eyes; 109 for the ratio (no sex difference, P = 0.93) | as R1 | same, Table 1 | full text | **B** |
| R3 | **Conflict:** Figure 4C's plotted horizontal diameters, read from the image by me | **10.53** mm (SD of the dots 0.20; range 9.98 to 11.10) against Figure 4F's vertical **10.90** (SD 0.40; 9.98 to 11.76) and Table 1's 11.38 and 10.84 | the figure's dots | pixel position of the dots against the axes' ticks in the 689 × 350 px JPEG; the same reading of the cynomolgus panels gives 10.26 and 9.61 against the Table's 10.25 and 9.64, so the method agrees to about 0.05 mm where it can be checked | same, Figure 4 | full text; figure read | C (a reading of an image) |
| R4 | Globe, **outer** diameters, excised: horizontal, vertical, antero-posterior | GH **20.40 ± 0.61**, GV **20.09 ± 0.61**, GAP **20.30 ± 0.73** mm; GV/GH 0.98 ± 0.02 | 111, 110, 110 eyes | as R1 | same, Table 1 | full text | B |
| R5 | The same method, other species (not used in the entry) | cynomolgus CH **10.25 ± 0.44**, CV 9.64 ± 0.44 (n 510, 505); baboon 10.79 ± 0.36, 9.96 ± 0.39 (n 98); human 11.91 ± 0.65, 11.26 ± 0.64 (SD; n 503, 496). The text says the rhesus cornea is over 10 % larger than the allometric expectation from the other three, and that Kaufman et al. 1981 found similar CH by in vivo MRI in eight young cynomolgus (the number is not in this paper) | | as R1 | same, Table 1 and text | full text | B |
| R6 | **Palpebral fissure, length** (the landmarks are not described) | **adults 16.87 ± 1.52 mm**; all 30: 16.47 ± 1.49 (14.11 to 19.69, median 16.37); juveniles 15.55 ± 0.98. Table 3 prints 16.8 ± 1.5 and 15.5 ± 0.9. No left-right (P = 0.83) or sex difference (P = 0.52); correlates with age (r = 0.79) and weight (r = 0.85) | **30 captive-bred animals** (20 M, 10 F; both eyes, 60 eyes; the animal was the unit for the age and sex tests, **whether the printed SD is of animals or of eyes is not said**): **21 adults (5 to 11 y)**, 9 juveniles (3 to 5 y); 3.3 to 9.2 kg; Royan Primate Research Center, Tehran; strain not stated | stainless-steel digital caliper (±0.02 mm), under ketamine 10 to 15 mg/kg and midazolam 0.5 mg/kg, supine, eyes held horizontal to the examiner | Davari et al. 2026, Table 2, Table 3, Results 3.5 | **full text** | **B** (one study; anaesthetised) |
| R7 | Palpebral fissure, **height** | **not measured** by any source read | | | | | |
| R8 | Shape of the opening in photographs of adults: eye-outline width over height (WHR), and height over the iris's diameter in the same photograph | WHR **1.82 ± 0.29** (1.49 to 2.61); **height / iris 1.01 ± 0.14** (0.70 to 1.35; median 1.02, quartiles 0.90 and 1.12; 12 of 22 at or above 1). The human, same data: WHR 3.46 ± 0.82, height / iris 0.82 ± 0.17 | **22 photographs** of adults (one collector; sex mostly unrecorded) | uncalibrated internet photographs, frontal, no obvious expression, ImageJ PAT-GEOM, in pixels; my arithmetic on the authors' dataset (SD between photographs) | Perea-García et al. 2022, OSF `individual_measurements.csv` | **full text and dataset** | C |
| R9 | **Sclera size index** (SSI = exposed eyeball's width over the iris's diameter) and what it gives | SSI **1.38 ± 0.16** (1.07 to 1.65; human 2.09 ± 0.15). Sclera at each corner, if symmetric: (SSI − 1) / 2 × 11.38 = **2.1 mm** (0.4 to 3.7). Exposed eyeball: 1.38 × 11.38 = **15.7 mm**, against R6's 16.87 (1.2 mm more: the folds and caruncle at the corners). **Height, two routes that disagree:** R6 / WHR = 16.87 / 1.815 = **9.3 mm**; height / iris × `W` = 1.013 × 11.38 = **11.5 mm** (see the derivation) | as R8 | derived (the arithmetic is mine) | R6, R8, R1 | | C |
| R10 | **Brightness** of the iris and of the conjunctiva beside it, photographs of adults, HSV brightness 0 to 100 (SD between photographs) | iris **37.9 ± 16.4**, conjunctiva **31.1 ± 17.4**; brightest tissue minus darkest **14.3 ± 10.6**. Human, same data: 27.5 ± 13.2, **63.5 ± 16.4**, **35.95 ± 17.8**. Conjunctival brightness ranks **29th of 81** species (the human 3rd; the authors call the rhesus an intermediate value) | 22 photographs (human 20) | as R8 | Perea-García et al. 2022, dataset and Fig. 3 | full text and dataset | C |
| R11 | Same, a second dataset, **per animal** (the photographs of an animal averaged) | iris **23.4 ± 11.5**; conjunctiva (anterior peri-iridal tissue) **18.1 ± 9.0**; distal sclera **29.1 ± 9.5** (n = 17); iris minus conjunctiva **+5.3 ± 7.0** (iris brighter in 31 of 39; **within 10 units in 32 of 39**); brightest minus darkest 7.1 ± 5.5 | **39 adults** (26 F, 13 M), **70 photographs**, one provider (S. Kaburu), the colony not stated in the text read | uncalibrated photographs, ImageJ, HSV brightness; my arithmetic on the authors' dataset | Perea-García et al. 2024, OSF `macaques02-10-23_IVs.csv` | **full text and dataset** | C |
| R12 | Iris colour and rings, adults (photographs) | iris colour: brown 12, deep yellow 5, grey 2, yellow, pale yellow-green and orange 1 each (22); a **dark ring at the limbus in 20 of 22** (human 12 of 20); a dark **temporal wedge** in 11 of 22 (human 0 of 20). In the macaque species of the second paper (115 photographs of both eyes; the rhesus not separated) the **temporal** quadrant beside the iris is darker than the nasal | 22; 115 | as R8 | Perea-García 2022 (dataset); 2024 (text) | full text and dataset | C |
| R13 | The sclera in primates: pigmented or white | human sclera is the one without pigment; most other primates have dark exposed sclera (K&K abstract); many species have white in some part of it, and pigmentation varies between individuals within a species (a commentary). **No macaque-specific sentence in what was read** | | | Kobayashi and Kohshima 2001; Kano 2023 | **abstract only**; commentary full text | C |
| R14 | **Infrared**: iris and sclera contrast; a tracker paper that cannot find the iris edge | **[open]: no measurement for the rhesus.** What exists: the one rhesus optical-tracking comparison read says the method needs a clear view of the pupil, which is hard in animals with a prominent brow ridge (it names rhesus) or narrow palpebral fissures; **it does not mention the iris edge**. Melanin's effect is minimal between 700 and 900 nm (human iris imaging) | 2 adult male rhesus | EyeLink 1000 against scleral coils | Kimmel et al. 2012; Daugman (web page) | full text (passages); page read | C |
| R15 | **Iris's own width** (the visible ring) | no source. Derived: (`W` − entrance pupil) / 2 = (11.38 − 4.57) / 2 = **3.4 mm** at the dark pupil of an anaesthetised animal, (11.38 − 2.48) / 2 = **4.5 mm** at the minimum, (11.38 − 8.39) / 2 = **1.5 mm** at the pharmacological maximum (the pupil section's apparent sizes, not corrected for the cornea's magnification) | | arithmetic | this page | | C |
| R16 | **Angles** (the cornea's extent, the visual field through the fissure) | **no source gives one.** Derived below | | | | | C |

**Reading R1, R2 and R4.** The article's Table 1 is an image in its PMC copy (the page's section 7 could not read it). PMC's own image address answers a
reCAPTCHA challenge, which I did not work around; the same JPEG is in the PMC open-access data on Amazon S3 (`pmc-oa-opendata`, the article's
folder, `i1552-5783-57-1-105-t01.jpg`), and the article's PDF in that folder has the table as text: both give the same numbers. No age-by-age value
is printed; the table is the average adult dimension.

### Derivation of the entry's field

`iris_radius = (W / 2) / R`, `W` = R1, `R` = 9.85 mm (section 4). The limbus's radius is **5.69 mm**; **`iris_radius` = 5.69 / 9.85 = 0.578**.
Width: the relative SD of `W`, 0.36 / 11.38 = 0.0316, and of `R`, 0.042, in quadrature, 0.0526; times 0.578, **0.030**. This treats `W` and `R` as
independent (a larger globe probably has a larger cornea, so the true spread of the fraction is likely narrower: said, not corrected). The
0.36 mm is the spread about the age curve, including the animals under 20 months; an adult-only SD was not computed (the data points are not printed).
**It does not include the conflict of R3** (below).

**The conflict (R1 against R3), unresolved.** Figure 4C's horizontal diameters sit at about 10.5 mm, below its own vertical (10.9 mm), which contradicts
Table 1 (CV / CH 0.95) and the text (horizontal and vertical differ, P < 0.0001, in all three species; the same figure's cynomolgus and the
rhesus vertical panels agree with the table). Two reasons to keep the table's 11.38: the horizontal diameter is the larger one in every species of
that paper and in the human, so the vertical 10.84 is a floor for it; and the text's "over 10 % larger than the allometric expectation" fits the table
(the cynomolgus 10.25 and the baboon 10.79 bracket a rhesus-sized head, 11.38 is about 9 to 10 % above them, 10.5 would be about on them; my
reading, no fit shown). So the data allow `W` between **10.84 and 11.38 mm**, i.e. `iris_radius` between **0.550 and 0.578**; the figure's own 10.53 would be
**0.534**. The paper's data points, or its author, would settle it. The entry keeps the table's value.

**Against `Rc` and `R`.** The limbus's radius 5.69 mm is below `Rc` 6.44 mm (ratio 0.88), as it must be. A sphere of radius `Rc` reaches the limbus at
**62.1° about the cornea's own centre** (the human page's numbers: 49.1°) with a sagitta of 3.42 mm, which is the whole anterior chamber's depth `a` (3.45
mm): a pure sphere of the central radius out to the limbus is an **upper estimate** for a cornea that flattens toward the periphery, more so than in the
human (sagitta 2.70 mm against `a` 3.6); the rhesus's peripheral cornea was not measured. The sclera sphere through the limbus (centre `B`, apex at
`D`): with `D` = 1.06 `R` (10.44 mm, the Reconciliation) it is **9.03 mm**, 0.81 mm (8 %) under `R` = 9.85; with `D` = 1.125 `R` (11.08 mm, the first
draft) **9.54 mm**, 0.31 mm (3 %) under. Put the other way, the cornea's sphere and a sphere of radius `R` meet at a circle of radius 4.13 mm with
`D` = 1.06 `R` (5.30 with 1.125 `R`), under the measured 5.69; the human page's numbers do the same (4.99 against 5.9). That difference comes
from the stand-in `D` and from the cornea not being one sphere, not from a measurement of the rhesus. The cornea's chord against the globe: 11.38 / 20.40 =
**0.558** of the outer horizontal diameter (cynomolgus 0.555, baboon 0.519, human 0.491), so the rhesus cornea is as wide a part of its globe as the
cynomolgus's and a wider part than the human's (0.578 of `L`).

**Circle or ellipse.** 11.38 against 10.84 mm: 4.7 % apart (0.27 mm in radius; the SER of either diameter is 0.35 mm). **A circle describes the limbus well enough**;
the equal-area circle (diameter 11.10 mm) gives 0.564, inside the width. The entry uses the horizontal diameter, as the brief says.

**Angles (my arithmetic, for the conversion the PI does; not from a source).** Limbus half-angle, horizontal (`W` = 11.38): about the cornea's own centre
(`Rc` 6.44) asin(5.69 / 6.44) = **62.1°**; about a sphere of radius `R` (9.85) **35.3°**; seen from `B` on the axis, **39.0°** with `B` at 1.06 `R` and 36.6° at
1.125 `R` (`B`'s depth is a stand-in). Vertical (10.84): 57.3°, 33.4°, 35.9° (1.06 `R`). The fissure, in mm only: length **16.87** (1.71 `R`), height **9.3**
(0.94 `R`) or **11.5** (1.17 `R`). If the corners and lid margins lay on the sphere of radius `R` about `B` (an assumption, not a measurement), the half-length
is asin(8.44 / 9.85) = 58.9° and the half-height 28.2° (9.3 mm) or 35.7° (11.5 mm), against the vertical limbus's 33.4°: the lids would cover about 5° of
the limbus above and below with 9.3 mm, and just clear it with 11.5.

**The fissure's height.** Two routes, which the data do not choose between. (a) The caliper length with the photographs' ratio: 16.87 / 1.815 = **9.3 mm**,
which is the height if the photographs' outline is the caliper's fissure. (b) The photographs' height over the iris's diameter, 1.013 × `W` = **11.5 mm**,
which is the height if the iris in the photographs is the ex vivo 11.38. They differ because the photographs' outline *width* is 1.82 irises = 20.7 mm at
`W` = 11.38, 23 % more than the caliper's 16.87 mm: in these photographs the outline includes more than the lid margins' corners (the exposed eyeball,
1.38 irises = 15.7 mm, agrees with the caliper to 1.2 mm), so the outline's height may include more than the opening too. In the human, same
method, the outline's width at 11.9 mm gives 32.6 mm and its height 9.8 mm, against about 30 and 10 mm in textbooks **[recalled, unverified]**: the width
overshoots by a tenth, the height not, which favours (b); a rhesus width that overshoots by a quarter favours (a). **Open** (section "[open]" below).

### Visibility

**The PI asked whether the sclera shows, and whether it is always white.** In the rhesus, with the eye open and at rest, the limbus is **seen at the two corners and
not above and below**, and the sclera is **not white**:

1. **Lids: they cover or touch the limbus's top and bottom; sclera shows at the corners.** In photographs the opening is as tall as the iris is wide (height / iris
   1.01 ± 0.14; the human's 0.82), and about 0.19 iris diameters of sclera, **2.1 mm**, show at each corner (SSI 1.38; the human's 2.09, about 0.55 per
   side). With the caliper fissure of 16.87 mm and the cornea's 11.38, 5.5 mm is left across the two corners, 2.7 mm each, of which the sclera is about
   2.1 and the rest the folds and the caruncle (a reading of two different studies, not a measurement). Whether the lids cover the cornea above and below depends on
   the fissure's height (9.3 or 11.5 mm against the vertical limbus's 10.84): **[open]**. The cornea is a large part of the rhesus globe (0.558 of its outer
   diameter against the human's 0.491), which is the PI's guess that "the iris is just that big", true here as a matter of degree.
2. **The sclera and the conjunctiva beside the iris are pigmented.** In photographs of adults the conjunctiva's brightness is 31 ± 17 and 18 ± 9 of 100 in two datasets
   (the human's 63 ± 16), with a dark ring at the limbus in 20 of 22 photographs and a darker temporal side than nasal (R12); the rhesus is mid-rank among the 81 species
   (29th), not at the dark end. The distal sclera is brighter (29 ± 10): the dark part is the band beside the iris. **No text read measured the sclera's colour in the
   animal itself** (histology, spectrophotometry): this is the photographs' brightness, with their lighting.
3. **So iris and sclera hardly contrast in visible light.** The iris is brighter than the conjunctiva beside it by only 5 ± 7 of 100 (within 10 units in 32 of 39
   animals; the second dataset) or 7 ± 17 (22 photographs; the brightest minus the darkest tissue 14 ± 11), against the human's 36 ± 18, in whom
   the iris is darker than the sclera. The dark limbal ring, present in most photographs, is what marks the limbus where it shows.
4. **Infrared: [open].** No measurement of the rhesus's iris and sclera in the near infrared was found, and no tracker paper that says it cannot find an iris
   edge. The one rhesus optical-tracking paper read says the pupil is hard to see clear of the brow and lids in rhesus (R14). **My inference, not a measurement:** melanin
   absorbs little at 700 to 900 nm (Daugman), so a brown iris and a pigmented conjunctiva both brighten and their contrast could fall below the visible-light
   difference of R11 (a few percent of full scale); the pupil, not the limbus, is then the feature to fit, as the trackers do.

For "placing by hand": an iris circle drawn on a rhesus image can rest on the left and right arcs only, the top and bottom being under or at the lids and
the edge itself low in contrast, so the circle's size is better taken from the corneal width (11.4 mm) than from the picture alone.

```json
"iris_radius": {"mean": 0.578, "sd": 0.030}
```

(Reliability **B**: one study, excised eyes, an unresolved conflict with its own figure; if the figure is right the mean is 0.534. This line supersedes
`"iris_radius": {"mean": 0.5, "sd": 0.0}` in the Reconciliation and 0.49 in the first entry, which were the human fraction and carried no width.)

### [open] (this section)

1. **The horizontal corneal diameter: Table 1 (11.38 mm) against Figure 4C (about 10.5 mm)** of Augusteyn et al. 2016: needs the paper's data points or a reply from its
   authors. An independent in vivo value (calipers, photographs with a scale, OCT) from adult rhesus is the other way to settle it; none was found.
2. **The fissure's height**, and so whether the lids cover the cornea above and below: no measurement. Needs calipers on the lid margins, or a photograph with a scale, of
   awake adult rhesus. Davari et al. 2026 measured under anaesthesia (the fissure's length awake may differ); the landmarks of their caliper (the skin canthi or
   the lid margins) are not in the text read.
3. **Infrared** contrast of iris and sclera of the rhesus, and a tracker paper for the iris edge: none found.
4. **The sclera's pigmentation in the rhesus itself** (not in photographs): none found; Kobayashi and Kohshima 2001's full text (the macaque rows) was not read.
5. **The two photograph datasets' animals**: colony, age within "adult", lighting; the first has one collector and mostly no sex, the second does not name the colony in
   the text read. The brightness differences are of photographs, not of tissue.
6. **A peripheral corneal shape (asphericity)** of the rhesus: none found; it decides how a limbus of 62° about the cornea's centre is drawn.

### Sources of this section

How read: full text, abstract only, dataset (the authors' own files, read as data), citation only.

- **Augusteyn RC, Maceo Heilman B, Ho A, Parel JM (2016)**, source 10 above: now **full text with Table 1, Figure 4** (JPEGs, from the PMC open-access data on Amazon S3,
  `pmc-oa-opendata`, folder `PMC4727523.1`) **and the PDF's text layer**.
- **Davari A, Abarkar M, Maleki S, Mirsadeghi E, Tabandeh MR, Ashrafi Tamai I, Hajinasrollah M, Vosough Taghi Dizaj A (2026).** Comprehensive ophthalmic evaluation of clinically normal rhesus monkeys
  (*Macaca mulatta*): selected ophthalmic diagnostic tests, tear-film biochemistry and serum correlations, conjunctival microbiota and ophthalmic artery haemodynamics. *Vet Med Sci* 12(6):e71277.
  doi:10.1002/vms3.71277, PMC13712712, PMID 42945352. **Full text.** (It cites a marmoset 7.83 mm and an African green monkey 15 mm, **not read**.)
- **Perea-García JO, Ramarajan K, Kret ME, Hobaiter C, Monteiro A (2022).** Ecological factors are likely drivers of eye shape and colour pattern variations across anthropoid primates.
  *Sci Rep*. doi:10.1038/s41598-022-20900-6, PMC9569326, PMID 36243745. **Full text and dataset** (OSF project `ms4ve`, files `individual_measurements.csv`, `allvarscontrast12-11-21.csv`; my statistics).
- **Perea-García JO, Massen JJM, Ostner J, et al. (2024).** Photoregulatory functions drive variation in eye coloration across macaque species. *Sci Rep* 14:29115.
  doi:10.1038/s41598-024-80643-4, PMC11586437, PMID 39582017. **Full text and dataset** (OSF project `ytxnw`, `macaques02-10-23_IVs.csv`, the only file extracted from the archive; my statistics).
- **Kimmel DL, Mammo D, Newsome WT (2012).** Tracking the eye non-invasively: simultaneous comparison of the scleral search coil and optical tracking techniques in the macaque monkey.
  *Front Behav Neurosci* 6:49. doi:10.3389/fnbeh.2012.00049, PMC3418577, PMID 22912608. **Full text** (the sentences on the brow ridge and fissures).
- **Kobayashi H, Kohshima S (2001).** Unique morphology of the human eye and its adaptive meaning: comparative studies on external morphology of the primate eye. *J Hum Evol* 40:419-435.
  doi:10.1006/jhev.2001.0468, PMID 11322803. **Abstract only.** The 1997 *Nature* 387:767-768 letter (PMID 9194557): **citation only**.
- **Kano F (2023).** Evolution of the uniformly white sclera in humans: critical updates. *Trends Cogn Sci* 27(1):10-12. doi:10.1016/j.tics.2022.09.011. **Full text** (a commentary: secondary for Kobayashi and Kohshima).
- **Daugman J.** Absorption spectrum of melanin, `cl.cam.ac.uk/~jgd1000/melanin.html`. **Page read** (human iris imaging).
- Read in full and found **without a rhesus number for this section**: Mearing et al. 2022, *Sci Rep* 12:14119 (PMC9388658; no rhesus among its species); Fernandes 2023, Lin 2021, Casanova 2022 (searched
  for corneal diameter, limbus, fissure: none); Vet Sci 2026, PMC12846661 (rhesus corneal layers' thickness, no diameters); the Biol Rev 2025 review PMC12407056 (macaque mentions are the pig-tailed macaque only).
  **Not read:** Perea-García et al. 2021, *Symmetry* 13:1270 (the author-hosted PDF had no text layer; the publisher's page returned 403), Kaufman, Calkins and Erickson 1981, Lapuerta and Schein 1995.
- Europe PMC's full-text endpoint returned HTTP 500 to 503 several times and was retried.

## The lens and the posterior surface (for P4)

*Added 2026-11-24, from the lens-optics brief (the DPI plugin's P4: P4-SPEC sections 1 and 9). Nothing else on this page was edited. This section
**supersedes** the item "Lens thickness: 3.3 mm against 4.2 mm, not resolved" in section 6 and note 2 of section 3 (both left as written), and gives the `optics`
block in the schema the core session sent the same day. Millimetres first, then fractions of `R` = 9.85 mm; `D` = 10.44 mm (1.06 `R`) is still **[assumed]**.*

**In short.**

| `optics` field | mm | over `R` (mean, sd) | What it is | Rel. |
|---|---|---|---|---|
| `lens_depth` | 3.45 ± 0.24 | **0.350, 0.028** | the lens's front vertex from the apex: A-scan, living eyes, measured | B |
| `lens_thickness` | 3.31 ± 0.25 | **0.336, 0.029** | A-scan, living eyes, measured; **the conflict is settled by judgement, not by a measurement** (below) | B |
| `lens_front_radius` | 9.32 ± 2.02 | **0.946, 0.209** | Purkinje-image phakometry (a model-dependent measurement), two studies that differ by 2.7 mm, 6 animals | C |
| `lens_back_radius` | 6.13 ± 0.72 | **0.622, 0.077** | the same, one study's value is **fitted**; 6 animals | C |
| `lens_index` | 1.447 | 1.447 | the in vivo equivalent index of one study (4 animals): **fitted, not measured** | C |
| `cortex_index` | 1.386 | 1.386 | **stand-in: the human's (Le Grand).** No rhesus lens's surface index was found | D |

Of the six, **two are measured** (`lens_depth`, `lens_thickness`), **two are measured through a model** (the radii: from the sizes of the Purkinje images III and IV, with assumed
indices), **one is a fit** (`lens_index`) and **one is a stand-in** (`cortex_index`). With the page's `Rc` 6.44 mm and `D` 10.44 mm: **`c1` = 4.00 mm, `c4` = 9.81 mm, `c4 - c1` = 5.81 ± 0.87
mm** (geometric, uncorrected), against 5.13 mm for a Le Grand lens scaled to this eye: **+0.68 mm, +13 %**, almost all from the flatter back surface and the deeper chamber.
**The thickness conflict** (Fernandes 3.31 against Lin 4.24 mm) is resolved in favour of 3.3 to 3.6 mm; Lin's value would lower `c4 - c1` by 0.93 mm. **P4 is plausible**: it was imaged in
the rhesus in three studies, and in the awake rhesus it is "typically the brightest object in the pupil" (excluding the glint) and is lost to the iris at about 10° from the central
position (OpenIrisDPI, section "Is P4 plausible").

### The numbers

Mean ± SD of animals unless said. Reliability is the README's. "Read": how I read it (the **page extraction** is the tool's paraphrase-and-quote of a PMC page; where it quotes, the
quotation marks are its; Europe PMC XML and the S3 text were read as text). The posterior radii are written as positive lengths here; the papers print them negative.

| # | Parameter | Mean ± SD | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|---|
| O1 | Lens's **front vertex depth** from the apex (the A-scan's "anterior chamber depth", which includes the cornea: section 3, row `a`) | **3.45 ± 0.24** (2.59 to 4.06); 3.40 (4.8 y, N = 4); 3.06 ± 0.13 (1 y, n = 10) | as section 3 | A-scan (VuPad); A-scan with human velocities (Qiao-Grider) | Fernandes 2023, Table 2; Qiao-Grider 2007, Tables 1, 2 | full text; page extraction | B |
| O2 | **Lens thickness**, free-ranging colony | **3.31 ± 0.25** (2.81 to 4.05); rises with age **0.04 mm/y** (mixed model, 95 % CI 0.03 to 0.05; P < 0.001) | up to 120 animals (73 M, 47 F), both eyes; mean age 12.56 ± 6.44 y; the A-scan n is not stated and the A-scan was not done under 7 y (Methods) | A-scan, Sonomed VuPad; ketamine + xylazine; one drop of tetracaine; the A-scan is listed **before** the tropicamide and cyclopentolate drops (the order is not stated outright); ACD 3.45 + lens 3.31 + vitreous 12.71 = 19.47 against an axial length 19.46 | Fernandes 2023, Table 2, Results, Methods | full text | B |
| O3 | Lens thickness, young adults and growth | **3.35** (4.8 y, schematic eye, N = 4); **3.59 ± 0.09** (1 y, n = 10); 3.34 ± 0.20 (3 weeks, n = 204); the curve ends 0.15 mm thinner than at 21 days (P = 0.11) | 4; 10; 204 | A-scan, cycloplegia (1 % tropicamide), ketamine + acepromazine; the lens's A-scan sum equals the axial length (3.40 + 3.35 + 11.93 = 18.68) | Qiao-Grider 2007, Tables 1, 2, Results | page extraction (tables) | B |
| O4 | Lens thickness, **captive colony (the conflicting value)** | **4.24 ± 0.53** (Results; the Discussion prints **4.24 ± 0.41** for the same mean, "average age 15.8 y" against the Abstract's 16.4 ± 7.5 y); males 4.20 ± 0.23, females 4.25 ± 0.50 (Table 1 prints 4.2 (0.2) and 4.3 (0.5)); P = 0.363 | **114 animals, 228 eyes**, 0.7 to 29.4 y | A-scan, Sonomed Pacscan Plus; ketamine + dexmedetomidine + midazolam; the dilating and cycloplegic drops (tropicamide, phenylephrine, cyclopentolate) are listed with the ophthalmoscopy, **whether the A-scan followed them is not stated**; no chamber depths or vitreous depth are printed, so the sum cannot be checked | Lin et al. 2021, Results, Table 1, Discussion | full text | C (an outlier: see the next section) |
| O5 | **In vivo lens thickness rises with age in adults** | +**0.029 mm/y** (r² = 0.281, SE 0.0084, P = 0.0015) for the unaccommodated lens; the abstracts of Fernandes 2003 (111 monkeys, 5 to 31 y), Bito 1982 (123 monkeys) and Koretz 1987b (25 aniridic eyes, 1 to 25 y) agree in sign; none of their thicknesses was read | 33 monkeys, 42 eyes, 4 to 23 y, iridectomized | A-scan (Sonomed 5500), ketamine + medetomidine or acepromazine + propofol; the mean thickness is not in the text (a figure) | Wendt et al. 2008 (page extraction); Fernandes 2003, Bito 1982, Koretz 1987b (abstracts) | full text (no table); abstracts | B |
| O6 | **Isolated (ex vivo, force-free = maximally accommodated) lens thickness** | **4.90 - 0.06 x age (y)** (P < 0.0001): 4.60 at 5 y, 4.15 at 12.6 y (my arithmetic); Augusteyn: the isolated lens thins from about 5 mm early in life to 3.6 to 3.8 mm in the oldest animals of the three primates | 61 lenses, 40 donors, 0.7 to 13.3 y (Borja); 58 rhesus lenses (Augusteyn; the ages of the dimension data are not stated) | optical comparator (shadowphotogrammetry), in DMEM/F-12, within hours of death | Borja et al. 2010, Table 1; Augusteyn et al. 2016, Results, Discussion | page extraction; full text | B (a different lens state: it bounds the in vivo value from above) |
| O7 | Accommodative thickening, pilocarpine | **+0.405 to +1.107 mm** (shrinks 0.022 mm/y with age); the isolated lens is the fully accommodated state | 21 monkeys | A-scan before and after 2 % pilocarpine | Wendt et al. 2008, Results | page extraction | B |
| O8 | **Lens front radius `R3`**, young adults | **8.43** (4.8 y, N = 4, Table 2: no SD printed); 8.96 (the curve at 1500 d, n = 10); 5.19 at 21 days | 4; 10 | video phakometry: the sizes of Purkinje images III and IV against catoptric ball-bearing images (camera-to-source angle 20°, three meridians), then **paraxial ray tracing** through the measured corneal power and A-scan depths; cycloplegia; the eye's indices assumed (cornea 1.3375 as an image index; aqueous and vitreous 1.336) | Qiao-Grider 2007, Table 2, Results, Methods | page extraction | B (n = 4; a schematic eye of averages) |
| O9 | Lens front radius, **unaccommodated, Purkinje** | **11.11 ± 1.58** (the paper does not say SD or SEM; the figures' bars are SD) | **4 eyes of 2 monkeys**, 9 y 1 mo and 9 y 3 mo, sex not stated; iridectomized | custom video Purkinje phakometer (30 Hz, a broad-spectrum white source, two collimated fibres 5 to 10° from the camera axis), PI, PIII, PIV heights; **a saline-filled speculum lens neutralised the cornea and "improved Purkinje image visibility"**; a Zemax eye model with A-scan depths; anaesthetised, before the Edinger-Westphal stimulation; the indices are **not stated** | Rosales et al. 2008, Abstract, Methods | page extraction | B (n = 2 animals) |
| O10 | **Lens back radius `R4`**, young adults | **5.87** (4.8 y, N = 4); 6.50 (the curve at 1500 d, n = 10); 4.24 at 21 days. **Fitted**: "an iterative procedure" finds the posterior radius **and** the lens's equivalent index that make the calculated refractive error equal the measured one | 4; 10 | as O8 | Qiao-Grider 2007, Table 2, Methods | page extraction | C (fitted together with the index) |
| O11 | Lens back radius, unaccommodated, Purkinje | **6.64 ± 0.62** | 4 eyes, 2 monkeys | as O9 | Rosales et al. 2008 | page extraction | B |
| O12 | Radii of the **isolated lens** (the accommodated state, ex vivo) | front **4.68 ± 1.10** (no age trend, P = 0.36); back **3.27 + 0.08 x age** in magnitude (about 4.0 at 9 y; the table's signs are hard to read in the extraction, and the lens power they give, 39.2 D at 9 y with the thickness and index of the same table, matches the measured 39.3 D from the same table: my arithmetic) | 43 lenses, 23 donors, 0.7 to 13.3 y | optical comparator, 20x, radius error 0.9 % | Borja et al. 2010, Table 2 | page extraction | B (not the in vivo, disaccommodated lens: **not used**) |
| O13 | Radii **against accommodation** | front **0.48 ± 0.14 mm/D**, back **0.17 ± 0.03 mm/D** (0 to 6 D: 3.25 and 1.14 mm); "the posterior lens surface remains fixed relative to the cornea" and the posterior curvature changes about 20 % more per diopter than the anterior (Koretz 1987b, abstract) | 4 eyes; 25 eyes | Purkinje phakometry; Scheimpflug slit-lamp photographs and A-scan | Rosales 2008; Koretz 1987b | page extraction; abstract only | B |
| O14 | **Equatorial diameter** | in vivo: the "overall range of lens diameters measured" **8.14 to 9.38 mm** (a range, no mean printed; no age trend for the unaccommodated lens; the accommodative decrease 0.379 to 0.966 mm); ex vivo: the largest observed **9.2 mm**; Borja's fit 7.42 + 0.53 ln(age), printed with a plus-minus: 8.6 mm at 9 y, 8.8 mm at 12.6 y (my arithmetic) | 33 monkeys; 58 lenses; 61 lenses | slit-lamp video through a saline plano lens, 31 µm per pixel; shadowphotogrammetry | Wendt 2008; Augusteyn 2016; Borja 2010 | page extraction; full text | B (range); **the mean is [open]** |
| O15 | **Equivalent index** of the lens | **1.4470** (4.8 y, N = 4), the curve **1.4712** at 1500 d, 1.4742 at 21 days: all fitted in vivo with the lens taken as one homogeneous body. Ex vivo, from the measured power and shape: **1.423 ± 0.005** (no age term, P = 0.41), the largest measured value 1.430 | 4; 10; 61 | the iterative fit (O10); Scheiner-principle power with the cortex index **assumed** | Qiao-Grider 2007, Table 2, Results; Borja 2010, Table 3, Discussion | page extraction | C (fitted); B (ex vivo, the accommodated lens) |
| O16 | **The index of the lens's surface (cortex) and the gradient** | **none for the rhesus.** Assumed outer-cortex values: **1.371** (Borja 2010: a uniform surface index, cited to Jones et al. 2005, which I recall is a human-lens MRI paper **[recalled, unverified]**); **1.365** (Maceo et al. 2011, for cynomolgus and baboon lenses). Measured in **cynomolgus** (*M. fascicularis*, not rhesus, kept out of the entry): surface **1.375 ± 0.003**, nucleus **1.429 ± 0.003** (group index at 825 nm; phase index at 633 nm: 1.365 and 1.419) | cynomolgus: 15 lenses, 3.0 to 7.3 y | in vitro OCT and an optimised gradient reconstruction | de Castro et al. 2013 (cynomolgus); Borja 2010; Maceo 2011 | page extraction; abstract (Maceo) | D (stand-in: 1.386, the human's) |
| O17 | Indices of the **cornea, aqueous, vitreous** | **not measured in the rhesus.** Assumed by Qiao-Grider: cornea 1.3375 (an image index for one surface), aqueous and vitreous 1.3360 | | | Qiao-Grider 2007, Table 2, Methods | page extraction | D |
| O18 | Central corneal thickness | **473.06 ± 32.16 µm** (120 animals); **483 ± 39 µm** (ultrasound) and 463 ± 33 µm (specular), 143 to 144 animals | | pachymetry; specular microscopy | Fernandes 2023; Casanova 2022 (section 3) | full text | A |
| O19 | **Posterior corneal radius** | **[open]**: no rhesus value found. Stand-in: Le Grand's ratio 6.5 / 7.8 = 0.833 times `Rc` 6.44 = **5.37 mm**. The nearest measurement is a four-eye *M. fascicularis* schematic eye from Scheimpflug photographs (Lapuerta and Schein 1995); its radii are not in the abstract | | | Lapuerta and Schein 1995 | **abstract only** (PubMed) | D |
| O20 | **Lens tilt and decentration** (the lens against the pupil's axis), unaccommodated | tilt **5.69 ± 3.31°** and **-0.69 ± 0.93°** (the text's axis labels disagree with its Table 1a, which is where these two numbers are the column means); decentration **0.10 ± 0.11 mm** horizontal, **0.82 ± 0.20 mm** vertical; per eye in Table 1a | 4 eyes, 2 monkeys | as O9 | Rosales 2008, Table 1a, Results | page extraction | B |
| O21 | **Schematic eyes of the rhesus** | Qiao-Grider's Table 2 (two ages, 21 d N = 10 and 4.8 y N = 4): `r1` 6.29, `r2` 8.43, `r3` -5.87, `d1` 3.40, `d2` 3.35, `d3` 11.93, `n3` 1.4470, axial length 18.67 (no SDs). **Measured:** the cornea, the distances, the front radius (paraxially from the image size); **fitted:** the back radius and the index (to the refraction); **assumed:** the three indices of O17. It is the only rhesus table of all of them | | | Qiao-Grider 2007, Table 2 | page extraction | B |
| O22 | **Purkinje images in the rhesus** | see "Is P4 plausible" below: three studies | | | | | |

### The thickness conflict, resolved (as far as the texts allow)

Two A-scan studies of adult colonies print 3.31 ± 0.25 mm (Fernandes 2023, O2) and 4.24 ± 0.53 mm (Lin 2021, O4): 0.93 mm apart, 3.7 of Fernandes's animal SDs. **The literature itself spans this
range**: Augusteyn et al. 2016, who list the in vivo studies, write that disaccommodated thickness estimates "vary from 3 to 4.5 mm at any age" with little agreement among
investigators. The evidence, in the order I weigh it:

1. **Fernandes's own animals do not reach Lin's mean.** The largest of its animals is 4.05 mm; Lin's colony mean is 4.24 mm, with sexes 4.20 and 4.25 (O2, O4).
2. **Fernandes's numbers close.** The three A-scan depths add to the axial length (19.47 against 19.46 mm, O2) and so does Qiao-Grider's set (18.68 against 18.67); **Lin prints no
   chamber depths**, so its lens cannot be placed in its eye: a 4.24 mm lens in Lin's 19.9 mm eye leaves 15.66 mm for the two chambers, 0.5 mm less than Fernandes's 16.16 mm (3.45 + 12.71) in an eye 0.44 mm shorter.
3. **A cycloplegic study agrees with Fernandes**, not with Lin: 3.35 mm at 4.8 y (N = 4) and 3.59 ± 0.09 mm at 1 y (n = 10) with tropicamide (O3). The resting refraction of rhesus under ketamine averaged -5 D (Bito 1982, abstract; its cause is not in the
   abstract) and the accommodated lens is thicker (O7), so an A-scan under ketamine alone may measure a partly accommodated lens. **Cycloplegia therefore does not explain Fernandes's lower value**: if its A-scan came before
   the drops, as the Methods' order suggests, its lens was at least as thick as a cycloplegic one (my reasoning, not a test).
4. **Age explains a little of it, not the gap.** The in vivo adult lens thickens 0.029 mm/y (Wendt, O5) to 0.04 mm/y (Fernandes): over the 3.8 years between Fernandes's mean age (12.56 y)
   and Lin's (16.4 y) that is **0.11 to 0.15 mm** (my arithmetic), of 0.93 mm.
5. **The ex vivo bound.** The force-free isolated lens, which is the accommodated state, is 4.15 mm at 12.6 y (4.90 - 0.06 age, O6; the fit stops at 13.3 y, its extrapolation to 16.4 y is
   3.92 mm) and 3.6 to 3.8 mm in the oldest animals (Augusteyn). A disaccommodated in vivo lens thicker than the force-free lens of the same age would need both ex vivo
   sources to be too low; Fernandes's 3.31 mm plus the pharmacological accommodative thickening of 0.4 to 1.1 mm (O7) gives 3.7 to 4.4 mm, which brackets the isolated lens.
   (Lin's 4.24 mm is not impossible by this argument: it needs a lens with almost no accommodative reserve at 16 y. Weaker than 1 to 4.)
6. **Lin's own text is not stable**: the same mean has two SDs (0.53 and 0.41) and two mean ages (16.4 and 15.8 y).

**Taken: 3.31 ± 0.25 mm (Fernandes), with Qiao-Grider's 3.35 mm (cycloplegic, N = 4) agreeing within 0.04 mm; Lin's 4.24 mm is left out of the entry** (the README says which study was left out and
why). This is a judgement among measurements, **not a measurement**: no cause of the 0.9 mm was found in the texts. The two untested candidates are **the accommodative state when the A-scan was
taken** (the order of the A-scan and the cycloplegic drops is not stated in either paper) and **the echo gates of the two instruments** (Pacscan Plus against VuPad; neither paper says how the lens echoes were
gated, and the lens velocity used is not printed). A reader with both instruments on the same animals would settle it. Reliability **B**: one adult colony of n over 10 and a second study that agrees,
against a second colony of n = 114 that does not. **The consequence for P4 is in the derivation**: `c4 - c1` shifts by -0.93 mm (-16 %) if Lin is right.

### What goes in the entry, and why

- **`lens_depth` 3.45 ± 0.24 mm** (Fernandes; Qiao-Grider's 3.40 at 4.8 y agrees). **It is not the page's pupil-plane depth `a`, though the number is the same.** `a` puts the pupil's plane at the lens's front
  vertex, as Le Grand's eye does; `lens_depth` is the vertex itself, from the A-scan's front-of-lens echo. Where the lens protrudes through the pupil, the iris's margin lies on the lens's surface at the pupil's
  radius `r`, which is `r²/(2 R3)` behind the vertex: with `R3` = 9.32 mm, **0.06 mm** at the real minimum pupil (diameter 2.14 mm, `r` 1.07), **0.21 mm** at the dark anaesthetised pupil (about 4.0 mm
  real, `r` 2.0) and **0.71 mm** at the pharmacological maximum (7.26 mm real, `r` 3.63). So the pupil plane is deeper than `lens_depth` by 0.06 to 0.7 mm, and `a`, `e` and
  `pupil_distance` are right only to that (my arithmetic; whether the rhesus iris lies on the lens as the human's does was not found; the apparent pupils of the Pupil size section divided by its `M` = 1.156).
- **`lens_thickness` 3.31 ± 0.25 mm**: above.
- **`lens_front_radius` 9.32 mm and `lens_back_radius` 6.13 mm**: the two Purkinje studies, weighted by animals (Qiao-Grider 4, Rosales 2; the README's n-weighted mean). The SD is the quadrature of the one
  within-study SD printed (Rosales: 1.58 and 0.62 mm) and the spread between the two study means (1.26 and 0.36 mm): **2.02 and 0.72 mm**. **They are not independent measurements of a surface**: both come from
  Purkinje image sizes through a ray-tracing model with assumed indices (Rosales does not state them), the back radius of Qiao-Grider is fitted together with its index, the ages differ (4.8 and 9 y),
  Rosales's animals are iridectomized and anaesthetised, and the studies differ by 2.7 mm (32 %) in the front radius and 0.77 mm (12 %) in the back. The adult trend (Koretz 1987b, abstract: both surfaces
  steepen with age in adults over 5 y) is the opposite of the two values' order, which is a sign of animal-to-animal spread, not of age. **The front radius does not enter `c4`**; the back radius enters it one for one.
  The isolated-lens radii (O12: 4.68 and about 4.0 mm) are the accommodated, force-free lens and **are not used**: an awake animal looking near moves toward them (O13: 0.17 mm of back radius per diopter), a cycloplegic or
  distant-fixating one does not.
- **`lens_index` 1.447**: Qiao-Grider's in vivo equivalent index at 4.8 y (N = 4, fitted, C). Against the ex vivo 1.423 ± 0.005 (Borja, B, the accommodated lens, with an assumed cortex index): the in vivo value
  absorbs every error of the eye's other numbers (the A-scan velocities, the corneal power, the refraction's plane), the ex vivo one is the lens's own power over its own shape. **This index goes with Qiao-Grider's radii, not
  with the entry's**: the paraxial lens power of 8.43, 5.87, 3.35 and 1.447 in the aqueous is 31.5 D, of the entry's 9.32, 6.13, 3.31 and 1.447 it is 29.5 D; the index that keeps 31.5 D with the entry's radii is
  1.455 (my arithmetic). The difference, 2 D of 31.5 (6 %), is a residual, not corrected.
- **`cortex_index` 1.386, a stand-in** (the human's, Le Grand's). Nearest sourced numbers, other species or assumed: cynomolgus 1.375 ± 0.003 (group index at 825 nm) and 1.365 (phase index at 633 nm); the values the
  ex vivo studies assumed, 1.371 and 1.365. They are 0.011 to 0.021 below the stand-in: see the brightness below.

### Derivation

All lengths in mm from the apex unless said; `R` = 9.85 mm (`sd_rel` 0.042); the SD of a fraction is the fraction times `sqrt((SD / mean)² + 0.042²)`, which overstates the width of a fraction whose part and `R`
correlate, as the README says.

| | mm (mean ± SD) | over `R` | width over `R` |
|---|---|---|---|
| `lens_depth` | 3.45 ± 0.24 | 0.3503 | 0.3503 x sqrt(0.0696² + 0.042²) = **0.028** |
| `lens_thickness` | 3.31 ± 0.25 | 0.3360 | 0.3360 x sqrt(0.0755² + 0.042²) = **0.029** |
| `lens_front_radius` | 9.32 ± 2.02 | 0.9465 | 0.9465 x sqrt(0.217² + 0.042²) = **0.209** |
| `lens_back_radius` | 6.13 ± 0.72 | 0.6220 | 0.6220 x sqrt(0.1172² + 0.042²) = **0.077** |

**The positions** (the DPI model: P1's mirror is the cornea's, with its centre at `c1` from the eye's rest centre `B`; P4's mirror is the back surface, centre at `c4`; the signal's gain is `c4 - c1`), with `D` = 10.44 mm **[assumed]**:

- `c1 = D - Rc` = 10.44 - 6.44 = **4.00 mm**.
- The back surface's vertex is `lens_depth + t` = 3.45 + 3.31 = 6.76 mm behind the apex, and its centre of curvature is `R4` = 6.13 mm in front of it, **0.63 mm behind the apex** (0.064 `R`): `c4 = D - (3.45 + 3.31 - 6.13)` = 10.44 - 0.63 = **9.81 mm**.
- **`c4 - c1` = 5.81 mm**, and it does not depend on `D`: `c4 - c1 = Rc + R4 - lens_depth - t` = 6.44 + 6.13 - 3.45 - 3.31. Its width, with the four terms independent (which overstates it if the depth and the thickness of the A-scan are
  anticorrelated): `sqrt(0.34² + 0.72² + 0.24² + 0.25²)` = **0.87 mm** (15 %). Over `R`: 0.590. The P4 - P1 signal grows by 5.81 x pi / 180 = **0.101 mm per degree** of eye rotation (Le Grand 0.108, scaled to this eye 0.089).
- **This is the geometric, uncorrected value**: it treats P4's mirror as if seen directly. The refraction through the anterior lens, the aqueous and the cornea shifts where P4's image appears and so the observed gain differs; for Le Grand's eye the geometric 6.2, the
  6.5 mm used and the 6.1 mm fitted on the rendered eyes (P4-SPEC 9) are within 5 %, and none was worked out for the rhesus. `c1` and `c4` each carry the assumed `D` (10.44 mm); their difference does not.

**Sensitivity** (`c4 - c1`, mm; the other terms as in the entry):

| What changes | `c4 - c1` | Change |
|---|---|---|
| the entry (O2, mean of O9/O11 and O8/O10) | **5.81** | |
| Qiao-Grider's own set (`Rc` 6.29, `R4` 5.87, depth 3.40, `t` 3.35) | 5.41 | -0.40 |
| the entry with Qiao-Grider's `R4` 5.87 | 5.55 | -0.26 |
| the entry with Rosales's `R4` 6.64 | 6.32 | +0.51 |
| **the entry with Lin's `t` 4.24** | **4.88** | **-0.93** |
| a Le Grand lens scaled to this eye (below) | 5.13 | -0.68 |

The plausible range is **4.9 to 6.3 mm**; the entry is 5.81 ± 0.87.

**Against a uniformly scaled Le Grand lens.** Le Grand's eye in the renderer is 24 mm long (`R` 12), the rhesus's 19.7 mm (`s` = 0.821); the fractions are the core's (lens depth 3.6 / 12 = 0.300, `t` 4.0 / 12 = 0.333, front 10.2 / 12 = 0.850, back
6.0 / 12 = 0.500, indices 1.42 and 1.386), here times 9.85 mm; `D` and `Rc` are the rhesus's own in both, so only the lens differs:

| | scaled Le Grand | rhesus entry | rhesus minus scaled | |
|---|---|---|---|---|
| lens depth | 2.96 mm (0.300) | 3.45 mm (0.350) | **+0.49 mm (+17 %)** | the deeper chamber (section 5): 2 SDs of `lens_depth` |
| thickness | 3.28 mm (0.333) | 3.31 mm (0.336) | +0.03 mm (+1 %) | agrees |
| front radius | 8.37 mm (0.850) | 9.32 mm (0.946) | +0.95 mm (+11 %) | within 0.5 of its own width (2.02 mm) |
| back radius | 4.93 mm (0.500) | 6.13 mm (0.622) | **+1.20 mm (+24 %)** | 1.7 of its own width (0.72 mm); flatter, as section 5 already had it (-5.87 against -4.92) |
| lens index | 1.42 | 1.447 | +0.027 | denser (section 5) |
| cortex index | 1.386 | 1.386 | 0 | the same number: a stand-in |
| **`c4`** | 9.13 mm | 9.81 mm | +0.68 | `D` the same |
| **`c4 - c1`** | **5.13 mm** (0.516 `R`) | **5.81 mm** (0.590 `R`) | **+0.68 mm (+13 %)** | +1.20 (back radius) - 0.49 (depth) - 0.03 (thickness) = +0.68; the front radius does not enter |

So the rhesus lens is **not** a scaled Le Grand lens at P4's mirror: the misfit is **+0.68 mm in `c4 - c1`, 13 %, 0.8 of its own width**, from a back surface 1.2 mm flatter and a lens 0.5 mm deeper. The rhesus signal is 6 % below
the human's per degree (0.101 against 0.108 mm) where a pure scaling would put it 18 % below (0.089).

### The entry lines

```json
"optics": {
  "lens_depth":        {"mean": 0.350, "sd": 0.028},
  "lens_thickness":    {"mean": 0.336, "sd": 0.029},
  "lens_front_radius": {"mean": 0.946, "sd": 0.209},
  "lens_back_radius":  {"mean": 0.622, "sd": 0.077},
  "lens_index":        {"mean": 1.447},
  "cortex_index":      {"mean": 1.386}
}
```

Lengths over `R` = 9.85 mm along the axis, the radii positive, the indices unitless. **Measured:** `lens_depth` (B) and `lens_thickness` (B, conflict settled by judgement). **Measured through a model:**
`lens_front_radius` and `lens_back_radius` (C: two small Purkinje studies, 6 animals, 4.8 and 9 y). **Fitted:** `lens_index` (C: the in vivo equivalent index of one study's 4 animals, paired with its own radii). **Stand-in:**
`cortex_index` (D: the human's 1.386; no rhesus value; the neighbours are 1.365 to 1.375). Nothing here is hardcoded to look right: the human's fractions are only the comparison.

### Is P4 plausible in the rhesus, and what a DPI tracker needs

**It exists in the rhesus, measured three ways.**
(a) *Qiao-Grider 2007*: video phakometry on Purkinje images I, III and IV, with the camera and the source on opposite sides of the optical axis: "Purkinje images I, III, and IV in the center of the pupil"
(page extraction); the lens radii of O8 to O11's schematic eyes (10 animals at 21 days, 4 at 4.8 y) come from them; the paper discusses no brightness or size. (b) *Rosales 2008*: PIII and PIV of four iridectomized eyes of two 9-year-olds at 30 Hz, tracked through accommodation; the saline speculum lens helped, and no brightness or size is printed.
(c) ***OpenIrisDPI*** (Ressmeyer, Otero-Millan, Horwitz and Yates, *J Neurosci Methods* 429:110693, 2026; PMC12900282): **two adult rhesus** (one male, one female, 11 sessions), **awake and head-fixed**, in a dark room; two FLIR BFS-U3-16S2M-CS cameras
with 100 mm macro lenses at 57 cm, **a 940 nm LED** at 25° and the cameras 35° below the line of sight; the camera's quantum efficiency is under 10 % at 940 nm. It reports that **"Excluding the CR, P4 is typically the brightest object in the pupil"** (Sec. 3.1), that the oblique layout "centers P4 in the pupil for neutral gaze",
and that **"P4 was visible for eye positions up to 10° from central position in any direction before becoming obscured by the iris"** (Sec. 2.2), the same limit it gives for the technique in general (Sec. 1, 4.2). The monkey's pupil size is **not reported**. White noise 0.39' and 0.44' (azimuth, elevation) for the DPI against 1.55' and 1.82' for pupil-minus-glint (Sec. 3.3.1). No P4-to-P1 brightness ratio and no lens geometry are in the paper.
The human original (Cornsweet and Crane 1973) is **citation only** (named in a search summary); **no other monkey dual-Purkinje study was found.**

**Is the back surface a usable mirror?** Yes: a smooth capsule-vitreous interface of radius 6.1 mm (4.9 mm if the lens were a scaled Le Grand's), imaged in all three studies. Its reflectance, by Fresnel at normal incidence between the cortex and the vitreous (1.336), is
**3.4 x 10^-4 at the stand-in cortex index 1.386**, against **2.5 x 10^-2** for P1 (air to a cornea of 1.3771): P1 / P4 = **75**. At the neighbours' 1.375 it is 122 and at 1.365 it is **218** (my arithmetic: no absorption, no losses at the front surfaces, no image size). The brief's "about 100 times dimmer" sits inside this range, and
**the rhesus cortex index, unmeasured, is a factor of 3 in P4's brightness.** Old animals' lenses may cloud (cataract is more frequent in the old monkeys of Fernandes 2003, abstract), which would scatter P4.

**Is the pupil wide enough?** The page's pupil (the Pupil size section, as the camera sees it): minimum 2.48 mm, the dark anaesthetised 4.57 to 4.67 mm, the pharmacological maximum 8.39 mm; the real pupil is that over `M` = 1.156: **2.14, about 4.0 and 7.26 mm**. The only datum for P4 against the iris is the 10° of OpenIrisDPI, in a dark room with the pupil size unstated:
**the paraxial model above fixes where the P4 mirror is, not when the iris hides its image**, and I did not model that. The plugin's calibration grid is ±8° (P4-SPEC 9), so the margin to 10° is 2°, and a bright room (pupil toward 2 mm real) would shrink it: not measured.

**What a DPI tracker needs for the rhesus.**
(1) **A per-animal calibration of the gain**: the prior `c4 - c1` is 5.81 ± 0.87 mm (15 %); Le Grand's 6.5 mm start would be 12 % high, and the lens-index and thickness conflict alone moves it 0.93 mm. The gain per degree is 0.101 mm (Le Grand's 0.108), so the plugin's fit (P4-SPEC 9: its `R` starts at 6.5 mm, its `w` at 1) needs only a different start for this species.
(2) **A geometry that centres P4 at neutral gaze**, as OpenIrisDPI does (the illuminator at a shallower angle, 25°, than the cameras, 35° below the line of sight), and, for a range of ±10°, a pupil that is not small: the anaesthetised dark pupil is about 4 mm real (the awake pupil of OpenIrisDPI's sessions is not reported).
(3) **Accommodation**: Koretz 1987b finds the back surface's vertex fixed relative to the cornea, so with accommodation only `R4` moves, 0.17 mm per diopter (Rosales), and `c4 - c1` falls about **3 % per diopter** (0.17 / 5.81); an animal looking at 57 cm (1.75 D) is 0.3 mm (5 %) from its far value. The lens also oscillates at the ends of saccades (OpenIrisDPI Sec. 4.1), which moves P4 and not P1.
(4) **Per-eye offsets**: the lens's tilt (5.7 ± 3.3°) and decentration (0.1 and 0.8 mm), O20, shift P4 by an amount the calibration's zero absorbs (two animals, iridectomized).
(5) **A sensor that sees 940 nm**: the camera's quantum efficiency was under 10 %; P4 is 75 to 220 times dimmer than P1, and the lens cortex's index sets which.

### [open] (this section)

1. **The rhesus lens's surface (cortex) index and its gradient**: none found; stand-in 1.386, neighbours 1.365 to 1.375 (cynomolgus, assumed values). A factor of 3 in P4's brightness. **Needs:** a gradient-index reconstruction of rhesus lenses (the method of de Castro et al. 2013 on cynomolgus).
2. **The cause of the 0.9 mm in lens thickness** (O2 against O4): the accommodative state at the A-scan and the instruments' echo gates. **Needs:** both instruments on the same anaesthetised animals, before and after cycloplegia.
3. **The lens radii of an adult sample**: 6 animals, two methods, one fitted, a 2.7 mm spread in the front radius. **Needs:** Purkinje phakometry or OCT of 10 or more adults; **Koretz 1987b** (25 eyes by Scheimpflug) has resting radii, **abstract only here**, and so has **Fernandes 2003**'s thicknesses (111 monkeys, 5 to 31 y).
4. **The posterior corneal radius, and the indices of the cornea, aqueous and vitreous**: no rhesus value (stand-in 5.37 mm; 1.3375 and 1.336 assumed). **Lapuerta and Schein 1995** (four *M. fascicularis*, Scheimpflug) would have the nearest numbers: abstract only.
5. **The mean in vivo equatorial diameter** (the range 8.14 to 9.38 mm is all that was read).
6. **P4's brightness and size in the rhesus** (no ratio to P1 in any study) and **the pupil size of the OpenIrisDPI sessions** (not reported), so the pupil needed for P4 at a given angle is unknown.
7. **`D`**: still the stand-in (section 4); `c4 - c1` does not depend on it, `c1` and `c4` do.

### Sources of this section

How read: **full text**; **page extraction** (a PMC page's text through an extraction tool that returns the tables and quotes; figures not seen); **abstract only** (PubMed E-utilities); **citation only**.

- **Fernandes AG et al. (2023)**, section 7 source 1: **full text** (Europe PMC XML: Methods, Table 2, Table 3, Results). **Lin KH et al. (2021)**, source 2: **full text** (Europe PMC XML: Results, Table 1, Discussion).
- **Augusteyn RC et al. (2016)**, source 10: **full text** (Europe PMC XML; the lens paragraphs and the reference list).
- **Qiao-Grider Y et al. (2007)**, source 5: **page extraction** of the PMC page (Tables 1 and 2, Methods; the first 100,000 of 115,069 characters); the table values agree with this page's section 3 rows, which an earlier reader took from the same paper.
- **Rosales P, Wendt M, Marcos S, Glasser A (2008).** Changes in crystalline lens radii of curvature and lens tilt and decentration during dynamic accommodation in rhesus monkeys. *J Vis* 8(1):18, 1-12. doi:10.1167/8.1.18, PMC2913469. **Page extraction** (Abstract, Methods, Results, Table 1a, 1b; a first attempt returned a bot check, which I did not work around; the second returned the text; figures not seen).
- **Wendt M, Croft MA, McDonald J, Kaufman PL, Glasser A (2008).** Lens diameter and thickness as a function of age and pharmacologically stimulated accommodation in rhesus monkeys. *Exp Eye Res* 86:746-752. doi:10.1016/j.exer.2008.01.022, PMC2913416. **Page extraction** (no table of means; figures not seen).
- **Borja D et al. (2010)**, source 18, now **page extraction** of the full text (Tables 1 to 3, Methods, Discussion; figures not seen); **Maceo BM et al. (2011)** *J Vis* 11(13):23, PMC3310215, baboon and cynomolgus lenses, **abstract** read from the full-text file (index 1.365 for the outer cortex); **de Castro A et al. (2013)** *Invest Ophthalmol Vis Sci* 54(9):6197-6207, PMC3771709, cynomolgus lenses: **page extraction** (the first 100,000 of 110,622 characters); neither is a rhesus source and neither is in a mean.
- **Ressmeyer RA, Otero-Millan J, Horwitz GD, Yates JL (2026).** OpenIrisDPI: an open-source digital dual Purkinje image eye tracker for visual neuroscience. *J Neurosci Methods* 429:110693. doi:10.1016/j.jneumeth.2026.110693, PMC12900282 (the bioRxiv preprint 10.1101/2025.04.18.649589 is the earlier version). **Page extraction** (the first 100,000 of 116,732 characters; the macaque sections 2.2, 2.4, 3.1, 3.3, 4.1, 4.2).
- **Abstracts only** (PubMed): Koretz JF, Bertasso AM, Neider MW, True-Gabelt BA, Kaufman PL (1987b) *Exp Eye Res* 45:317-326 (PMID 3653294); Koretz et al. 1987a (3582515, section 7 source 9); Fernandes A et al. (2003), source 8; Bito LZ, DeRousseau CJ, Kaufman PL, Bito JW (1982) *Invest Ophthalmol Vis Sci* 23:23-31 (PMID 7085219); Augusteyn RC et al. (2006) *Mol Vis* 12:740-747 (PMID 16865087; immersion media, no values used); Lapuerta P, Schein SJ (1995) *Vision Res* 35:2245-2254 (PMID 7571461), **four *M. fascicularis*, not rhesus**.
- **Citation only:** Cornsweet TN, Crane HD (1973), the human first-and-fourth-image tracker (named in a search summary); Ostrin LA, Glasser A (2005) *Invest Ophthalmol Vis Sci* 46:609-617 and (2004) 45:215-221 (page extractions: no resting lens thickness or radii in either, only changes); Vilupuru AS, Roorda A, Glasser A (2004) *J Vis* 4:299-309 (one monkey, no lens radii).
- Not reachable: Europe PMC's full-text endpoint returned HTTP 500 for the author manuscripts (PMC1995079, 2913416, 2913469, 2868391); PMC's own pages gave a bot check once (Rosales) and otherwise text; the Journal of Vision, the CORE and the CSIC repository pages refused (403 or a bot check), and I did not work around them.

## The orbit's orientation (for orbit_deg)

*Added 2026-11-24 (the orbit-orientation round; the PI: "another parameter of the head across species has to be the orientation of the orbit"). Only this section and the "how read" of source 17 were edited. `orbit_deg` is `{h, v}`: degrees from straight ahead, **h temporal-positive, v up-positive**, 0, 0 for the human. The file's rhesus value today is a named stand-in (alpha minus 5° = 0°, v 0).*

**In short.** One study measured the rhesus and the human on skulls with one method: **Shigehara 1996, Table 1** (full text, in Japanese, read as page images). Horizontal, the rhesus's orbit is **18.7° to the side by its margin plane and 22.2° by its axis; the human's, same table, 14.5° and 20.8°**. Rhesus minus human: **+4.2° (margin plane) or +1.3° (axis)**. Proposed `orbit_deg` under (b), margin plane: **`{"h": 4.2, "v": 0.0}`** (axis: `{"h": 1.3, "v": 0.0}`; the stand-in is 0). The sample is **6 rhesus skulls (2 male, 4 female), no SD printed**, and the human's own offset changes by 6° between methods, so +4.2° is inside what a change of method moves: this evidence cannot tell the rhesus's orbit from the human's by more than a few degrees. **Vertical: nothing read, [open]**; 0 stays as a named stand-in.

### 1. What the numbers are (definitions read)

- **Orbital convergence** (Cartmill 1970, Ross 1995, Heesy 2004) is "the dihedral angle between the mid-sagittal plane and the plane of the orbital margin" (Cartmill's definition, as quoted by Denion et al. 2015, full text). Kopania and Clark 2025 (full text) measure it as the angle between the plane through three points of the orbital margin (orbitale superius, anterius and inferius, or posterius) and the sagittal plane, citing Heesy 2004 and Ross 1995; Pilatti and Astúa 2017 (full text) compute the same dihedral. **In the Ross and Heesy convention the angle is taken to the posterior half of the sagittal plane, so a margin plane facing straight ahead is 90° and a plane whose normal points θ to the side is 90° − θ**: Denion's Table 3 converts the published values to the anterior half-plane as 180° minus the value (Heesy's human 79.3° appears as 100.7°). So **θ = 90° − convergence**, one orbit against the midline: **no halving**.
- **Shigehara's two angles** are between the two orbits, measured on a top-view drawing (his Figure 1): **A, the orbital axis angle**, the angle between the two orbital axes, an axis being the line from the midpoint of the orbit's width to the lowest point of the optic foramen (after Adachi 1899); **B, the bi-orbital entrance-plane angle**, the angle where the two lines through the orbits' widths (the margin plane seen from above) meet in front of the face, his version of Cartmill's convergence (he says it is close to it, not the same). For a symmetric skull each orbit's axis is **α = A / 2** from straight ahead, and B = 180° − 2θ, so **θ = (180° − B) / 2**. The two orbits are taken as mirror images (a symmetric skull); the angles are in the horizontal projection, so they are the horizontal parts only.
- **The skull is not the animal's posture.** Shigehara's front views were photographed with orbitale and porion on a line (the Frankfurt orientation); the orientation of the top views is not stated in the pages read. An angle read from a top view is the angle in the projection onto the plane the skull lay in: it is the horizontal part of the orbit's direction in the head only if that plane is the head's horizontal, which a skull does not say (the habitual posture is a separate fact, row "Vertical" below).

### 2. The numbers

| Quantity | Value | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|
| Orbital axis angle A, **rhesus** (*M. mulatta*) | **♂ 45.0°, ♀ 44.0°** (pooled by n: 44.3°) | 2 ♂, 4 ♀ | skulls (the table marks photographed specimens; these rows are not marked); top-view construction; means by sex, **no SD** | Shigehara 1996, Table 1 (p. 167) | full text (J-STAGE scan, Japanese) | B |
| Bi-orbital entrance-plane angle B, **rhesus** | **♂ 141.0°, ♀ 143.5°** (pooled: 142.7°) | same | same | same | same | B |
| Orbital axis angle A, **human** (*Homo sapiens*), same table | **♂ 41.1°, ♀ 43.6°** (pooled: 41.6°) | 36 ♂, 10 ♀ | same; modern Japanese skulls (acknowledgments: Shinshu University School of Medicine; the age is not stated in the pages read) | same | same | B |
| B, **human**, same table | **♂ 151.1°, ♀ 150.6°** (pooled: 151.0°) | same | same | same | same | B |
| The human's margin plane by other methods (the spread of the offset being subtracted), as θ | Heesy 2004: convergence 79.3° = θ 10.7°; Denion 2015: 98.1° in the anterior convention = θ 8.1°; Denion's "opening angle" 107.1° = 17.1° (the mean printed beside Winckler's values in Denion's text, taken as his human sample's opening angle); Winckler 1939: orbit entry 15 to 17.5° from the frontal plane | Heesy 2 skulls; Denion 100 skulls (± in the table: SEM, 0.28°); Winckler not given | Heesy: orbital margin plane against the sagittal plane; Denion: neuro-ocular plane, by protractor on skulls | Heesy 2004 as printed in Denion et al. 2015, Table 3; Denion's Table 3 and text (Winckler as quoted there) | secondary for Heesy and Winckler; Denion full text | C (Heesy, Winckler); B (Denion) |
| Convergence of the rhesus, Heesy's table | 73.9° (SD 7.1°) on **6** specimens, binocular overlap 140°, source column "Ross (2000)" | 6 | | Heesy 2004, Table 1 | **seen only in a search engine's summary of a ResearchGate copy of the table, not read**; the earlier page attributes the same 73.9° to Vakkur and Bishop 1963 and Ross 1995 (also a search summary): the two attributions conflict | **kept out of every number below**; C at best |
| Angle between the left and right **visual** axes | 0° in humans and Old World monkeys (Johnson 1901) | | ophthalmoscopy (as quoted) | quoted in Shigehara 1996, p. 176 | secondary, inside the full text | C |
| **Vertical**: frontation or the orbit's elevation | **none read for the rhesus or the human.** Strait and Ross 1999 (29 species filmed): the Frankfurt plane was horizontal in humans and inclined in all non-human primates; nearly all primates, humans included, held their orbits facing "anteriorly and slightly inferiorly"; no angle in the abstract | 29 species | filmed locomotion, angles against gravity | Strait and Ross 1999, *Am J Phys Anthropol* 108:205 | **abstract only, through a fetch tool's summary** | D |

### 3. The arithmetic

Shigehara's table gives means by sex, so the pooled value weights them by n (rhesus 2:4, human 36:10); the sex-matched differences are shown because the two samples' sex ratios differ and the human sexes differ by 2.5° in A.

| | Rhesus ♂ | Rhesus ♀ | Rhesus pooled | Human ♂ | Human ♀ | Human pooled |
|---|---|---|---|---|---|---|
| A (axis angle) | 45.0 | 44.0 | 44.33 | 41.1 | 43.6 | 41.64 |
| **α = A / 2**, the axis from straight ahead | 22.50° | 22.00° | **22.17°** | 20.55° | 21.80° | **20.82°** |
| B (entrance-plane angle) | 141.0 | 143.5 | 142.67 | 151.1 | 150.6 | 150.99 |
| **θ = (180° − B) / 2**, the margin plane's normal from straight ahead | 19.50° | 18.25° | **18.67°** | 14.45° | 14.70° | **14.50°** |

- **(a), the bony measure from straight ahead, lateral +:** margin plane **+18.7°** (♂ 19.5, ♀ 18.3), axis **+22.2°** (♂ 22.5, ♀ 22.0). The human's, same table: +14.5° and +20.8° (the README's section on the orbit says the human's bony axis is about 23° lateral: Shigehara's 20.6° to 21.8° is the same measure, 1 to 2° less).
- **(b), minus the human's from the same table:** margin plane **+4.2°** (pooled; sex-matched ♂ +5.05°, ♀ +3.55°); axis **+1.3°** (pooled; ♂ +1.95°, ♀ +0.20°).
- **Vertical, (a) and (b): [open].** Shigehara measured the horizontal projection only. No skull-plane angle was read, and a skull reference plane is not the animal's habitual head posture (Strait and Ross: the Frankfurt plane is inclined in non-human primates and horizontal in humans), so even a frontation from a source would need that correction, named.
- **The same lead through the Heesy-type value, for scale only (kept out):** 73.9° would be θ = 90° − 73.9° = 16.1°; against Heesy's human 10.7° that is +5.4°, the same few degrees as +4.2° (a different human sample, n = 2).

### 4. Proposed `orbit_deg`

```json
"orbit_deg": {"h": 4.2, "v": 0.0}
```

- **Under (b), margin plane (proposed): h = +4.2°.** It assumes **the lids face along the bony orbit's margin plane normal offset by the human's offset** (the human's lids face about 0° while its margin plane faces +14.5° and its axis +20.8°; the rhesus's lids are taken to face the same amount less than its margin plane's +18.7°). The margin plane is the nearer skull analog of what the lids and the skin face, so it is the lean; the axis reading is beside it: `{"h": 1.3, "v": 0.0}`. **v = 0.0 is the stand-in, not a measurement** ([open]).
- **Under (a)**, without the human's offset: `{"h": 18.7, "v": 0.0}` by the plane, `{"h": 22.2, "v": 0.0}` by the axis. Not consistent with the human at 0, 0 by construction; given for the number a reader may want.
- **Against the current stand-in (alpha minus 5° = 0° h; 0° v):** the proposal is **+4.2° h** (plane) or **+1.3° h** (axis), and 0 in v. (a) is +18.7° or +22.2° from it.
- **How firm:** the human's own margin-plane offset is 8.1°, 10.7°, 14.5° or about 17° depending on the method (a 6° to 9° spread), so +4.2° and +1.3° are inside the noise of the method; the rhesus is 6 skulls with no SD. Fair summary: the rhesus's orbit faces the same way as the human's to within a few degrees, and the stand-in's 0° is within the uncertainty of the number replacing it. The widths of the number are **[open]**: no SD in the source.

### 5. [open], stand-ins and conflicts

- **Vertical (frontation or elevation, reference plane): [open].** Needs Heesy 2004's frontation column (not read), Ross 1995 or Ravosa et al. 2000, or a CT of rhesus skulls with the reference plane named, and the habitual head posture in the same animals.
- **Heesy 2004, Table 1: not read.** Wiley, ResearchGate and PMC pages refused (HTTP 403 or a browser check); the only readable trace is the human 79.3° (n = 2) in Denion 2015's Table 3. **The rhesus row (73.9°, n = 6) is a search-engine summary, unverified.** Ross 1995: not read. **Kopania and Clark 2025** (full text) measured convergence on museum skulls by a dihedral goniometer and their tree has *M. mulatta* and *H. sapiens*, but the values are in their Supplementary Table S1, which was not reached (the GitHub repository they name has scripts only): **needed, because it would be one more same-method rhesus and human pair.**
- **Two definitions, two answers; shown, not averaged:** axis +1.3°, margin plane +4.2°. The PI's open question (the bony axis or the direction the palpebral fissure faces) is not settled by any source; no measurement of the rhesus's palpebral fissure's direction (photographs or photogrammetry of the head) was found.
- **Small samples:** 2 male and 4 female rhesus skulls (one study); strain and age not stated.
- **A secondary quote worth keeping:** Johnson (1901), as quoted by Shigehara, found the left and right visual axes parallel (0°) in humans and Old World monkeys while the orbits' axes diverge by 41° to 45° (this table): the orbit does not look where the eye does, which is why the README's convention X (line of sight straight ahead, alpha carrying the rest) leaves the orbit's direction as a separate number.

### 6. The leads, checked

- **Shigehara 1996 exists** (*Primate Research* 12(2):165-178, open on J-STAGE) and says the orbital axes of Old World monkeys are "between 40° and 50°" (English summary, p. 178). **It is the angle between the two axes, not an orbit's angle from the midline**: each rhesus orbit's axis is about 22° from straight ahead (Table 1: 44.3° pooled). The definition the earlier page lacked is on p. 166.
- **The 73.9° "Heesy" row** is not confirmed (above). The only Heesy figure verified is the human's 79.3° (n = 2), in Denion 2015.

### 7. Sources for this section

- **Shigehara N (1996).** Metrical study of the direction of the orbits in primates. *Primate Research* 12(2):165-178. doi:10.2354/psj.12.165. **Full text** (a scanned PDF, 14 pages, Japanese with an English summary; read as page images, the table from zoomed crops; Table 1, pp. 166 to 169 and 175 to 176). 222 primate skulls of 38 species and 51 specimens of 18 other mammal species (the prosimians partly from published photographs; the rows used here are measured on specimens); specimens from the Japan Monkey Centre, Dokkyo Medical University, Shinshu University (the human skulls), Kyoto University.
- **Denion E, Hitier M, Guyader V, Dugué AE, Mouriaux F (2015).** Unique human orbital morphology compared with that of apes. *Sci Rep* 5:11528. doi:10.1038/srep11528, PMC4480145. **Full text**: Cartmill's definition, Table 3 (Heesy's 79.3° with n = 2, Ross's apes, their own human CA).
- **Kopania EEK, Clark NL (2025).** Mammalian retinal specializations for high acuity vision evolve in response to both foraging strategies and morphological constraints. *Evol Lett*. doi:10.1093/evlett/qrae072, PMC11968189. **Full text** (methods; Supplementary Table S1 not reached).
- **Pilatti P, Astúa D (2017).** Orbit orientation in didelphid marsupials. *Curr Zool*, PMC5804188. **Full text** (the definition only).
- **Strait DS, Ross CF (1999).** Kinematic data on primate head and neck posture. *Am J Phys Anthropol* 108:205-222. **Abstract only**, through a fetch tool's summary.
- **Heesy CP (2004)**, *Anat Rec A* 281:1104, doi:10.1002/ar.a.20116: **citation only** (the macaque row by a search summary; the human row through Denion). **Ross CF (1995)**, *J Hum Evol* 29:201, **not read**.

## 8. Second reading (2026-11-24)

An independent reader re-opened the sources of the headline rows. **All confirmed:** Fernandes 2023 Table 2 (L 19.46 ± 0.56,
ACD 3.45 ± 0.24, KM 52.41 ± 2.74, so Rc 6.44 ± 0.34; the abstract's 19.49 ± 1.24 against the table is a real conflict in the paper);
Lin 2021 Table 1; Casanova 2022; Qiao-Grider 2007 Tables 1 and 2; the interocular figures (Caziot 31 mm; Walton about 34 mm and
"25 to 35 mm"); the abstracts read. Table labels say SD. **Not read:** Miller and Robins (a scanned PDF).

## Reconciliation with the human page (2026-11-24, later)

The core's `docs/eye-population.md` and its `EyePopulation` (`eye_population.hpp`) moved the entry to the eye's rest center
`B` (12.5 mm behind the apex for the human, 1.06 `R`), `R` 11.8, the vertical-to-horizontal ratio 0.82 ± 0.10 (README, *Reconciled with the human
page*). **This section supersedes the entry above for the fields that depend on them** (`pupil_distance`, `cornea_offset`,
`vertical_to_horizontal_ratio`, the stand-in widths); the measured millimetres and the derivation's measured parts stand. What is below loads
with `EyePopulation::from_json` (every field a number), `D` = 1.06 `R` **[assumed: no species' center is measured]**.

```json
{
  "name": "rhesus-macaque",
  "description": "An adult rhesus macaque eye (docs/eye-populations/rhesus-macaque.md). Measured: the globe, the cornea, the entrance pupil, the eyes' distance (4 animals). Stand-ins (the human's, docs/eye-population.md): B's depth, the iris, alpha, the vertical-to-horizontal ratio and the two widths.",
  "radius": {"mean_mm": 9.85, "sd_rel": 0.042},
  "pupil_distance": {"mean": 0.757, "sd": 0.11},
  "cornea_offset": {"mean": 0.406, "sd": 0.1},
  "cornea_radius": {"mean": 0.654, "sd": 0.044},
  "iris_radius": {"mean": 0.5, "sd": 0.0},
  "alpha_deg": {"h": 5.0, "v": 0.0, "sd": 2.0},
  "kappa_deg": {"h": 5.0, "v": 0.0, "sd": 2.0},
  "vertical_to_horizontal_ratio": {"mean": 0.82, "sd": 0.1},
  "eye_distance": {"mean": 3.3, "sd": 0.18}
}
```

Measured here: `radius` (A), `cornea_radius` (B), the `e` inside `pupil_distance` (C), `eye_distance` (C: 4 animals in two papers; its width is surely too narrow). **Stand-ins (D), the human's:** `B`'s depth (1.06 `R`, so `pupil_distance` and `cornea_offset`), their widths, `iris_radius` (0.50), `alpha_deg` (5°, 0°, 2°), `vertical_to_horizontal_ratio` (0.82 ± 0.10). `kappa_deg` (the pupil's axis against the line of sight) is not measured: its stand-in is `alpha_deg`'s, the pupil on the axis.

## Pupil size: minimum and maximum

**Status:** 2026-11-24, draft (the pupil-size round: `pupil_min`, `pupil_max`, README, *The pupil's range*). Every number below was
seen in a text read in this session, except those marked **[recalled, unverified]**. Only rhesus data are in the entry; the one
other-species number (a cynomolgus macaque, *M. fascicularis*) is a labelled stand-in and in no mean.

**In short.** No study read measured the **natural pupil of an awake adult rhesus in bright light or in darkness, in millimetres**.
What exists is (a) the pupil **under ketamine anesthesia in the dark**, 4.4 to 4.7 mm, (b) the **largest constriction of that pupil to a
1 s bright flash**, as a percent of the dark size (young animals), and (c) the **pharmacologically dilated** pupil, 8.39 mm. So:
- **`pupil_max` is the pharmacological maximum** (the only maximum with a size; an animal does not reach it in the dark). The physiological
  maximum in darkness is **[open]**; the dark pupil under anesthesia, 4.6 mm, is only a lower bound of it.
- **`pupil_min` is derived** from a flash-limited constriction of anesthetized nine-month-old animals; it is probably **above** the
  true minimum in steady bright light.
- Both are what a camera sees through the cornea, the **entrance pupil**; the real pupil is 1.16 times smaller (see *Real or apparent*).

### The numbers

How read: **full text** (the paper's words and tables), **abstract only**. SD, not SEM, unless said. "Dark" below is the room light
the paper states, **always with infrared illumination for the camera**. Reliability letters are the README's.

| Parameter | Mean ± SD | n | Method and light | Source | Read | Rel. |
|---|---|---|---|---|---|---|
| **Maximum, pharmacological**: the dilated pupil, diameter | **8.39 ± 0.23 mm**, at 15 min, kept for at least 65 min (the text prints "±" without naming it: **read as an SD**, see the derivation) | **10 rhesus, one eye each**; ages and sex **not stated** for these ten (the five iridectomized monkeys of the same paper: 3, 4, 5, 5 and 11 years) | infrared retroilluminated video pupillography (camera 0.3 m from the eye, 20 infrared diodes), "calibrated images"; ketamine 10 mg/kg + acepromazine 0.5 mg/kg intramuscular, supplemented; head holder, lid speculum, a PMMA contact lens on the cornea during the images; **two 0.1 mL topical doses of 10 % phenylephrine, 2 minutes apart** (four dose protocols were compared in one animal first; this one gave the largest and quickest dilation); the **room light is not stated** | Ostrin and Glasser 2004 (P1), Results, Fig. 2 | full text | B (one study; age not stated) |
| the same animals: increase over their pre-drug size | **3.82 ± 1.01 mm** | 10 | as above ("a mean increase in pupil diameter of 3.82 ± 1.01 mm from baseline") | P1, Results | full text | B |
| **Pre-drug (baseline) pupil**, dark-ish, anesthetized, **derived** | **8.39 − 3.82 = 4.57 mm**; SD about **1.0** (**calc**: `sqrt(1.01² − 0.23²)` = 0.98, assuming the baseline and the maximum are independent) | 10 | as above; ten baseline images over 2 minutes before the drug; the light **not stated** | P1 (arithmetic mine) | full text | C |
| **Dark pupil of the natural eye**, anesthetized (a physiological pupil in darkness, a lower bound of the awake maximum) | **4.67 ± 0.71 mm** (the control animals). The red-light-reared: 4.38 ± 0.60 (n = 18); the blue-light-reared: 3.77 ± 0.88 (n = 18; smaller, P = 0.01: a rearing effect, not used) | **8** (broadband "white" light, the controls), of 46 animals in all; **age 267.7 ± 50.4 days (9 months): juveniles, not adults**; sex not given | ViewPoint (Arrington) infrared eye tracker, 60 Hz, the camera "calibrated before the start of each session"; the right eye (consensual response; the left eye dilated with 1 % tropicamide and stimulated); **baseline in the dark, 4 to 10 s**; ketamine 10 mg/kg + acepromazine 1 mg/kg, a half dose about every 10 min (the authors: heart rate kept at 180 to 200 per minute, "similar to the awake state", so the sympathetic system not suppressed) | Lou et al. 2021 (P2), Table 4 ("mean ± SD") | full text | B (young, anesthetized, one study) |
| **Largest constriction to a 1 s flash**, percent of the dark size, from that baseline | **46.95 ± 8.11 %** to the strongest flash (456 nm "blue", **500 cd/m²**, Ganzfeld 10 mm in front of the left eye, consensual response measured); 44.97 ± 4.90 % at 250 cd/m²; 33.66 ± 5.87 % to a 651 nm "red" 133 cd/m². The red- and blue-reared: 49.17 ± 7.65 % and 44.13 ± 7.85 % at 500 cd/m² (no difference between the groups, P = 0.20) | 8 (controls) | as the row above; "maximum constriction = the baseline minus the smallest diameter during the stimulation, as a percent of the baseline" | P2, Table 4, Methods | full text | B (it is a percent of a diameter; the number is not a size) |
| **Minimum pupil, derived**: the dark size after that constriction | **4.67 × (1 − 0.4695) = 2.48 mm**; SD **0.53** (**calc**, independence assumed) | 8 | the two rows above | P2 (arithmetic mine) | full text | C |
| *a check on the minimum:* the same product for the red- and blue-reared at 500 cd/m² | 4.38 × (1 − 0.4917) = 2.23 mm; 3.77 × (1 − 0.4413) = 2.11 mm; the three groups pooled by n: **2.22 mm** (**calc**) | 8, 18, 18 | | P2 (arithmetic mine) | full text | C |
| Constriction **amplitude** (not a size) in two other juvenile monkeys | "light-evoked pupil constriction of ≈ **3.2 mm** at a retinal irradiance of 14.0 log quanta cm⁻² s⁻¹" (452 to 552 nm, sustained, normal eye); the fit's maximum Pmax = **3.0 mm**; about 2.1 mm after the rod and cone blockade. **The pupil's size before the light is not in the text read**, so no minimum follows | **2 juvenile males** | ISCAN RK406 video pupillometer, 500 Hz, infrared; the fixation target 5 cd/m² at 58 cm; the stimulated right eye dilated with 1 % tropicamide / 2.5 % phenylephrine, the consensual response of the left eye measured; scleral coils | Gamlin et al. 2007 (P3), Results, Fig. 1 and 3 | full text (PDF text layer) | C, **not used** |
| **Stand-in, another species:** the tonic pupil of **awake, head-restrained cynomolgus macaques** in dim light | **3.44 ± 0.53 mm** (the five animals' 3.57, 4.06, 3.42, 2.60, 3.56; the SD is mine) | 5 (four males, 10 to 18 years, mean 13.8): *M. fascicularis*, **not rhesus** | EyeLink Portable Duo, 500 Hz, in mm (the conversion is not described); room about **6 lx**, a silent cartoon on a laptop screen, **median 35 ± 1 cd/m²**; the block without sounds | Selezneva et al. 2021 (P4), Results, Table 1 | full text | D (the stand-in of a related species) |
| Pupil **shape** and **both axes** | **no text read states the shape or gives a width and a height.** Every source gives one "diameter" (a circle assumed by the video devices). Round in light and dark: **[recalled, unverified]** | | | none | | D |
| **Hippus**, the spontaneous spread of the size | **[open]** as a fraction of the size. The only rhesus statement: for 3 to 5 s of very bright constant light "the simian pupil underwent oscillations at frequencies of 0.9 to 1.6 Hz", "similar" to human hippus; **no amplitude** | 3 rhesus | | Pong and Fuchs 2000 (P5), abstract | **abstract only** | C |
| Pupil **in relation to the eye** (iris, cornea, axial length) | **[open]**: nothing read. Against the page's stand-ins only (not a measurement): 8.39 mm is 0.85 of the stand-in iris diameter (0.5 R × 2 = 9.85 mm) | | | | | D |
| **Growth** and age | **[open]**: the pupil was measured at 9 months (P2) and in animals of unstated age (P1); no text read compares ages | | | | | |

**Searched and not usable** (so the next reader need not):
- Full texts read **without a millimetre value** for the rhesus pupil: Machado et al. 2011 (six adult male rhesus, 5.8 to 8.7 years; "dark-adapted
  pupil diameter" was measured at 120 Hz with an ASL video tracker, but only as a percent), Ebitz et al. 2014 (four male rhesus,
  EyeLink II, baseline defined, no absolute size), Durand et al. 2024 (four female rhesus, 8 to 16 years; "horizontal pupil
  diameter"; no millimetre value found by a text search), and a text search of the open-access papers Claron 2022, Hwang 2025, Hassani
  2024, Murphy and Bachevalier 2020, Gacoin 2023, Jiang 2022 and Kronemer 2024 (no sentence with the pupil and a length or a lux).
- **Not read** (the full text could not be fetched: a bot check or an access error; **abstract-level only**): Joshi et al. 2016 (Gold lab, the locus coeruleus and
  pupil), Wang et al. 2012, Lehmann and Corneil 2016, Mitz et al. 2017, **Clarke, Zhang and Gamlin 2003** (the alert rhesus's light
  reflex; abstract: an alpha-1 blocker "resultant miosis", no size), Gamlin et al. 1998 (abstract), Ostrin et al. 2004 (pirenzepine, five
  rhesus; abstract: the pupil "increased 2.02 ± 0.41 mm", the baseline not read), Ostrin and Glasser 2010 (four rhesus; abstract:
  echothiophate −3.07 mm and epinephrine +2.76 mm, "mean ± SEM"; changes only).
- **Pong and Fuchs 2000** (P5; three behaving rhesus; the light reflex measured as the pupil's **area**, in mm²): the abstract was
  read; the full text (403) was not. A search tool's summary quoted "pupillary sizes ranging from 17.8 to 59.17 mm²": **[recalled,
  unverified], not in any text I read, kept out**. As circles the two would be 4.8 and 8.7 mm: a lead, a possible physiological
  range for a reader with the paper.
- One search summary said infant pigtail macaques (*M. nemestrina*, not rhesus) viewed a 27 cd/m² display with natural pupils "about
  6 mm" by photographs (a scanned 1988 paper, which could not be read): **citation only, kept out**.

### Derivation

All of it as the README's, with `R` = 9.85 mm (`sd_rel` 0.042).

**Shape.** No axes exist; the sources treat the pupil as a circle (they report a diameter), and a round rhesus pupil is
**[recalled, unverified]**. So the **area-equivalent diameter** `d_eq = sqrt(width × height)` is **taken equal to the measured
diameter** (width = height). It is an equivalent of a circle assumed, not a measured one.

**The width of the pupil measurement.** For the maximum: 0.23 / 8.39 = 0.0274. The "±" is not named in the text read (the abstract
neither). **Read as an SD**, because as an SEM (n = 10) it would be an SD of 0.73 mm, and then the increase's "± 1.01" would be an
SD of about 3.2 mm, wider than the whole step from 4.6 to 8.4 mm; read as SDs the two fit (a drug ceiling spreads little, the
baselines about 1.0 mm). That is my reading, not a statement of the paper. For the minimum: `d = b (1 − c)`, `b` = 4.67 mm (relative
SD 0.71 / 4.67 = 0.152), `1 − c` = 0.5305 (relative SD 0.0811 / 0.5305 = 0.153); independent: `sqrt(0.152² + 0.153²)` = 0.216, so
0.53 mm. The baseline and the percent probably correlate, so the SD is approximate.

**The fractions** (`d / R`; the SD of a fraction = the fraction × `sqrt((SD_d / d)² + 0.042²)`; this overstates the width of a
fraction whose part and `R` correlate, said once as the README says):
- **maximum** (pharmacological): `d_eq` = **8.39 mm**; 8.39 / 9.85 = **0.852**; × `sqrt(0.0274² + 0.042²)` = 0.0502 gives **0.043**.
- **minimum**: `d_eq` = **2.48 mm**; 2.48 / 9.85 = **0.252**; × `sqrt(0.216² + 0.042²)` = 0.2196 gives **0.055**.

**Real or apparent.** A video camera (and so each source) sees the **entrance pupil**: the real pupil magnified by the cornea. The
spec defines the fields as the **real** pupil's (PLUGINS-SPEC 8.5.4; RENDERED-EYE-SPEC, its `pupil_diameter` row: for Le Grand's eye the
entrance pupil "looks 13 % bigger"). With this page's own measured depth `a` = 3.45 mm and `Rc` = 6.44 mm, `n` = 1.336 (**calc**, the same paraxial
formula as `e`): `M = (n / a) / (n / a − (n − 1) / Rc)` = 0.3873 / (0.3873 − 0.0522) = **1.156**. The numbers above are **as measured
(apparent)**. The real pupil (apparent / 1.156): maximum **7.26 mm = 0.737 R** (SD 0.037), minimum **2.14 mm = 0.218 R** (SD
0.048). No correction is put in the entry below: which of the two the renderer and the pupil finder want is the core's to say.
(Ostrin's images were taken with a plano contact lens on the cornea, which changes the cornea's power in a way not worked out here.)

### The lines of the entry

```json
"pupil_min": {"mean": 0.252, "sd": 0.055},
"pupil_max": {"mean": 0.852, "sd": 0.043}
```

(diameters over `R` = 9.85 mm, **as the camera sees them**; in the real pupil's terms: `pupil_min` 0.218 ± 0.048, `pupil_max` 0.737 ± 0.037.)

**What these are, plainly:**
- `pupil_max` = **8.39 mm is pharmacological** (two doses of 10 % phenylephrine under ketamine); the physiological maximum in
  darkness is **[open]**. The animals' dark pupil under anesthesia, 4.6 to 4.7 mm (0.47 R), is a lower bound for it, not an estimate.
  Under this entry a drawn pupil could reach 8.4 mm; no source read shows an untreated rhesus reaching it.
- `pupil_min` = **2.48 mm is flash-limited and from nine-month-old, anesthetized animals** (a 1 s, 500 cd/m² flash, the pupil of
  the other eye measured): probably **above** the steady-light minimum, so a pupil finder's lower search limit made from it should have
  a margin. The pooled groups give 2.2 mm.
- **What the anesthetic does to the dark pupil was not measured by any source read.** In the alert rhesus an alpha-1 blocker causes
  miosis (Clarke et al. 2003, abstract); acepromazine, in both anesthetic mixtures here, is an alpha-adrenergic blocker **[recalled,
  unverified]**, so the anesthetized dark pupil may be smaller than the awake one, by an unknown amount.
- **No source is a head-fixed awake rhesus in mm.** The nearest, a cynomolgus's 3.44 ± 0.53 mm in a dim room with a screen, is a
  stand-in of another species; it lies between the two ends (and between the anesthetized dark pupil and the minimum).
- **A conflict:** none between rhesus sources (the two dark baselines, 4.57 derived and 4.67 measured, agree within their spreads; they
  share a lab family and the same anesthetic, so they are not independent). The stand-in's 3.44 mm is not a conflict: other species, light,
  state.

### Sources for this section

- **P1** Ostrin LA, Glasser A (2004). The effects of phenylephrine on pupil diameter and accommodation in rhesus monkeys. *Invest
  Ophthalmol Vis Sci* 45(1):215-221. PMC2913435, PMID 14691176. **Full text** (Methods, Results; this section's numbers are from the Results
  text and Fig. 1 and 2 legends; the figures themselves were not seen). The page's source 12 is the same paper, read there as an abstract only.
- **P2** Lou L, Arumugam B, Hung L-F, She Z, Beach KM, Smith EL III, Ostrin LA (2021). Long-term narrowband lighting influences activity
  but not intrinsically photosensitive retinal ganglion cell-driven pupil responses. *Front Physiol* 12:711525.
  doi:10.3389/fphys.2021.711525, PMC8358670. **Full text** (Methods, Table 4).
- **P3** Gamlin PDR, McDougal DH, Pokorny J, Smith VC, Yau K-W, Dacey DM (2007). Human and macaque pupil responses driven by
  melanopsin-containing retinal ganglion cells. *Vision Res* 47:946-954. PMC1945238. **Full text** (a PDF's text layer; the figures
  not seen).
- **P4** Selezneva E, Brosch M, et al. (2021). Comparison of pupil dilation responses to unexpected sounds in monkeys and humans.
  *Front Psychol* 12 (article number 754604, from a search result's address), PMC8732861, PMID 35002851. **Full text.** *M. fascicularis*: a stand-in.
- **P5** Pong M, Fuchs AF (2000). Characteristics of the pupillary light reflex in the macaque monkey: metrics. *J Neurophysiol*
  84(2):953-963, PMID 10938319. **Abstract only** (the full text: 403).
- Not read beyond abstracts or titles: Clarke RJ, Zhang H, Gamlin PDR (2003) *J Neurophysiol* 89, PMID 12611973; Ostrin LA, Frishman LJ,
  Glasser A (2004) *Invest Ophthalmol Vis Sci* (pirenzepine), PMID 15452069, PMC2908322; Ostrin LA, Glasser A (2010) *Exp Eye Res*
  (autonomic drugs), PMID 19782072, PMC3637388.

**Since this section:** the file `populations/species.json` is the source and has the limbus from the *Iris radius and the limbus* section, the pupil range (*Pupil size*), and a `stand_ins` list; read it, not the JSON above.
