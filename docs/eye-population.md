# The human eye population: the numbers and where they come from

The 3D eye model (PLUGINS-SPEC 8.5.3) is
fitted with priors: for every parameter a mean and a width. A named **eye population**
(8.5.4) holds those numbers for one kind of eye,
expressed as one scale (the eyeball's radius `R`) and fractions of it. This page is the reference for the **adult
human** population: each number, the studies behind it, how reliable it is, and how it becomes the entry.

**How the evidence was gathered (2026-11-24).** Five readers went through the open literature, one topic each (the
centres of rotation, the globe's size, the cornea and the pupil, angle kappa, the interpupillary distance). Every page
reached them through a summarizing fetch tool, and many journals' pages (PMC, PubMed, Semantic Scholar, IOVS) were
closed to automated reading, so some values come from Europe PMC's full-text XML, some from search summaries, and
some only as one paper's citation of another. **Before a number here is quoted in a paper, check it against the
source.** The tags:

| Tag | Meaning |
|---|---|
| **P** | the number was read in the paper's own text or table (through the fetch tool) |
| **C** | cited second-hand, in another paper that was read |
| **S** | seen only in a search result's summary |
| **calc** | worked out for this page from other numbers; not in any source |

## 1. The entry

**In the program** (2026-11-24): this is the `human` population (`src/core/eye_model/eye_population.cpp`), the default of the setting
`subject.population`; `le-grand` is the schematic eye with one center of rotation that the rendered and synthetic eyes are drawn from; `berkeley-emmetropic`
and `berkeley-myopic` are the human's with the optics of the Berkeley eye models (section 8). A source
that draws eyes says which, and the setting follows it. Plugins add more (`EyePopulations::instance().add`).

Fractions are in units of the **scale**, measured **from the eye's rest center `B`**, the center the vertical turns are about
(the model's `rest_center`, 8.5.3). A width is
a standard deviation: of the scale, relative to its mean; of the fractions, in units of the scale; of the vertical-to-horizontal ratio, absolute.

**`R` is the globe's radius: the sclera's sphere about `B`, without the cornea** (the PI, 2026-11-24: *"R should be the radius of the globe, the
sclera. Without cornea. Otherwise is too confusing"*). The cornea's sphere (center `C1`, radius) meets it in a ring, the **limbus**, as wide as the iris;
**the plane of that ring holds the iris and, a little behind it, the pupil as the camera sees it** (*"limbus plane … contains the iris and the pupil"*). So the numbers
are **`R`, the cornea's radius, the iris's width and the pupil's offset behind the limbus's plane; the cornea's center follows them** (the PI, 2026-11-24, on `R` changing
when the cornea or the iris was edited: *"R should not change"*, *"Yes, C1 follows R"*): the ring is on the globe, so the limbus's plane is `sqrt(R² − (iris/2)²)`, and the
cornea's sphere goes through it, so **`C1 = sqrt(R² − (iris/2)²) − sqrt(rc² − (iris/2)²)`**; the pupil's distance from `B` is the plane less the offset. Four numbers (`R`, `C1`, `rc`,
iris) have three degrees of freedom, and `C1` is the one that gives way. The scale is `R`, and only typing it changes it: an edit of the cornea's radius or the iris's width
moves `C1` and the apex, and leaves `R` where it is; an edit of `R` in the Eye model tab scales every part, `C1` with them. `C1` keeps its spread, how far a calibration may move it. For the human the globe comes to **11.44 mm**; the ORNL model has 11.5 ([references.md](references.md)). The entry used to take half the axial
length (23.6 / 2 = 11.8 mm, section 3) for `R`; the sclera's sphere through the limbus is 3 % smaller.

| Parameter | Symbol | Mean | Width | Basis (section) |
|---|---|---|---|---|
| Scale (the globe's radius `R`) | `R` | 11.44 mm | 0.04 (0.46 mm) | the sclera's sphere through the limbus, from the numbers below; the axial length's spread, 23.6 mm ± 1.0, is 4 % of half (3) |
| Vertical-to-horizontal ratio | `ρ` | 0.82 | 0.10 | the four centre-of-rotation studies (2) |
| Cornea's center from `B` | | 0.413 (4.72 mm), **derived** | 0.103 (1.2 mm) | follows `R`, the cornea's radius and the iris (above); 12.5 − 7.8 (2, 4) |
| Cornea's radius | | 0.681 (7.79 mm) | 0.021 (0.24 mm) | keratometry and topography (4) |
| Iris radius (not fitted) | | 0.516 (5.9 mm) | 0.020 (0.22 mm) | white-to-white 11.8 mm ± 0.45 (4) |
| Pupil, behind the limbus's plane | | 0.032 (0.36 mm) | 0.035 (0.4 mm) | the entrance pupil's 3.05 mm behind the apex against the limbus's plane, 2.7 mm; the width is about the anterior chamber's depth spread, **an assumption, source not read** (4) |
| *Follows:* the limbus's plane / the pupil's distance / the apex | | 9.80 / 9.44 / 12.51 mm | | the pupil's distance was a number of its own, 0.80 R (9.45 mm), width 0.11 |
| Alpha, horizontal (nasal) and vertical: the line of sight from the optical axis (the cornea's and lens's, the one P1 and P4 follow) | | 5°, 0° | 2° each | **no study of alpha here**: the numbers are kappa's below, which is what the entry had before kappa and alpha were told apart (5) |
| Kappa, horizontal (nasal) and vertical: the line of sight from the pupil's axis (fitted only with P4) | | 5°, 0° | 2° each | magnitude 5.0° ± 1.4° (5) |
| Eyes' distance (between the eyeballs' centers) | | 5.34 (63 mm) | 0.31 (3.7 mm) | the interpupillary distance, far (6) |
| Real pupil's smallest and largest diameter | | 0.17 and 0.68 (2 and 8 mm) | none | **the usual textbook range; no source read yet** (7) |
| Lens (for the P4 image): front 3.6 mm behind the apex, 3.6 mm thick, radii 10.2 and 6.0 mm, indices 1.42 and 1.386 | | 0.305, 0.305, 0.864, 0.508 | none | **Gullstrand's and Le Grand's schematic eyes, not measured populations**; no spread known |

```json
{
  "name": "human",
  "description": "An adult human eye (docs/eye-population.md).",
  "radius":         {"mean_mm": 11.442, "sd_rel": 0.04},
  "vertical_to_horizontal_ratio": {"mean": 0.82, "sd": 0.10},
  "cornea_offset":  {"sd": 0.103},
  "cornea_radius":  {"mean": 0.6806, "sd": 0.0206},
  "iris_radius":    {"mean": 0.5156, "sd": 0.0196},
  "pupil_offset":   {"mean": 0.0318, "sd": 0.0350},
  "alpha_deg":      {"h": 5.0, "v": 0.0, "sd": 2.0},
  "kappa_deg":      {"h": 5.0, "v": 0.0, "sd": 2.0},
  "eye_distance":   {"mean": 5.507, "sd": 0.320},
  "pupil_min":      {"mean": 0.1748, "sd": 0.0},
  "pupil_max":      {"mean": 0.6992, "sd": 0.0},
  "optics": {"lens_depth": {"mean": 0.3146, "sd": 0.0}, "lens_thickness": {"mean": 0.3146, "sd": 0.0},
             "lens_front_radius": {"mean": 0.8914, "sd": 0.0}, "lens_back_radius": {"mean": 0.5244, "sd": 0.0},
             "lens_index": {"mean": 1.42}, "cortex_index": {"mean": 1.386}}
}
```

Three things to know about it:
- **The widths are mostly the studies' spreads, which include measurement error**, so they are generous. The data a
  calibration collects (about 1 % on the gain from a grid) outweigh the prior wherever they can see a parameter; the
  widths decide what the data can't tell apart.
- **The fractions are not independent.** The cornea's center starts from `B`, so it carries the uncertainty of where `B` is; the pupil's distance now
  follows the cornea's sphere and the iris (the limbus's plane), so what moves one moves the other. The entry keeps each number's own width.
- **The vertical-to-horizontal ratio is the least certain number here** (2): the studies disagree by more than their stated spreads.

## 2. The centres of rotation: horizontal and vertical

The model turns the eye about two axes at different depths (8.5.3,
"The eye's two centers"). The depth of each behind the corneal apex, from the studies that measured both:

| Study | n | Horizontal (mm) | Vertical (mm) | Difference | Read |
|---|---|---|---|---|---|
| Ohlendorf, Schaeffel, Wahl 2022 | 59 right eyes, age 36.6 ± 9.1, −9.7 to +6.8 D | 15.3 ± 1.5 (12.4–18.0) | 12.5 ± 1.3 (7.3–15.7) | 2.8 ± 1.5 | **P** |
| Grolman 1963 | 50 | 14.5 ± 0.55 | 13.1 ± 0.7 | 1.4 | **C** (via Ohlendorf) |
| Fry & Hill 1962 | 6 (28 for the horizontal in another report) | 14.9 (or 14.8) | 12.3 (or 12.2) | 2.6 | **C** (the two secondary sources differ by 0.1 mm) |
| Aguirre 2021 (preprint) | 30 right eyes, mean age 28 | 13.9 median (13.8 in the abstract) | 12.2 median (12.1) | about 1.7 | **P** |

- **Methods differ.** Ohlendorf: a video eye tracker, the centre found from the lateral displacement of the pupil
  over saccades to ±11.9° at 80 cm, assuming the entrance pupil 3.6 mm behind the apex and the cornea's radius 7.6 mm.
  Aguirre: a model fitted to a nine-target gaze calibration. Fry & Hill: fixation at ±40° horizontally, the centre
  taken as the intersection of lines. Grolman measured "the sighting center".
- **Direction agrees:** the horizontal centre is deeper in all four, by 1.4 to 2.8 mm.
- **The vertical-to-horizontal ratio** is `(vertical − p) / (horizontal − p)`, `p` the entrance pupil's depth (3.05 mm; 3.6 for
  Ohlendorf, as they assumed). **calc:** Ohlendorf 0.76, Fry & Hill 0.78, Aguirre 0.85, Grolman 0.88; mean 0.82,
  spread between studies 0.05. Ohlendorf's difference SD (1.5 mm over a reach of 11.7) puts the spread between
  subjects, measurement error included, near 0.13. The entry takes 0.82 ± 0.10.
- **Why they differ is not known.** Ohlendorf calls the flatter vertical meridian of the globe "speculative"; the
  globe's measured diameters do not support it (3). The difference is unrelated to axial length (p > 0.99).
- **Other dependences.** Both centres sit deeper with axial length, weakly (Ohlendorf: r = 0.28 horizontal, 0.25
  vertical; Aguirre: about 0.2 mm per mm). Fry & Hill: about 0.15–0.17 mm per dioptre of myopia (**C**). Von Noorden
  & Campos: 13.5 mm in emmetropes, 14.5 in myopes (**C**, via Ohlendorf).
- **Where the single 13.5 mm comes from.** The model has used one center, 13.5 mm behind the apex (Le Grand). It
  is close to the average of the two depths above (about 14.7 and 12.5, mean 13.6). The entry's `B` is the vertical
  one, 12.5 mm behind the apex; the horizontal axis is `s (1/ρ − 1)` behind it, about 2.1 mm for these numbers.
- **Not read:** Fry & Hill and Grolman's own texts; Hayami 2002; a Demer-group MRI paper whose abstract claims a true
  axis more than 2 mm medial and about 1 mm posterior to the globe center (unverified; PMC blocked it).

## 3. The globe's size

| Quantity | Value | Source |
|---|---|---|
| Axial length, healthy adults, IOLMaster | 23.80 ± 1.05, n = 218 (men 24.2 ± 1.0, women 23.4 ± 1.0), age 21–69 | Zocher 2016 **P** |
| Axial length, emmetropes | 23.54 ± 0.73 (Zocher, about 81 eyes); 23.66 ± 0.62, n = 27 (Gilmartin 2013); 23.11 ± 0.62, n = 40, age 60 (Kim 2017, clinic) | **P** |
| Axial length, a population (Lenstar, age 40–64) | 23.14, n = 4,869; SD about 1.0 (from the mean ± 2 SD range) | Hashemi 2012 **P**, SD **calc** |
| The globe's three diameters | width 23.56, height 24.14, length 24.16 at 0 D (3 T MRI, n = 58, age 18–28) | Pope 2017 **P** (regression intercepts, not means) |
| Temporal–nasal and inferior–superior, emmetropes (MRI) | 25.33 ± 0.69 and 25.67 ± 0.81 (right) | Gilmartin 2013 **P** |
| Height 23.58 ± 0.61, width 23.19 ± 0.90, axial 23.40 ± 0.68 | emmetropes | Kuo 2021 **P** (the paper's n and table disagree) |
| Transverse 24.16, sagittal 23.80 (CT, n = 250) | | Bekerman 2014 **P** (SDs inflated by 3 mm slices) |

- **Half the axial length** is 23.6 / 2 = 11.8 mm; the SD of the axial length is 0.6–0.75 mm in emmetropes and
  about 1.0 mm in mixed-refraction adults, so ± 0.3–0.5 mm: 3–4 %. **That is the entry's spread for `R`** (4 %), but not its mean: `R` is the sclera's
  sphere about `B` through the limbus, 11.44 mm (section 1), 3 % under half the axial length; the globe about `B` is not the axial length's sphere
  (the back of the eye is the retina's curvature, and `B`, the vertical center of rotation, is not its center). 12 mm was our first round number.
- **The globe is not a flatter sphere vertically.** The MRI studies (internal outline) find the vertical diameter
  1–2 % **larger** than the horizontal; textbook external values and the CT study the horizontal 1.5–2 % larger. None
  finds a vertical diameter flat enough to explain a vertical-to-horizontal ratio of 0.8.
- **Not read:** Atchison 2005, Bron/Tripathi, Singh 2006 (no emmetrope dimensions); Atchison 2004's abstract only.

## 4. The cornea, the pupil and the iris

| Quantity | Value | Source |
|---|---|---|
| Corneal radius, mean of flat and steep | 7.83 ± 0.23 mm, n = 229, age 20–29, myopic (keratometer) | Kato 2019 **P** |
| | 7.86 ± 0.25, n = 500, Pentacam | Al-Somali 2023 **P** |
| | mean K 43.48 D (7.76 mm **calc**), n = 2,672, no SD | Hashemi 2021 **P** |
| | 7.77, n = 100 (abstract) | Read 2006 **S** |
| Anterior chamber depth (apex to lens front) | 3.80 ± 0.26, deeper in myopes (r = −0.30) | Kato 2019 **P** |
| | 3.08–3.14, cataract eyes, IOLMaster 700 | Teshigawara 2020 **P** |
| Entrance pupil depth behind the apex | 3.038 (Le Grand, ray-traced for a pupil at 3.60); 3.045 (Gullstrand) | lecture notes, Gross 2008 **P**; a model output, not a measurement |
| White-to-white | 11.71 ± 0.42, n = 390, Orbscan II | Rüfer 2005 **S** |
| | 11.80 (men 11.87, women 11.75), SD about 0.5, n = 4,787, Lenstar | Hashemi 2015 **P** |
| | by device, n = 35: Orbscan 11.77 ± 0.40, IOLMaster 12.40 ± 0.43, Galilei 12.25 ± 0.42 | Buckenham Boyle 2021 **P** |

- **Cornea:** 7.8 mm ± 0.25 (about 3 %). Horizontal against vertical radii, with SDs, were not found in open text
  (Dubbelman 2006, Kiely 1982, Guillon 1986 are paywalled). With-the-rule astigmatism of 1 D or more is in 27 % of one
  large sample (Hashemi 2021): the vertical meridian is usually the steeper.
- **Entrance pupil:** no study measured it in a population. **calc:** with an axial magnification of about 0.96, the
  anterior chamber's SD of 0.26 mm gives about 0.25 mm. Dilation to 6 mm or more moves the chamber by 0.06 mm.
- **Iris:** 11.8 mm ± 0.45; the device changes it by up to 0.6 mm. Half of it over `R` is 0.50: the iris radius is
  about half the eyeball's radius.
- **Where the classical numbers come from (Gross 2008, the Handbook of Optical Systems).** Le Grand's theoretical eye:
  cornea 7.80, thickness 0.55, aqueous 3.05, so the pupil 3.60 behind the apex; the center of rotation 13.5 behind it.
  Gullstrand's cornea is 7.70, entrance pupil 3.045. The handbook calls the values "synthetic and effective" and says
  real eyes scatter broadly around them. Nothing read says which are measured means and which are rounded;
  the original papers (Gullstrand 1909, Le Grand & El Hage 1980) were not read. 13.5 is "for convenience".
- **Guestrin & Eizenman 2006** (eye tracking, Appendix A): cornea radius 7.8, the cornea's center 5.3 mm from the
  center of rotation, the apex 13.1 mm from it; 5.3 is "inferred" from Young & Sheena 1975 (not read), no variability.
  **calc:** with the cornea's radius 7.8 and the two centres' depths above, the cornea's center is about 7.5 mm
  from the horizontal center and 4.7 mm from the vertical one.

## 5. Angle kappa

| Study | n | Result | Read |
|---|---|---|---|
| Gharaee 2015, Orbscan II | 977 adults (1,954 eyes), age 18–35 | magnitude 4.97 ± 1.38° (right 5.16 ± 1.44, left 4.78 ± 1.31), falling with age (5.53° under 20, 4.76° over 35) | **P** (Europe PMC XML) |
| Hashemi 2010, Orbscan II | 442 people, 800 eyes | right-eye magnitude 5.46 ± 1.33°; myopes 5.13, emmetropes 5.72, hyperopes 5.52 | **S** (abstract) |
| Choi & Kim 2013, Orbscan II | 436 eyes, Koreans, age 59 | men 4.70 ± 2.70°, women 4.89 ± 2.14° | **P** |
| Neuman 2024, IOLMaster 700 | 8,119 eyes, cataract candidates, age 70.7 | in **mm**: horizontal right 0.289 ± 0.222, left 0.229 ± 0.225; vertical right 0.020 ± 0.210, left 0.055 ± 0.216 | **P** |
| Tabernero 2007, Purkinje | 18, age 20–26 | the pupil's axis temporal to the line of sight; larger in hyperopes; no numeric mean in the text | **P** |

- **What these measure.** Orbscan, IOLMaster and Casia report the offset of the pupil's center from the first
  Purkinje reflex (a chord, in mm, or an angle worked out from it), not the angle between the pupil's axis and the
  line of sight. They scale to the usual 5° but are not the same thing.
- **The horizontal mean of about 0 in Gharaee (−0.02 ± 0.49) is an artifact:** the sign is mirrored between the eyes,
  so right and left cancel (right −0.44, left +0.37). Gharaee's component values are labelled mm in the tables and
  degrees in the abstract; **do not derive a component SD in degrees from it.**
- **What stands:** a magnitude of about 5° ± 1.3–1.4°, nasal for the line of sight relative to the pupil's axis;
  hyperopes larger than myopes (four studies); a small fall with age in the young adult studies (the cataract study
  has the opposite). Per component, only mm values exist (0.2 mm, about 2°); the entry takes 2° for each.
- **Alpha and kappa, and the pupil's decentration.** The model has two angles and the pupil's place follows from them. **Alpha** is the line of sight from the model's
  axis, the cornea's and lens's optical axis (the one P1 and P4 follow); **kappa** is the line of sight from the pupil's axis, the clinic's angle; the **pupil's
  decentration** is alpha less kappa: how far the pupil's center is off the optical axis, in degrees seen from the cornea's center of curvature (4.7 mm from the
  entrance pupil), nasal and above, and it is not a number of the entry or of the fit. A fit with P4 fits both alpha and kappa; without P4 the pupil is on the
  model's axis, so kappa is alpha and one angle is fitted. The kappa studies above are the prior of kappa; alpha has no study here and takes the same numbers
  (so the decentration's prior is 0°, 2.8° wide). What it is compared with: Wildenmann and Schaeffel 2013 (the abstract only; 4 mm pupil, the pupil's
  center against the corneal center) found the pupil 0.14 to 0.18 mm nasal and 0.27 to 0.30 mm above, a spread of 0.2 to 0.3 mm (about 2° and 3.5°), and its
  change with the pupil's size is another 0.05 mm per mm of diameter on average (some people more than 1.5° per mm). It is against the corneal center (the
  limbus's), not against the axis P1 and P4 give, which is close, not the same. Before this split the entry carried that pair as a prior of the decentration
  itself (2°, 3.5°, 3° wide) and kappa's numbers stood for alpha.

## 6. The distance between the eyes

| Source | Women | Men | Pooled |
|---|---|---|---|
| ANSUR II 2012 (Gordon et al., Natick TR-15/007; Hoya pupillometer; age 17–58) | 61.7 ± 3.6, n = 1,986 | 64.0 ± 3.4, n = 4,082 | 63.25 ± 3.63, n = 6,068 (**calc**, 67 % men) |
| ANSUR I 1988 (Dodgson 2004, Tables 1–2) | 62.31 ± 3.60, n = 2,205 | 64.67 ± 3.71, n = 1,771 | 63.36 ± 3.83, n = 3,976 |
| Fesharaki 2012 (Iranian clinic, autorefractor) | 61.13 ± 3.5 | 63.58 ± 3.9 | 62.10 ± 3.7, n = 1,500, range 42–75 |

- **A 50/50 sex mix** of ANSUR II: about 62.85 ± 3.68 (**calc**). The entry takes 63 ± 3.7 mm.
- **Age:** about 1–2 mm gained after 20 (Fesharaki: 61.5 at 20–29, 62.1 at 30–50, 63.1 over 50).
- **It is the far value.** Near (40 cm) is about 3 mm lower (Gantz 2021, n = 199: 59.3 to 56.3; Jung & Chu 2024). The
  model's eyes' distance is that of the eyeballs' centers, which at far fixation equals the pupils': the entry is the
  far one. **calc:** the pupils' nasal shift from convergence at 40 cm is about 1.7 mm in all, less than the 3 mm
  measured; nothing read explains the rest (kappa moves the pupils too).
- **Left–right asymmetry** (monocular distance from the nose bridge, Arenas 2014, n = 1,262): 31.65 ± 1.86 right,
  30.90 ± 1.80 left; the mean absolute difference 1.28 ± 1.04 mm. This is what the head's `left` deviation looks
  like for an eye, and is the setup's to bound.
- **Not read:** the ANSUR I report; Evereklioglu 1999 (the near–far difference, via Dodgson).

## 7. Open points

- **Vertical-to-horizontal ratio.** Four studies with different methods; the entry's 0.82 ± 0.10 covers them. A direct measurement
  of the pupil's excursion against the angle, up against aside, in a video tracker would settle it; none was found.
  The fit of `ρ` on real recordings is the test.
- **Covariance.** The fractions measured from `B` share the pivot's depth. A full covariance for the entry is possible
  (8.5.3); not used yet.
- **Kappa in degrees, per component.** Not in the open literature that was reachable. **Alpha** has no study of its own here: it takes kappa's numbers.
- **Entrance pupil depth.** A model output (3.04–3.05); its population spread is **calc**.
- **Axial length by age, sex and refraction** move `R` by 0.5 mm or more (men 0.4–0.8 mm longer than women; myopes
  2 mm longer than emmetropes). The entry is for adults of mixed refraction.
- **The pupil's range** (2 and 8 mm) is the textbook figure; a source for it, and for its spread, is to be read.
- **Other species** are a separate page each (`docs/eye-populations/`).

## 8. The Berkeley populations

`populations/berkeley-eye-models.json` holds two more human entries, **`berkeley-emmetropic`** and **`berkeley-myopic`**: the optics of the Berkeley
wide-field eye models (Hastings, Tiruveedhula, Roorda, *J Vis* 2024) with the `human` entry's numbers for what those models do not hold. They are
options of `subject.population`; the `human` stays the default.

**The models.** Optical eye models (Zemax) *fitted* to wide-field wavefront aberrations that five laboratories measured earlier: 28 emmetropic right
eyes (−0.5 to +0.5 D) and 20 myopic (−1.5 to −4.5 D), and three representative eyes made from them: the *ideal* and the *typical* emmetropic eye (the
mean of the 28: their radii and thicknesses are the cohort's mean) and the typical −2.75 D myopic eye (the mean of the 20). Each has a biconic cornea
(front and back), an aqueous, a lens with aspheric surfaces and a graded index (Navarro), a vitreous, a retina, and the tilts and decenters of the cornea
and the lens. During the fit every anatomical parameter was held to the range the literature gives for it. The authors' table of all the models
(the paper's supplement, with the Zemax files) allows its use for research and asks that publications cite the paper; it is not in this repository.
`python3 scripts/berkeley_populations.py TABLE.xlsx --write` makes the file from it.

**What an entry takes.** Lengths in mm, **P** = a number of the table, **calc** = worked out for the entry (paraxial optics; the numbers are rounded):

| Part | `berkeley-emmetropic` | `berkeley-myopic` | From |
|---|---|---|---|
| Cornea's radius (the two meridians' mean) | 7.69 ± 0.36 | 7.80 ± 0.34 | **P**: the representative eye; the SD of the eyes |
| Lens's front, behind the apex (cornea + aqueous) | 4.04 ± 0.42 | 4.02 ± 0.37 | **P** (0.587 + 3.453; 0.585 + 3.430) |
| Lens: thickness | 3.96 ± 0.42 | 3.81 ± 0.36 | **P** |
| Lens: front radius, back radius | 11.5 ± 2.0, 5.46 ± 0.51 | 11.1 ± 2.5, 5.36 ± 0.44 | **P** |
| Lens: uniform index, cortex index | 1.4186, 1.371 | 1.4209, 1.371 | **calc**: the power the model's lens must have for the eye to focus on its retina (0 D; −2.75 D), as a uniform lens of its radii and thickness; and the model's lens-surface index at the d line |
| Pupil, behind the limbus's plane | 0.72 ± 0.33 | 0.74 ± 0.35 | **calc**: the stop imaged through the cornea is 3.48 (3.44) mm behind the apex, the limbus's plane 2.76 (2.70) for the human's iris width; the SD is the eyes' own |
| Globe's radius `R` | 11.40, SD 3.8 % | 11.45, SD 4.1 % | the apex as far from `B` as the human's (12.51 mm), as for the human; the SD of the axial length (24.25 ± 0.91; 25.17 ± 1.03 mm) |
| Iris, eyes' distance, vertical-to-horizontal ratio, alpha, kappa, the pupil's range, the cornea's allowed move | the human's | the human's | the models do not hold them; the same sizes in mm |

Against `human`: the cornea is 0.1 mm steeper (7.69 against 7.79 mm), the iris and the lens's front 0.44 mm deeper (4.04 against 3.6), the lens a little
thicker (3.96 against 3.6) and flatter in front, the entrance pupil 0.4 mm deeper behind the apex (3.48 against 3.07), and **every lens number has a
spread** where the human's (Gullstrand and Le Grand) has none.

**Read before relying on a spread.**
- **They are the spreads of fitted models, not of measured eyes.** A fit that holds each parameter to a range leaves many eyes at the range's end: the
  aqueous is at its largest value (to 0.3 % of the cohort's range) in 19 of 28 emmetropic eyes and 12 of 20 myopic, the cornea at its thickest in 15 and
  12, the lens's back radius at its smallest in 5 and 10. The SD of the lens's depth is largely the range's, and the means of those parts are pulled to
  the range's end too. The paper says the same of the covariances: they are not understood.
- **The widths are independent**, as the human's are; the paper warns that a model made of independent draws need not be a plausible eye.
- **The cohorts are small** (28 and 20) and the myopic one spans 3 D; its lens index is matched at the typical eye's −2.75 D.
- **What the format cannot hold stays out:** the biconic cornea (its two radii are averaged), the graded index (a uniform lens of the same power stands
  in for it, so P3 and P4 are those of that lens), and the tilts and decenters of the cornea and lens (a lens tilt of 3 to 5° and a decenter of 0.5 mm
  would move P3 and P4 on the eye).
- **The rendered eye's posterior cornea is the renderer's, not the models'.** It is drawn through Le Grand's thickness and the iris's root, which
  for these deeper irises gives a radius of 6.15 (6.17) mm, against the models' 6.61 (6.53). The entrance pupil is where the entry's `pupil_offset`
  puts it, so a camera still sees the pupil there.
- **The indices are the d line's** (1.376, 1.336, 1.371; the paper's Cauchy coefficients give the same). The models' indices are dispersive: at 850 nm,
  the infrared of a tracker, the cornea, the aqueous and the lens's surface are 0.006 to 0.007 lower (calc).
- **The borrowed parts are the human's, not these eyes':** `R` follows the human's depth of the eyeball's center, so a longer eye does not get a deeper one
  here (a deeper `B` for the longer myopic eyes is possible: the centers of rotation sit deeper with the axial length, section 2).

## References

- Hastings GD, Tiruveedhula P, Roorda A. Wide-field optical eye models for emmetropic and myopic eyes. *J Vis* 2024 (preprint and supplement: the parameters of the 51 models, Zemax files). [eScholarship](https://escholarship.org/uc/item/7dp2m4tx). Navarro R, Palos F, González L. Adaptive model of the gradient index of the human lens I. *JOSA A* 2007;24:2175 (the lens of these models); Navarro R. Adaptive model of the aging emmetropic eye and its changes with accommodation. *J Vis* 2014;14(13):21 (their media and the dispersion).

- Ohlendorf A, Schaeffel F, Wahl S. Positions of the horizontal and vertical centre of rotation in eyes with different refractive errors. *Ophthalmic Physiol Opt* 2022;42:376. [PMC9303901](https://www.ncbi.nlm.nih.gov/pmc/articles/PMC9303901/)
- Fry GA, Hill WW. The center of rotation of the eye. *Am J Optom* 1962;39:581–95. Grolman B. The sighting center. 1963 (cited in Ohlendorf).
- Aguirre GK. A model of the appearance of the moving human eye (preprint, 2021); The entrance pupil of the human eye (bioRxiv 325548; *Sci Rep* 2019, [PMC6597540](https://pmc.ncbi.nlm.nih.gov/articles/PMC6597540/)).
- Zocher MT et al. *BMC Ophthalmol* 2016;16:79, [PMC4895813](https://pmc.ncbi.nlm.nih.gov/articles/PMC4895813/). Gilmartin CA et al. *IOVS* 2013;54:7240. Hashemi H et al. *BMC Ophthalmol* 2012, [PMC3500253](https://pmc.ncbi.nlm.nih.gov/articles/PMC3500253/). Kim et al. *Sci Rep* 2017, [PMC5517507](https://pmc.ncbi.nlm.nih.gov/articles/PMC5517507/).
- Pope JM et al. *Biomed Opt Express* 2017;8:2386, [PMC5480487](https://pmc.ncbi.nlm.nih.gov/articles/PMC5480487/). Kuo et al. *Healthcare* 2021;9:966, [PMC8394670](https://pmc.ncbi.nlm.nih.gov/articles/PMC8394670/). Bekerman I et al. *J Ophthalmol* 2014:503645, [PMC4238270](https://pmc.ncbi.nlm.nih.gov/articles/PMC4238270/). Atchison DA et al. *IOVS* 2004;45:3380.
- Kato et al. *Sci Rep* 2019, [PMC6814799](https://pmc.ncbi.nlm.nih.gov/articles/PMC6814799/). Al-Somali et al. 2023, [PMC10926314](https://pmc.ncbi.nlm.nih.gov/articles/PMC10926314/). Hashemi H et al. *J Curr Ophthalmol* 2021, [PMC8102948](https://pmc.ncbi.nlm.nih.gov/articles/PMC8102948/); 2015;27:21. Rüfer F et al. *Cornea* 2005;24:259. Buckenham Boyle et al. *PLoS ONE* 2021, [PMC8284630](https://pmc.ncbi.nlm.nih.gov/articles/PMC8284630/). Teshigawara et al. 2020, [PMC7372826](https://pmc.ncbi.nlm.nih.gov/articles/PMC7372826/).
- Gross H (ed). *Handbook of Optical Systems*, vol 4, ch 36 (Wiley-VCH 2008). Guestrin ED, Eizenman M. *IEEE Trans Biomed Eng* 2006;53:1124.
- Wildenmann U, Schaeffel F. Variations of pupil centration and their effects on video eye tracking. *Ophthalmic Physiol Opt* 2013;33:634, [doi:10.1111/opo.12086](https://doi.org/10.1111/opo.12086) (5, the pupil's decentration: the abstract only).
- Gharaee H et al. *Iran Red Crescent Med J* 2015;17:e17873. Hashemi H et al. *J Refract Surg* 2010;26:966. Choi SR, Kim US. *Korean J Ophthalmol* 2013;27:421. Neuman et al. *Graefes Arch* 2024;263:157. Tabernero J et al. *JOSA A* 2007;24:3274. Basmak H et al. *J Refract Surg* 2007;23:456.
- Gordon CC et al. *2012 Anthropometric Survey of U.S. Army Personnel* (Natick/TR-15/007), item 53. Dodgson NA. Variation and extrema of human interpupillary distance. *SPIE* 5291, 2004. Fesharaki H et al. *J Ophthalmic Vis Res* 2012;7:231. Arenas et al. *Sci World J* 2014. Gantz L et al. *J Optom* 2021;14:299. Jung, Chu 2024.
