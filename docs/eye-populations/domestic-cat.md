# Domestic cat (*Felis catus*), adults: eye population

**Status:** 2026-11-24, draft. Follows the conventions, symbols, derivation formulas and reliability scale of
[README.md](README.md) and the entry schema of
PLUGINS-SPEC 8.5.4. Every number below was
seen in a text that was read; **how each source was read is in section 7** (most of the cat optics literature
of the 1960s and 70s is paywalled or scanned, and several rows rest on an abstract only: those are marked
**C**). Where a source could not be reached, the page says **[open]** and does not fill the gap.

> **Version 2 (2026-11-24, later).** In this page `R` means half the axial length `L/2` (10.32 mm), the pages' working scale, and every fraction below is over it. The entry in `populations/species.json` now has the globe's radius for its scale, **R = 9.89 mm** (the sclera's sphere about B through the limbus), `pupil_offset` −1.54 mm (the cornea is not a sphere out to the limbus: README) in place of the pupil's distance, and every fraction over that R: [README, Version 2](README.md#version-2-the-scale-is-the-globes-radius-2026-11-24-later). The JSON blocks on this page are earlier versions; the measured millimetres do not change.

## 1. In short

The entry, in mm (the fractions are in section 2):

| | Value | What it rests on | Reliability |
|---|---|---|---|
| `L` axial length (apex to retina) | **20.64 mm**, SD 0.72 (3.5 %) | three living-eye studies, 69 adult cats: A-scan/B-mode ultrasound (two, abstracts only) and CT (full text) | **B** |
| `R = L/2` | **10.32 mm** (0.86 of the human 12) | | **B** |
| `Rc` anterior cornea, central | **8.93 mm**, SD 0.44 (an overstatement, see 4) | keratometry in 64 + 18 adult cats and photokeratoscopy in 9 | **B** |
| `a` pupil plane's depth (chamber + cornea) | **4.51 mm**, SD 0.37 | UBM (n 20) and CT (n 24) chamber depth + ultrasound pachymetry (n 18) | **C** (derived) |
| `e` entrance pupil's depth | **3.87 mm** | derived, section 4 | **C** |
| `W` corneal diameter, horizontal | **16.5 mm** (vertical 16.2) | one study, 20 eyes, abstract only | **C** |
| `D` center of rotation behind the apex | **11.61 mm = 1.125 `R`** | **[assumed]**, the human's fraction; **no measurement exists for the cat** | **D** |
| `D − e` pupil distance | **7.74 mm** | derived from the assumed `D` | **D** |
| `α` alpha, **area centralis convention** (the line of sight through the area centralis against the optic axis; the optic axis is **temporal** of it, as in the human) | **h = 16°**, v **[open]** (stand-in 0) | one study of 23 cats of all ages, abstract only; no spread given | **C** |
| `IED` between the eyeballs' centers | **34.7 mm** | **stand-in**: skull landmarks from two studies, not a measurement of the eyes | **D** |
| `ρ` vertical-to-horizontal ratio | 0.91 | **[assumed]**, the human's draft; no measurement | **D** |
| `α`, **head-forward convention** (the optic axis's direction in the head at rest) | **[open]**; by derivation (section 4) it is **16° minus half the convergence of the visual axes**, which no source I could read gives | no source gave an azimuth and elevation of the resting optic axis | |

**Solid:** the globe (`L`, and with it `R`: three studies agree within 0.6 mm), the cornea's radius (`Rc`:
three studies within 0.3 mm). **Stand-ins:** `D`, `ρ`, alpha's vertical part and its width, `IED`.
**Not found:** the center of rotation (nor any two-center or translation measurement during saccades), the
optic axis's resting direction in the head (the other alpha), the interocular distance, the refractive indices of the cat's cornea, aqueous and lens, the
lens's radii, the pupil's size in infrared or dim light.

**Where the cat does not fit the model** (said plainly, details in section 5): its **alpha is about 16°**, not
the human's 5° (the area centralis is far off the optic axis, and it is a streak, not a fovea; two conventions for
the cat's alpha are in section 4, the page's entry takes the area centralis one); its **lens is
about 39 % of the axial length** (the human's about 17 %) and its cornea is **0.80 `R` in radius at the limbus**
(the human's 0.49); its **pupil is a vertical slit** in light, which a circular pupil cannot draw; and a
**tapetum** lights the fundus where the renderer has a dark pupil.


![The cat eye model drawn to scale from its entry](../images/eye-populations/domestic-cat.svg)

*The cat eye model to scale (`make_figures.py`, from `populations/species.json`): the right eye from above and the two eyes in the head. Orange: stand-ins, the human's numbers carried over. The lids and the iris's root are the renderer's human ones, scaled by R / 12.33, not this species'.*

## 2. The entry (draft)

*Superseded in part (2026-11-24, later): the fields that depend on the rest center `B` and the human's vertical-to-horizontal ratio are in the last section, **Reconciliation**; this entry is as first drafted, from the spec of that morning.*

```json
{
  "name": "domestic-cat",
  "description": "An adult domestic cat (Felis catus) eye, draft. Globe, cornea, chamber and limbus measured; the center of rotation, the vertical-to-horizontal ratio, the eyes' distance and alpha's vertical part and width are stand-ins.",
  "radius":         {"mean_mm": 10.32, "sd_rel": 0.035},
  "pupil_distance": {"mean": 0.750, "sd": 0.091},
  "cornea_offset":  {"mean": 0.259, "sd": 0.098},
  "cornea_radius":  {"mean": 0.866, "sd": 0.053},
  "iris_radius":    {"mean": 0.800},
  "alpha_deg":      {"h": 16.0, "v": 0.0, "sd": 2.0},
  "kappa_deg":      {"h": 16.0, "v": 0.0, "sd": 2.0},
  "vertical_to_horizontal_ratio": {"mean": 0.91, "sd": 0.04},
  "eye_distance":   {"mean": 3.36, "sd": 0.10}
}
```

Which values are stand-ins: `cornea_offset` and `pupil_distance` depend on `D = 1.125 R` **[assumed]** and carry
the human draft's 0.083 `R` width for it; `alpha_deg.v` (0) and `.sd` (2.0) are the human's, because the source
gives neither; `vertical_to_horizontal_ratio` is the human draft's; `eye_distance` is the skull-landmark stand-in. `kappa_deg` (the pupil's axis against the line of sight) is not measured for the cat: its stand-in is `alpha_deg`'s numbers, the pupil on the axis. **Laterality is alpha**
(README, "How lateral the eye looks: alpha"), no other field: this entry's `alpha_deg.h = 16°` is in the **area
centralis convention** (the line of sight is the line through the area centralis; the optic axis is temporal of it
by 16°, the same sign as the human's 5°); the head-forward convention's number (the optic axis's direction in the
head at rest) **cannot be given from the sources found** (row 20, section 4, section 6). The spread of alpha
across cats is not in any source I could read, so `sd = 2.0` is the human's, which is very likely too narrow for
an angle three times as large.

## 3. The numbers

Mean ± SD of **animals** unless said. "n" is cats / eyes. All ± are SD where the source says so; where the
text I saw does not label the ± it says "± not labelled". Units converted from cm where the source gave cm.

| # | Parameter | Symbol | Mean ± SD | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|---|---|
| 1 | Axial length, apex to fundus | `L` | **20.3 ± 0.4 mm** (2.03 ± 0.04 cm, right eye; left 2.03 ± 0.05) | 24 cats (12 domestic shorthair, 12 brachycephalic; 12 M, 12 F), adults, age 39.5 ± 12.4 months (20 to 60) | CT, 64-slice, 0.625 mm slices, **awake, no sedation**, multiplanar: "from the maximal distance of the corneal epithelium to the fundus"; shorthairs alone 2.02 ± 0.03 | Yuwatanakorn 2021, Table 2 | full text | **A** |
| 2 | same | `L` | **20.91 ± 0.53 mm** | 25 live adult mixed-breed cats | ultrasonic biometry (probe, mode and sound velocities not seen) | Gilger 1998 | abstract only | C |
| 3 | same | `L` | **20.7 ± 1.0 mm** ("anterior to posterior dimension of the globe", ± SD: the abstract's own label) | 20 Persian cats (40 eyes) | B-mode ultrasound, probe not stated | Mirshahi 2014 | abstract only | C |
| 4 | same, **left out of the mean** | `L` | 19.75 ± 1.59 mm | 98 cats (196 eyes), **kittens (2 months) to adults pooled**; refractive study | A-mode ultrasound | Konrade 2012 | abstract only | C |
| 5 | same, **left out of the mean** | `L` | 22.8 ± 0.1 mm (1 month after PRK), 22.9 ± 0.2 (3 months); "not significantly different from preoperative"; the preoperative value and the n for it are not in the text | cats of a PRK study (n for this measure not stated) | partial coherence interferometry (IOLMaster), anesthetized | Nagy 2007 | full text (not confirmed by a second reader) | C |
| 6 | Globe's equatorial width, horizontal; height | | 19.9 mm (GW 2.00 ± 0.08 right, 1.98 ± 0.07 left cm); 20.2 mm (GH 2.02 ± 0.05 cm both) | as row 1 | CT: GW "from the medial to the lateral aspect of the globe fundus", GH retina-choroid-sclera to the same | Yuwatanakorn 2021, Table 2 | full text | A |
| 7 | Anterior corneal radius, mean of the two principal meridians, central | `Rc` | **8.82 ± 0.49 mm**, all ages (R1 8.95 ± 0.53, R2 8.68 ± 0.46; R1, R2 are the flattest and steepest meridians, not necessarily horizontal and vertical); right and left eyes equal. **Cats older than 2 years (the abstract's age): group means 8.80 to 8.99; under 1 year (n 9): 8.04; 1 to 2 years, females, Table 3: 8.64**; derived adults-only mean **8.93** (section 4) | 73 cats (146 eyes), 2 months to 18 years (mean 6.9 ± 5.4), 3.8 ± 1.3 kg, 78 % mixed breed; 64 are over 1 year | **awake**, handheld autokeratometer-refractor (HandyRef-K, Nidek), at least 3 readings per eye averaged; keratometric index not reported | Kawasaki 2021, Table 1 and text | full text | **B** (adults-only value C) |
| 8 | same | `Rc` | **8.84 ± 0.20 mm** (38.20 ± 0.84 D); Galilei 8.80 ± 0.19 mm (38.37 ± 0.83 D) | 18 mixed-breed cats (36 eyes), 18 to 48 months, 10 M, 8 F | autokeratometer; Galilei (devices as named in the abstract). The 8.84 mm to 38.20 D conversion is a keratometric index of 1.3375: 0.3375 / 8.84 = 38.18 D | de Andrade Ramos 2023 | abstract only | C |
| 9 | same | `Rc` | **9.06 mm (steeper meridian), 9.20 mm (flatter)**, mean 9.13; no SD in the abstract; corneal astigmatism 0.61 D; shape factors 0.33 and 0.31 as printed (definition not read) | 9 unanesthetized cats | photokeratoscope (Wesley Jessen PEK 2000) | Carrington and Woodward 1984 | abstract only | C |
| 10 | Anterior radii by OCT, **cross-check only** | | epithelial surface 8.96 ± 0.9 mm; stromal interface 8.9 ± 0.8; endothelium 8.1 ± 0.4 (central 6 mm, before PRK) | **2 eyes** (a PRK subgroup), ± of two eyes is not a spread | anterior-segment OCT, anesthetized | Nagy 2007 | full text | C |
| 11 | Central corneal thickness | CCT | **623.03 ± 48.17 μm**; Galilei 617.34 ± 53.38 μm | 18 cats (36 eyes) | ultrasonic pachymeter; Galilei | de Andrade Ramos 2023 | abstract only | C |
| 12 | same | CCT | 575 ± 53 μm | cats of the PRK study (n not seen) | anesthetized; pachymeter or OCT (same by the text) | Nagy 2007, Table 1 | full text | C |
| 13 | same | CCT | 0.755 ± 0.33 mm **as printed** (the SD is evidently misprinted or the method differs: 0.33 is 44 % of the mean; not used) | 17 eyes | not in the abstract | Carrington and Woodward 1986 | abstract only | C |
| 14 | Perilimbal corneal thickness (not central) | | 590 ± 72 μm (range 350 to 680) | 20 eyes of 20 adult domestic shorthairs (5.5 ± 3.15 years, 5.32 ± 0.85 kg) | ultrasound biomicroscopy, anesthetized; epithelium at the limbus to endothelium | Kim 2026, Table 2 | full text | B |
| 15 | Corneal diameter, **horizontal** (= `W`) | `W` | **16.5 ± 0.60 mm** (± not labelled) | 20 eyes (animals not stated) | photographic; ages not reported | Carrington and Woodward 1986 | abstract only | **C** |
| 16 | Corneal diameter, vertical | | 16.2 ± 0.61 mm; horizontal larger than vertical, p < 0.001, paired t | same 20 eyes | same | same | abstract only | C |
| 17 | Anterior chamber depth, **endothelium to anterior lens capsule** | | **4.11 ± 0.32 mm** (range 3.60 to 4.65) | 20 eyes of 20 adult domestic shorthairs | UBM (VuPAD, water-filled cover), anesthetized (propofol, isoflurane), dorsal, **no cycloplegia**; scanned in angle-detail mode at the 12 o'clock limbal position (the text I read does not say the chamber depth is the central one) | Kim 2026, Tables 1 and 2 | full text | **B** |
| 18 | same definition ("corneal endothelium to the anterior lens capsule") | | **3.7 ± 0.3 mm** (0.37 ± 0.03 cm right, 0.37 ± 0.04 left; shorthairs 0.36) | 24 cats, **awake** | CT | Yuwatanakorn 2021, Table 2 | full text | B |
| 19 | Anterior chamber, **definition not seen** (cornea included or not: unknown), **left out** | | 5.07 ± 0.36 mm (Gilger, 25 live cats); 4.1 ± 0.7 (Mirshahi, 20 Persians); 4.66 ± 0.86 ("anterior chamber length", Konrade, kittens included) | | ultrasound | Gilger 1998; Mirshahi 2014; Konrade 2012 | abstracts only | C |
| 20 | **Optic axis's resting direction in the head** (azimuth + lateral, elevation; the source's reference plane): the head-forward alpha's source | `α` (head-forward) | **[open]**: no source gave a number of this kind, (a) resting position, (b) orbit axis or (c) target-based. What exists: section 5.1 | | | | | |
| 21 | Lens thickness | | 8.5 ± 0.3 mm (0.85 ± 0.03 cm); 7.77 ± 0.23 mm (Gilger, same cats as row 2, assumed); 7.7 ± 0.5 mm (Mirshahi, Persians). The awake CT lens is thicker by 0.7 mm: possibly accommodation (an inference, not measured) | 24; 25; 20 | CT awake; ultrasound; B-mode | Yuwatanakorn 2021; Gilger 1998; Mirshahi 2014 | full text; abstracts | B |
| 22 | Vitreous chamber depth | | 7.6 ± 0.4 mm (CT: 0.76 ± 0.04 right, 0.74 ± 0.04 left cm); 8.2 ± 0.4 (Mirshahi); 7.92 ± 0.86 (Konrade, kittens in) | 24; 20; 98 | as above | as above | | B / C |
| 23 | Posterior nodal distance, the cat's eye | | **12.50 mm** as used by Kang and colleagues "taking 12.50 mm as the posterior nodal distance for the cat's eye"; another paper's "1 mm on the retinal surface corresponds to 4.6° of visual angle" is 12.45 mm. Source cited: Vakkur et al. 1963 | | | Kang 2009 and another paper, **in the citation contexts** | **citation only** | C |
| 24 | Aqueous index; cornea index; lens index; lens radii | | **[open]**: not found (Vakkur and Bishop 1963's schematic eye and Hughes 1976 hold them; neither was readable) | | | | | |
| 25 | Center of rotation behind the corneal apex; two centers or a vertical/horizontal reach difference; translation during saccades | `D`, `ρ` | **[open]**: none found for the cat (section 5.2). `D = 1.125 R = 11.61 mm`, `ρ = 0.91`: **[assumed]**, the human's | | | | | D |
| 26 | Angle between the pupil's axis and the visual axis (line of sight through the area centralis), each eye, area centralis convention: **the angle the model calls alpha** (the line of sight against the optic axis; the source measured it from the pupil's axis, taken here as the optic axis, and kappa proper, the pupil's own axis, is not separately measured) | `α` (area centralis) | **about 16° in adults** (about 25° at 14 days); the visual axes of the cats are **convergent** at all ages while the pupillary axes diverge, so the line of sight lies **nasal** of the pupil's axis, i.e. the optic axis **temporal** of it (my reading of the abstract; **vertical part not given, no SD, adult n not given**) | 23 normally reared cats, 14 days to adult (the adult n is not in the abstract) | pupil photographs for the pupillary axis; visual axis by mapping receptive fields in cortical area 17 of paralyzed cats | Olson and Freeman 1978 | abstract only | **C** |
| 27 | Interocular distance (between the eyeballs' centers) | `IED` | **[open]** for the eyes. **Stand-in 34.7 mm** = interorbital distance + orbit width (section 4), SD 1.0 mm from the bone measurements alone | 5 skulls (orbit, bizygomatic width); 10 shorthairs from a CT/MRI archive (relative interorbital distance) | bony landmarks | Persian-cat craniofacial study 2026; Schmidt 2017 | full texts (tables partly) | D |
| 28 | Palpebral fissure length (noted only) | | **20 ± 2 mm** (2.0 ± 0.2 cm) | 53 healthy adult cats, 5 breeds | caliper, medial to lateral canthus | Oksa-Minalto 2023 | abstract only | C |
| 29 | same, **disagrees** | | 27.8 ± 2.7 mm | 37 cats | sliding calipers | Stades 1992, **cited in a search-engine summary only** | citation only | not used |

## 4. Derivation

Adults, living eyes, the README's conventions. `n_w` is the n-weighted mean; the pooled SD is
`sqrt( Σ n (sd² + (mean − M)²) / Σ n )`, so it includes the spread between studies.

**`L` and `R`.** Rows 1, 2, 3 (adult, apex to retina, living): (24 × 20.3 + 25 × 20.91 + 20 × 20.7) / 69 =
**20.64 mm** (CT right eye 20.3; the CT's numbers are printed to 0.01 cm = 0.1 mm). Pooled
SD **0.72 mm** (the studies' means differ by 0.26 mm as a spread of means; the animals' SDs are 0.4, 0.53, 1.0).
`R = L / 2 =` **10.32 mm**, `sd_rel = 0.72 / 20.64 =` **0.035** (the human draft's is 0.05). **Left out:** row 4
(kittens in the sample; an adults-only value may be in the full text, which I did not read) and row 5 (see section 6: it
disagrees by 2 mm; the IOLMaster is an optical-path method that assumes the human eye's average index, which is general
knowledge and not from the paper; the number of cats and the preoperative value are not in the text I read).

**`Rc`.** The adults-only mean of Kawasaki (the paper prints the all-age mean 8.82, n 73, and the under-1-year mean
8.04, n 9): (8.82 × 73 − 8.04 × 9) / 64 = **8.93 mm** (derived: the arithmetic uses two printed means; the
paper's adults-only groups range 8.80 to 8.99, consistent). n-weighted with de Andrade Ramos (8.84, n 18) and
Carrington and Woodward (9.13, n 9): (64 × 8.93 + 18 × 8.84 + 9 × 9.13) / 91 = **8.93 mm**. Width: pooled SD of
the two studies that give an SD, **0.44 mm**: Kawasaki's 0.49 includes the nine kittens (8.04 mm) and a handheld
instrument in awake cats, de Andrade Ramos's 0.20 does not, so **0.44 overstates the adults' spread** (stated, not
corrected). `cornea_radius = Rc / R =` 8.93 / 10.32 = **0.866**; width `0.866 × sqrt((0.44/8.93)² + 0.035²) =` **0.053**.

**`a`, the pupil plane's depth.** Chamber depth (endothelium to lens capsule) n-weighted over rows 17 and 18:
(20 × 4.11 + 24 × 3.7) / 44 = **3.89 mm** (pooled SD 0.37; the two differ by 0.41 mm: the CT cats were awake,
the UBM cats anesthetized without cycloplegia; the lens is 0.7 mm thicker in the awake CT cats: row 21: the
difference may be accommodation, which is an inference, not a measurement). Plus the central corneal thickness
**0.623 mm** (row 11; ultrasound, n 18) = **a = 4.51 mm**; the width adds the CCT's 0.048:
`sqrt(0.37² + 0.048²) =` **0.37 mm**. This assumes, as for Le Grand, that the pupil plane is at the anterior lens
(**[open]** whether the pupil margin lies on the lens in the cat).

**`e`, the entrance pupil.** `e = 1 / (n/a − (n − 1)/Rc)`, `n = 1.336`: n/a = 1.336 / 4.509 = 0.29627;
(n − 1)/Rc = 0.336 / 8.93 = 0.037626; difference 0.25864; **`e = 3.87 mm`** (for Le Grand: 3.05, the check). The
cat's aqueous index is not known to me (row 24): 1.336 is the human's, **[assumed]**. Width of `e`: from the
derivatives (de/da = 0.98, de/dRc = −0.063): `sqrt((0.98 × 0.37)² + (0.063 × 0.44)²) =` 0.37 mm.

**`D`, `cornea_offset`, `pupil_distance`.** No measurement of the center of rotation exists in the sources found:
`D = 1.125 R =` **11.61 mm [assumed]**. `cornea_offset = D − Rc = 11.61 − 8.93 =` 2.68 mm = **0.259 `R`**.
`pupil_distance = D − e = 11.61 − 3.87 =` 7.74 mm = **0.750 `R`**. Widths: `pupil_distance`:
`sqrt((0.375 × sqrt((0.37/3.87)² + 0.035²))² + 0.083²) =` **0.091** (the first part is the measured spread of `e/R`,
0.038; 0.083 is the human draft's width for `D`, a stand-in); `cornea_offset`: `sqrt(0.053² + 0.083²) =` **0.098**.

**Cross-check of the spherical cornea against the globe (not an independent measurement of `D`).** The renderer
meets the cornea's cap with a sclera sphere at the limbus. With `D = 11.61`, `Rc = 8.93` and the limbus's radius
8.25 mm: the cornea's center is at 11.61 − 8.93 = 2.68 mm from the center of rotation, the limbus is at
2.68 + sqrt(8.93² − 8.25²) = 6.10 mm, so the sclera sphere through the limbus has radius sqrt(6.10² + 8.25²) =
**10.26 mm**, the globe's own radius `R` = 10.32 within 0.06 mm. With the center of rotation at the globe's
center (`D = R`) it would be 9.53 mm. The cap's sagitta is 5.51 mm. The cat's cornea flattens to the periphery
(shape factors 0.33 and 0.31 in row 9), so a sphere of the central radius is deeper than the real cornea: the
number is a consistency check of the draft's geometry, nothing more.

**`iris_radius = W / 2 R =`** 8.25 / 10.32 = **0.800** (`W` = the horizontal corneal diameter, 16.5 mm; the
cornea is 0.80 of the globe's diameter L). No width (the iris isn't fitted).

**`alpha`: two conventions, and which the entry takes.** The cat has an area centralis in a visual streak, not a
fovea (McIlwain 1977), so alpha depends on what "line of sight" means (README, "How lateral the eye looks: alpha"):
1. **Area centralis convention (the entry's):** the line of sight is the line from the area centralis through the
   eye's nodal point, the optic axis the pupil's (the source's stand for it). This is alpha (kappa proper, the pupil's own axis, is not separately measured), and the one number the
   sources give: **about 16° in the adults**, each eye (row 26, Olson and Freeman 1978, abstract only). Its sign:
   the pupillary axes diverge and the visual axes converge, so the line of sight is nasal of the pupil's axis: the
   optic axis is **temporal** of the line of sight, **the human's sign**: `h = +16°`. As I read the abstract
   (through Europe PMC; not a quotation), the fall of the pupillary divergence with age is attributed to the angle
   between the pupillary axis and the visual axis in each eye getting smaller, which fits an angle taken in the
   horizontal plane (an inference from the wording; **[assumed]** that all of the 16° is horizontal).
2. **Head-forward convention:** the line of sight is the direction the eye sees straight ahead in the head at rest,
   so alpha is the optic axis's own direction in the head at rest (the orbit's axis, the eye's resting position). **No
   source gave that** (section 5.1). A relation does follow from the abstract. For one eye, call `α` the 16° above, `φ`
   the azimuth of its line of sight in the head at rest (+ lateral), `φ_opt` the azimuth of its optic axis:
   `φ_opt = φ + α`; the head-forward alpha is `φ_opt` itself, the optic axis's angle from straight ahead. In the paralyzed adult the visual axes
   **converge**, so `φ < 0`: if the convergence angle is `γ` and the eyes are symmetric (**[assumed]**), `φ = −γ/2` and
   the optic axis is at `φ_opt = α − γ/2` from the midline, and the two pupillary axes diverge by
   `δ = 2α − γ`. The paper measured `δ` (from photographs) and `γ` (from receptive fields), but neither adult
   value is in the abstract. **So the head-forward alpha is 16° minus half the convergence, below 16°, the amount
   unknown: [open]**. Whether a paralyzed, anesthetized cat's resting eyes are its natural rest is itself not known.

The entry takes the **area centralis convention**, the only one with a number: `h = +16°`. **`v`:** the vertical
part of the angle is **not in any source I could read**; `v = 0` is the human's, a **stand-in**, and the cat's
area centralis lies on the retina's visual streak, so a vertical part is not excluded. **Spread:** no source gives
the SD of alpha across cats (the abstract gives a mean at two ages and 23 cats of all ages), `sd = 2.0` is the
human draft's **stand-in**, and the README notes that a species whose alpha is tens of degrees needs a width that
is the spread of that direction in the animals (and of the head's posture): **[open]**. The fit's prior with
`16 ± 2°` is therefore tighter than the evidence supports, and an eye of the head-forward convention would be a
different entry (`h` below 16°).

**`eye_distance`.** Interorbital distance (the "minimum distance between the most medial parts of the orbit") =
relative interorbital distance 0.15 × skull width (bizygomatic) 69.01 mm = 10.35 mm (the two numbers come from
**different** samples: 10 shorthairs by CT and 5 shorthair skulls) plus the horizontal orbital diameter (medial
to lateral margin of the orbital opening) 24.37 mm = **34.7 mm**, assuming the globe's center is at the middle of
the orbital opening (**[assumed]**: the orbit is not a closed ring in the cat, two of five skulls had a complete
margin). `eye_distance = 34.7 / 10.32 =` **3.36 `R`**. Width: `sqrt((10.35 × sqrt((0.008/0.15)² + (2.54/69.01)²))² +
0.79²) =` 1.0 mm = **0.10 `R`**: **the bone's spread only; the assumption's error is several mm and is not in
the width.** A measured interocular or interpupillary distance (photographs of live cats with the corneal
diameter as the scale, or CT of the globes) would replace it.

**`rho`.** 0.91 ± 0.04: the human draft's; no cat measurement.

## 5. Known, noted only (out of scope for the first plugin)

**5.1 Where the optic axis points in the head at rest (row 20: the head-forward alpha's source).** The README asks for
the azimuth and elevation of the optic axis, the reference plane, and which of (a) the resting position, (b) the
orbit's axis, (c) a target-based direction the source gives, and whether it is the optic axis or the line of sight.
**No source gave an azimuth and elevation of the cat's optic axis in the head.** What was found, by kind:
- **(a) the eye's resting position:** Harris, Goltz and Steinbach 1993 studied "the effect of gravity on the
  resting position of the cat's eye" in a paralyzed cat (orientation steps of 45° in roll and pitch; eye rotation
  toward the lowest orbit 0.55° on average in roll; vertical rotation ±1.42° and torsion ±1.3° in pitch; **eye
  translation: 0.72 mm temporal in forward pitch, 0.23 mm vertical when upside down**). The absolute direction is not
  in the abstract (abstract only). This is also the only measurement of the cat's eye **translating**, by gravity
  and not in saccades, and for one animal.
- **(b) the orbit's axis:** none read at its source. A comparative table (a PMC table, read only through a
  search-engine summary, citing Heesy 2004) lists the cat as having an **orbital convergence of 66.3°** and a
  **binocular overlap of 98 to 120°**; Gaillard 2023 (full text) quotes Heesy 2004 for an estimated binocular
  field of about 120° for *Felis*. I did not read what Heesy's "convergence" is measured against or how the
  reference plane is set; **not a direction in the head frame, not used.** IMAIOS's vet-anatomy page defines the
  "angle of orbital axes" but gives a value only for the dog (about 60°); none for the cat.
- **(c) target-based or the axes' relation:** Olson and Freeman 1978 (abstract): the **visual axes of cats of all
  ages are convergent**, the pupillary axes diverge (the divergence shrinks over the first 2 months), and the angle
  between each eye's pupillary axis and its visual axis is about 16° in adults (row 26). The adult angles
  themselves are not in the abstract. Cooper and Pettigrew 1979 (abstract): average net **intorsion of 9°** between the
  paralyzed cat's two eyes, from slit-pupil photographs (a torsion, not a direction). Stryker and Blakemore 1972
  ("Saccadic and disjunctive eye movements in cats"): a search-result summary says the cat's eyes deviate up to 20°
  from the midline (**citation only**; abstract not available to me).
- **Reference plane:** the cat visual physiology (Bishop, Kozak and Vakkur 1962) works with an "axis and plane of
  reference" tied to the optic discs; its numbers were not readable (scanned). In a recent citation context the optic
  disc lies at azimuth 14.6° and elevation −6.5° relative to the area centralis (J Neurosci 1988, in a citing
  summary; signs not interpretable without the source) and elsewhere the area centralis is "at an azimuth of 15 and
  an elevation of 6" (a 2008 paper's context): these are positions in the visual field in the physiology's
  convention, **not an optic axis in the head's frame**, and not used.

**5.2 The center of rotation.** Searched: "center of rotation" and "axis of rotation" with the cat and the eye in
Europe PMC (abstracts, and open full texts), cat vestibulo-ocular and linear-VOR papers (Angelaki and Anderson
1991; Baker et al. 1988: their abstracts give no eye-center number), scleral-coil and video eye-tracking papers.
**None gave a cat eye's center of rotation, a distance behind the cornea, two centers, or the eye's translation
in saccades** (the one translation measurement is the gravity one above). Candidates not reached: Hughes 1977
(*Handbook of Sensory Physiology*), Vakkur and Bishop 1963.

**5.3 Pupil.** A **vertical slit in light**, round and large when dilated; its area changes about **135-fold** in the
cat (against about 15-fold for the human's), Banks et al. 2015, Introduction and "Control of retinal illumination"
(full text; they cite two sources for it, not read). The slit's axis follows the retina's visual streak: in five
paralyzed, anesthetized cats the streak's tilt from the horizontal equalled the pupil's tilt from the vertical to
within 1 to 2° (to 0.5° in the three cats with lesions as a check), McIlwain 1977 (abstract only). Sizes: with
phenylephrine in anesthetized cats the pupils dilated "beyond 12.0 mm", and the largest pupil obtainable in awake,
fixating cats under the aberrometer was "usually 8.0 to 9.0 mm" (Nagy 2007; the light was not stated); an older
maximum pupil area of 230 mm² (LaMotte and Brown 1970, via a citing paper; a 17 mm circle's area) is **citation
only**. **The pupil's diameter under infrared or dim light, and the slit's width in light: [open].**

**5.4 Lids.** Palpebral fissure **length 20 ± 2 mm** (53 adult cats, 5 breeds, caliper, abstract only), against
**27.8 ± 2.7 mm** in an older study (37 cats, cited in a search-engine summary, not seen); the fissure's height:
**[open]**.

**5.5 How the cat's eye differs from the scaled Le Grand eye the renderer draws**, said plainly:
- **A smaller globe, a bigger cornea:** the globe is **nearly spherical, 20.3 (axial) × 19.9 (horizontal) × 20.2
  (vertical) mm** (CT, row 6); the horizontal corneal diameter is 16.5 mm, 0.80 of the globe's diameter, against
  the human's 11.7 / 24 = 0.49. The cornea's central radius is 0.866 `R` (the human's 0.65). The limbus is almost
  round (horizontal 16.5, vertical 16.2 mm).
- **A very thick lens:** 7.7 to 8.5 mm, **0.37 to 0.41 of `L`** (about 39 % at the mean), against the
  human's 4 / 24 = 0.17; the vitreous is 7.6 to 8.2 mm. The lens's size, radii and index (the renderer uses
  Le Grand's 1.42 and a front at 3.6 mm in the human) **are not in the sources found**: scaling the human lens
  (4.0 mm) by `R` would give 4.0 × 10.32 / 12 = 3.4 mm for the cat, less than half the measured thickness.
- **A deeper chamber relative to the globe:** `a / L = 0.22`, the human's 0.15; the entrance pupil lies 3.87 mm
  behind the apex, 0.375 `R` (human 0.25 `R`).
- **Alpha 16°, a streak and not a fovea:** the cat has an area centralis in a visual streak (McIlwain 1977, above);
  the human fit's alpha of 5° ± 2° would be 11° off.
- **Slit pupil and a tapetum:** the renderer's pupil is a circle and its fundus dark; the cat's is a slit in light
  with a reflective tapetum behind the retina (a 1979 method of eye-position monitoring uses "tapetal reflection" to image
  the fundus, source 26 in section 7; abstract only), so the fundus can light the pupil where the renderer's is dark
  (not measured here).
- **Indices:** the cornea's and the aqueous's index for the cat: **[open]**; 1.336 is the human's (`e` above uses it).
- **Frontal eyes, diverging optic axes:** the cat's visual axes converge (binocular overlap 98 to 120° in a
  comparative table, source 30 in section 7, citation only) while the pupils' axes diverge: that is the 16° alpha
  above, carried by `alpha_deg`, no other field; the resting direction of the optic axis in the head is **[open]**.

## 6. [open]

1. **The optic axis's resting direction in the head** (azimuth, elevation, reference plane; the head-forward
   alpha): no source. Needed: the full text of Bishop, Kozak and Vakkur 1962 (axis and plane of reference), Olson and
   Freeman 1978 (adult pupillary divergence `δ` and visual-axis convergence `γ`, each with n and SD), Sherman 1972,
   Hughes 1976 and 1977, or CT/MRI of the orbit axes with the head's plane named.
2. **The center of rotation**, one center or two, and any translation in saccades: no measurement for the cat.
   Needed: coil or video calibrations of the cat's eye radius of rotation, MRI of the eye in the orbit.
3. **Alpha, area centralis convention**: the vertical part, the adults' n and the SD across cats (Olson and Freeman's
   full text; Bishop et al. 1962); whether the 16° is all horizontal, as taken here.
4. **The interocular distance**: a measured distance between the eyes' centers (or pupils) in adults; the stand-in
   rests on two bone studies and one assumption.
5. **The schematic eye's own numbers** (Vakkur and Bishop 1963; Vakkur, Bishop and Kozak 1963; Hughes 1976): the
   lens's radii, thickness, index, the cornea's and aqueous's indices, the posterior nodal distance (12.50 mm only
   as quoted by a later paper).
6. **Axial length: 20.3 to 20.9 mm (CT, ultrasound) against 22.8 mm** (IOLMaster, Nagy 2007): not explained. The
   IOLMaster measures to the retinal pigment epithelium by optical path and assumes the human eye's group index, and
   the cat's eye has a lens twice as thick as the human's; that would not, by itself, account for 2 mm (my estimate:
   the index error is about 1 %, 0.2 mm). The n and the cats' size in the PRK study are not in the text I read.
   Needed: a second interferometry or MRI measurement.
7. **The chamber depth: 3.7 (CT, awake) to 5.1 mm** (Gilger, definition not seen): awake against anesthetized, or
   different landmarks; the lens's thickness moves the other way (8.5 against 7.7 to 7.8 mm). Needed: the same cats
   measured awake and anesthetized, or the ultrasound methods of Gilger 1998 and Mirshahi 2014 (probe, whether the
   cornea is in the "chamber").
8. **Corneal diameter**: one study, 20 eyes, abstract only; ± not labelled (SD or SEM unknown, the paper's
   ages unreported). A second study of the cat's horizontal visible iris, or a caliper study.
9. **CCT**: 575 to 623 μm in modern studies; 755 in the 1986 one (SD misprinted in the abstract); the method and n of
   Nagy's 575 are not in the text read. The central cornea's thickness at the apex for the **adult** only.
10. **The cornea's shape factor** (0.33, 0.31) is as printed in an abstract; its definition was not read, and the
    cornea's peripheral flattening, which the spherical cap of the renderer does not have.
11. **Konrade 2012's adult values** (axial length, chamber, vitreous): in the full text, not the abstract.
12. **Pupil sizes under infrared or dim light**; the slit's width and height in light; whether the iris lies on the
    lens.
13. **Growth**: the cat's cornea steepens over the first year (under 1 year 8.04 mm against 8.80 to 8.99 after, n
    9; no age effect after 1 year, Kawasaki 2021); the globe stops growing by an age that no source read says. The
    adults of the entry are over 1 year.
14. **Strain and sex**: mostly mixed-breed and domestic shorthair; one Persian study (brachycephalic) in the mean of
    `L`; the CT study's globe length did not differ between 12 brachycephalic and 12 other cats. Males have flatter
    corneas than females (Kawasaki: 8.88 against 8.75 mm, p < 0.01).

## 7. Sources

How each was read: **full text**; **abstract only**; **citation only** (someone else's report of it, or the
record without an abstract). Open full texts were read through Europe PMC's full-text XML; the scanned and
paywalled ones were not. One author's PDF (Nagy 2007) was saved by the fetch tool and its text decoded locally.

**Cat eye optics and biometry**
1. Vakkur GJ, Bishop PO (1963). The schematic eye in the cat. *Vision Res* 3:357-381. doi:10.1016/0042-6989(63)90009-9,
   PMID 14168302. **Citation only** (metadata from Crossref; no abstract anywhere I looked).
2. Vakkur GJ, Bishop PO, Kozak W (1963). Visual optics in the cat, including posterior nodal distance and retinal
   landmarks. *Vision Res* 3:289-314. doi:10.1016/0042-6989(63)90004-X, PMID 14168297. **Citation only.**
   (The 12.50 mm in row 23 is from Kang et al.'s text as returned by the Semantic Scholar citation-context API.)
3. Bishop PO, Kozak W, Vakkur GJ (1962). Some quantitative aspects of the cat's eye: axis and plane of reference,
   visual field co-ordinates and optics. *J Physiol* 163:466-502. doi:10.1113/jphysiol.1962.sp006990, PMID
   13971235, PMC1359720. **Citation only** (PMC scanned pages, text not readable by my tools).
4. Hughes A (1976). A supplement to the cat schematic eye. *Vision Res* 16:149-154. PMID 1266054. **Citation only**
   (record without abstract; its existence is also confirmed by Nagy 2007's reference list). Hughes A (1977). The
   topography of vision in mammals of contrasting life style: comparative optics and retinal organisation.
   *Handbook of Sensory Physiology* VII/5:613-756. **Citation only.**
5. Gilger BC, Davidson MG, Howard PB (1998). Keratometry, ultrasonic biometry, and prediction of intraocular lens
   power in the feline eye. *Am J Vet Res* 59:131-134. PMID 9492923. **Abstract only.**
6. Konrade KA, Hoffman AR, Ramey KL, Goldenberg RB, Lehenbauer TW (2012). Refractive states of eyes and associations
   between ametropia and age, breed, and axial globe length in domestic cats. *Am J Vet Res* 73:279-284. PMID
   22280390. **Abstract only.**
7. Mirshahi A, Shafigh SH, Azizzadeh M (2014). Ultrasonographic biometry of the normal eye of the Persian cat. *Aust
   Vet J* 92:246-249. PMID 24964833. **Abstract only.**
8. Yuwatanakorn K, et al. (2021). Comparison of computed tomographic ocular biometry in brachycephalic and
   non-brachycephalic cats. *Vet World* 14:727-733. doi:10.14202/vetworld.2021.727-733, PMID 33935419,
   PMC8076462. **Full text** (Methods, Table 1, Table 2; the table's units are not labelled per row: "cm and HU" in
   the caption).
9. Kim D, Kwon M, Jung JS, Hwang J, Lee S, Lee M, Seol H, Park KM (2026). Anterior segment measurements in normal
   cats using ultrasound biomicroscopy. *Vet Sci* 13:50. doi:10.3390/vetsci13010050, PMID 41600706, PMC12846405.
   **Full text** (Methods, Tables 1 and 2; the abstract was read only in part).
10. Chandrakumar SS, et al. (2019). Computed tomography measurements of intraocular structures of the feline eye.
    *Vet Rec* 184:651. PMID 31040219. **Abstract only** (no numbers in it).
11. Kawasaki M, et al. (2021). Keratometry in normal cats: a cross-sectional study in Japan using an automated
    handheld keratometer. *J Vet Med Sci* (2021). PMID 34162774, PMC8437713. **Full text.**
12. de Andrade Ramos L, Seullner Brandão CV, Arce CG, Micheline L, Gordon Gandolfi M, Padovani CR (2023). Simulated
    keratometry and central corneal thickness measured in cats. *Vet Ophthalmol* 26:128-134. PMID 36383444.
    **Abstract only.**
13. Carrington SD, Woodward EG (1984). The topography of the anterior surface of the cat's cornea. *Curr Eye Res*
    3:823-826. PMID 6734262. **Abstract only.**
14. Carrington SD, Woodward EG (1986). Corneal thickness and diameter in the domestic cat. *Ophthalmic Physiol Opt*
    6:385-389. PMID 3627798. **Abstract only.**
15. Nagy LJ, MacRae S, Yoon G, Wyble M, Wang J, Cox I, Huxlin KR (2007). Photorefractive keratectomy in the cat eye:
    biological and optical outcomes. *J Cataract Refract Surg* 33 (June 2007), from p. 1051. doi:10.1016/j.jcrs.2007.02.021, PMC1993426.
    **Full text** (the author PDF, decoded locally: Methods, Table 1, Results, Discussion; the table of the
    preoperative axial length is not in it).
16. Thorn F, Gollender M, Erickson P (1976). The development of the kitten's visual optics. *Vision Res* 16:1145-1149.
    PMID 969227. **Citation only** (no abstract).

**Eye position, alignment, pupil, lids**
17. Olson CR, Freeman RD (1978). Eye alignment in kittens. *J Neurophysiol* 41:848-859. PMID 681990. **Abstract only.**
18. Cooper ML, Pettigrew JD (1979). A neurophysiological determination of the vertical horopter in the cat and owl.
    *J Comp Neurol* 184:1-26. **Abstract only.**
19. Harris LR, Goltz HC, Steinbach MJ (1993). The effect of gravity on the resting position of the cat's eye. *Exp Brain
    Res* 96:107-116. PMID 8243573. **Abstract only.**
20. McIlwain JT (1977). Orientation of slit pupil and visual streak in the eye of the cat. *J Comp Neurol* 175:337-344.
    **Abstract only.**
21. Stryker M, Blakemore C (1972). Saccadic and disjunctive eye movements in cats. *Vision Res*. PMID 4636124.
    **Citation only** (record without abstract; the ±20° is from a search-result summary). Sherman SM (1972).
    Development of interocular alignment in cats. *Brain Res* 37:187-203. **Citation only** (no abstract in the
    record). Schoppmann A, Hoffmann KP (1985). *Invest Ophthalmol Vis Sci* 26:350-358; von Grünau MW (1979). *Exp Brain
    Res*; Elberger AJ (1979). *Exp Brain Res*; Cynader M (1979). *Invest Ophthalmol Vis Sci*: **abstracts only, no
    angles in them.**
22. Banks MS, et al. (2015). Why do animal eyes have pupils of different shapes? *Sci Adv*. PMID 26601232, PMC4643806. **Full text** (the cat's mentions only).
23. Wilcox JG, Barlow HB (1975). The size and shape of the pupil in lightly anaesthetized cats as a function of
    luminance. *Vision Res* 15:1363-1365. PMID 1210019. **Citation only** (no abstract); LaMotte and Brown (1970),
    **citation only** via a citing paper.
24. Oksa-Minaļto J, Maggs DJ, Akimova J, Ilgaža A, Sebbag L (2023). Ocular surface physiology and aqueous tear
    secretion in cats of diverse cephalic conformations. *Vet Ophthalmol* 26 (Suppl 1):109-118. PMID 36519689.
    **Abstract only.**
25. Stades FC (1992), palpebral fissure length in the dog and cat, as cited in a search-engine summary
    (27.8 ± 2.7 mm, 37 cats): **citation only**, not verified.
26. Improved use of tapetal reflection for eye-position monitoring (1979). *Invest Ophthalmol Vis Sci* 18:490-495 (the
    authors were not confirmed by the record I saw; the lead names Pettigrew, Cooper and Blasdel). **Abstract only**
    (through a search-engine record).

**Skull, orbit, interocular distance**
27. Morphological and morphometric craniofacial variations in Persian cats: anatomical basis for brachycephalic-related
    disorders. *Animals* 16(13):2001 (2026). doi:10.3390/ani16132001, PMC13359505 (authors not retrieved).
    **Full text** (Tables 1, 2, 5: 5 domestic shorthair skulls, 3 M, 2 F, mature).
28. Schmidt MJ, et al. (2017). The relationship between brachycephalic head features in modern Persian cats and
    dysmorphologies of the skull and internal hydrocephalus. *J Vet Intern Med* 31:1487. PMID 28833532, PMC5598898.
    **Full text** (the relative interorbital distance 0.15 ± 0.008 for 10 domestic shorthairs; the absolute values
    are in a supplement I did not see).
29. Klećkowska-Nawrot J, et al. (2026). Descriptive comparative morphology of the eye and ocular adnexa in Felidae
    (a clouded leopard, African lions, a Pallas's cat). *BMC Vet Res*. PMC13238145. **Full text read for the domestic
    cat: no domestic-cat measurements in it.**
30. Heesy CP (2004). On the relationship between orbit orientation and binocular visual field overlap in mammals.
    *Anat Rec*. **Citation only**, through a comparative table in PMC6632579 (a J Neurosci 2010 paper
    on orientation processing) as returned by a search-engine summary, and through Gaillard et al. (2023), Seeing
    through the eyes of the sabertooth *Thylacosmilus atrox*, *Commun Biol* (PMC10030895, **full text** read for the
    cat's mentions). IMAIOS, "Angle of orbital axes" (vet-anatomy.imaios.com): **full page** read; no cat value.

**Citation contexts (Semantic Scholar API), each a sentence of a citing paper, not the paper**
31. Kang I, et al. (2009). Contrast sensitivity of cats and humans in scotopic and mesopic conditions. *J Neurophysiol*,
    PMID 19458146: "posterior nodal distance for the cat's eye" 12.50 mm. A 2009 study of dim-light cells in the awake
    cat's lateral geniculate (4.6° per mm). Anderson PA, et al. (1988), The overall pattern of ocular dominance bands
    in cat visual cortex, *J Neurosci* (PMC6569326): optic disc 14.6°, −6.5° relative to the area centralis. A 2008
    paper on adaptation in adult cat visual cortex: the area centralis at azimuth 15°, elevation 6°. **Citation only.**

## Iris radius and the limbus

*Added 2026-11-24, from the iris-radius brief: the limbus's size as an anatomical number, whether it shows in life, and why it
does or does not. Nothing else on this page was edited; where this section differs from an earlier one it says so.*

**In short.** The limbus is almost a circle, **16.4 mm across horizontally** (two studies, 16.5 and 16.3 mm; vertically 16.2 mm,
one study), radius **8.21 mm = 0.795 `R`**, reliability **B**. The first draft's 0.800 (row 15 alone) was **not wrong**: a second
study read in full (Telle 2019) agrees within 0.2 mm. **In life the limbus is not a visible ring**: the cornea is 82 % of the
fissure's length (16.4 of 20 mm), the lids cover most of the limbus (clinical statements, not a measurement), and about 1.8 mm of
non-corneal width is left at each end if the cornea is centred; where a little sclera shows, the iris and the sclera contrast weakly in visible light (50 of 255 grey levels, the dog's
is 122). The sclera is **not** dark-pigmented. In infrared: **[open]**, nothing was found to read. The palpebral fissure's height:
**[open]**.

### The numbers

Mean ± SD of animals. "n" is cats / eyes / photographs as said. Rel. is the README's scale.

| # | Parameter | Mean ± SD | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|---|
| L1 | Corneal diameter, **horizontal** (`W`) | 16.5 ± 0.60 mm (± not labelled) | 20 eyes; animals, age, sex, breed not in the abstract | "photographic method"; scale and landmarks not in the abstract | Carrington and Woodward 1986 (this page's row 15) | abstract only | C |
| L2 | same: maximum horizontal diameter, temporal to nasal limbus (`W`) | **16.3 ± 0.5 mm** (SD, between cats; the two eyes were averaged per cat) | **14 normal cats**: domestic shorthair, sexually intact, one research colony (Wisconsin); the study's cats were 7 months to 3.5 years (the range is for both groups), the 14's sex split is not given | digital calipers, awake, gently restrained, three readings per eye averaged, one observer | Telle et al. 2019, Methods and Table 1 | **full text** | **B** |
| L3 | Corneal diameter, **vertical** | 16.2 ± 0.61 mm; the horizontal is larger, p < 0.001, paired t | the same 20 eyes as L1 | same | Carrington and Woodward 1986 (row 16) | abstract only | C (no second source) |
| L4 | **Pooled horizontal diameter, the entry's** | **16.42 mm**, pooled SD **0.57** (3.5 %) | 34 (20 eyes + 14 cats) | n-weighted L1 and L2; the SD includes the 0.2 mm between the studies | derived | | **B** |
| L5 | Palpebral fissure, **length**, medial to lateral canthus | 20 ± 2 mm (2.0 ± 0.2 cm) | 53 healthy adults of 5 breeds (11 British Shorthair, 11 Burmese, 10 Devon Rex, 10 Scottish Fold, 11 Sphynx) | caliper (the method sentence is not in the abstract I read; a search-engine snippet of the paper says calipers, canthus to canthus: not confirmed) | Oksa-Minalto et al. 2023 (row 28) | abstract only | C |
| L6 | same, **conflict** | 27.8 ± 2.7 mm (dogs 32 ± 4.2) | 37 cats (386 dogs) | calipers, as a search-engine snippet of the abstract's page says; the page itself returned HTTP 403 | "Palpebral fissure length in the dog and cat", 1992 (row 29) | citation only | not used |
| L7 | Palpebral fissure, **height** | **[open]** | | no source found (searched: Europe PMC, PubMed-indexed cat ocular-surface and conformation papers, the web) | | | |
| L8 | Width of the fissure that is not cornea: L5 − L4 | **3.6 mm** in all, **1.8 mm each side** if the cornea is centred (with L6: 11.4 mm, 5.7 each) | | arithmetic; the medial part is the third eyelid and caruncle, not sclera | | | C |
| L9 | Is the limbus visible, eye open at rest | "Most of the limbus is invisible in the normal cat except, sometimes, laterally." The limbal zone is usually sharply defined where seen, by a rim of pigment on the corneal side (paraphrase) | a clinical statement, no n | slit-lamp examination text | Crispin 2006 (WSAVA) | full text | C (no measurement) |
| L10 | Scleral exposure against the dog | cats have relatively larger corneas and less scleral exposure; the UBM of cats needed anaesthesia and a lid speculum to expose the limbus (paraphrase of the Methods) | 20 cats | | Kim et al. 2026 (source 9) | full text | C (no measurement) |
| L11 | Brightness of the visible sclera plus conjunctiva, **house cat** | **161.4** grey levels (8-bit scale, 0 to 255, assumed; wildcat 169.3; dog 171.9, wolf 142.4, rabbit 205.0, horse 93.1) | **16 photographs** of adults (wildcat 15); brachycephalic and albino animals excluded; photographs chosen so that iris and sclera can be told apart | ImageJ grey values, the mean of the lowest and highest value in the visible sclera; limbus, reflections and shadows avoided; **no SD per species in the table** | Caspar, Hüttner and Begall 2023, Table 1 | full text | C |
| L12 | **Highest irido-scleral contrast**, house cat | **49.9** grey levels (wildcat 56.9; dog 122.3, wolf 84.3, rabbit 184.5, horse 79.1, goat 52.3) | as L11 | the highest contrast between the visible iris and sclera, from each tissue's highest and lowest grey value (my reading of the Methods) | same, Table 1 | full text | C |
| L13 | Iris pigmentation and colour | lightly pigmented in most cats, uniform in colour (collarette often not visible), from a very pale iris thin enough to transilluminate to darker ones; the normal feline iris is "brightly colored" (Miller and Maggs); the wild "Domestic Cat Lineage" lost brown eyes and has green and light-grey ones, blue possibly in the *F. silvestris* ancestor (the domestic cat itself was left out of that study, its colours being bred) | | clinical texts; colour categories from photographs | Crispin 2006; Miller and Maggs 2008; Tabin and Chiasson 2024 | full text (all three) | C |
| L14 | **Contrast in infrared** | **[open]**: no measurement of the cat's iris-sclera contrast in infrared was found, and no tracker paper that says it cannot find an iris edge | | the cat's eye trackers read are a dual-Purkinje tracker (Körding 2001) and a scleral coil (Nagypál 2014), neither of which uses the iris or the pupil | Körding et al. 2001; Nagypál et al. 2014 | abstracts only | |
| L15 | **Iris's own width** (visible extent) | not given by any source. Derived: limbus radius minus pupil radius, 8.21 − 5.85 = **2.36 mm** at the largest entrance pupil of the pupil section (11.7 mm, pharmacological); constricted, the iris fills the cornea's width except the slit (about 1 mm, the derived stand-in above) | | arithmetic | this page | | C |
| L16 | Iris root behind the limbus: limbus to the first ciliary process (not the visible extent); iris thickness at the base and at the middle | 2.26 ± 0.58 mm; 0.34 ± 0.06 and 0.53 ± 0.11 mm (the UBM's "widths" are thicknesses) | 20 eyes, 20 adult shorthairs | UBM, anaesthetized | Kim et al. 2026, Table 2 | full text | B |
| L17 | Angles | **no source gives an angle** for the cornea's extent or for the visual field through the fissure; derived angles are below | | | | | C |

### Derivation of the entry's field

`iris_radius = (W / 2) / R`. `W` = 16.42 mm (L4: (20 × 16.5 + 14 × 16.3) / 34; the two studies weighed by their n, eyes for one
and cats for the other, since the first gives no number of animals); the limbus's radius is **8.21 mm**; `R` = 10.32 mm (section 4).
**`iris_radius` = 8.21 / 10.32 = 0.795** (0.800 from L1 alone). Width: the relative SD of `W`, 0.57 / 16.42 = 0.0347, and of `R`,
0.035, in quadrature, 0.049; times 0.795, **0.039**. This treats `W` and `R` as independent; a cat with a bigger globe probably
has a bigger cornea, so the true spread of the fraction is likely narrower (said, not corrected). The 0.57 includes the 0.2 mm
between the studies; Telle's cats are from one colony and were 7 months to 3.5 years, Carrington and Woodward's ages are unknown.

**Against `Rc` and `R`.** The limbus's radius 8.21 mm is below `Rc` 8.93 mm (ratio 0.92), as it must be; the cornea's cap is
**133.6° across about its own centre**, and its sagitta 5.41 mm (0.26 of `L`), a sphere of the central radius, so an upper
estimate for a cornea that flattens toward the limbus (row 9). The sclera sphere through the limbus: with `D` = 1.125 `R`
(11.61 mm, the first draft) it is **10.28 mm**, `R` within 0.04 mm; with `D` = 1.06 `R` (10.94 mm, the Reconciliation) it is
**9.89 mm**, 0.43 mm (4 %) under `R`. That difference comes from the stand-in `D`, not from a measurement of the cat.

**Circle or ellipse.** Horizontal 16.5, vertical 16.2 mm (L1, L3, the same eyes): 1.8 % apart (0.3 mm, half of either SD), significant
in the paired test but small; **a circle describes the limbus well**. The mean of the two (16.35 mm) would give 0.792, inside the width.

**Angles (my arithmetic, for the conversion the PI does; not from a source).** The limbus's half-angle, horizontal, `W` = 16.42 mm:
about the cornea's own centre (`Rc` 8.93) asin(8.21 / 8.93) = **66.8°**; about the centre of a sphere of radius `R` (10.32)
**52.7°**; seen from `B` on the axis, 56.1° with `B` at 1.06 `R` and 53.0° at 1.125 `R` (`B`'s depth is a stand-in). Vertical (L3, one
study): 65.1° and 51.7°. The fissure is given in mm only (L5, length; height [open]). One caution on converting it: where the
globe is steep (50° to 75° from the axis) 1.8 mm of projected width is a wide arc; if the fissure's corners lay on the globe,
asin(10 / 10.32) = 75.7° against the limbus's 52.7°, about 23° of arc (the corners' position is an assumption, not measured).

### Visibility

**The PI asked whether the sclera shows, and whether it is always white.** In the cat, with the eye open at rest, the limbus is
**not seen as a ring**. The reasons, in order of weight:

1. **The cornea and iris fill the opening, and the lids cover the limbus.** The cornea is 16.4 mm wide in a fissure 20 ± 2 mm long
   (82 %), so at most 1.8 mm of non-corneal width is left on each side, part of it the third eyelid and caruncle at the medial corner;
   vertically the cornea is 16.2 mm. Crispin (clinical text) says that most of the limbus is invisible in the normal cat except,
   sometimes, laterally; Kim 2026 says the same thing from the other side (cats have larger corneas and less scleral exposure than
   dogs, and a speculum was used to bare the limbus). **How much of the cornea the lids cover above and below is not measured: the
   fissure's height is [open].** The older 27.8 mm fissure length (L6, citation only) would leave 5.7 mm per side and does not
   fit those statements; the disagreement with 20 mm (L5) is unresolved (a different landmark or sample: unknown).
2. **The sclera is not dark.** In photographs of adult cats the visible sclera plus conjunctiva averages 161 of 255 grey levels, as the
   wildcat's 169 and near the dog's 172 (the horse's is 93): the authors find the conjunctiva bright in carnivorans and lagomorphs
   and dark in ungulates, domesticated or wild. So no pigmented-sclera case here; the white of the cat's eye is white, there
   is just little of it.
3. **Where some sclera shows, the contrast with the iris is weak in visible light.** The highest irido-scleral contrast is 50 grey
   levels (about 20 % of the scale; the dog's 122, the rabbit's 185), because the cat's iris is lightly pigmented and bright (L13).
   The photographs were chosen so that iris and sclera could be told apart, so the 50 is for cats that show some sclera. What
   does mark the limbus where it can be seen is a thin pigment rim on the corneal side (L9).
4. **Infrared: [open].** No measurement of the cat's iris and sclera in near infrared was found, and the cat eye trackers read do not
   use the iris edge (L14). **My inference, not a measurement:** melanin absorbs less in the near infrared and the cat's iris has
   little of it, so the visible-light contrast of 50 levels is unlikely to be larger in infrared; the pupil, a dark slit in
   light (and bright with coaxial light when the tapetum lights the fundus), is the feature to fit, not the limbus.

For "place by hand" this means an iris circle drawn on a cat's image can rest only on the arcs of limbus that show (mostly lateral); the
rest of the circle is under the lids, so its size is better set from the corneal width (16.4 mm) than from the image alone.

```json
"iris_radius": {"mean": 0.795, "sd": 0.039}
```

(Reliability **B** for the mean, **C** for the width. This line supersedes `"iris_radius": {"mean": 0.8, "sd": 0.0}` of the entries above, which had no width.)

### [open] (this section)

1. **The vertical corneal diameter** has one source (an abstract); a second needs calipers or photographs of living cats, vertical and horizontal.
2. **The palpebral fissure's height**, and how much of the cornea the lids cover at rest: no source; photographs with a scale, or a caliper study with the lid margins.
3. **The fissure's length**, 20 ± 2 mm against 27.8 ± 2.7 mm (and about 28 mm in a feline ophthalmology manual's text, seen only as a search-engine snippet,
   not read): different landmarks (skin canthi against the lid margins) or samples? The full texts of both are needed.
4. **Carrington and Woodward 1986**: number of animals, age, scale and landmarks of the photographic method, what the ± is. Telle's cats: 7 months to
   3.5 years; whether the cornea is adult-sized at 7 months is not in any source read.
5. **Infrared iris and sclera contrast** (and a tracker paper for the cat that fits the iris edge or the pupil): none found; a measurement is needed, with the camera and wavelength named.
6. **Breed**: the sources are mostly domestic shorthairs; Persians and other brachycephalic cats show more of the globe (the Persian CT study's exophthalmos grades, not
   measured here) and are outside this number.

### Sources of this section

Read through NCBI's PMC XML (Europe PMC's full-text endpoint returned HTTP 500/502 at the time).
**Telle MR, Chen N, Shinsako D, Kiland JA, Oikawa K, Trane RM, McLellan GJ** (2019; online 2018). Relationship between corneal sensitivity,
corneal thickness, corneal diameter, and intraocular pressure in normal cats and cats with congenital glaucoma. *Vet Ophthalmol*,
doi:10.1111/vop.12558, PMID 29517120, PMC6129219: **full text** (author manuscript; Methods, Results, Table 1; its abstract has the two groups' n swapped
against the Methods and Table 1, which are followed here, the glaucomatous group being the one with 18.1 ± 1.5 mm).
**Caspar KR, Hüttner L, Begall S** (2023). Scleral appearance is not a correlate of domestication in mammals. *Zool Lett* 9:12,
doi:10.1186/s40851-023-00210-z, PMC10228120: **full text** (Methods, Table 1, Results, Discussion).
**Crispin S** (2006). Clinical approach to the cat with ocular disease. WSAVA World Congress Proceedings, VIN, vin.com/doc/?id=3859090: **full text**.
**Miller PE, Maggs DJ** (2008). The glaucomas. In Maggs DJ, Miller PE, Ofri R (eds), *Slatter's Fundamentals of Veterinary Ophthalmology*, 4th ed.,
PMC7170202: **full text** (one sentence on the feline iris used). **Tabin JA, Chiasson KA** (2024). Evolutionary insights into Felidae iris color through
ancestral state reconstruction. *iScience* 27:110903, PMC11465125: **full text** (the domestic cat was excluded from its sample).
**Kim et al. 2026** (source 9): Methods sentence and Tables 1 and 2, **full text**. **Körding KP, Kayser C, Betsch BY, König P** (2001). Non-contact eye-tracking on cats.
*J Neurosci Methods* 110:103-111, PMID 11564530: **abstract only**. **Nagypál T, et al.** (2014). A new, behaving, head restrained, eye movement-controlled feline model for
chronic visual electrophysiological recordings. *J Neurosci Methods*, doi:10.1016/j.jneumeth.2013.09.004: **abstract only**. L5 and L6: rows 28 and 29 of this page
(Oksa-Minalto: abstract only; the 1992 study: citation only through a search-engine snippet).

## The lens and the posterior surface (for P4)

*Added 2026-11-24, from the lens-optics brief (the PI: "for DPI, we need some geometry relevant to p4"). Nothing else on this page was
edited. Symbols as in the DPI spec: `a` the pupil plane's depth (this page's 4.51 mm), `t` the lens's axial thickness, `R3` and `R4` the
radii of its front and back surfaces (positive lengths; `R4`'s center of curvature is on the cornea's side), `c1 = D - Rc`,
`c4 = D - (a + t - R4)`, so `c4 - c1 = Rc + R4 - (a + t)`: **`D` cancels**, and the stand-in center of rotation does not enter.*

**In short.**
- **Measured here:** the lens's thickness, **8.00 mm** (SD 0.50; three living-eye studies, 69 cats; the study read in full, awake CT,
  gives 8.5 ± 0.3, the two ultrasound abstracts 7.7 and 7.8), and with the page's chamber depth and corneal thickness the lens's front at
  **4.51 mm** and its **back vertex at 12.51 mm** behind the apex (0.61 `L`: the lens is 39 % of `L`).
- **Not found in any text I could read:** the front and back radii, the equatorial diameter, the lens's equivalent index and its cortex
  index, the cornea's, aqueous's and vitreous's indices. The cat's schematic eyes (Vakkur and Bishop 1963; Hughes 1976) and the isolated-lens study
  (Jagger 1990, five lenses, shape and index distribution) hold them and are paywalled or scanned in Elsevier's archive: **[open]**.
  The entry's radii and indices are the **Le Grand fractions, named stand-ins (D)**.
- **`c4 - c1` = 1.6 mm**, geometric and uncorrected, **with the stand-in `R4` = 5.16 mm**; it is `R4` - 3.58 mm, so 0.4 to 5.4 mm for `R4`
  from 4 to 9 mm. Le Grand's is 6.2. The thickness alone takes 4.6 mm off it. **The dominant unknown is `R4`, which no text I read gives.**
- **P4 exists in the cat and has been tracked:** a Fourward dual-Purkinje tracker works on awake cats (Körding et al. 2001, read in
  full), after a 15° outward rotation, a focus change for a P4 that is slightly out of focus, and a darkened room. See the last two
  subsections.

### The numbers

Mean ± SD of **animals**; n is cats. Reliability is the README's scale. **Read:** full text, abstract only, citation only.

| Parameter | Mean ± SD | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|
| Lens axial thickness, awake | **8.5 ± 0.3 mm** (0.85 ± 0.03 cm, right eye; left the same; shorthairs 0.85 ± 0.03, brachycephalic 0.87 ± 0.02 and 0.04; printed to 0.1 mm) | 24 adult cats (12 + 12), 39.5 ± 12.4 months, 12 F (10 spayed), 12 M (castrated) | multiplanar CT, 0.625 mm slices, **awake**, lens thickness on the dorsal and sagittal planes | Yuwatanakorn 2021, Table 2 (re-read) | full text | **B** |
| same, tranquilized | 7.77 ± 0.23 mm | 25 live adult mixed-breed cats | A-scan ultrasound (probe and velocities not in the abstract) | Gilger 1998 (this page's row 21) | abstract only (re-read in PubMed) | C |
| same | 7.7 ± 0.5 mm (labelled SD in the abstract) | 20 Persian cats (40 eyes) | B-mode ultrasound | Mirshahi 2014 | abstract only | C |
| **same, the entry's** | **8.00 ± 0.50 mm** | 69 | n-weighted mean of the three; the SD includes the 0.8 mm between the studies, which is also awake against anesthetized or tranquilized (the same cats were not measured both ways) | derived | | **B** |
| Lens front's depth from the apex = chamber + cornea | **4.51 ± 0.37 mm** (3.89 + 0.623); CT alone 4.32 | 44 and 18 | this page's `a` (rows 11, 17, 18); the UBM paper defines a landmark where the iris contacts the lens, which supports taking the pupil plane as the lens front | Kim 2026, Yuwatanakorn 2021, de Andrade Ramos 2023 | full text, full text, abstract | C |
| **Back vertex's depth** = `a + t` | **12.51 mm** (0.606 `L`, 1.213 `R`). Per study: CT 3.7 + 0.623 + 8.5 = **12.82**; Mirshahi 4.1 + 0.623 + 7.7 = 12.42; Gilger 5.07 + 7.77 = 12.84 (13.46 if his chamber excludes the cornea: the abstract does not say) | | derived. Check: CT's own vitreous 7.6 against L - 12.82 = 7.5 | as above | | C |
| Anterior lens radius `R3` | **[open]**. Stand-in **8.77 mm = 0.85 `R`** (Le Grand 10.2 / 12) | | | | | D |
| **Posterior lens radius `R4`** (P4's mirror) | **[open]**. Stand-in **5.16 mm = 0.50 `R`** (Le Grand 6.0 / 12) | | | | | D |
| Lens equatorial diameter | **[open]**. Not measured in the CT study read (it gives only the globe's width, 19.9 mm). A lead, unverified: see [open] 3 | | | | | |
| Lens equivalent index (the uniform lens with the real power) | **[open]**. Stand-in **1.42** (Le Grand). The paraxial power budget below points to **1.54** (1.52 to 1.59), derived and conditional | | | | | D |
| Lens cortex index (what reflects) | **[open]**. Stand-in **1.386** (Le Grand). The index distribution was measured by Jagger 1990 (Pulfrich refractometer, five lenses) and the cat's dispersion by Sivak and Mandelman 1982: numbers not read | | | Jagger 1990; Sivak and Mandelman 1982 | abstracts only | D |
| Cornea, aqueous, vitreous indices | **[open]**. Stand-ins 1.3771, 1.3374, 1.336 (the human's); the page's `e` uses 1.336 | | | | | D |
| Posterior cornea's radius | 8.1 ± 0.4 mm (endothelium, central 6 mm; the anterior surface of the same two eyes 8.96 ± 0.9): 0.90 of its anterior radius, against Le Grand's 0.83. **Two eyes: not a spread** | 2 eyes | anterior-segment OCT, anesthetized | Nagy 2007 (this page's row 10, not re-read) | full text | C |
| Central corneal thickness | 623 ± 48 μm (used); 575 ± 53 | 18 cats (36 eyes); not seen | ultrasonic pachymeter; pachymeter or OCT | this page's rows 11 and 12 | abstract; full text | C |
| Posterior nodal distance of the cat's eye | **12.50 mm** (4.6° per mm = 12.45 mm) | | quoted by two later papers, from Vakkur and Bishop 1963 | this page's row 23 | **citation only** | C |
| The cat's schematic eyes | none readable. V. and B. 1963: the dioptric elements of **seven excised eyes** were measured and each eye's dioptric system calculated, all with a positive refractive state (as the abstract was returned by a search engine). Hughes 1976 is a supplement. Coile and O'Keefe 1988 recompute cat, dog and four others **from literature values with a homogeneous lens** (a model, not a measurement) | 7 excised eyes | | Vakkur and Bishop 1963; Hughes 1976; Coile and O'Keefe 1988 | citation only; citation only; abstract only | none |
| The cat's isolated lens | the shape and the internal index distribution of **five** left lenses measured, an optical model of each built with no freely adjustable parameter; the abstract calls the isolated lenses accommodated. Secondary: iso-index surfaces are ellipsoids, the distribution about a paraboloid. No radius or index is in the text read | 5 cats | Pulfrich areal refractometer, laser ray tracing | Jagger 1990 (secondary: citing papers) | abstract only | none |

**What a model number is.** The lens index of Vakkur and Bishop's eye is an **equivalent** index, found by successive approximation until the
calculated vertex separation equals the measured one, a fictitious total index that lets a uniform lens of the real dimensions stand in
for the real one (how Hughes 1972, on the rabbit, and a 1986 starling paper describe it; **both in citation contexts**). It is the
quantity `lens_index` means, **not** the cortex's: P4's brightness needs the cortex's, and the cat's is [open]. Radii of a schematic lens
that was fitted are the measured surfaces' radii only if the fit left them alone: not known here. **Which state of the lens the ex vivo
numbers describe is unsettled:** Jagger's abstract calls his isolated lenses accommodated; Vakkur and Bishop's, as a search engine
summarized it, argues against an excised lens being at its greatest power. The 0.8 mm of thickness between the awake CT and the
tranquilized ultrasound may be the same effect in the living eye (an inference).

### Derivation

**Lengths over `R` = 10.32 mm** (the README's rule: the part's and `R`'s relative SDs added in quadrature, which overstates the width where
the two correlate).
- `lens_depth` = 4.51 / 10.32 = **0.437**, SD 0.437 × sqrt((0.37 / 4.51)² + 0.035²) = **0.039**. It is the lens's **front** from the apex (chamber +
  cornea). It is **numerically this page's `a`**, because `a` was defined as the pupil plane's depth with the pupil plane taken to lie on the lens
  front (the UBM defines an iris-lens contact, supporting that); they would differ if the iris stood off the lens.
- `lens_thickness` = 8.00 / 10.32 = **0.776**, SD 0.776 × sqrt((0.505 / 8.00)² + 0.035²) = **0.056**.
- `lens_front_radius` 0.85 and `lens_back_radius` 0.50 are Le Grand's fractions (10.2 / 12 and 6.0 / 12), **stand-ins**, SD 0.0 meaning
  none known (as `pupil_min`'s above).

**Positions (the core's formulas, in mm).** `D` = `cornea_offset` + `cornea_radius` = (0.195 + 0.865) `R` = 1.06 `R` = **10.94 mm** [assumed, as above].
`c1 = D - Rc` = **2.01 mm**. `c4 = D - (a + t - R4)` = 10.94 - (4.51 + 8.00 - 5.16) = **3.59 mm** (3.58 from the entry's rounded fractions).
**`c4 - c1` = 1.58 mm** (1.57 from the rounded fractions). The measured parts' spread alone, `sqrt(0.44² + 0.37² + 0.50²)` = 0.77 mm; **it leaves out `R4`'s,
which is the largest and unknown.** This is the **geometric, uncorrected** value: the light reaches the posterior surface through the cornea,
the aqueous and the whole lens, and the refraction on the way in and out shifts where P4's image appears (Le Grand's: 6.2 geometric, 6.5 used,
6.1 fitted, a correction of 5 %; the cat's lens is twice as thick and, by the power budget below, much stronger, and its correction is **not known**).

| `R4` (mm) | 4 | 5.16 (stand-in) | 6 | 7 | 8 | 9 |
|---|---|---|---|---|---|---|
| `c4 - c1` (mm) | 0.42 | **1.58** | 2.42 | 3.42 | 4.42 | 5.42 |

With the awake CT alone (front 4.32, thickness 8.5, back vertex 12.82) it is 1.27 mm at `R4` 5.16.

**Against a uniformly scaled Le Grand lens** (every length times 10.32 / 12 = 0.860; Le Grand's `R` taken as 12):

| mm | cat (this page) | Le Grand × 0.860 | difference |
|---|---|---|---|
| lens front `a` | 4.51 | 3.10 | +1.41 |
| thickness `t` | **8.00** | 3.44 | **+4.56** (2.3 times) |
| back vertex `a + t` | 12.51 | 6.54 | +5.97 |
| `R3`, `R4` | stand-ins 8.77, 5.16 | 8.77, 5.16 | 0 (they are the same numbers) |
| `Rc` | 8.93 | 6.71 | +2.22 |
| `c4 - c1`, the whole scaled eye | | 5.33 | |
| `c4 - c1`, cat's `Rc` and `a`, scaled lens | | 6.14 | |
| `c4 - c1`, cat's `Rc` and `a`, **measured `t`** | **1.58** | | **-4.56**: the thickness alone |

So the misfit of the scaled human lens is a **4.6 mm** overstatement of `c4 - c1` (74 % of the scaled lens's 6.14 mm), from the thickness alone.
Le Grand's 0.333 `R` for the thickness is 0.776 `R` here.

**A power budget for the index (mine, derived; no source gives the cat's lens index).** The posterior nodal distance (12.50 mm, citation
only) is the eye's first focal length, so its power is 1000 / 12.50 = **80 D**. The cornea as one surface (the page's `e` model: 1.336, `Rc`
8.93) is 37.6 D, so with the lens front at 4.51 mm the lens must supply **about 57 D**. A uniform lens of thickness 8.00 mm with the stand-in
radii (8.77, 5.16) and Le Grand's 1.42 gives **25 D, an eye of 56 D: 24 D short** (the cat's adult refraction is -0.39 ± 0.85 D, Konrade
2012, abstract only: it is close to emmetropic). The index that restores 80 D is **1.54** for those radii and 1.52 to 1.59 for the pairs
`R3` 7 to 10 and `R4` 5 to 7 mm that I tried. It rests on a citation-only nodal distance, on emmetropia and on stand-in radii, so it is
**not** put in the entry; it says only that **1.42 is wrong for a cat** (that small eyes' thick lenses have equivalent indices near 1.5 is
**[recalled, unverified]**, not from a text read here).

**What the missing diameter would do (a model, not data).** If both surfaces are spherical caps of one radius meeting at the equator,
`R = (r² + t²/4) / t` with `r` the equatorial radius: for a diameter of 10, 11.5 and 13 mm, `R` = 5.1, 6.1 and 7.3 mm and `c4 - c1` = 1.5, 2.6
and 3.7 mm. The stand-in 5.16 mm is the 10 mm diameter's, so it is the low end of this range. A real posterior surface is usually steeper than the
anterior one, which this model does not capture.

**The entry (proposed; lengths over `R`, the radii positive, the indices unitless).**

```json
"optics": {
  "lens_depth":        {"mean": 0.437, "sd": 0.039},
  "lens_thickness":    {"mean": 0.776, "sd": 0.056},
  "lens_front_radius": {"mean": 0.850, "sd": 0.0},
  "lens_back_radius":  {"mean": 0.500, "sd": 0.0},
  "lens_index":        {"mean": 1.42},
  "cortex_index":      {"mean": 1.386}
}
```

**Of the six, measured: `lens_thickness` (B: three living-eye studies, one read in full) and `lens_depth` (C: derived from three, with the
assumption that the pupil plane lies on the lens). Stand-ins (D), not measurements: `lens_front_radius`, `lens_back_radius`, `lens_index`,
`cortex_index`.** The widths 0.0 mean none known. With these: `D` 10.94, `c1` 2.01, `c4` 3.59, **`c4 - c1` = 1.58 mm**. If the awake CT is taken alone:
`lens_depth` 0.419, `lens_thickness` 0.824.

### Purkinje images in the cat

| What | Where | Read |
|---|---|---|
| **A dual-Purkinje tracker on awake cats**: a Fourward Technologies tracker (an infrared beam, P1 and P4; both images are plainly visible in the video of the eye it also gives), cats head-fixed by an implant, sleeved, trained 1 to 2 weeks, sessions of about 10 min. **Changes from the human setup:** P4 is a little out of focus in the cat (the fourth detector moved to the front of its housing); the cat's P4 lies much farther toward the nose than a human's, and unmodified the tracker does not find it at all (the whole tracker rotated about **15° outward**, the zero set on an artificial eye); **the room darkened**, because P4 is dim and because the irises constrict in bright light, which shrinks the range of tracking; **false locks**, the eye's border taken for P4 (about once per 10 min with the artificial-eye calibration, more when calibrated on the cat's eye). **Calibration** by photographs of the tapetal reflection of the retina through the pupil on a tangent screen: the gain 302 mV per degree in the example (horizontal), the line's standard error 0.15° over more than 30°, the area centralis located to about 2°; the signals' bandwidth up to 400 Hz | Körding, Kayser, Betsch, König 2001 (*J Neurosci Methods* 110:103-111) | full text (the repository PDF's text decoded locally; its figures not seen) |
| **P1 to P4 used to find the optic axis**, with a slightly modified reversible ophthalmoscope, the images seen about 10° from the beam: the optic axis against the presumed visual axis (the area centralis) in 9 cats, **right +11° (SD 4, range 7 to 18), left -14° (SD 6, -6 to -25) horizontally, -1 and 0° vertically (SD 3 and 2)**; the text gives **13° lateral** to the visual axis on average, so that with parallel visual axes the optic axes diverge by 26°; earlier values quoted there: 14 to 18° (Johnson 1901), 26° (Duke-Elder 1958), 10° in man. The authors call the method approximate and put part of the scatter down to its inaccuracy. **This is a measurement of the cat's alpha in the area-centralis convention: 11 to 14° with a spread of 4 to 6° across cats, against the 16° (Olson and Freeman, abstract) and the stand-in width of 2° in the entry above.** | Bishop, Kozak, Vakkur 1962, Table 3 and pp. 494, 495, 500 | the pages read as scanned images; the rest of the paper not read |
| DPI in cats again | Moeller, Kayser, Knecht, König 2004 (*Exp Brain Res* 157:215-224): its abstract does not mention the tracker; a search engine's summary said it used this method (spatial accuracy under 1°, 1000 samples/s): **unverified** | abstract only |
| Tapetal reflection for eye position in cats | the page's source 26 (1979) | abstract only |
| **P4's size, brightness or position in the cat, in a number** | **none found** (a measured P4-to-P1 gain per degree, P4's brightness against P1's, P4 against the tapetal glow in infrared). (P4 in rodents is outside this page.) | |

### Is P4 plausible in the cat, and what a DPI tracker would need

**Yes: it has been done.** The posterior lens surface is a smooth, convex-backward mirror (a concave mirror for the light inside), and a
commercial DPI tracker locks onto P4 in awake cats (Körding 2001). **What follows is mine**, on the stand-in lens; an order of magnitude, not a
measurement.
- **Brightness.** A reflection at the cortex/vitreous step, with the human's indices (1.386 against 1.336), is 3.4 × 10⁻⁴, against 2.5 × 10⁻² for the cornea's
  front (1.3771 against 1): **1 / 75** of P1 before the two passes through the media, in line with the DPI spec's about 100 times dimmer. The cat's
  cortex index is [open]; Körding also calls P4 dim.
- **Where P4 lies.** A paraxial trace (cornea as one surface, the lens as uniform with the index that gives it 80 D, the stand-in radii) puts P4's real
  image about **10.3 mm behind the apex, 5.8 mm behind the pupil plane and 5.8 mm behind P1** (P1's virtual image lies near `Rc`/2 = 4.5 mm; the same trace
  gives Le Grand's P4 4.98 mm and P1 3.9 mm behind the apex, about 1 mm apart, which is why one focus serves both in a human eye: general
  knowledge, not from a text read). For the cat that is five times the human's separation, in line with Körding's report that P4 is a
  little out of focus and the detector's move: **a camera must hold P1 and P4 in focus about 6 mm apart** (inside the eye; the cornea
  changes the apparent depths, not computed). It moves little with `R4` (9.7 mm for `R4` 7).
- **The pupil.** P4 lies deep behind the pupil plane, so a camera off the optic axis by `φ` sees it through the pupil displaced across the
  plane by about 5.8 mm × tan(asin(sin `φ` / 1.54)): **about 1 mm at 15°.** The cat looks along a line that is 11 to 16° from its optic axis, so a camera on its
  line of sight is at that angle, and **needs a pupil at least about 2 mm wide horizontally: the page's photopic slit is 1.5 mm wide (6 × 1.5 mm, a secondary
  value) and its constricted end narrower**, while the dilated pupil is 8 to 12 mm. In bright light the slit blocks P4 for horizontal
  turns and leaves the vertical ones: that fits the shrinking range in bright light that Körding reports, and the dark room. The 15° outward
  rotation of Körding's tracker is about the cat's angle between line of sight and optic axis: it brings the camera near the optic axis,
  where `φ` is smallest (a camera on the optic axis, about 11 to 16° temporal of the line of sight; the exact angle is a number to measure per cat).
- **Sensitivity.** `c4 - c1` 1.6 mm against Le Grand's 6.2: P4 - P1 moves **a quarter** as far per degree (0.03 mm per degree against 0.11), so the pixel
  size must be correspondingly finer for the same angular resolution, and the gain must be **fitted per cat**, not taken from the model (the
  fit of the core's DPI signal starts at 6.5 mm for a human; **start a cat's near 1.6 mm and let it range to 5 mm**, as `R4` is [open]).
- **What a tracker would need:** infrared light, off the camera axis if the tapetum lights the pupil (whether the tapetal glow in infrared hides P4 is
  **[open]**); a dim room or a pupil held open; a camera on the optic axis, 11 to 16° temporal of the line of sight; depth of field or two
  focal planes for P1 and P4 about 6 mm apart (in the eye; the camera sees them through the cornea); a lock that rejects the eye's border (Körding's false lock);
  a per-cat calibration of the gain, with the tapetal-reflection photographs as an independent check; the pupil finder's search range
  from the pupil section above; and the eyelid margin kept off the pupil, since the lids and the 20 mm fissure leave little room.

### [open] (this section)

1. **`R3`, `R4`, the equatorial diameter, the equivalent and the cortex indices of the cat's lens.** Needed: the tables of **Vakkur and Bishop 1963** (seven excised eyes) and
   **Vakkur, Bishop and Kozak 1963**, **Hughes 1976**, **Jagger 1990** (five isolated lenses: the shape and the index distribution), **Sunderland and O'Neill 1976** (by its title, the cat lens's optical
   parameters against circumferential force) and **Sivak and Mandelman 1982** (the cat among seven animals), none readable here (Elsevier and Wiley archives, 403 or paywall; PMC holds only
   scans of the 1962 papers). In vivo: no Scheimpflug, OCT, MRI or Purkinje-phakometry study of the cat's lens was found (PubMed and Europe PMC,
   searched for cat or feline with each). **The DPI itself can supply `c4 - c1`**, by a calibration grid.
2. **The state of the lens.** Awake CT 8.5 mm against 7.7 to 7.8 mm tranquilized or under ultrasound: one cause is accommodation, an inference; no study
   measured both states in the same cats, and none says whether the eyes were cycloplegic (the awake CT's cats were unsedated, so presumably not). For an awake cat in a DPI rig, 8.5 mm is the nearer value.
3. **A lead, unverified:** a web search's summary of the ResearchGate page of Chandrakumar et al. 2019 (*Vet Rec* 184:651, CT of 19 adult cats) gave a lens
   median axial length of 0.86 cm and equatorial width of 1.33 cm (the same summary also gave 0.74 and 1.15 cm, which another search placed in a **canine**
   study). I could not open the page (403) and the abstract has no lens numbers: **not used, in no mean; the full text should be read.**
4. **Posterior cornea's radius**: two eyes (Nagy 2007). **The cornea's, aqueous's and vitreous's indices** for the cat: none found (searched PubMed for cat with each).
5. **P4 in the cat in numbers**: the P4 - P1 gain per degree, its brightness, its image's size, the tapetum's effect in infrared. Körding's Fig. 2 (infrared images of both) was
   not seen. Whether Moeller et al. 2004 used the same tracker: abstract only.
6. **Alpha**: the page's `alpha_deg.sd` of 2° is narrower than the 4 to 6° of Bishop et al. 1962 (9 cats, Purkinje method with its own error); the vertical part is about -1 to 0°
   there (sign convention not checked). Not edited here.

### Sources of this section

**Yuwatanakorn et al. 2021** (this page's source 8, PMC8076462): Methods and Tables 1 and 2 re-read through NCBI's PMC XML: **full text**.
**Kim et al. 2026** (source 9): the definitions of the iris and lens landmarks, **full text**. **Gilger et al. 1998**, **Mirshahi et al. 2014**, **Konrade et al. 2012**
(sources 5 to 7): the abstracts re-read in PubMed: **abstract only**. **Körding KP, Kayser C, Betsch BY, König P** (2001). Non-contact eye-tracking on cats.
*J Neurosci Methods* 110:103-111, doi:10.1016/S0165-0270(01)00423-X, PMID 11564530: the PDF from the Institute of Neuroinformatics' (ETH/University of Zurich)
repository, its text streams decoded locally; **full text**, figures not seen. **Bishop PO, Kozak W, Vakkur GJ** (1962) (source 3, PMC1359720): pages 490 to 500
(Table 3 and the sections on the optic axis, the discussion and the summary) read as the scanned page images: **full text of those pages**; the rest not read.
**Moeller GU, Kayser C, Knecht F, König P** (2004). Interactions between eye movement systems in cats and humans. *Exp Brain Res* 157:215-224,
doi:10.1007/s00221-004-1835-z, PMID 15042263: **abstract only**. **Jagger WS** (1990), *Vision Res* 30:723-738, doi:10.1016/0042-6989(90)90098-6, PMID 2378065: **abstract only**
(the elliptical-paraboloid statement is from citing papers: Jagger 1992 and a 1999 model paper, **citation contexts**). **Sivak JG, Mandelman T** (1982). Chromatic dispersion
of the ocular media. *Vision Res* 22:997-1003, PMID 6982563: **abstract only** (the cat is one of seven animals). **Coile DC, O'Keefe LP** (1988). Schematic eyes for domestic animals.
*Ophthalmic Physiol Opt* 8:215-220, PMID 3211562: **abstract only**. **Vakkur and Bishop 1963** and **Vakkur, Bishop and Kozak 1963** (sources 1 and 2), **Hughes 1976**
(source 4), **Sunderland HR, O'Neill WD** (1976), *Vision Res* 16:1151-1158, PMID 969228, **Nakao S, et al.** (1968), *Nihon Ganka Kiyo*, PMID 5692432, **Thorn F, Gollender M,
Erickson P** (1976; kittens), PMID 969227: **citation only**, no abstract in any record (the V. and B. abstract sentence is from a search engine's copy). **Chandrakumar et al. 2019**
(PMID 31040219): **abstract only** (no lens numbers). **Hughes A** (1972), A schematic eye for the rabbit, and a 1986 starling schematic-eye paper: **citation contexts** through the
Semantic Scholar API, for the meaning of the equivalent index. Sources whose pages answered 403 or a bot check (ScienceDirect, ResearchGate, Springer, Bielefeld) were not read.

## The orbit's orientation (for orbit_deg)

*Added 2026-11-24, from the orbit-orientation brief (the PI: "another parameter of the head across species has to be the orientation of the orbit").
It supersedes section 5.1 (b) and source 30 only in this: Heesy's 66.3° there was a lead read through a search engine; it is now found in two texts that
reproduce it, and what it is measured against is read. Nothing else on this page was edited. Heesy 2004 itself was **not read** (Wiley, closed; no
open copy found), so every Heesy number below is a **secondary** reading, said row by row.*

**In short.** Heesy's "orbital convergence" is **the dihedral angle between the orbital margin plane and the midsagittal plane**; 90° is a margin plane
facing straight ahead, 0° one facing sideways, so **the plane's normal looks `90° − C` lateral of straight ahead (not `C / 2`)**. The cat's `C` is
**66.3°** (Heesy 2004, Table 1, secondary) or **65.4°** (Heesy's 2005/2008 database): the margin plane faces **23.7°** (24.6°) lateral. The human's `C` in the
same table is **79.3°** (n = 2 skulls): **10.7°** lateral. **The cat's orbit faces 13.0° more lateral than the human's.** Proposed `orbit_deg`, definition (b):
**h = 13.0**, **v [open]** (the human's frontation is not read; 0 stays as the stand-in); definition (a): h = 23.7, v = +28 against the palate, a skull plane and not a head posture.
Reliability **C** (secondary tables; n and SD of the cat [open]). The current stand-in is h 10.0 (alpha 15° minus 5°), v 0.

### The numbers

`C` convergence, `F` frontation, `V` verticality, in degrees; Heesy's method is defined under the table. "Read" is how I read the source.

| Quantity | Value | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|
| Convergence `C`, cat (*Felis silvestris* in the table) | **66.3°** (with binocular overlap 98 to 120°) | [open] | orbital plane against the midsagittal plane on dry skulls (Heesy's landmarks, below); species mean | Heesy 2004 Table 1, as reproduced in Ng et al. 2010 Table 1 | **secondary table**: the PMC table page returned a browser check that I did not pass, so I have its row as a search tool quoted it (cat 66.3° and 98 to 120°; human 79.3° and 140°; footnote: values "mainly derived from" Heesy 2004 Table 1) | C |
| Convergence `C`, cat (*Felis silvestris catus*) | **65.4°** | [open] | same method; species mean from Heesy's database | Heesy 2005 (J Morphol) and 2008 (Brain Behav Evol) data, as compiled in Gaillard et al. 2023, Supplementary Data 1 (column "H05"), and in the public data file of Heesy 2008 (Griffin's reanalysis; taxon *Felis_silvestris*) | **two copies of one dataset**: the xls parsed locally from the Europe PMC supplement, and the csv through a fetch tool; the cat's four numbers agree in both, and so do the Lynx and Panthera rows I compared | C |
| Frontation `F` (angle between the nasion-inion chord and the line where the orbital and midsagittal planes meet) | **56.9°** | [open] | as above | as above (columns "Frontation H05", "Frontition") | as above | C |
| Verticality `V` (orbital plane against the palatal plane) | **62.1°** | [open] | as above | as above | as above | C |
| Orbitotemporal angle (noted only) | 120.9° | [open] | as above | as above | as above | C |
| The 21 extant felid entries, `C` (species means, so the spread is between species) | mean 62.6°, SD 4.2°, range 53.6 to 71.2° (`F` 54.4 ± 5.7°, `V` 60.2 ± 5.2°) | 21 taxa | as above | Gaillard 2023 Supplementary Data 1 | xls, parsed locally | C |
| **Human `C`, same table as the cat's 66.3°** | **79.3°** (the "equivalent" 100.7° = 180° − 79.3° is Denion's way of writing it) | **2 skulls** | as above | Heesy 2004, as quoted in Denion et al. 2015, Table 3; the same 79.3° and 140° overlap in Ng et al. 2010 Table 1 | **full text** of Denion (E-utilities XML), Table 3, a secondary report of Heesy; Ng's row as above | C |
| Human `C` by another method (**not subtractable from the cat's**) | CA **98.1° ± 0.282** (SEM; SD 2.8°, n of 100 skulls) in Denion's convention (the orbital plane against the part of the sagittal plane in front of the orbit; 90° straight ahead, larger is more lateral) | 100 | orbital plane against the neuro-ocular plane's reference; landmarks differ from Heesy's | Denion et al. 2015 Table 1 | full text | B |
| Human `F`, `V` on Heesy's scale | **[open]**. Not in Heesy 2008's data file (no *Homo* row). Nearest, **a stand-in and not the human**: *Pan troglodytes* in the same file as the cat, `C` 80.0, `F` 79.9, `V` 87.5 | | | Heesy 2008 data file | fetch tool | D |
| Convergence on **other planes** (conflicts, not averaged) | Finarelli and Goswami: *Felis silvestris* `C` 33.2°, `F` 79.0°; Casares-Hidalgo (no cat): *Lynx* `C` 43.8 to 45.1°, *Panthera leo* 53.3 to 55.2° against Heesy's 59.6 to 65.0° and 59.9 to 67.6° for the same genera | | their own landmarks | Finarelli and Goswami 2009 (through a fetch tool's summary of the PMC page); Gaillard 2023 Supplementary Data 1 | secondary | C |
| Direct: the pupillary axes against the visual axes, cat | pupillary axes diverge, visual axes converge, the angle between each pupillary axis and visual axis about 16° in adults; **no number for the axes' angles themselves** | 23 cats, all ages | photographs; cortical receptive fields | Olson and Freeman 1978 | abstract only (re-read) | C |
| Direct: the lids, the fissure's orientation | **[open]**; only the length is in the page (20 ± 2 mm, row 28) | | | | | |

**What Heesy's convergence is measured against (read).** The orbit is reduced to a plane through three landmarks on its margin: for Heesy, **orbitale superius, orbitale anterius and
orbitale inferius** (Gaillard 2023, Supplementary Information, Table S2, the Heesy 2005 column; the reanalysis page names the same three, OS, OA, OI). Convergence is the dihedral angle
between that plane and the (mid)sagittal plane, with Heesy 2004 as the citation (Gaillard, same text). Three other texts say it the same way: the octodontine-rodent paper (PLoS One 2013:
"following Hessy (2004)", their spelling, the dihedral angle of the orbit plane and the sagittal plane), Pilatti and Astúa 2017 (the dihedral angle of the orbital and sagittal planes; divergent
orbits face more laterally) and Finarelli and Goswami 2009 (through a fetch tool's summary). The midsagittal plane is built from landmarks among prosthion, nasion and inion (Table S2 as I could extract it,
which interleaves four papers' columns: the exact three for Heesy are not certain). Frontation is the angle between the nasion-inion direction and the line where the orbital and midsagittal planes
meet (Gaillard's Supplementary Methods); verticality is the angle between the orbital plane and the palatal plane, which the reanalysis page builds from the prosthion and the midpoints of the first
molars' alveolar borders. **So the marmoset page's reading is the right one: a plane facing straight ahead is 90°, and Gaillard's *Thylacosmilus* at 34.8° is the divergent orbit, like a cow's or a
horse's, that its abstract describes.** Heesy 2004's own methods text was not read: that its landmarks are those of 2005 is an inference.

### The arithmetic

Symmetric skull assumed (left and right orbits mirror images; Heesy's tables are species means, and I do not know whether they average the two sides). Let the margin plane's
outward normal lie at `α` lateral of straight ahead. It makes the angle `90° − α` with the midsagittal plane's normal (the lateral direction), so **`C = 90° − α`, `α = 90° − C`**.
Check: facing straight ahead gives `C` = 90°; Denion's 98.1° for the human is the same plane read from the front half of the sagittal plane, `α = CA − 90°`, and
his table pairs Heesy's 79.3° with 100.7°, i.e. `α` 10.7° either way.

| | `C` | (a) `α = 90° − C`, lateral of straight ahead | angle between the two orbits' normals, `2 α` |
|---|---|---|---|
| Cat, Heesy 2004 Table 1 | 66.3° | **23.7°** | 47.4° |
| Cat, Heesy 2005/2008 data | 65.4° | 24.6° | 49.2° |
| Human, Heesy 2004 (n = 2) | 79.3° | **10.7°** | 21.4° |
| Human, Denion 2015 (n = 100, other plane) | 81.9° on Heesy's scale (180° − 98.1°) | 8.1° | 16.2° |

**Horizontal.** (a) the cat's margin plane faces **23.7°** lateral (24.6° on the 2005/2008 number). (b) species minus human from one table: **23.7° − 10.7° = 13.0°**
(identically `79.3° − 66.3°`: the human's `C` is the offset, and the symmetric assumption cancels). With the 2005/2008 cat against the 2004 human it would be 13.9°, but that
mixes two tabulations, so 13.0° is the figure. "Convergence" read the other way, as the angle between the two orbit normals (zero for a pair facing forward), is `2 α`
(47.4° for the cat), and one orbit's angle is **half** of it; the paper's definition is the dihedral, so the half-of-convergence rule does not apply to these numbers.

**Vertical.** Elevation `ε` of the plane's normal above a named reference: `ε = 90° − V` against the palatal plane, `90° − F` against the nasion-inion chord. Cat: `ε` = 90 − 62.1 = **27.9°**
(palate) and 90 − 56.9 = **33.1°** (chord); the two references differ by about 5° in the cat's skull, so the pair is consistent. **The sign (up) is an assumption**: the angles
are unsigned as printed. I take it from Pilatti and Astúa's wording ("more or less dorsal orientations of orbits") and from the pattern of the dataset (most non-primates well below
90°; callitrichids at 83 to 95° for `F` and 88 to 102° for `V`, i.e. at or past facing forward from the palate), which would be a quirk if low meant facing down. **The palatal plane and
the chord are skull references, not the cat's habitual head posture**, which I did not find (the cat's horizontal canal is held near horizontal in alert animals according to a
search result, not read; its angle to the palate: [open]). If the cat carries its palate pitched nose-down by some tens of degrees, most of the 28° vanishes in the head frame.
(b) for the vertical needs the human's `V` or `F` from the same study: **[open]**. With the chimpanzee as a named stand-in for the human (`V` 87.5 gives `ε` 2.5°; `F` 79.9 gives 10.1°),
the cat would be 25.4° (palate) or 23.0° (chord) above it: a figure about an ape, not a human.

### The proposed `orbit_deg`

| | h (lateral +) | v (up +) | What it assumes |
|---|---|---|---|
| **(b), proposed** | **13.0** | **[open]**: keep the stand-in 0 until the human's `V` and the cat's posture are known (conditional figure above: about +25, chimpanzee stand-in) | the lids face along the margin plane's normal **offset by the human's offset** (the human's lids look straight ahead (0, 0) while its margin plane faces 10.7° lateral): a **named assumption**, not tested on a cat; the symmetric skull; that Heesy's cat (*silvestris*, domestic or wild skulls not said) is the domestic cat |
| (a) | 23.7 | +27.9 (palate) | the lids face along the bony margin plane's normal, whatever the human's do; the vertical is against the skull's palate, not a posture |
| current stand-in | 10.0 (alpha 15° minus 5°) | 0 | the lids open along the optic axis offset by Le Grand's 5°; couples the orbit to alpha, which the PI says are two parameters |
| (b) minus the stand-in | **+3.0°** | | |
| (a) minus the stand-in | +13.7° | +27.9° | |

```json
"orbit_deg": {"h": 13.0, "v": 0.0}
```

(h from definition (b), reliability C; **v is the unchanged stand-in**, not a finding.) That the stand-in lands within 3° of (b) is not a confirmation: the stand-in is an optic-axis
rule, (b) a skull-plane difference, and they are different quantities. The cat's optic axis is `α − γ/2` lateral of straight ahead by this page's section 4 (`α` 16°, `γ` the convergence of the
visual axes, positive in every age by Olson and Freeman's abstract), so **at most 16°**, **while the margin plane faces 23.7°: the margin plane faces at least 7° more lateral than the
optic axis does**, an inequality from an abstract and a derivation, not a measurement.

### What is [open], and the conflicts

1. **Heesy 2004's own text and Table 1** (the cat's n, its SD, the left and right orbits, the landmarks of that paper, whether the cat is domestic): not read; closed, no open copy.
   The 66.3° and 79.3° are as two other papers print them. Needed: the paper, or Heesy's thesis (Stony Brook 2003), which Gaillard cites as the origin of the database.
2. **The human's frontation and verticality on Heesy's scale**: not in the 2008 data file, not read in 2004. Needed for the vertical (b).
3. **The cat's habitual head posture against the palate**, the only way to move `ε` from the skull to the head: not found.
4. **The lids' direction against the bony margin plane**: no photograph or fissure orientation found for the cat; the cat's orbit is an incomplete ring (section 4 of this page: two of five skulls had a complete margin), so
   the margin landmarks sit on an incomplete rim in most skulls (that a ligament closes it in life is general knowledge, not from a source read here).
5. **Conflicts, shown not averaged:** cat 66.3° (2004) against 65.4° (2005/2008), 0.9°; the same genera on other planes read 33.2° (Finarelli and Goswami) and 43.8 to 55.2° (Casares-Hidalgo): the number
   is the plane's, which is why the human must come from the same table; human 79.3° (n = 2) against 81.9° on Denion's plane (n = 100, SD 2.8°), 2.6°. The bony **axis** (a line through the orbit's apex), the
   brief's alternative to the margin plane, is given for the cat by **no source read**.
6. A binocular overlap of 98 to 120° for the cat (Heesy 2004 via Ng; 120° via Gaillard) is a visual field and not an orbit direction: not used.

### Sources for this section

- **Heesy CP (2004).** On the relationship between orbit orientation and binocular visual field overlap in mammals. *Anat Rec A* 281:1104-1110, doi:10.1002/ar.a.20116, PMID 15470671. **Citation only** (OpenAlex lists no open copy); its Table 1 values only as printed in the next two.
- **Ng BSW, Grabska-Barwinska A, Gunturkun O, Jancke D (2010).** Dominant vertical orientation processing without clustered maps: early visual brain dynamics imaged with voltage-sensitive dye in the pigeon visual Wulst. *J Neurosci* 30(19), doi:10.1523/JNEUROSCI.4078-09.2010, PMID 20463233, PMC6632579. Table 1 (cat and human rows) **as a search tool quoted it**; the PMC table page was behind a browser check, not passed; the publisher forbids the XML. Its pigeon and barn-owl rows (80.44° and 81.44° with a lateral pigeon) do not follow the dihedral scale and come from elsewhere, so I used only the two mammal rows, which agree with the other texts.
- **Denion E et al. (2015)** (first author's initial as printed in the paper's how-to-cite line; the other authors not retrieved). Unique human orbital morphology compared with that of apes. *Sci Rep* 5:11528, doi:10.1038/srep11528, PMC4480145. **Full text** (E-utilities XML), Tables 1 and 3, the Discussion on `CA` and the "equivalent" 180° − `CA`.
- **Gaillard C, MacPhee RDE, Forasiepi AM (2023).** Seeing through the eyes of the sabertooth *Thylacosmilus atrox* (Metatheria, Sparassodonta). *Commun Biol*, doi:10.1038/s42003-023-04624-7, PMC10030895. **Full text** (E-utilities XML) and the **Supplementary Information PDF** (text extracted crudely: Table S2, the Methods on the angles) and **Supplementary Data 1** (xls, "Selected data on orbital orientation of Carnivora and Marsupialia from the literature", parsed with a small script of my own from the Europe PMC supplement archive; columns H05, F&G09, P&A17, CH19).
- **Heesy 2008 data file** (*Brain Behav Evol* 71:54-67, doi 10.1159/000108621, which I did not read): the public data of Griffin's reanalysis, `Heesy_2008_reanalysis/data/HeesyData.csv` on GitHub, 296 taxa with phylogeny, read **through a fetch tool's extraction** (a small model's table of the rows asked for). The reanalysis page says the data came with the paper.
- **Heesy CP (2005).** Function of the mammalian postorbital bar. *J Morphol* 264:363-380, doi:10.1002/jmor.10334. **Citation only** (landmarks through Gaillard's Table S2).
- **Finarelli JA, Goswami A (2009).** The evolution of orbit orientation and encephalization in the Carnivora. *J Anat* 214:671-678, PMC2707091. **Through a fetch tool's summary of the PMC page** (Table 1: *Felis silvestris* `C` 33.161, `F` 79.028; the definitions; the authors warn their plane "does not directly correspond to the orbital plane").
- **Casares-Hidalgo C, Perez-Ramos A, Forner-Gumbau M, Pastor JF, Figueirido B (2019).** Taking a look into the orbit of mammalian carnivorans. *J Anat* 234:622-636, PMC6481418. **Citation only** (the PMC XML is not provided, the repository answered with a bot check); its values only through Gaillard's Supplementary Data 1.
- **Octodontine rodents paper.** "Does nocturnality drive binocular vision? Octodontine rodents as a case study", *PLoS One* (2013), doi:10.1371/journal.pone.0084199, PMC3877236 (authors not retrieved). **Full text** (Methods, "Determination of Orbit Convergence Angle").
- **Pilatti P, Astúa D (2017).** Orbit orientation in didelphid marsupials. *Curr Zool* 63:403-415, PMC5804188. **Full text** (E-utilities XML).
- **Olson and Freeman 1978:** abstract re-read through Europe PMC (PMID 681990). **Cox PG, Jeffery N (2008)** and **Jeffery N, Cox PG (2010)**, *J Anat* (extraocular muscle planes against the canals, cat among them): **abstracts only**, no angles.
- Looked for and not reached: Bishop, Kozak and Vakkur 1962 (PMC scan, no text layer I could read), Hughes 1977, Cartmill 1970; Nature Communications' own article page (cookie redirect), the UJI repository (bot check).

## 8. Second reading (2026-11-24)

An independent reader re-opened the sources of the headline rows. **Confirmed:** Yuwatanakorn Table 2 (L 20.3 ± 0.4, ACD 3.7 ± 0.3,
n 24, non-sedated); Kawasaki Table 1 (Rc 8.82 ± 0.49, n 73, 146 eyes; the adults-only 8.93 recomputed); Kim 2026 Table 2 (ACD
4.11 ± 0.32, n 20); the abstracts of Gilger, Konrade, de Andrade Ramos, Carrington 1984 and 1986, and Olson and Freeman (23 cats,
the angle 25° to 16°). **Corrected:** Mirshahi's ± is SD (row 3); Kawasaki's older group is "older than 2 years" in the abstract,
and Table 3's 1-to-2-year females are 8.64 (row 7). **Could not read:** Nagy 2007, so its "full text" is unconfirmed.

## Reconciliation with the human page (2026-11-24, later)

The core's `docs/eye-population.md` and its `EyePopulation` (`eye_population.hpp`) moved the entry to the eye's rest center
`B` (12.5 mm behind the apex for the human, 1.06 `R`), `R` 11.8, the vertical-to-horizontal ratio 0.82 ± 0.10 (README, *Reconciled with the human
page*). **This section supersedes the entry above for the fields that depend on them** (`pupil_distance`, `cornea_offset`,
`vertical_to_horizontal_ratio`, the stand-in widths); the measured millimetres and the derivation's measured parts stand. What is below loads
with `EyePopulation::from_json` (every field a number), `D` = 1.06 `R` **[assumed: no species' center is measured]**.

```json
{
  "name": "domestic-cat",
  "description": "An adult domestic cat eye (docs/eye-populations/domestic-cat.md). Measured: the globe, the cornea, the limbus, the entrance pupil, alpha to the area centralis (16 deg). Stand-ins: B's depth, alpha's vertical part and width, the vertical-to-horizontal ratio, the eyes' distance (skull landmarks), the widths.",
  "radius": {"mean_mm": 10.32, "sd_rel": 0.035},
  "pupil_distance": {"mean": 0.685, "sd": 0.11},
  "cornea_offset": {"mean": 0.195, "sd": 0.1},
  "cornea_radius": {"mean": 0.865, "sd": 0.053},
  "iris_radius": {"mean": 0.8, "sd": 0.0},
  "alpha_deg": {"h": 16.0, "v": 0.0, "sd": 2.0},
  "kappa_deg": {"h": 16.0, "v": 0.0, "sd": 2.0},
  "vertical_to_horizontal_ratio": {"mean": 0.82, "sd": 0.1},
  "eye_distance": {"mean": 3.36, "sd": 0.1}
}
```

Measured here: `radius` (B), `cornea_radius` (B), `iris_radius` (C, one abstract), the `e` inside `pupil_distance` (C), `alpha_deg.h` (C: Olson and Freeman 1978, abstract only; the area-centralis convention). **Stand-ins (D):** `B`'s depth (1.06 `R`), the two widths, `alpha_deg.v` and `.sd` (the human's), `vertical_to_horizontal_ratio`, `eye_distance` (from skull landmarks in two studies). `kappa_deg` (the pupil's axis against the line of sight) is not measured for the cat: its stand-in is `alpha_deg`'s numbers, the pupil on the axis.

## Pupil size: minimum and maximum

*Added 2026-11-24, from the pupil-size brief; a search of PubMed, Europe PMC, PMC full texts (through NCBI E-utilities), a
thesis repository and the web.* **In short.** The cat's pupil is a vertical slit when constricted and about round when
dilated. **No primary text I could read gives the slit's width and height at full constriction, nor a measured
dark-adapted maximum with an n and an SD**: the two papers that measured the pupil against luminance (Hammond and Mouat
1985, awake adults, abstract read; Wilcox and Barlow 1975, anaesthetized, no abstract) are paywalled and were not
opened. The entry therefore holds: **a maximum of 11.7 ± 1.5 mm, a pharmacological value** (0.5 % tropicamide, 8 cats, full
text), which agrees within 0.3 mm with the one dark-adapted figure found (12 mm, a thesis that quotes Hammond and Mouat);
and **a minimum of 1.03 mm area-equivalent, a derived stand-in** (the 135-fold area range applied to that 12 mm). Both are
diameters of the **entrance pupil** (the pupil seen through the cornea), as every source measured it.

### The numbers

Mean ± SD of animals unless said; "n" is cats. Horizontal pupil diameter of a vertical slit is the slit's **width**. Sources
are at the end of this section; codes in the Source column.

| Parameter | Mean ± SD | n (cats) | Method and light | Source | Read | Rel. |
|---|---|---|---|---|---|---|
| Shape | **vertical slit** when constricted; **round** (a 12 × 12 mm circle in the thesis's scotopic case) when dilated; the slit's axis follows the retina's visual streak (section 5.3) | none given | photographs and description; Banks Fig. 1A shows "the vertical-slit pupil of the domestic cat" | B15; P15 | full text (both) | B |
| Area range, dilated to constricted | **135-fold** ("area changes of 135- and 300-fold" for the cat and the gecko, refs 3 to 5: Hammond and Mouat 1985, Wilcox and Barlow 1975, Roth et al. 2009; the thesis attributes the cat's 135 to Hammond and Mouat) | not given | not given | B15 (Introduction); P15 (ch. 5) | full text of both; **primary not read** | C |
| Axes by light, **secondary quote** | scotopic **12 × 12 mm**; mesopic **10.6 × 7 mm**; photopic **6 × 1.5 mm** (area-equivalent 12.0, 8.6 and 3.0 mm; areas 113, 58 and 7.1 mm²). Read as height × width: the thesis defines its pupil by "a vertical height and horizontal width" and writes its vertical slit as 12 × 1.5 mm; **it does not label the axes of these three** | **none, no SD** | "pupil sizes based on measurements from real cats", Hammond and Mouat 1985; no luminance in cd/m²; the paper's table or figure not seen | P15 section 5.2.1 (pp. 74 to 76) | **secondary**: the thesis's text, full | C |
| **Minimum**: fully constricted, bright light (width, height) | **[open]**: no width and height at full constriction in any text read. The photopic 6 × 1.5 mm above is not it: against the scotopic 12 × 12 mm it is a 16-fold area range, not the 135-fold | | | | | |
| Lowest group mean of the horizontal diameter, primary texts (**not a physiological minimum**) | **3.7 ± 2.3 mm** (the untreated eye 7 h after the other eye's drop; text); **3.53 mm** (before oral tropicamide; no SD in the abstract) | 8; 18 | caliper 10 mm in front of the eye, **200 to 220 foot-candles (2150 to 2370 lux)**, cats handled in a room; light and method not in the abstract | EG11; S06 | full text; abstract only | B; C |
| Baseline horizontal diameter in room light, handled cats (**not a physiological state**) | **5.1 ± 1.7** (OD), 5.7 ± 1.5 (OS); **7 ± 0.8** (the second experiment's pre-treatment, Table 1); **5.9** (95 % CI 5.02 to 6.84, a mixed model over day and night); **7.2 ± 1.9**; **9.3 ± 3.2**; **9.35 ± 0.30** (± not labelled; the control eyes pooled) | 8; 6; 10 (12 to 19 months); 6; 10 (10 months to 14 y); 22 cats (1 to 11 y), 22 control eyes | caliper; EG11 at the lux above; S20 3-hourly round the clock, lux metered (values not seen); M16 hourly, light not stated; K20 "fixed light conditions"; P26 oral gabapentin 100 mg an hour before, light not stated | EG11; S20; M16; K20; P26 | full text (all five) | B |
| **Maximum, physiological**: darkness | no primary value read. **12 × 12 mm** (the secondary, scotopic, above); **"usually 8.0 to 9.0 mm"** in awake fixating cats under an aberrometer, light not stated (this page, 5.3, **not re-read here**); 230 mm² in LaMotte and Brown 1970 (a 17 mm circle's area, **citation only**) | | see the rows above | P15; N07 | secondary; as on this page | C |
| **Maximum, pharmacological**: 0.5 % tropicamide, one 30 µL drop | **11.7 ± 1.5 mm** at 1 h (maximal horizontal diameter; text: "maximal pupil dilation"); **11.1 ± 0.7** at 1 h in a second experiment (Table 1; may include the same cats); **10.66 ± 0.17** (± not labelled, n not in the abstract; topical, non-anaesthetized) | **8** (5 F, 3 M, mean 2.2 y, range 0.5 to 5.9; research colony; 3 of 8 Siamese phenotype); 6; not stated | caliper as above, 200 to 220 fc; the 2019 study abstract only | **EG11**; EG11; I19 | **full text**; full text; abstract only | **B** |
| Maximum, pharmacological: other drugs | **14.0 ± 1.7 mm** at 40 min, 1 % cyclopentolate (initial 9.3 ± 3.2); phenylephrine in anaesthetized cats "beyond 12.0 mm" (this page, 5.3); oral tropicamide 8.25 mm 60 min after the dose, still rising (3.53, 6.36, 8.25 mm at T60 = the dose, T90, T120); atropine 0.1 % and 1 %: significant mydriasis, **no sizes in the text** (figures only) | 10 (mixed breed, 10 months to 14 y); not re-read; 18; 6 | Jameson caliper, "fixed light"; as stated; abstract; caliper | K20; N07; S06; H25 | full text; as on this page; abstract; full text | B; C; C; not used |
| Pupil in **infrared or dim light**, dark-adapted tracker | **[open]**: no cat figure from video pupillometry in the dark or in infrared was read. The nearest: Magnin et al. 2026, infrared pupillometry (Neurolight) in 28 awake cats, "good reliability" of the diameter, **no numbers in the abstract**, full text paywalled | | | M26 | abstract only | |
| Pupil's size at rest (hippus), as a fraction | **[open]**. One abstract (1975): regular respiratory fluctuations in the cat's pupil are seen in lightly anaesthetized or tranquilized cats, **not in alert ones**; no amplitude in it | | | R75 | abstract only | C |
| Pupil in relation to the eye | **derived**: 11.7 / 16.5 mm corneal diameter (section 3, row 15) = **0.71**; 11.7 / 20.64 mm axial length = 0.57 (the 14.0 mm one: 0.85 of the cornea). No study reported the ratio | | | | | C |
| Growth and age | **[open]** for the pupil. The 8 cats include one of 6 months; the 22 cats of P26 were 1 to 11 y; **no study read compares ages**. Magnin et al. 2026 find the pupil's diameter associated with **body weight** (abstract) | | | EG11; P26; M26 | | |

**Not used, and why.** Whelan et al. 2026 (*Animals* 16:339) draws cat pupils of **11 ± 1.5, 5.1 ± 1.7 and 3.7 ± 2.3 mm** in
a photograph of one cat "based on a paper by Espinheira Gomes et al.": the same numbers as EG11's (its "11" for EG11's 11.7),
**not an independent measurement**. Medetomidine (70 µg/kg) dilated the pupil to 9.35 ± 0.98 mm (subcutaneous at GV20) and
6.94 ± 1.78 mm (intramuscular) at 30 min, 8 cats per group (an abstract in *Am J Vet Res* 2026, PMID 42575156): a sedative's
effect, neither end of the range. The ellipse with a = 8 mm and b = 0.25 mm in the design of a feline-eye-inspired camera
(*Sci Adv* 2024, PMID 39292769, PMC11409943: full text) is a design parameter, not a cat measurement.

### Derivation to the entry

- **Area-equivalent diameter** (README): `d_eq = sqrt(width × height)`, the diameter of the circle of the same area
  (an ellipse of axes `w`, `h` has area `π w h / 4 = π d_eq² / 4`). **It is an equivalent**: the constricted cat pupil is
  lens-shaped (two arcs), not an ellipse (Parnell says the ellipse is a sufficient approximation, not that it is exact); a
  lens shape of the same `w` and `h` has about 15 % less area than the ellipse (my geometry, not a source), so an equivalent
  from `w` and `h` of a real slit would be about 8 % too large.
- **Maximum.** The dilated pupil is taken as round (the thesis's 12 × 12 mm; EG11 measured only the horizontal axis), so
  `d_eq = d = 11.7 mm`, SD 1.5 mm (8 cats; the text does not label the ± and Table 1's legend says SD). `pupil_max = 11.7 / 10.32 =`
  **1.134**. Width: the relative SD of the pupil measurement 1.5 / 11.7 = 0.128 and `sd_rel` of `R` 0.035 in quadrature,
  `sqrt(0.128² + 0.035²) = 0.133`, times 1.134 = **0.151**. Caveats, said: it is **pharmacological**, taken at the peak of the group
  mean at 1 h (a maximum of means); the 8 cats are 0.5 to 5.9 y, so the youngest are not adults of the page's `R`; and it is one
  laboratory's colony measured with a caliper from outside. The other tropicamide figures (11.1 ± 0.7, 10.66 ± 0.17) are within
  its spread; the thesis's physiological 12 mm is 0.3 mm above it (1.163 `R`); 14.0 mm (cyclopentolate, 1.357 `R`) and Nagy's
  8.0 to 9.0 mm (0.78 to 0.87 `R`) are the extremes of what was read.
- **Minimum, a derived stand-in.** `A_min = A_max / 135`; with `A_max` the 12 mm circle's 113.10 mm²: `A_min = 0.838 mm²`,
  `d_eq = 12 / sqrt(135) =` **1.033 mm** (with 11.7 mm instead: 1.007 mm), `pupil_min = 1.033 / 10.32 =` **0.100** (0.098).
  `w × h = 1.07 mm²` for an ellipse; **no width and height were read at this end.** The two numbers come from the same
  source family (Hammond and Mouat via two secondary texts), **their pairing is an assumption** (that the 135-fold range ends at
  the 12 mm circle), and neither has an n or a spread. **Width `sd = 0.0` means none known**, as on the human page (the spread of `R`
  alone, 0.035 × 0.100 = 0.0035, would only look like a width).
- **What the entry is, and is not.** `pupil_max` is the physiological one only by agreement with a secondary figure; the entry
  says it is **pharmacological** (README). `pupil_min` is a **stand-in built from a ratio**, reliability **D**. The photopic
  6 × 1.5 mm (3.0 mm area-equivalent, 0.29 `R`) is the larger "bright room" value a finder would meet more often than the
  extreme; it is **not** the minimum.
- **Entrance pupil.** Every caliper and photograph sees the pupil through the cornea, larger than the iris opening; with this page's
  `a` 4.51 mm, `e` 3.87 mm and the assumed aqueous index 1.336 the paraxial magnification is `1.336 × 3.87 / 4.51 = 1.15` (derived,
  C). The entry's diameters are of the entrance pupil, the same kind of object as `pupil_distance` (depth `e`) and as the pupil
  finder's fit.

```json
"pupil_min": {"mean": 0.100, "sd": 0.0},
"pupil_max": {"mean": 1.134, "sd": 0.151}
```

(Diameters over `R` = 10.32 mm: 1.03 mm and 11.7 mm; as radii for the finder, 0.52 mm and 5.85 mm, from the camera's scale.
`pupil_max`: **B**, pharmacological, one laboratory's 8 cats; as a physiological maximum **C**. `pupil_min`: **D**, a stand-in
derived from a ratio, no spread.)

### Conflicts

1. **Dark maximum.** 12 × 12 mm (secondary, scotopic) and 11.1 to 11.7 mm (tropicamide) agree; **8.0 to 9.0 mm** (awake, fixating,
   aberrometer, light not stated) is 3 mm smaller. The aberrometer's fixation task is not darkness; that is my reading, not
   the paper's, and the page keeps both.
2. **Room-light baselines** run from 3.5 to 9.4 mm as group means (SD 0.3 to 3.2 mm) across laboratories: neither light nor the
   cats' arousal was controlled, so none is a physiological minimum or a typical dim-light value, and none shows a range
   near 135-fold.
3. **Photopic against the extreme:** 6 × 1.5 mm (16-fold below the scotopic circle) against a 135-fold range: the first is
   not the constricted end.

### [open] and where to look

- **Hammond P, Mouat GSV (1985)** *Exp Brain Res* 59:485-490, doi 10.1007/BF00261338: the width, height and area against
  luminance, with n and the light in cd/m² (the paper that would replace the minimum and the secondary 12 mm); **Wilcox JG,
  Barlow HB (1975)** *Vision Res* 15:1363-1365; **Kappauf WE (1943)** *J Comp Psychol* 36:125-131 (awake cats' pupil width and
  height); **Oh, Bohnsack, Troy (1995)** *Vis Neurosci* 12:281-284 (pupil area against retinal illuminance, urethane; the
  publisher offered a PDF, not opened); Douglas RH (2018) *Prog Retin Eye Res*, PMID 29723580 (review; the repository's copy was
  blocked by a bot filter). Not read: the supplementary tables of Banks et al. 2015.
- **A video-pupillometry study of dark-adapted or infrared-lit cats** (the tracker's own case), with the pupil's axes; Magnin et
  al. 2026 may hold diameters; hippus as a fraction; kittens against adults.

### Sources of this section

B15 Banks MS, et al. (2015) *Sci Adv* 1:e1500391, PMC4643806: **full text** (Introduction; Fig. 1 caption; the 12 × 1.5 mm slit
of Fig. 2 is a model setting). P15 Parnell JAQ (2015) *Depth perception in humans and animals*, Durham PhD thesis,
etheses.durham.ac.uk/id/eprint/11260, ch. 5: **full text** (a secondary source: no table of the cats' data). EG11 Gomes FE,
Bentley E, Lin T-L, McLellan GJ, *Vet Ophthalmol* 14 Suppl 1:75-83 (2011), PMID 21923827, PMC3348182: **full text** (the author
manuscript, read through E-utilities XML; Methods, Results, Table 1). S06 Schmidt KS, Hacker DV, Kass PH (2006) *Vet Ophthalmol*
9:137-139, PMID 16497239: **abstract only**. K20 Kovalcuka L, Nikolajenko M (2020) *Open Vet J* 10:59-67, PMC7193883: **full
text** (Table 3). S20 Slenter IJM, et al. (2020) *Vet Ophthalmol* 23:16-24, PMC7004053: **full text**. M16 McDonald JE, et al.
(2016) *Vet Ophthalmol* 19 Suppl 1:13-23, PMC4755930: **full text**. P26 Park S-E, Hwang J, Kang N, et al. (2026) *Vet Ophthalmol* 29,
doi 10.1111/vop.70078, PMC12961361: **full text**. I19 "Effects of intracameral injection of epinephrine and 2 % lidocaine on pupil
diameter, intraocular pressure, and cardiovascular parameters in healthy cats", *Vet Ophthalmol* 2019, PMID 29975454: **abstract
only**. H25 Handel, et al. (2025) *Vet Ophthalmol*, PMID 39175191, PMC12274123: **full text** (no pupil sizes in tables or text). M26 Magnin
M, et al. (2026) *Res Vet Sci* 198, doi 10.1016/j.rvsc.2025.105982: **abstract only**. R75 "Respiratory fluctuations in pupil size"
(1975) *Am J Physiol*, PMID 1130509: **abstract only**. N07 Nagy 2007, section 7 item 15 of this page (not re-read). HM85, WB75,
K43: **citation only** (HM85: abstract read). Whelan, et al. 2026 *Animals* 16:339, PMC12837537: **full text**, no new data.

**Since this section:** the file `populations/species.json` is the source and has the limbus from the *Iris radius and the limbus* section, the pupil range (*Pupil size*), and a `stand_ins` list; read it, not the JSON above.

**Alpha updated (2026-11-24, after the lens report; the angle was then called kappa):** the file has `alpha_deg` h 15°, v 0°, sd 5°. Two studies: Olson and Freeman 1978, 16° (23 cats of all ages, abstract only), and Bishop, Kozak and Vakkur 1962, right 11 ± 4° and left 14 ± 6° lateral, 13° on average, vertical about −1 and 0° (SD 3 and 2) in 9 cats by Purkinje images, read from the page images (Table 3, pp. 494, 495, 500; the authors call the method approximate). The mean of the two weighted by n is 15°, and the width is the animals' own spread, 5°, in place of the human's stand-in 2°.
