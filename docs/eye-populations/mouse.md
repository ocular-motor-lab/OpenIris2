# Mouse (*Mus musculus*, mostly C57BL/6J)

**Status:** 2026-11-24, draft. A literature review of the adult laboratory mouse's eye in the terms of the
[README](README.md) (conventions, symbols, derivations, reliability scale). Almost every number is from the
C57BL/6 strain (pigmented); other strains are named where a source used them and are **not** in the entry's
means. Adults here means 8 weeks (P56) and older: the eye's length grows fast to about P40, slowly to about
4 months, and very slowly after (Tkatchenko 2010; Tang 2024; Chou 2011), so each row says the age.

> **Version 2 (2026-11-24, later).** In this page `R` means half the axial length `L/2` (1.618 mm), the pages' working scale, and every fraction below is over it. The entry in `populations/species.json` now has the globe's radius for its scale, **R = 1.64 mm** (the sclera's sphere about B through the limbus), `pupil_offset` −0.30 mm in place of the pupil's distance, and every fraction over that R: [README, Version 2](README.md#version-2-the-scale-is-the-globes-radius-2026-11-24-later). The JSON blocks on this page are earlier versions; the measured millimetres do not change.

What is solid and what is not, in one paragraph: the globe (`L`), the anterior cornea's radius (`Rc`), the
pupil plane's depth (`a`) and the lens and chamber depths come from living-eye biometry (OCT, partial
coherence interferometry, MRI, keratometry) in several labs, and agree to a few percent after the
definitions are matched (grade **B**). The limbus (`W`) rests on one histology paper (grade **C**). **No
measurement of the mouse eye's center of rotation exists in what was readable**: `D` is the README's
carried-over 1.125 `R` (grade **D**), and every mouse eye-tracking paper that calibrates a rotation radius
assumes one from the anatomy. The interocular distance is a measured corneal-apex-to-apex distance
(n = 18 mice), turned into a center-to-center distance by arithmetic that needs the assumed `D`. **Alpha is
large and is a convention**: the mouse has no fovea, and the page gives it both ways the README allows
(X: the optic axis from head-forward at rest; Y: the optic axis to the axis the mouse brings prey to).

## In short

- **Entry (mm):** `L` = **3.235** (apex to the retinal pigment epithelium, the end of every in-vivo
  measurement), so `R` = **1.618 mm**, `sd_rel` 0.024; `Rc` = **1.53** (sd 0.05); `a` = **0.52** (sd 0.04), the
  entrance pupil `e` = **0.42 mm** behind the apex; `W` = **2.6** (`iris_radius` 1.3 mm, 0.80 `R`);
  `D` = **1.82 mm** (1.125 `R`, **assumed**, grade D), so `pupil_distance` = 1.40 mm (0.86 `R`) and
  `cornea_offset` = 0.29 mm (0.18 `R`); `IED` (centers) = **9.1 mm** (5.6 `R`), derived (C) from a measured
  12.12 mm between the two corneal apexes (B).
- **Alpha, convention X** (the optic axis against head-forward at rest): **h = +64°** (the optic axis 64°
  temporal), **v = -22°** (the optic axis 22° above the head's forward direction, the horizon-referenced
  posture; the sign convention is stated in the derivation), from one study of 10 mice with no spread
  reported in the text (B). **The paper states no sign convention: the −22 is this page's own reading** (second reader). **Convention Y** (the optic axis against the axis the mouse brings prey to): a
  radial **64.3 ± 7.5° (left) and 63.3 ± 9.9° (right)**, N = 3 mice, one study (C); the vertical part is [open]
  as a measurement: the paper gives only a radial distance and an angle whose zero is not stated, and the split into h and v below is my arithmetic, **unconfirmed** by a second reader (it reads the angle from the horizontal, the other way would give a vertical part of about 50°), so it is not used. X and Y agree within their spreads for the mouse:
  the mouse puts prey head-forward by turning its head, so Y's resting azimuth is about 0.
- **Not found / [open]:** the center of rotation and any translation of the eye (none measured for the
  mouse); the corneal radius of each principal meridian and the vertical corneal diameter (one source calls
  the cornea circular); the lid aperture; the spread of the resting direction across animals; Listing's law
  for the mouse (a source says it cannot be tested: no retinal torsion reference); the vertical-to-horizontal ratio; a
  second measurement of the limbus's diameter.
- **Where the mouse does not fit a scaled Le Grand eye** (numbers in "Known"): the lens is a nearly
  spherical ball 1.8 to 2.0 mm thick, **55 to 62 % of the axial length** (Le Grand's 17 %), with a
  homogeneous-equivalent index of **1.57 to 1.66** (not 1.42), so the vitreous is only **0.52 to 0.59 mm** (16 to
  19 % of `L`; the human's 68 %); the cornea is the front of the globe (`Rc`/`R` **0.95**; the human's 0.65) and
  its limbus is **58°** off the corneal axis (the human's 49°), 2.6 mm wide (1.65 times a scaled Le Grand
  eye's); the pupil plane's depth is the one number a uniform scale gets right (0.52 against 0.48 mm). The
  anterior chamber is *not* shallow relative to the globe (`a`/`L` 0.16, the human's 0.15); it is shallow
  relative to the cornea's radius (`a`/`Rc` 0.34 against 0.46). The eyes look **64° to the side**.


![The mouse eye model drawn to scale from its entry](../images/eye-populations/mouse.svg)

*The mouse eye model to scale (`make_figures.py`, from `populations/species.json`): the right eye from above and the two eyes in the head. Orange: stand-ins, the human's numbers carried over. The lids and the iris's root are the renderer's human ones, scaled by R / 12.33, not this species'.*

## The entry

*Superseded in part (2026-11-24, later): the fields that depend on the rest center `B` and the human's vertical-to-horizontal ratio are in the last section, **Reconciliation**; this entry is as first drafted, from the spec of that morning.*

Draft. `alpha_deg` is in convention X (the README's "How lateral the eye looks"); its `sd` is the nearest
measured spread (Y's, N = 3 mice), not X's own, which is [open]. `vertical_to_horizontal_ratio` is [open]: if a rendered mouse
must be drawn, 1 (one center, the rendered eyes' 8.5.4) is the named stand-in. `kappa_deg` (the pupil's axis against the line of sight) is not measured: its stand-in is `alpha_deg`'s numbers, the pupil on the axis.

```json
{
  "name": "mouse",
  "description": "Adult C57BL/6J mouse (P56 and older). Axial length to the RPE; D assumed (1.125 R); alpha is a convention (X: optic axis 64 deg temporal and 22 deg above head-forward at rest, no fovea); eye_distance is derived from a corneal-apex distance.",
  "radius":         {"mean_mm": 1.618, "sd_rel": 0.024},
  "pupil_distance": {"mean": 0.863, "sd": 0.060},
  "cornea_offset":  {"mean": 0.180, "sd": 0.068},
  "cornea_radius":  {"mean": 0.945, "sd": 0.038},
  "iris_radius":    {"mean": 0.804},
  "alpha_deg":      {"h": 64.0, "v": -22.0, "sd": 10.0},
  "kappa_deg":      {"h": 64.0, "v": -22.0, "sd": 10.0},
  "vertical_to_horizontal_ratio": {"mean": "[open]", "sd": "[open]"},
  "eye_distance":   {"mean": 5.62, "sd": 0.31}
}
```

The widths of `pupil_distance` and `cornea_offset` contain the spread between two stand-ins for `D`
(1.82 and 1.73 mm, 0.056 `R`), because `D` has no measured spread: the true width is [open].

## The numbers

mm unless said. "SD" is the animals' SD as the source labels it; "(SE)" where the source says standard
error (not converted, since n is not always given). "Chou's Table 2/3" and the review tables are secondary:
the row says so. `n` is mice unless "eyes". Reliability per the README.

### Globe

| Parameter | Symbol | Mean ± SD (mm) | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|---|
| Axial length, to the RPE/choroid, P58 | `L` | 3.262 ± 0.042 (PCI, awake); 3.264 ± 0.047 (SD-OCT, anesthetized) | 17 mice (four litters), 20 eyes | C57BL/6J, P56-60; 780 nm partial coherence interferometry and 1310 nm SD-OCT, same eyes, tropicamide | Park et al. 2012 | full text (abstract and methods read; numbers from the abstract) | B |
| same, 2-3 months | `L` | 3.089 ± 0.045 | 6 | C57BL/6J; whole-eye time-domain OCT, anesthetized (ketamine/xylazine), to the RPE, lens index assumed 1.45. Table 1 says "mean ± SD", Figure 4 says "mean ± SEM", and the ± values shrink with n: I take the table's label, flagged | Chou et al. 2011, Table 1 | full text | B |
| same, 6-7 months | `L` | 3.303 ± 0.036 | 6 | same | Chou 2011, Table 1 | full text | B |
| same, older | `L` | 8-9 mo 3.342 ± 0.023 (n 5); 10-11 mo 3.335 ± 0.024 (4); 12-14 mo 3.363 ± 0.019 (4); 15-17 mo 3.353 ± 0.030 (4); 18-20 mo 3.388 ± 0.031 (3) | 3 to 5 each | same | Chou 2011, Table 1 | full text | B |
| Axial length, P67 | `L` | 3.233 ± 0.030 | 10 | OCT with focal-plane advancement, C57BL/6; this AL is 0.18 mm longer than the sum of its own components (below), so its definition may differ | Zhou et al. 2008, as Chou's Table 2 | abstract only; numbers from a secondary table | C |
| Axial length, 8 weeks | `L` | 3.158 ± 0.0216 | not seen | swept-source OCT | Wang et al. 2010 (J Biomed Opt 15:046004), as Chou's Table 2 | citation only | C |
| Axial length, frozen sections | `L` | 3.372 (SE not given for the total; components below are SE); 3.340 at P100 | not seen | enucleated eyes frozen, cut: Remtulla and Hallett (98-203 days, to the back of the retina: 0.093 + 0.452 + 2.032 + 0.558 + 0.237); Schmucker and Schaeffel (P100) | R and H 1985; S and S 2004, as Chou's Table 2 and a BOE table | abstract only; tables from secondary sources | C |
| S and S's regression of axial length on age (frozen sections, 34 eyes of 20 mice, P22-100) | `L` | 2.899 + 0.0044 per day (at P100: 3.339); lens 1.619 + 0.0055 per day; vitreous 0.896 - 0.0032 per day | 20 mice, 34 eyes | frozen sections, cryostat | Schmucker and Schaeffel 2004 (schematic eye) | abstract only | C |
| Axial length (posterior cornea to the inner sclera), P89 | | 3.289 ± 0.002 (the SD seems too small to be between animals; not taken at face value); P67 3.246 ± 0.003; P40 3.168; P32 3.100; P21 2.954 | 4 | 4.7 T MRI, ketamine/xylazine, right eye, five measurements each; add the corneal thickness (0.12) for apex to the inner sclera: about 3.41 | Tkatchenko et al. 2010, Table 1 | full text | B (4 mice) |
| Equatorial diameter, inner sclera, P89 | | 3.236 ± 0.014 (P67 3.177 ± 0.012; P21 2.932 ± 0.054) | 4 | same MRI | Tkatchenko 2010, Table 1 | full text | B |
| Growth | | MRI: 11 µm/day to P40, 3 to P67, 2 to P89; OCT (Chou): 3.089 at 2-3 months to 3.388 at 18-20 months (+9 %); OCT (Tang): corneal thickness, chamber, lens and axial length change little after 4 months | | | Tkatchenko 2010; Chou 2011; Tang et al. 2024 | full text | B |
| Retinal thickness | | 0.215 ± 0.009 (2-3 and 6-7 months); 0.243 ± 0.009 (P21 to 4 months, at 3 mm from the disc) | 6; 6 mice (12 eyes) per group | OCT | Chou 2011; Tang 2024 | full text | B |
| Axial length to the vitreo-retinal surface | | about 3.02 (derived: 3.235 minus 0.215) | | | arithmetic | | C |
| Globe's other diameters, outer | | **[open]**: a laser-micrometer paper measured nasal-temporal and superior-inferior diameters of 150 enucleated eyes of C57BL/6J and rd10 mice and reports regressions on age (a nasal-temporal intercept of 3.252) and a tight nasal-temporal to superior-inferior correlation (r 0.87), no means | 150 measurements (the table's count) | laser micrometer, enucleated, dried 13 % in about 13 minutes | Wisard et al. 2010 | full text; no means read | |

### Cornea and limbus

| Parameter | Symbol | Mean ± SD (mm) | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|---|
| Anterior corneal radius, P95 | `Rc` | 1.546 ± 0.012 (P22: 1.316 ± 0.011) | 10 per age | keratometry, C57BL/6, living | Zhou et al. 2008, as quoted in Tang 2024's discussion | abstract only; number from a secondary text | B |
| same, P67 | `Rc` | 1.503 ± 0.013 (the whole cornea) | 10 | Topcon keratometer | Zhou 2008, as Chou's Table 3 | secondary table | B |
| same, 6-7 months | `Rc` | 1.474 ± 0.040 (anterior); posterior 1.460 ± 0.037 | 6 | conic-section fit of the OCT's corneal surface, with a refraction correction | Chou 2011, Table 3 | full text | B |
| same, 2-3 months | `Rc` | 1.301 ± 0.076 (anterior); posterior 1.338 ± 0.081 | 6 | same | Chou 2011, Table 3 | full text | B |
| same, P89 | `Rc` | 1.568 ± 0.049 (P67: 1.483 ± 0.016; P21: 1.261 ± 0.013) | 4 | MRI: calculated from the chamber's depth and width, CRC = ACD/2 + ACW²/(8 ACD): an indirect number | Tkatchenko 2010 | full text | C |
| same, infrared photokeratometry, P22-100 pooled | `Rc` | 1.414 ± 0.019 ("did not change with age") | not seen | photokeratometry | Schmucker and Schaeffel 2004 (schematic eye) | abstract only | C |
| same, frozen sections, P100 | `Rc` | 1.493 ± 0.080 (posterior 1.415 ± 0.044) | not seen | frozen sections | S and S, as Chou's Table 3 | secondary table | C |
| same, 5 months | `Rc` | 1.457 ± 0.085 (SE; posterior 1.404 ± 0.074) | not seen | curve fit of frozen sections | Remtulla and Hallett 1985, as Chou's Table 3 | secondary table | C |
| Radius of each principal meridian | | **[open]**: every source gives one number; the cornea is circular in outline (below) | | | | | |
| Central corneal thickness | | 0.121 ± 0.007 (6-7 mo, n 6); 0.120 ± 0.007 (2-3 mo, n 6) [Chou]; 0.148 ± 0.010 (4 mo, n 6 mice, 12 eyes) [Tang]; 0.114 ± 0.007 (P67, n 10) [Zhou, as Chou's Table 2]; 0.137 ± 0.014 (C57BL/6, histology, fixed, n 3) [Henriksson]; 0.106 ± 0.00345 (BALB/c, n 8 male, in vivo OLCR) [Schulz]; 0.093 ± 0.004 (SE, frozen) [R and H] | as listed | OCT / histology / OLCR | Chou 2011; Tang 2024; Zhou 2008; Henriksson 2009; Schulz 2003; R and H 1985 | full text (Chou, Tang, Henriksson); abstract only (Schulz, Zhou, R and H) | B |
| Corneal diameter, horizontal (limbus to limbus) | `W` | **2.6 ± 0.2** (C57BL/6); 2.6 ± 0.1 (BALB/c); 2.3 ± 0.1 (129/SvJ) | table says n = 4, 4, 5 (the text says three mice per strain) | 6-8 weeks, enucleated and fixed in 2 % glutaraldehyde, digital calipers (0.1 mm) under a dissecting microscope; "The mouse cornea was found to be circular, not oval like the human cornea", so horizontal = vertical | Henriksson et al. 2009, Table 1 | full text | C (fixed, n 3-4, one lab) |
| same, other values | | 3.1 (a review's table, no source tied to the number); 3.5 (one BALB/c at 6 months, reported by Henriksson, not read) | | | Loiseau et al. 2023, Table 1; Zhang et al. via Henriksson | secondary | C, conflicts |
| Corneal diameter, vertical | | **[open]** (equal to the horizontal if the cornea is circular, as one source says) | | | | | |
| Corneal index | | 1.4015 (655 nm), 1.4102 (488 nm) | | refractometry or interferometry of frozen eyes; the numbers every OCT paper and the BOE model use | Remtulla and Hallett 1985, as a BOE table; Chou 2011 | abstract only; a table from a secondary source | C |

### Anterior chamber, lens, vitreous, indices

| Parameter | Symbol | Mean ± SD (mm) | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|---|
| Anterior chamber depth (posterior cornea to the lens) | | 0.398 ± 0.022 (2-3 mo); 0.430 ± 0.022 (6-7 mo); 0.448 ± 0.024 (8-9 mo) [Chou]; 0.396 ± 0.025 (4 mo; P21 0.253 ± 0.022) [Tang]; 0.370 ± 0.013 (P67) [Zhou, as Chou's Table 2]; 0.413 ± 0.0074 (8 weeks) [Wang 2010]; MRI 0.385 ± 0.004 (P89) [Tkatchenko]; 0.452 ± 0.008 (SE) [R and H]; 0.293 (frozen, P100) [S and S] | 6, 6, 5; 6; 10; ?; 4; ?; ? | OCT / MRI / frozen sections | as listed | full text (Chou, Tang, Tkatchenko); secondary otherwise | B |
| Pupil plane's depth behind the apex (iris on the lens) | `a` | **0.52 ± 0.04** (entry); studies: 0.551 (Chou 6-7 mo), 0.518 (Chou 2-3 mo), 0.544 (Tang 4 mo), 0.484 (Zhou P67); R and H 0.545; S and S frozen 0.378 | 28 mice in the mean | corneal thickness + chamber depth, derived (the pupil plane is taken at the lens's front: the mouse iris lies on the lens) | derivation below | | C (derived from B rows) |
| Lens thickness | | 1.771 ± 0.023 (2-3 mo); 2.016 ± 0.023 (6-7 mo) [Chou, OCT, lens index 1.45 assumed]; 1.989 ± 0.013 (P39; P21 1.690 ± 0.027; "continued to increase slowly until 4 months") [Tang]; MRI 1.940 ± 0.024 (P67), 2.037 ± 0.004 (P89) [Tkatchenko]; 1.734 ± 0.029 (P67) [Zhou]; 2.032 ± 0.021 (SE) [R and H]; 2.049 (P100, frozen) [S and S; this value does not add up to S and S's axial length: its regression gives 2.17 at P100] | as listed | OCT / MRI / frozen | as listed | full text (Chou, Tang, Tkatchenko); secondary otherwise | B; the range is **1.77 to 2.04**: an OCT lens thickness depends on the lens index assumed, which the MRI does not need |
| Vitreous chamber depth (lens to the RPE for OCT; to the inner sclera for MRI) | | Chou 0.586 ± 0.031 (2-3 mo), 0.521 ± 0.031 (6-7 mo); Tang 0.544 ± 0.032 (P82; P21 0.645 ± 0.050); MRI 0.908 ± 0.036 (P67), 0.854 ± 0.008 (P89) [includes retina and choroid]; R and H 0.558 ± 0.020 (SE) | as above | | | full text | B |
| Lens radii of curvature | | anterior 0.982 (P22) to 1.208 (P100); posterior -1.081 ± 0.054 (constant); a model table (R and H with S and S) uses 1.248 and -1.155 | 20 mice, 34 eyes | frozen sections | S and S 2004 (abstract); a BOE table | abstract only; table from a secondary source | C |
| Lens index, homogeneous equivalent | | 1.568 (P22) to 1.605 (P100) [S and S, from ray tracing]; 1.659 at 655 nm, 1.695 at 488 nm [R and H, via the BOE table]; Tang's OCT uses 0.0005 x age(days) + 1.557 | | back-vertex power in albumin (R and H) | as listed | abstract only; secondary tables; Tang full text | C |
| Aqueous, vitreous index | | 1.3336 and 1.3329 (655 nm); 1.3376 and 1.3365 (544 nm) | | refractometry / interferometry | R and H via the BOE table; used by Chou 2011, Tang 2024 | table from a secondary source | C |
| Lens, gradient or not | | the mouse lens is a gradient-index lens; Chou assumes a mean of 1.45 from a parabolic profile (core 1.50, surface 1.39) copied from the rat; Holmgren fits a lens index to a gradient plus a constant | | | Chou 2011; Holmgren 2021 | full text | (noted) |

### Center of rotation, translation, rotation radius

| Parameter | Symbol | Value | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|---|
| Center of rotation, distance behind the apex | `D` | **[open]**: not measured. Stand-in 1.125 `R` = **1.82 mm** (the README's human fraction) | | | README | | **D** |
| Anatomical assumption used by mouse trackers | | eyeball model radius 1.6 mm, rotation center = the eyeball's center; the center of the corneal curvature 0.2 mm in front of it; lens-center 0.1 mm from it; effective rotation radius of the pupil 1.25 mm. These are *assumed* from R and H's schematic eye, not measured: D = `Rc` + 0.2 = 1.73 mm (with `Rc` 1.53) | 3 mice for the tracking test (8 weeks, male, C57BL/6J) | pupil displacement converted to angle | Sakatani and Isa 2004 (the Part 1 of Sakatani's thesis, read) | full text of the thesis | D (assumed) |
| Eye does not rotate about the corneal curvature's center | | "the rotation center exists at slightly behind the spherical center calculated from the reflections" (Sakatani, citing Stahl 2000); "the eye does not rotate exactly about its center" (Payne and Raymond, citing Stahl 2000); no number | C57BL/6 | camera rotated about the animal; pupil against corneal reflection | Stahl, van Alphen, De Zeeuw 2000 | abstract only; both statements from secondary texts | C |
| Pupil's radius of rotation `Rp` | | depends on the pupil's size and on the eye's vertical position: a pupil-size correction curve is measured (de Jeu and De Zeeuw); an anatomical `Rp` taken from an equatorial section is 1.08 times too large at the resting elevation of 22° (1/cos 22°) and 1.12 times at a head pitch of 45° (Oommen and Stahl); `Rp0`'s session-to-session range is 6.3 % of the mean (range 1.1 to 15.8 %) in 13 mice. The numbers of `Rp0` are in a figure not read | 13 mice | camera-rotation calibration | de Jeu and De Zeeuw 2012; Oommen and Stahl 2008 | full text | B (the method), no value |
| Eye translation while it turns | | **none found for the mouse.** The mouse papers that track the pupil in a head-mounted camera say they correct "eye image displacement", by the method of the rat paper (Wallace et al. 2013, "lateral eyeball displacement", not read); no magnitude given | | | Holmgren 2021 (methods); Wallace 2013 (citation) | full text; citation only | **[open]** |
| Vertical vs horizontal reach | `ρ` | **[open]** | | | | | |

### Alpha: where the optic axis points, the retina's landmarks, the fixation axis

| Parameter | Value | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|
| **Primary (resting) direction of the optic axis in the head** (X) | **azimuth 64° lateral to the midsagittal plane, elevation 22° above the earth horizontal**, the eye's "rest" position while the animal walks with the lambda-bregma axis 29.3 ± 4.6° nose-down (the head's own plane is therefore 29° below the elevation's reference). **Type (a): the eye's resting position**, awake, in the light, **the optic axis** (the pupil's axis; the pupil tracker's reference is the pupil's direction), not a line of sight; reference plane: the mid-sagittal plane and the earth horizontal | 10 mice, 5-10 months, C57BL/6 | head-fixed video oculography at known body tilts (360° of pitch and roll), combined with the head pitch measured during walking; no spread of the resting direction is given in the text (the figure's error bars are 1 SD): **[open]** | Oommen and Stahl 2008 | full text | B |
| same, check | azimuth 62° "tabulated for rats and mice" (Walls 1942, from Johnson 1901); elevation 18° with the head restrained at 18° nose-down in a different group of C57BL/6 (Stahl et al. 2006); 18.7° from this paper's curve at the same pitch | | | Oommen and Stahl 2008 (quoting) | full text; the others are citations only | B |
| same, a head-plate model | ±60° azimuth, 30° elevation "relative to the animal's head plate", an existing geometric model of the C57BL/6J's eye axes in the head; the same results with 64°, 22°. With the head moving, the eye axis (fixed in the head) averages 16.2° above the horizontal plane and the gaze 32.8° (as the paper writes them: 16.2° ± 3.5°, SD 19.3° ± 1.1°; 32.8° ± 3.5°, SD 9.9° ± 1.3°; the ± is not defined in the sentence read) | 5 mice (10 eyes), freely moving, 44-49 days at surgery | head-mounted cameras and IMU | Meyer et al. 2020 | full text | B; **type (a/b): a model's orbit axis**, adopted, not measured there |
| same, anesthetized | the eyes "are naturally wide open ... with pupils pointing laterally and upward" (ketamine/xylazine); in anaesthetised mice Dräger and Hubel noted that the eyes were always diverted outwards (quoted by Sterratt, not read) | | | Chou 2011; Sterratt 2013 | full text | (noted) |
| same, headset design | optical centers of the mouse eye at ±70° azimuth, 10° elevation, "approximated from a previous study" (no n); the headset's ~25° binocular overlap is a design, not a measurement | | | Isaacson et al. 2025 | full text | C (citation only) |
| Optic disc's place in the retina | **within 3.7° of the retina's geometric pole** (colatitude 3.7°, SD 7.4°, which includes the reconstruction's error); so the optic axis (taken as the pole) passes near the disc | 72 adult retinae (strain not read) | flat-mounts reconstructed onto a sphere | Sterratt et al. 2013 | full text | B |
| Optic disc's direction in the visual field | 60° lateral and 35° above (anesthetized, an older estimate quoted by Sterratt); revised by Sterratt to **66° azimuth, 25° elevation** by matching the uncrossed projection to the vertical meridian | 7 animals | tracer injections into the dLGN, retinae reconstructed | Sterratt 2013 | full text | B |
| Fovea | none. "Mice cannot be trained to fixate small targets"; "this species lacks any sort of a retinal structure that could be used to define an absolute torsional reference position" | | | Oommen and Stahl 2008 | full text | B |
| Retinal specializations, anatomical | "a slight area centralis ... just ventral to the optic nerve head"; the highest overall ganglion-cell density around the optical axis (Dräger and Olsen 1981, quoted); the alpha-ON sustained ganglion cells peak in the dorso-temporal retina (area retinae temporalis, ART), the proposed homolog of the area centralis; no visual streak ("no pronounced horizontal streak") | | ganglion-cell mapping (spatial transcriptomics, a complete map) | Budoff and Poleg-Polsky 2025; Sterratt 2013; Holmgren 2021 | full text; Bleckert 2014 and Dräger and Olsen 1981 are citation only | B; the angle from the optic axis is [open] |
| Binocular zone, retina | the uncrossed (ipsilateral) ganglion cells form a crescent in the ventro-temporal retina, **20 %** of the retina's area in black mice (17 % in albinos); its edge (the decussation line) lies **64.1 ± 1.6°** from the retinal pole, 63.4 ± 1.3° from the optic disc; the crescent spans 134.1 ± 1.5° of the rim | 7 animals (Sterratt); abstract only (Dräger and Olsen 1980) | retrograde tracing | Sterratt 2013; Dräger and Olsen 1980 | full text; abstract only | B |
| Binocular field's width and center | **52° at its greatest width**, starting a few degrees below the horizon and continuing behind the head, centered on the head's midline by construction (the decussation line is matched to the vertical meridian, an assumption; Sterratt's 52° is for its revised axis of 66° azimuth and 25° elevation, which it tested, not for 64° and 22°); earlier estimates 30 to 40° (Dräger and Hubel; Wagor et al. 1980) and 50 to 60° (Rice et al.; Coleman et al.), citation only. In freely moving mice the field's overlap fluctuates at its edges with the eye's movement: "continuous binocular coverage ... commencing just nasal of the optical axis", i.e. the **binocular region lies nasal of the optic axis, its edge near the axis**; the eye's position stays within ±20°, "less than the size of the binocular zone" (Michaiel) | 7 animals (Sterratt); 3 mice (Holmgren); 7 mice (Michaiel) | geometry from the tracing; head and eye tracking | Sterratt 2013; Holmgren 2021; Michaiel et al. 2020 | full text | B/C |
| **Behavioral fixation axis** (Y): where the pursued prey's image falls | the "functional focus" (the 50 % contour's center of the cricket image's density): **64.3 ± 7.5° (left eye) and 63.3 ± 9.9° (right eye) from the optic axis**, in the paper's polar coordinates at rotational angles 126.2 ± 8.9° and -115.7 ± 6.1° (the zero of the angle is not stated in the text read: the paper calls the place "the lower nasal binocular quadrant" of the eye's view, upper-temporal in its summary of the retina). In the head frame the same focus is at azimuth 1.4 ± 8.8° (left) and -4.4 ± 9.3° (right), elevation 5.7 ± 2.1° and 4.9 ± 1.4°, N = 13,641 frames. The retinal specialization, the highest ganglion-cell density, projects laterally (azimuth -66.2 ± 6.7° and 70.3 ± 4.7°, elevation 30.8 ± 12.2° and 41.0 ± 13.5°): **the prey's image does not fall on the density peak** | 3 male C57BL/6J mice (of 9 in the study), 57 detect-track sequences | head and eye tracking in all three rotations, anatomical calibration, a refractive eye model (Barathi 2008's dimensions) projecting the retina to the cornea; freely moving, crickets | Holmgren et al. 2021 | full text | C (3 mice, one lab); **type (c): behavior at a target, not a resting direction** |
| How the two eyes align on the prey | the eyes do **not converge**: "during approach toward the cricket the two eyes become stably aligned, but at a neutral vergence angle that is neither converged or diverged"; the head, not the eyes, is aimed at the prey (the eyes' saccades do not target it) | 7 mice, 105 trials | head-mounted cameras, bilateral | Michaiel et al. 2020 | full text | B |
| Ipsilateral ganglion cells and the final approach | ablating the ipsilaterally projecting ganglion cells lowers capture success at under 6 cm (the binocular zone is used for close-range capture) | | | Johnson et al. 2021, as Holmgren's rebuttal | citation only | (noted) |

### Eye distance, pupil, lids

| Parameter | Symbol | Mean ± SD | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|---|
| Distance between the corneal apexes | | **median 12.12 mm** (the number is in a figure: not confirmed by a second reader); range about 11.5 to 12.7 (read off the scatter); my SD from the histogram's bins 0.34 (bin width 0.2: arithmetic, not the paper's) | 18 mice younger than 30 weeks (11-22 weeks); C57BL/6 wild type and three transgenic lines; the histogram pools them | anesthetized, photographed from above against a ruler, apex to apex | Isaacson et al. 2025, Extended Data Fig. 2 (the figure was viewed; the text gives no number) | full text; the number from the figure | B |
| Distance between the eyes' centers | `IED` | **9.1 mm** (derived, range 8.9 to 9.5); a tracking paper *assumes* 10 mm ("1 cm") for the field calculation | | arithmetic in "Derivation" | | | C |
| Interpupillary distance | | **[open]** (not given; the pupil is about 0.4 mm behind the apex, so about the apex distance minus 2 x 0.4 x sin 64° x cos 22° = 0.7 mm: 11.4 mm, derived) | | | | | C |
| Pupil shape | | round: every tracker fits a circle, or the ellipse a circle makes off-axis (Sakatani's thesis; Imai: "the pupil edge is a circle"; Michaiel: "when the eye is pointed directly at the camera axis, the pupil is circular"); no measured aspect ratio, no slit | | | Sakatani's thesis; Imai 2016; Michaiel 2020 | full text | (noted) |
| Pupil diameter, room light 50-100 lux | | "usually adjusted to 0.5-1.5 mm" | 3 mice (8 weeks) | video, 880 nm | Sakatani's thesis | full text | B |
| Pupil diameter, awake, head-fixed | | 0.4 to 1.6 mm | | | McGinley et al. 2015, as quoted by Meyer 2018 | citation only | C |
| Pupil diameter, constricted and dilated | | the mean of the constricted and dilated pupil's radii, 0.594 mm (diameter 1.19), taken from Pennesi 1998 | | | Holmgren 2021 (methods); Pennesi et al. 1998 | citation only | C |
| Pupil diameter, dark / infrared only | | the pupil "became too large to allow for reliable tracking" after about 20 minutes in the dark (without a miotic); under 940 nm light alone it "dilate[s] and become[s] occluded by the eyelid"; trackers use physostigmine 0.5 % or pilocarpine 4 % to hold it small; drug-dilated (2.5 % phenylephrine and 0.5 % tropicamide, anesthetized): "a dilated pupil diameter of 2 mm", numerical aperture 0.49 | | | Meyer 2018; Payne and Raymond 2017; de Jeu 2012; Geng et al. 2011 | full text | C; **a number for the dark pupil is [open]** |
| Lid aperture (palpebral fissure) | | **[open]** | | | | | |
| Eye diameter, as quoted | | 3.4 | | a review's and a tracking paper's "average eye diameter" | Payne and Raymond 2017 (Remtulla and Hallett); Loiseau 2023, Table 1 | full text | C |

## Derivation

### `L`, `R`

The adult in-vivo axial lengths, each to the RPE, with each study's age and n (mice; Park's 17 mice):

| Study | `L` | SD | n |
|---|---|---|---|
| Park (P58) | 3.264 (SD-OCT; the PCI gives 3.262) | 0.047 | 17 |
| Zhou (P67) | 3.233 | 0.030 | 10 |
| Chou (2-3 months) | 3.089 | 0.045 | 6 |
| Chou (6-7 months) | 3.303 | 0.036 | 6 |

n-weighted mean (n = 39): **3.235 mm**. The between-study SD is 0.066 (dominated by Chou's 2-3-month group,
0.17 mm shorter than Park's at about the same age, which has a different lens index and a different instrument:
the disagreement is not explained, only shown), the pooled within-study SD 0.041; combined 0.078 mm, so
`sd_rel` = 0.078/3.235 = **0.024** (the within-study spread alone is 0.013). Left out of the mean: Tkatchenko's
MRI (a different endpoint, the inner sclera; 4 mice; its SDs of 1 to 4 micrometres are not between-animal),
the frozen-section lengths (enucleated, shrinkage unknown; their 3.34 to 3.37 mm are 0.1 mm longer, they
include the retina to its back), Wang's (n unseen), and the older Chou groups (a growth question, not a
population). `R` = 3.235/2 = **1.618 mm**. If `L` is to the vitreo-retinal surface, the retina (0.215 mm) comes
off: `L` = 3.02, `R` = 1.51 mm (6.6 % smaller); **the entry uses the RPE**, since that is what every
in-vivo instrument returns and since the outer globe (the inner sclera's equatorial diameter 3.24 mm in
MRI, apex to the inner sclera about 3.41) is closer to it, but the core's owner should choose.

### `Rc`, `a`, `e`

`Rc`: the adult in-vivo studies whose age is P67 or more and whose method measures the cornea's surface or
a calculation from the chamber: Zhou P95 1.546 ± 0.012 (n 10), Chou 6-7 months 1.474 ± 0.040 (n 6),
Tkatchenko P89 1.568 ± 0.049 (n 4): n-weighted mean (n = 20) **1.529 mm**, between-study SD 0.037, within
0.032, combined **0.049 (3.2 %)**. Left out: the photokeratometry value 1.414 ± 0.019 (P22 to P100 pooled,
abstract only: including it, with n = 10 as a guess, gives 1.49 ± 0.07), the 2-3-month OCT value (1.301,
the cornea flattens until about 6 months), and the frozen-section values (enucleated). The conflict between
1.41 (photokeratometry) and 1.5 to 1.57 (keratometry, OCT, MRI) is **not resolved**; it is in the width.

`a` = corneal thickness + chamber depth (the iris lies on the lens), per study: Chou 6-7 months 0.121 + 0.430 =
0.551 (n 6); Zhou P67 0.114 + 0.370 = 0.484 (n 10); Tang 4 months 0.148 + 0.396 = 0.544 (n 6); Chou 2-3
months 0.120 + 0.398 = 0.518 (n 6). n-weighted mean (n = 28) **0.5185 mm**, between-study SD 0.028, within
0.021, combined **0.035**.

The entrance pupil's depth (the README's formula, `n` = 1.336): `e` = 1/(1.336/0.5185 - 0.336/1.529) =
1/(2.577 - 0.220) = **0.424 mm** (the same formula gives the human's 3.05; the pupil's apparent size is
1.09 times its size, the human's 1.13). Its width: 0.032 mm (from `a` and `Rc`). In `R` units, `e` = 0.262.

### The entry's fractions

- `R` = 1.618 mm; `sd_rel` 0.024.
- `D` = 1.125 `R` = 1.820 mm (**assumed**). The only anatomical alternative in the readable literature
  (R and H's eye as used by Sakatani: the rotation center 0.2 mm behind the corneal curvature's center)
  gives `D` = `Rc` + 0.2 = 1.729 mm = 1.07 `R`, 0.09 mm (0.056 `R`) less.
- `cornea_radius` = `Rc`/`R` = 1.529/1.618 = **0.945**; width = 0.945 x sqrt(0.032² + 0.024²) = 0.038 (the part and
  `R` assumed independent, which overstates it).
- `cornea_offset` = `D` - `Rc` = 1.820 - 1.529 = 0.291 mm = **0.180 `R`**; with the alternative `D`: 0.2 mm (0.124 `R`).
  Width: 0.038 combined with the 0.056 between the stand-ins: **0.068**.
- `pupil_distance` = `D` - `e` = 1.820 - 0.424 = 1.396 mm = **0.863 `R`** (the human's 0.87); with the
  alternative `D`: 1.305 mm (0.81 `R`). Width: sqrt(0.021² + 0.056²) = **0.060**.
- `iris_radius` = `W`/2 = 1.3 mm = **0.804 `R`** (the human's 0.49). One source (C); no width (the README gives
  none), but 3.1 (an unreferenced table) would make it 0.96 `R`.
- `eye_distance`: the apex-to-apex distance is the measured one (12.12 mm). Each eye's center lies a
  distance `D` behind its apex along the optic axis, which points at azimuth 64° and elevation 22°: the
  centers are **closer** than the apexes by 2 `D` sin 64° cos 22° = 2 x 1.82 x 0.899 x 0.927 = 3.03 mm, so
  `IED` = 12.12 - 3.03 = **9.09 mm** = **5.62 `R`** (human 5.25). With the other `D` (1.73) 9.24 mm; with the
  head-plate model's 60° and 30° 9.40 mm. The animals were anesthetized (the eyes turn outward under it:
  the azimuth is then larger, the centers closer). Width: 0.34 (the apexes' spread, mine from a
  histogram) + `D`'s 0.09 mm x 2 x 0.9 x 0.93 (0.33) + 10° of azimuth (0.26): about 0.5 mm = **0.31 `R`**.
- `vertical_to_horizontal_ratio`: [open].

### Alpha, both ways

**Convention X** (the optic axis from the direction the eye sees head-forward at rest; the README's sign:
the optic axis temporal of it is +; the README's table words alpha as "the line of sight against the eye's
optic axis, horizontal (+ nasal) and vertical (+ up)"): the optic axis rests 64° lateral to the midsagittal plane and 22° above the earth horizontal
(Oommen and Stahl 2008: 10 mice; no spread given in the text). So **`alpha_h` = +64°**, and **`alpha_v` = -22°** (the
head-forward direction, in the horizon-referenced posture the mouse takes when it walks, is 22° *below* the
optic axis). **Plainly:** the sign of the vertical part depends on whether "+ up" refers to the line of
sight against the optic axis (then -22) or the optic axis against the line of sight (then +22); the
page takes the README's wording, and the core's owner should confirm. **The reference is the horizon with the
head in its walking posture, not the skull**: the walking head's lambda-bregma axis is 29.3 ± 4.6° nose-down. For a
head-frame defined by the skull's lambda-bregma plane held level, the same direction is (my arithmetic, a
pitch about the interaural axis only, no roll): azimuth 78.4°, elevation 31.7° (pitch 24.7° to 33.9°: 75.7° to
81.2°, 30.7° to 32.5°); Meyer's head-plate model gives 60° and 30° for a plate whose orientation to the skull
is not stated. The three agree on a large temporal angle (60 to 78°) and a raised axis (22 to 32°); they do not
agree to within 10°, and **the head frame must be chosen before the number is**. Spread across animals:
[open] (the text gives none; the walking head pitch's is 4.6°).

**Convention Y** (the optic axis to the axis the mouse looks with; here, the axis the prey's image is brought
to): the anatomical candidates are poor: the mouse has no fovea; the area centralis is "slight", just ventral to
the optic disc, which sits within 3.7° of the retinal pole, so the density peak is within a few degrees of the optic
axis (the angle itself is [open]); the ART (dorso-temporal) is the proposed homolog but has no measured angle
here. The behavioral axis is measured (Holmgren 2021): **the prey's image sits 64.3 ± 7.5° (left) and
63.3 ± 9.9° (right) from the optic axis, N = 3 mice**, i.e. **Y's alpha is 64° in magnitude, nasal and
somewhat below** (the paper's words: the lower nasal quadrant). The decomposition into `h` and `v` is not in the
text read; from the head-frame direction of the focus (azimuth about 0°, elevation about 5°) and an optic
axis at 60 to 70° azimuth and 22 to 41° elevation, my arithmetic (Fick: horizontal first) gives **h = 61 to
68° nasal, v = 5 to 12° below (unconfirmed by a second reader; the 41° input is the retinal specialization's elevation, not the optic axis's)** (angular distances 62 to 69°, against the paper's 64°). With Y, "how lateral
the eye is" lives in the line of sight's resting direction in the head: the focus at azimuth 1.4 ± 8.8° and -4.4 ± 9.3°
(elevation 5 to 6°): **Y's resting azimuth is about 0°, within its spread**. X's alpha = Y's alpha + Y's resting azimuth:
64° ≈ 64° + 0°, as the README says, within the spreads (about 8 to 10°).

The two conventions differ in one thing for the mouse, which the model should know: **the prey's image does not fall
on the retina's densest region** (that region projects at 66 to 70° lateral), and **the mouse does not converge its
eyes** on it (neutral vergence, Michaiel 2020); it aims its head. Convention Y's axis is then a property of the behavior
(the head's forward direction), not of the eye: there is no eye-fixed fixation axis that the literature
supports. The page's entry is in X.

## Known, noted only (out of scope for the first plugin)

- **Pupil:** round (no slit); 0.5 to 1.5 mm in room light (3 mice), 0.4 to 1.6 mm awake head-fixed (a quoted
  range), larger than a tracker can use after about 20 minutes in the dark (so a dark number is [open]); a
  drug-dilated pupil was 2 mm in one wavefront study. The iris is pigmented in C57BL/6J (the pupil is trackable in
  infrared); albino strains (BALB/c) give too little contrast (de Jeu and De Zeeuw).
- **Lids:** palpebral fissure [open]. Under ketamine/xylazine the eyes are wide open; a dark-adapted, large pupil
  is partly covered by the upper lid in infrared (Payne and Raymond).
- **Resting direction:** in the table (64° azimuth, 22° elevation above the horizon, one study; 60° and 30°
  from the head plate in another's model); Listing's law for the mouse is [open]: the 2D eye position is
  measured absolutely, the torsion is not (no retinal reference); a 3D video method exists (Imai 2016, iris
  freckle), and ocular torsion tracked by dots on the cornea correlates with head pitch in the rat
  (Wallace 2013) and the mouse (Holmgren), with no Listing's plane reported in either text read.
- **How the mouse differs from a scaled Le Grand eye** (scale `R`/12 = 0.135; Le Grand: cornea 7.8, anterior
  lens vertex 3.6 from the apex, lens 4.0 thick, posterior vertex at 7.6, indices 1.3771, 1.3374, 1.42,
  1.336; the renderer's globe sphere 12.335):

  | | Scaled Le Grand | Mouse | Ratio |
  |---|---|---|---|
  | Anterior corneal radius | 1.05 | 1.53 | 1.46 |
  | Limbus, half-chord | 0.79 | 1.30 | 1.65 |
  | Limbus, angle from the corneal axis | 48.6° | 58.2° | |
  | Corneal cap's depth at the limbus | 0.36 | 0.72 | 2.0 |
  | Pupil plane's depth `a` | 0.485 | 0.52 | 1.07 |
  | Lens thickness | 0.54 | 1.77 to 2.04 | 3.3 to 3.8 |
  | Lens front radius / back radius | 1.37 / -0.81 | about 1.0 to 1.25 / -1.08 to -1.16 | |
  | Vitreous depth | 2.21 | 0.52 to 0.59 (OCT; the retina 0.2 is extra) | 0.24 to 0.27 |
  | Lens as a fraction of `L` | 0.17 | 0.55 to 0.62 | |
  | Cornea's index | 1.377 | 1.40 | |
  | Lens index (uniform) | 1.42 | 1.57 to 1.66 | |

  Said plainly: **uniform scaling gets the depth of the pupil plane and the lens's surface radii roughly right
  and every other part wrong**: the cornea's radius is 1.5 times too small and the limbus 1.65 times too narrow, the
  lens is 3.3 to 3.8 times too thin and of too low an index, the vitreous 4 times too deep. The lens fills the
  globe: it is nearly a sphere of 2 mm, the mouse has no accommodation (a rigid lens; the ciliary muscle
  is absent per Tkatchenko, rudimentary per Pardue et al.), and the cornea is the front hemisphere of a globe whose radius it nearly shares.
  The anterior chamber is *not* shallow relative to the globe (see "In short"); it is shallow in
  absolute depth (0.40 to 0.45 mm) and relative to the cornea's radius. The posterior glints (P3, P4 of the
  rendered eye) would come from a lens whose cortex and core indices are not Le Grand's: [open].
- **Eyes:** lateral, 64° from the midline; the visual field of each eye is 180° in azimuth and about 140° in
  elevation (a quoted figure; Isaacson 2025); the binocular zone is 30 to 52° wide, nasal of each optic axis.
- **Strain:** DBA/2J has a smaller chamber at 2-3 months and a much larger one later (Chou 2011); the cornea of C3H
  is about 20 % thicker, and CD-1 has the longest eyes (Puk 2006, abstract only); 129/SvJ's cornea is smaller (2.3 against 2.6 mm).
  None of these is in the entry.

## [open]

1. **The center of rotation `D`, and any translation of the eye while it turns.** No mouse measurement was
   found. Every tracker assumes it (the corneal curvature's center, the eyeball's center, 0.2 mm behind), and
   two sources say the true center is "slightly behind" the corneal curvature's center. Needed: a measurement
   such as a calibration that fits the rotation center and the radius of the pupil's path to both
   horizontal and vertical eye movements, with `Rp0` (a figure in Oommen and Stahl's supplement, not read).
2. **`Rc` of each principal meridian**, the cornea's asphericity (Chou's fit has it; the number was not
   read), and a second reading of the corneal diameter: the one primary caliper measurement is on fixed
   eyes and conflicts with an unreferenced 3.1 and with 3.5 in one BALB/c.
3. **The lens**: its thickness by two methods differs by 0.27 mm (OCT 1.77 against MRI 1.94 at P67) because of the
   index assumed; the gradient index profile is not measured in the mouse (the rat's is borrowed).
4. **Axial length by the definition the README wants** (to the vitreo-retinal surface): only by subtraction.
   Tang's supplementary table (axial length from 4 to 22 months, 6 mice per group) was not retrievable here.
5. **The spread of the optic axis's resting direction across animals**, and in which head frame it is wanted
   (the skull's lambda-bregma plane, the head plate, the walking posture).
6. **The vertical part of Y's alpha** as a measurement; the zero of Holmgren's rotational angle; more than 3 mice.
7. **The lid aperture; the dark pupil's diameter in infrared; the pupil's shape's aspect ratio.**
8. **Interocular distance of the centers**: only the corneal apexes are measured; the figure's histogram was read by eye.
9. **Listing's law and the primary position (in the engine's sense)**: no mouse study found.
10. **Leads from the brief I could not verify or that were misattributed:** "Kaplan" (no such mouse biometry
    paper found); Oommen and Stahl 2005 (only the 2008 Brain Research paper, and a 2007 abstract it cites);
    Wallace et al. 2013 is about the **rat**; Zoccolan 2010 is the **rat** (its `Rp0` of 2.623 mm is one
    pigmented rat, not the mouse); Zhou and Williams 1999 was not read.

## Sources

How each was read: **full text**, **abstract only**, **a table or figure from a secondary source**,
**citation only**.

1. Park H, Qazi Y, Tan C, Jabbar SB, Cao Y, Schmid G, Pardue MT. 2012. Assessment of axial length measurements in mouse eyes. *Optom Vis Sci* 89:296-303. PMID 22246334, PMC3310398. **Full text** (abstract and methods read; numbers from the abstract).
2. Chou TH, Kocaoglu OP, Borja D, Ruggeri M, et al. 2011. Postnatal elongation of eye size in DBA/2J mice compared with C57BL/6J mice: in vivo analysis with whole-eye OCT. *Invest Ophthalmol Vis Sci* 52:3604-3612. PMID 21372015, PMC3109044. **Full text** (Tables 1 to 3). Its Tables 2 and 3 are also the **secondary source** for Zhou 2008, Wang 2010, Remtulla and Hallett 1985, Schmucker and Schaeffel 2004.
3. Tang T, Ren C, Cai Y, Li Y, Wang K, Zhao M. 2024. Lifelong changes in the choroidal thickness, refractive status, and ocular dimensions in C57BL/6J mouse. *Invest Ophthalmol Vis Sci* 65(12):26. PMID 39422919, PMC11500047. **Full text**; the supplementary tables were not retrieved.
4. Tkatchenko TV, Shen Y, Tkatchenko AV. 2010. Analysis of postnatal eye development in the mouse with high-resolution small animal magnetic resonance imaging. *Invest Ophthalmol Vis Sci* 51:21-27. PMID 19661239, PMC2828876. **Full text**.
5. Zhou X, Shen M, Xie J, Wang J, Jiang L, Pan M, Qu J, Lu F. 2008. The development of the refractive status and ocular growth in C57BL/6 mice. *Invest Ophthalmol Vis Sci* 49:5208-5214. DOI 10.1167/iovs.07-1545. **Abstract only**; numbers from Chou's tables and Tang's discussion.
6. Schmucker C, Schaeffel F. 2004. A paraxial schematic eye model for the growing C57BL/6 mouse. *Vision Res* 44:1857-1867. DOI 10.1016/j.visres.2004.03.011. **Abstract only** (the lead exists and says what was claimed). Also: Schmucker C, Schaeffel F. 2004. In vivo biometry in the mouse eye with low coherence interferometry. *Vision Res* 44:2445-2456 (abstract only; 23 mice, P25-53, no adult numbers).
7. Remtulla S, Hallett PE. 1985. A schematic eye for the mouse, and comparisons with the rat. *Vision Res* 25:21-31. DOI 10.1016/0042-6989(85)90076-8. **Abstract only** (the lead exists); numbers from Chou's tables and the BOE table (item 8).
8. Bawa G, Tkatchenko TV, Avrutsky I, Tkatchenko AV. 2013. Variational analysis of the mouse and rat eye optical parameters. *Biomed Opt Express* 4:2585-2595. PMID 24312744, PMC3829552 (Table 2, the mouse model from R and H and S and S). **Full text**; a **table from a secondary source**.
9. Pardue MT, Stone RA, Iuvone PM. 2013. Investigating mechanisms of myopia in mice. *Exp Eye Res* 114:96-105. PMID 23305908, PMC3898884 (Table I). **Full text**; a **review's table** of axial lengths (Wisard 2010: 3.231 ± 0.069 laser micrometer at P60; Park 2012; Chou 2011), not used for means.
10. Henriksson JT, McDermott AM, Bergmanson JP. 2009. Dimensions and morphology of the cornea in three strains of mice. *Invest Ophthalmol Vis Sci* 50:3648-3654. PMID 19264894, PMC2752418. **Full text**.
11. Schulz D, Iliev ME, Frueh BE, Goldblum D. 2003. In vivo pachymetry in normal eyes of rats, mice and rabbits with the optical low coherence reflectometer. *Vision Res* 43:723-728. **Abstract only**.
12. Loiseau A et al. 2023. Animal models in eye research: focus on corneal pathologies. *Int J Mol Sci* 24:16661. PMC10706114 (Table 1). **Full text**, a **review's table** (the mouse's corneal diameter 3.1 and axial length 3.4, no source tied).
13. Puk O, Dalke C, Favor J, de Angelis MH, Graw J. 2006. Variations of eye size parameters among different strains of mice. *Mamm Genome* 17:851-857. **Abstract only**.
14. Wisard J, Chrenek MA, Wright C, Dalal N, Pardue MT, Boatright JH, Nickerson JM. 2010. Non-contact measurement of linear external dimensions of the mouse eye. *J Neurosci Methods* 187:156-166. PMID 20067806, PMC2832717. **Full text**; no means used.
15. Oommen BS, Stahl JS. 2008. Eye orientation during static tilts and its relationship to spontaneous head pitch in the laboratory mouse. *Brain Res* 1193:57-66. PMID 18178173, PMC2278379. **Full text**.
16. Stahl JS, van Alphen AM, De Zeeuw CI. 2000. A comparison of video and magnetic search coil recordings of mouse eye movements. *J Neurosci Methods* 99:101-110. PMID 10936649. **Abstract only**; statements from Sakatani's thesis and Payne and Raymond. Stahl JS. 2004. Using eye movements to assess brain function in mice. *Vision Res* 44:3401-3410 (abstract only).
17. Sakatani T, Isa T. 2004. PC-based high-speed video-oculography for measuring rapid eye movements in mice. *Neurosci Res* 49:123-131 (abstract only). **Read: Sakatani T, Development of the high-speed video-oculographic system and its application to the study on the saccadic eye movements in mice, doctoral thesis, Graduate University for Advanced Studies (Sokendai), Part 1 = the 2004 paper, Sokendai repository (record 1141): full text.** Sakatani T, Isa T. 2007. *Neurosci Res* 58:324-331 (abstract only).
18. de Jeu M, De Zeeuw CI. 2012. Video-oculography in mice. *J Vis Exp* e3971. PMC3476421. **Full text**.
19. Imai T, Takimoto Y, Takeda N, Uno A, Inohara H, Shimada S. 2016. High-speed video-oculography for measuring three-dimensional rotation vectors of eye movements in mice. *PLoS One* 11:e0152307. PMC4811530. **Full text**.
20. Payne HL, Raymond JL. 2017. Magnetic eye tracking in mice. *eLife* 6:e29222. PMC5584990. **Full text**.
21. Meyer AF, Poort J, O'Keefe J, Sahani M, et al. 2018. A head-mounted camera system integrates detailed behavioral monitoring with multichannel electrophysiology in freely moving mice. *Neuron* 100:46-60. PMC6195680. **Full text**. Meyer AF, O'Keefe J, Poort J. 2020. Two distinct types of eye-head coupling in freely moving mice. *Curr Biol* 30:2116-2130. PMC7284311. **Full text**.
22. Michaiel AM, Abe ET, Niell CM. 2020. Dynamics of gaze control during prey capture in freely moving mice. *eLife* 9:e57458. PMC7438109. **Full text**.
23. Holmgren CD, Stahr P, Wallace DJ, Voit K, et al. 2021. Visual pursuit behavior in mice maintains the pursued prey on the retinal region with least optic flow. *eLife* 10:e70838. PMC8547958. **Full text**.
24. Sterratt DC, Lyngholm D, Willshaw DJ, Thompson ID. 2013. Standard anatomical and visual space for the mouse retina: computational reconstruction and transformation of flattened retinae with the Retistruct package. *PLoS Comput Biol* 9:e1002921. PMC3585388. **Full text**.
25. Budoff SA, Poleg-Polsky A. 2025. A complete spatial map of mouse retinal ganglion cells reveals density and gene expression specializations. *Proc Natl Acad Sci USA* 122:e2515449122. PMC12772174. **Full text**.
26. Dräger UC, Olsen JF. 1980. Origins of crossed and uncrossed retinal projections in pigmented and albino mice. *J Comp Neurol* 191:383-412. **Abstract only**. Dräger UC, Olsen JF. 1981. Ganglion cell distribution in the retina of the mouse. *Invest Ophthalmol Vis Sci* 20:285-293. **Citation only** (via Holmgren).
27. Isaacson M, Chang H, Berkowitz L, et al. 2025. MouseGoggles: an immersive virtual reality headset for mouse neuroscience and behavior. *Nat Methods* 22:380-385. PMC11810773. **Full text**; Extended Data Fig. 2 **viewed as an image** (the inter-eye distance).
28. Geng Y, Schery LA, Sharma R, Dubra A, et al. 2011. Optical properties of the mouse eye. *Biomed Opt Express* 2:717-738. PMC3072116. **Full text** (a drug-dilated pupil of 2 mm; not used for biometry).
29. Zoccolan D, Graham BJ, Cox DD. 2010. A self-calibrating, camera-based eye tracker for the recording of rodent eye movements. *Front Neurosci* 4:193. PMC2998901. **Full text**; the **rat**, cited only for the method.
30. Citation only, not read: Wallace DJ et al. 2013, *Nature* 498:65-69 (the rat); Bleckert A et al. 2014, *Curr Biol* 24:310-315; Pennesi ME, Lyubarsky AL, Pugh EN 1998, *Invest Ophthalmol Vis Sci* 39:2148-2156; McGinley MJ et al. 2015, *Neuron* 87:1143-1161; Wagor E, Mangini NJ, Pearlman AL 1980; Dräger UC 1978; Johnson KP et al. 2021, *Neuron* 109:1527-1539; Wang L, Hofer B, Chen YP, Guggenheim JA, Drexler W, Povazay B. 2010. Highly reproducible swept-source, dispersion-encoded full-range biometry and imaging of the mouse eye. *J Biomed Opt* 15:046004 (the 8-week row of Chou's Table 2); Han T et al. 2022, *Heliyon* 8:e12402; Zhou G, Williams RW 1999.

## Iris radius and the limbus

*Added 2026-11-24 (the iris-radius brief: the limbus as an anatomical number, and whether it shows in life). Adults are 8 weeks and
older; the strain is C57BL/6 (J) unless a row says otherwise. No other part of the page was edited; where this section disagrees with
another part, it says so. "Page above" means the Sources list above; the sources new here are listed at the end of this section.*

**In short.**

- **The limbus** (white to white) is **2.6 ± 0.2 mm** across, one study of fixed eyes (3 to 4 mice, 6 to 8 weeks), grade **C**. Its radius over `R`
  (1.618 mm) is **`iris_radius` = 0.804 ± 0.065**. The page's `W` (2.6) stands: I found nothing that contradicts it and several things that
  rule out the larger numbers (3.1, 3.4, 3.5). The cornea is circular by the one source that says; the vertical diameter was not measured.
- **The 3.0 mm drug-dilated pupil is the wrong number, not the cornea** (the pupil section's conflict 2; that section is not edited): the
  cornea's own geometry caps any limbus at 3.06 mm and any pupil well below that (below).
- **Visible in life: no.** The lids sit at the limbus: the opening is 2.3 to 2.6 mm high against a 2.6 mm cornea, so no sclera shows above or
  below. Along the opening (3.3 to 3.9 mm long) at most 0.35 to 0.65 mm on each side is not cornea, and that is a dark grey rim at the corners, not
  white. The sclera is not white in the pigmented mouse. In infrared the iris is a mid-grey textured disc that runs to the lid margins; no
  tracker paper uses an iris edge, all use the pupil (and in two the eye corners).
- **Not found:** a measured vertical corneal diameter; any second limbus-to-limbus measurement on a living eye; the iris's own width; an angle
  stated by a source for the cornea.

### The numbers

mm unless said. "SD" is the animals' SD; where a paper gives a standard error it is converted (`SD = SEM x sqrt(n)`) and the row says so.

| Parameter | Mean ± SD (mm) | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|
| **Corneal (limbal) diameter, horizontal** | **2.6 ± 0.2** (BALB/c 2.6 ± 0.1; 129/SvJ 2.3 ± 0.1) | the table: 4 (BALB/c 4, 129/SvJ 5); the text: 3 mice per strain, one eye each | C57BL/6, 6 to 8 weeks; enucleated, fixed in 2 % glutaraldehyde for 4 to 6 h; digital calipers (0.1 mm) under a dissecting microscope at 25x, limbus to limbus at the corneoscleral junction, whose transition zone the authors put at about 0.1 mm; one meridian measured; fixation's effect on size not tested (the authors say their fixative avoids shrinkage of the sections) | Henriksson 2009, Table 1 (page above, 10) | full text, re-read | **C** |
| Corneal diameter, vertical | **[open]**: not measured. The source calls the cornea circular and says the two meridians do not differ, having measured one | | | Henriksson 2009 | full text | D (assumed equal) |
| Same, a review's table | 3.1 | none given | no source is tied to the number (the column cites a block of references); the table's header says µm for what are mm | Loiseau 2023, Table 1 (page above, 12) | full text of a review's table | C, **not used** |
| Same, one BALB/c, 6 months | 3.5 | 1 eye | method not given here | Zhang et al., quoted in Henriksson's discussion | citation only | D, **not used** |
| Same, the 2.6 reused | "typical C57BL/6 corneal diameter 2.6" and an OCT analysis diameter of 2.08 (1.55 to 2.42) after excluding the parts of the cornea hidden by the eyelid or blurred by signal roll-off | 10 mice (11 eyes), 29 to 301 days | OCT of the cornea in living mice under ketamine and xylazine | Liu et al. 2019 (L1) | full text | not independent (it cites Henriksson); shows that the lids hide part of the cornea in a living mouse |
| "Corneal diameter" measured on photographs | **3.36** (the text, ± 0.03) or **3.4** (the figure's bar labelled corneal width, ± 0.08): the text and the figure swap the two numbers | 4 eyes | wild-type mice of a C57BL/6J knock-in line, 7 months; calipers in ImageJ on photographs of the anterior segment with a graticule; the ± of the text are SEs and the figure's bars 95 % CIs, which is my inference from their ratio | Hassall et al. 2023 (L2), Fig. 2 | full text; Fig. 2a viewed | **D for the limbus**: not a limbal diameter (below); it measures the visible opening |
| Outer globe, equatorial (nasal-temporal; superior-inferior) and axial | 3.394 ± 0.113; 3.396 ± 0.119; axial 3.495 ± 0.129 (the authors read the axial excess over the equator, 0.10, as the cornea's bulge) | about 150 measurements (the page's count); mean age 309 ± 164 days | enucleated fresh eyes, laser micrometer; C57BL/6J and rd10 pooled; the ± as the paper writes them, not defined in the sentence | Wisard 2010 (page above, 14), Discussion | full text (the page above says "no means read": these are in the Discussion) | B |
| Inner globe, equatorial | 3.236 ± 0.014 (P89) | 4 | 4.7 T MRI, inner sclera to inner sclera | Tkatchenko 2010, Table 1 (page above, 4) | full text | B |
| Chamber's width at the lens front's plane | **2.06** (P89), 1.98 (P67) | 4 | derived with the paper's own formula, `ACW = sqrt(8 ACD (CRC - ACD/2))`, from its ACD 0.385 and CRC 1.568 (P67: 0.381 and 1.483); a chord of the posterior cornea at the lens's plane, **not** the limbus | Tkatchenko 2010 | full text; arithmetic | C |
| **Palpebral fissure, length** (canthus to canthus) | **3.29 ± 0.25** (SEM 0.09), baseline; the group means of six untreated or vehicle groups run **3.23 to 3.73**, n-weighted **3.41**, animals' SD about 0.5 (from the SEMs) | 8 mice at baseline; six groups of 5 to 8 (38 in all, the same mice may recur) | male Nav1.8-ChR2 mice (a Scn10a-Cre x Ai32 cross), 13 to 21 weeks, awake in a sheltering tube, 1920 x 1080 video at 24 frames/s, the eyelid margins and canthi labelled by DeepLabCut, pixels converted to mm (the conversion is not described); the camera's angle to the eye is not stated | Gupta et al. 2024 (L3) | full text | **B** |
| same, photographs | **3.88 ± 0.31** (P56), 3.96 ± 0.14 (P120); P42 3.83 ± 0.33 | 12 per age | C57BL/6J controls of a mutant-mouse study; photographs at a fixed distance; canthus to canthus; the legend says SEM but the ± are as large as SDs (body weight 20.2 ± 2.6 g at P90, n 12), so I read them as SDs; **the P56 and the P90 rows of Table 3 are identical** (a copy error or a plateau) | Wang et al. 2026, Table 3 (L4) | full text | C |
| **Palpebral fissure, height** (upper to lower margin, "eyelid distance") | **2.29 ± 0.51** (SEM 0.18) baseline; saline 2.35 ± 0.20 (SEM 0.07); six group means **2.29 to 2.64**, n-weighted **2.46**, animals' SD about 0.4; one control mouse over a minute: 2 to 3 mm, below 2 mm in a blink | as above | as above | Gupta et al. 2024 | full text | **B** |
| Fissure under anesthesia | not measured; the eyes are wide open under ketamine and xylazine | | | Chou 2011 (page above, 2; rows above) | full text | (noted) |
| **Iris's own width** (limbus to pupil, or the iris root) | **no source gives it** | | | | | **[open]** |
| An angle for the cornea, or the opening | none stated for the cornea; each eye's visual field 180° in azimuth, about 140° in elevation (a quoted figure, rows above) | | | Isaacson 2025 (page above, 27) | full text | C |

### Derivation of the entry's field

- `W` = 2.6 mm, SD 0.2 (relative SD 0.0769); the limbus's radius 1.30 mm. `R` = 1.618 mm, `sd_rel` 0.024 (above).
- `iris_radius` = 1.30 / 1.618 = **0.8035**. Width: sqrt(0.0769² + 0.024²) = 0.0806 of the fraction, so 0.8035 x 0.0806 = **0.065**
  (the diameter and `R` taken as independent, which overstates it if they correlate). The SD is the one study's, of 3 to 4 mice, and it does
  not carry the disagreement with 3.1 and 3.5, which the geometry below rules out. With `R` to the vitreo-retinal surface (1.51 mm) the
  fraction is 0.861; the mm do not change.
- **Against `Rc` and `R`.** The limbus's half-chord, 1.30 mm, is below `Rc` (1.529 mm): the cornea's cap is 0.72 mm deep and the limbus is
  **58.2°** from the corneal axis about the cornea's own center (51.7° to 66.3° for 2.4 to 2.8 mm). Seen from `B`, 1.06 `R` = 1.715 mm behind
  the apex, it is 52.7° from the axis (a spherical cornea; arithmetic).
  The model's own two spheres (globe of 1.618 mm about `B`; cornea of 1.529 mm) meet in a circle 2.76 mm across; the outer globe
  (radius 1.697 mm, its pole 0.10 mm behind the corneal apex as Wisard's axial excess says) and the same cornea meet in 2.51 mm. The measured
  2.6 lies between the two: a plausibility check, not a measurement (it needs the surface the globe sphere stands for and the position of `B`,
  neither measured).
- **Circle or not.** The one source finds the cornea circular and measured one meridian, so a circle is the description with no number against
  it. The *opening* is not a circle (about 1.4 : 1, below), but that is the lids, not the cornea.

### Why 3.1, 3.4 and 3.5 are not the limbus (my reading; the page's `W` row is not changed)

1. **A cornea of `Rc` 1.529 mm cannot be wider than 3.06 mm** (a hemisphere); a limbus of 3.1 or 3.5 would need a cap deeper than a
   hemisphere, or an `Rc` the page's sources do not give.
2. **The globe**: outer equatorial diameter 3.39 mm (Wisard), inner 3.24 (Tkatchenko). A limbus of 3.1 would be 91 % of the outer equator, of 3.4
   the equator itself.
3. **The photographs' 3.36 to 3.4 equals the same paper's own globe diameter** (3.3 to 3.4 mm, enucleated) and the fissure's length in the other two studies
   (3.3 to 3.9): in the photographs (Fig. 2a, viewed) the dark brown disc runs from canthus to canthus with the lid margin at its edge, so the caliper
   measured the visible opening, not the limbus. Growth does not explain 2.6 against 3.4 (+ 29 %): the axial length grows 4 % from P40 to P89
   (Tkatchenko) and 9 % from 2 to 3 months to 18 to 20 months (Chou).
4. **The review's 3.1** has no primary source; **Zhang's 3.5** is one BALB/c eye at 6 months, reported by Henriksson with a different method.

Still unsettled: Henriksson's mice are at the young end (6 to 8 weeks; a 2 to 4 % larger limbus at P90 would follow if the axial length's
growth carries over, **not applied**) and fixed; there is **no second measurement of the limbus on a living eye**. 2.6 is the best-supported number
and a single one.

### The 3.0 mm pupil against the limbus

Manno's tropicamide pupil of 3.0 mm (abstract only; the pupil section above, conflict 2) cannot be right, and the cornea can. A pupil is a hole in
the iris, inside the limbus, and the video pupil is the entrance pupil, 1.093 times the real one. The bounds from the eye itself: the limbus
2.6 mm (at most 3.06 for a cornea of this `Rc`); the chamber's width at the iris's plane, 2.0 to 2.1 mm (above), where the iris lies on the lens,
so the real pupil is under about 2.1 mm (a little more if the angle's recess reaches further out) and the entrance pupil under about 2.3 mm; the opening in life, 2.3 to 2.6 mm high, which a
3.0 mm pupil would exceed. The other dilated pupils are inside these bounds: 2.26 (cyclopentolate), 2 (wavefront), the dark-adapted 1.82 (awake).
And Manno's miotic gave a pupil larger than the dark-adapted one, which no miotic does: his scale is suspect (a **judgment from the geometry**, not a
finding in his text, which was not read). The pupil sizes of that section stand; Manno stays out of the entry.

### How much sclera shows

- **Above and below: none to a sliver.** The opening is 2.3 to 2.6 mm high (group means; the animals' spread about 0.4) against a 2.6 mm
  cornea: the ratio cornea/opening is 1.06 and the two are the same within the spread. In the photographs the upper lid's edge crosses the top
  of the iris disc (Hassall, Fig. 2a); a not fully constricted pupil touches the upper lid in a mouse (Imai 2016), and a dilated one is hidden by it
  (Payne and Raymond 2017; Sakatani's thesis tests its pupil fit with up to half of the pupil hidden, by an occlusion or a shadow). **So the lids sit
  at, or slightly inside, the limbus vertically.**
- **At the corners: at most 0.35 to 0.65 mm each side.** (3.3 to 3.9 - 2.6) / 2; the mean fissure (3.41) gives 0.40 mm, 12 % of the length at each end.
  This is an **upper bound**: it includes the lid margins, the canthal skin and the conjunctiva, and the nictitating membrane that a review gives the
  mouse (non-functional), and the camera's angle is not stated in either study (a lateral eye seen obliquely has a foreshortened length, and a
  foreshortened cornea too). What it looks like: a thin grey-blue rim at a corner or the lower margin in the photographs, **not white**.
- The eye is very prominent: the opening's length (3.3 to 3.9 mm) is as long as the globe's outer diameter (3.39 mm), so the lids open to about
  the globe's equator, as the 180° visual field in azimuth says.

### Visibility: why the PI does not see a limbus in the mouse

**Not visible in life, for three reasons that all hold, and the first is the one the PI suspected.** (1) *The cornea and iris fill the opening.*
Vertically the lids sit at the limbus (above); horizontally at most 0.4 mm per side remains. There is no band of sclera to be a contrast to. (2) *The sclera
is not white.* In the pigmented C57BL/6J the enucleated globes in Hassall's Fig. 2a (lower row, viewed) are black to dark brown all over, and in the
anterior photographs the iris is brown and what rims it is a dark blue-grey. The usual reason, a thin sclera with the pigmented choroid and RPE behind it,
is **mine, not read in a source**; whether the mouse sclera has melanocytes of its own I did not find in a text I read (**[recalled from a search
summary, unverified]**: the innermost layer next to the choroid). (3) *In infrared the iris and the rim have the same grey.* The two infrared
images I looked at (Imai 2016, Fig. 3A, an infrared CCD from the side; Michaiel 2020, Fig. 1B, head-mounted cameras with an IR LED) show a mid-grey,
textured iris that runs to the lid margins, the pupil darker (in Imai) or only a little darker (in Michaiel), the fur and lids bright around it, and **no
sclera band and no iris edge**. What the trackers do agrees: Michaiel fits an ellipse to eight DeepLabCut points on the pupil's edge; Imai fits the
pupil's ellipse and tracks one iris freckle (visible when the pupil is small); Sakatani thresholds the dark pupil and fits its circle; Meyer 2020 tracks the pupil and the
two eye corners; Holmgren 2021 tracks the pupil's boundary and tracks by hand when the pupil-iris contrast is too low; and in none of the nine
rodent tracker texts I searched (Imai 2016, Michaiel 2020, Meyer 2018 and 2020, Holmgren 2021, de Jeu and De Zeeuw 2012, Payne and Raymond 2017,
Zoccolan 2010, Sakatani's thesis) do the words limbus or limbal, or an iris edge, appear at all. **None of them tried and failed to find an iris edge; none looked for one.** The **albino** differs and is no help: the iris
has no pigment, de Jeu and De Zeeuw say pupil tracking is "impossible when the contrast between pupil and iris is too low" (the BALB/c), and in the albino
rat the infrared pupil turns bright because light leaks through the unpigmented iris and globe (Zoccolan 2010). The albino's color in visible
light (a translucent iris, a white sclera) is **[recalled, unverified]**. **For the program:** placing `R` by hand from an iris circle drawn on a
mouse image has no iris edge to follow; the lid margins stand where the limbus is vertically (not horizontally, where the opening is wider than
the cornea), and the pupil's size and the freckle, not the iris's outline, are what the image gives.

### The entry's line

```json
"iris_radius": {"mean": 0.804, "sd": 0.065}
```

This supersedes `"sd": 0.0` of the Reconciliation block below (that block is not edited here). Grade **C** (one fixed-eye study, 3 to 4 mice, 6 to
8 weeks, one lab; the geometry is consistent with it).

### For the angles (the PI's conversion: raw numbers, and my arithmetic marked as such)

Limbus diameter 2.6 mm (2.4 to 2.8 by one SD of the animals); fissure length 3.3 to 3.9 mm, height 2.3 to 2.6 mm (group means). Arithmetic, mine: the limbus
is 58.2° from the corneal axis about the cornea's center and 52.7° from `B` (1.06 `R` behind the apex); a 2.3 to 2.6 mm opening on a sphere of 1.697 mm
radius is 85° to 102° tall in all (taking the margins on that sphere, which the sources do not say), and the length reaches about 180° (the
canthi at the equator). No source states "the cornea covers x degrees".

### [open] (limbus, lids, contrast)

1. A **limbus-to-limbus diameter on a living eye**, and the **vertical** diameter, in the same animals as the **fissure's length and height** and the camera's angle,
   with the scale stated: it would settle the corner's width and whether the lids cover the cornea's top and bottom.
2. Henriksson's number at 10 weeks or more, and fixed against fresh.
3. The sclera's pigmentation (melanocytes in the sclera, the conjunctiva) in C57BL/6J and in an albino strain, and the iris and sclera's reflectance in the
   near infrared (850 or 940 nm): I saw only the images of two papers, not a measurement.
4. The iris's width (the iris root's radius) and thickness.
5. Manno's pupil scale (the full text, the abstract's "3.0 mm").
6. The table's P56 and P90 duplicates and the SD-or-SEM label in Wang et al.; the text and figure swap in Hassall et al.

### Sources (limbus, lids, contrast)

How each was read: **full text**, **abstract only**, **citation only**; "viewed" means a figure was looked at as an image.

- L1. Liu AS, et al. 2019. Topography and pachymetry maps for mouse corneas using optical coherence tomography. *Exp Eye Res* 190:107868. PMC6961820. **Full text** (the methods and Table 1; its text on the analysis diameter).
- L2. Hassall MM, Javadiyan S, Klebe S, Awadalla MS, et al. 2023. Phenotypic consequences of a nanophthalmos-associated TMEM98 variant in human and mouse. *Sci Rep* 13:11017. DOI 10.1038/s41598-023-37855-x, PMC10328987. **Full text**; Fig. 2 **viewed** (from the publisher's figure image).
- L3. Gupta S, Yamada A, Ling J, Gu JG. 2024. Quantitative orbital tightening for pain assessment using machine learning with DeepLabCut. *Neurobiol Pain* 16:100164. DOI 10.1016/j.ynpai.2024.100164, PMC11404079. **Full text**.
- L4. Wang J, Gao F, Zheng Y, et al. 2026. Characterization of a spontaneous microphthalmia-like mutant mouse with isolated ocular defects. *PLoS One* 21(3):e0340185. DOI 10.1371/journal.pone.0340185, PMC12952626. **Full text** (Table 3, the methods on the fissure).
- Re-read here, as in the page above: Henriksson 2009 (10; full text), Wisard 2010 (14; the Discussion's means), Tkatchenko 2010 (4; Table 1, ACD and CRC), Loiseau 2023 (12; Table 1), Imai 2016 (19; Fig. 3A **viewed**), Michaiel 2020 (22; Fig. 1B **viewed**), Meyer 2020 (21), Holmgren 2021 (23), de Jeu and De Zeeuw 2012 (18), Payne and Raymond 2017 (20), Zoccolan 2010 (29; the albino rat's bright pupil), Sakatani's thesis (17), Chou 2011 (2), Isaacson 2025 (27). A search of the nine rodent tracker texts for limbus, limbal and iris edge returned none.
- **Citation only:** Zhang et al. (the BALB/c eye of 3.5 mm), through Henriksson's discussion.
- **Not opened, a search summary only:** a web result that said C57BL/6 histology shows melanocytes in the sclera's innermost layer next to the choroid; the 2 mm donor, 1.5 mm bed of mouse keratoplasty protocols (not used).

## The lens and the posterior surface (for P4)

*Added 2026-11-24 (the P4 round). It touches no other part of the page; where it supersedes a line above it says so. The PI: "for DPI, we need some
geometry relevant to p4." `R` = 1.618 mm, `Rc` = 1.529 mm, `a` = 0.5185 mm (above); conventions and the reliability scale: the [README](README.md).
The DPI model (P4-SPEC 1 and 9): P4 moves with the eye as if its mirror's center of curvature were `c4` in front of the rest center `B`, P1's being the
cornea's `c1`; the signal's sensitivity is `c4 − c1`. Lengths here are millimetres; the entry's lines are over `R`. "Summarizer" below means the paper's page
was read through a summarizing fetch, so its numbers are as that tool quoted them (a second pass agreed where I ran one) and should be checked against the
paper's own table; "full text" means read directly (Europe PMC XML).*

**In short.**
- **The lens is a nearly spherical ball, 2.05 ± 0.08 mm thick (63 % of `L`, 1.27 `R`; Le Grand's 17 % and 0.33 `R`)**: an n-weighted mean of five groups (41 mice or
  lenses) measured by methods that need no assumed index (MRI in vivo, fresh lenses ex vivo), grade **B**. Equatorial diameter **2.35 ± 0.09** (12 lenses, ex vivo,
  one study). Apex radii of curvature, front **1.23** and back **1.16 mm** (0.76 and 0.72 `R`), grade **C**: one in-vivo MRI study (5 mice: 1.30 and 1.28), one
  frozen-section abstract (1.21 and 1.08) and two model tables (1.25 and 1.16; 1.15 and 1.13) that disagree by up to 0.2 mm on the back radius.
- **Lens front depth `lens_depth` = 0.5185 mm (0.320 `R`), the same number as the page's `a`** (corneal thickness + chamber depth, 28 mice). They differ in meaning, not
  in value: see "Where the lens depth differs from `a`" below (the iris plane lies 0.01 to 0.33 mm *behind* the lens's front vertex, by the lens's sag over the pupil).
- **Indices.** *Equivalent* (uniform, power-giving): **1.605** (Schmucker and Schaeffel, calculated) to **1.659** (Remtulla and Hallett, from the back-vertex power in
  albumin, 655 nm): entry **1.63**. This is **above every measured peak** of the gradient: 1.55 (X-ray, ex vivo, adult), 1.47 to 1.56 (MRI): **a conflict, not
  resolved** (below). *Cortex*, what reflects P3 and P4: **1.38** (MRI, 10 weeks, 5 mice, a T2-derived value; **not a surface measurement**). The mean index along the
  axis (OCT, ex vivo) is **1.42 ± 0.01**: a third number, for a third question.
- **`c4 − c1` = 0.126 mm geometric (0.078 `R`), ± 0.14 mm: the sensitivity cannot be told from zero at one SD.** A scaled Le Grand eye gives 0.84 mm (0.517 `R`), so the
  mouse's is **0.15 of it**. With the refraction through the cornea and a uniform lens (a model, below): 0.22 mm, 0.25 of a scaled Le Grand eye's 0.87. About 2 to 4 µm of
  P4 − P1 per degree of rotation (a human: 108 µm).
- **P4 in the mouse: nobody has tracked or measured it.** The geometry is not hopeless (the mirror exists, a pupil of 0.33 mm still passes it to about ±12°) but the
  signal is small, P4's image is 2 mm behind P1's, and **P3 would be brighter and sharper than P4** (model). One rat abstract photographed the lens's back reflection.

### The numbers

mm unless said. SD is the animals' SD as the source labels it ("none" where it gave none). `n` is mice unless "lenses". Reliability per the README. Strain C57BL/6
(J) unless said.

| Parameter | Mean ± SD | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|
| **Lens thickness** `t`, in vivo, 10 weeks | **1.90 ± 0.01** | 5 (male) | 7 T MRI, each lens surface fitted by an ellipse (constrained least squares), thickness along the line through the two vertices; isoflurane + xylazine, tropicamide; "mean ± SD" stated | Pan et al. 2020, Table 1 | summarizer (two passes agree) | B |
| same, P89 | **2.037 ± 0.004** (P67 1.940 ± 0.024; P40 1.812 ± 0.030) | 4 | 4.7 T MRI, "the distance between the anterior and posterior poles", five measurements per parameter (the SD is of those, not between animals: the page's row, re-read) | Tkatchenko et al. 2010, Table 1 | summarizer | B |
| same, ex vivo, OCT | 4 wk 1.78 ± 0.03; **10 wk 2.02 ± 0.05; 16 wk 2.12 ± 0.06** | 10 per age (mice or lenses not said; the mean of both eyes) | isolated lenses in DMEM, 1310 nm SD-OCT; thickness from the optical thickness and the displacement of the dish floor, with the lens's own measured index | Chakraborty et al. 2014 | abstract; summarizer | B |
| same, ex vivo, images | axial **2.08 ± 0.05**; equatorial **2.35 ± 0.09**; aspect ratio (equatorial / axial) 1.15 ± 0.04 | 12 lenses (mice not stated; 4 mice for the body weight) | 7 to 10 weeks; fresh lenses dissected in PBS; side-view image through a 45° mirror, FIJI; "mean ± standard deviation" stated; (volume printed 6.66, which the two diameters do not give: 6.0, as an ellipsoid) | Cheheltani et al. 2025, Table 1 | summarizer | B |
| same, in vivo OCT (the page's rows) | 1.77 (2-3 mo) to 2.02 (6-7 mo) [Chou]; 1.989 (P39) [Tang] | 6; 6 | OCT thickness depends on the index assumed (Chou 1.45; Tang 1.557 + 0.0005 per day of age): not in the mean | rows above | | B |
| same, frozen sections and models | R and H 2.032 (± 0.021, SE); S and S 2.049 at P100 (regression 2.17); Barathi (as Holmgren's Table 2) 2.004 | n not seen | enucleated, frozen; a ray-tracing model | the page's rows; Holmgren 2021 | full text (Holmgren); abstract | C |
| **`t`, the entry** | **2.049 ± 0.084** (between groups 0.067, within 0.050) | 41 | n-weighted mean of the five index-independent groups above (Pan 10 wk, Tkatchenko P89, Chakraborty 10 and 16 wk, Cheheltani 7 to 10 wk) | arithmetic | | **B** |
| **Front (anterior) apex radius** `R3` | **1.30 ± 0.27** (conic constant 0.60 ± 0.50), 10 weeks | 5 (male) | from the ellipse fit: radius = a²/b, a and b the ellipse's axes | Pan 2020, Table 1; method in Pan 2023 | summarizer; full text (method) | B |
| same | frozen sections: 0.982 at P22 to **1.208 at P100** | 20 mice (34 eyes), 3-4 eyes at each of 9 ages | horizontal sections of eyes frozen after enucleation, measured on magnified videographs ("close to the equator"); the ± is not defined in the abstract | Schmucker and Schaeffel 2004 | abstract only | C |
| same | **1.248** (a schematic eye whose table says "R and H and S and S", no parameter attributed) | not given | a homogeneous-lens model: the radii are from sections, the index is derived | Bawa et al. 2013, Table 2 | summarizer | C |
| same | **1.150** ("from Barathi et al., 2008"; Holmgren says a different strain from theirs; Barathi's own strain: BALB/cJ in its abstract) | not given | a ray-tracing model | Holmgren 2021, Table 1 | full text; Barathi not read | C |
| **Back (posterior) apex radius** `R4` (P4's mirror) | **1.28 ± 0.02** (conic constant 0.40 ± 0.10) | 5 | as above | Pan 2020 | summarizer | B |
| same | **1.081 ± 0.054**, constant with age (P22 to P100) | 20 mice (34 eyes) | frozen sections | Schmucker and Schaeffel 2004 | abstract only | C |
| same | **1.155**; **1.134** | not given | the two model tables above | Bawa 2013; Holmgren 2021 | summarizer; full text | C |
| **`R3`, `R4`, the entry** | front **1.2265 ± 0.277**; back **1.1625 ± 0.099** | the four sources each (n 5, 20 mice, two unknown) | unweighted mean of the four (n is not known for two); width = the between-source spread in quadrature with the one animal SD per radius (Pan's 0.27 and 0.02, S and S's 0.054, pooled 0.05 for the back): **the front's width is one study of 5 mice and probably too wide** (the between-source spread alone is 0.063) | arithmetic | | **C** |
| Lens's equatorial diameter | **2.35 ± 0.09** | 12 lenses | the image row above | Cheheltani 2025 | summarizer | B (one study, young adult, fresh) |
| same | Pan 2023 (in vivo MRI, 3 weeks to 12 months, 4 per age, Figure 2B) and Cheng 2019 (ex vivo, 2 to 30 months, "at least 8 lenses per age", Figures 1 and 2): **numbers in figures only; not read** | | | | full text | [open] |
| Lens's shape | "nearly spherical", more so between 2 and 4 months; aspect ratio always above 1, unchanged after 4 months | | | Cheng 2019; Pan 2023 | full text | B |
| Lens's growth | thickness +8 % and volume +23 % from 3 weeks to 3 months, +7 % and +14 % to 8 months, none from 8 to 12 months (Pan); the equatorial diameter does not grow after 8 months, the axial one slightly to 18 months (Cheng) | 4 per age; at least 8 lenses per age | in vivo MRI; ex vivo images | Pan 2023; Cheng 2019 | full text | B |
| **Lens's equivalent (uniform) index** | **1.568 (P22) to 1.605 (P100)**, the abstract's "calculated homogeneous lens index" (the wavelength is not in the abstract) | 20 mice (34 eyes) | schematic eye: ray tracing with the section dimensions and photorefraction (**fitted**, not measured) | Schmucker and Schaeffel 2004 | abstract only | C |
| same | **1.659** (655 nm), 1.6778 (544), 1.6952 (488) | not seen | "the equivalent refractive index of the crystalline lens ... from its back-vertex power in albumin" (the abstract); values from the model table | Remtulla and Hallett 1985; Bawa 2013, Table 2 | abstract; summarizer | C |
| Lens's mean index along the axis | **1.42 ± 0.01** (4 wk 1.41 ± 0.01; 10 wk 1.42 ± 0.02; 16 wk 1.44 ± 0.01) | 10 per age | ex vivo, 1310 nm OCT: optical thickness over geometric thickness, **a homogeneous lens assumed**; the paper says a gradient exists and was not measured | Chakraborty 2014 | summarizer | B (for what it measures: not the power-giving index) |
| Lens's gradient: peak | **1.552 ± 0.006** in the adult lens; ~1.55 reached at 6 months, then only the central plateau widens; "a rounder central region than a human's" | at least 3 lenses per age | whole eyes of B6-albino mice in DMEM, X-ray Talbot interferometry; the X-ray index converted to the optical one through the protein concentration | Cheng et al. 2019 | full text | B |
| same, MRI | maximum 1.45 (3 wk), 1.52 (6 wk), 1.53 to 1.56 (6 to 12 months); **nucleus 1.47 ± 0.007, cortex 1.38 ± 0.001** at 10 weeks | 4 per age; 5 | T2 mapped onto the index with a calibration from Cheng's X-ray data (3 months in 2020; one per age in 2023: its peaks, 1.52 to 1.53, are above the 2020 nucleus's 1.47) | Pan 2023; Pan 2020, Table 2 | full text; summarizer | B (the peak); **C for the cortex's 1.38** |
| same, assumed or fitted | core 1.50 and surface 1.39 (a parabolic profile **copied from the rat**; mean 1.45); a fitted model lens of **1.36 to 1.55** whose gradient component is forced to 1.333 at the boundary | | assumption; model | Chou 2011 (summarizer); Holmgren 2021 Table 2 (full text) | | (noted) |
| Surface values of the measured profiles | in Figures 11 to 13 (Cheng), 5 to 7 (Pan 2023) | | | | | [open] (figures not read) |
| Cornea, aqueous, vitreous indices | **1.4015, 1.3336, 1.3329** at 655 nm (cornea 1.4102 to 1.4015, aqueous 1.3390 to 1.3336, vitreous 1.3390 to 1.3329 from 488 to 655 nm); none at the infrared wavelengths a tracker uses | not seen | refractometry or interferometry of frozen eyes | Remtulla and Hallett 1985, as used by Tang 2024 (full text, Methods) and Bawa 2013 (Table 2) | full text; summarizer | C |
| Posterior cornea's radius; corneal thickness | 1.460 ± 0.037 (6-7 mo); 0.121 ± 0.007 | 6 | the page's rows (Chou 2011): used in the model trace below | | | B |

**Which is best.** For the thickness, the index-independent groups agree to 0.2 mm (1.90 to 2.12) and the spread is growth as much as noise (the lens thickens 7 %
between 3 and 8 months; the five groups are 7 to 16 weeks old), so 2.05 is a young adult's, and the page's `L` (a mix of 2 months to 7 months) goes with it only
roughly: with it the vitreous plus retina is 3.235 − 0.5185 − 2.049 = 0.667 mm (Chou's own: 0.521 + 0.215 = 0.736). In-vivo OCT thicknesses (1.77 to 2.02) are
lower or equal, and depend on the index assumed: the one measurement of the mean index along the axis (Chakraborty, 1.42 to 1.44, ex vivo, 1310 nm) is nearer Chou's 1.45 than Tang's 1.58 to 1.62
(an OCT thickness is the optical path over the index, so Tang's would give a lens about 10 % thinner than Chou's index would). For the radii **no source is best**: the only in-vivo study (Pan) has the largest radii and the largest SD on the front one, the
frozen-section radii are smaller, and the two model tables sit between; the entry is their mean and says so.

### Derivation

Fractions over `R` = 1.618 mm: depth 0.5185 / 1.618 = **0.320**; thickness 2.049 / 1.618 = **1.266**; front radius 1.2265 / 1.618 = **0.758**; back radius 1.1625 / 1.618 =
**0.718**. Widths: each part's relative SD in quadrature with `R`'s 0.024 (independent parts assumed, which overstates it: a longer eye has a thicker lens): depth 0.035 mm
(the page's `a`) gives 0.320 × 0.0716 = **0.023**; thickness 0.084 / 2.049 = 0.041, so 1.266 × 0.0475 = **0.060**; front radius 0.277 / 1.2265 = 0.226, so 0.758 × 0.227 =
**0.172**; back radius 0.099 / 1.1625 = 0.085, so 0.718 × 0.088 = **0.064**.

**Positions** (mm; geometric and uncorrected: the refraction through the lens's front, the aqueous and the cornea shifts where P4's image appears, and this
does not include it). `D` = `cornea_offset` + `cornea_radius` = (0.114 + 0.946) `R` = **1.715 mm** [assumed, the page's carried-over 1.06 `R`]; it drops out of `c4 − c1`.
- `c1` = `D` − `Rc` = 1.715 − 1.531 = **0.184 mm** (0.114 `R`, the entry's `cornea_offset`).
- The mirror's center of curvature is `a` + `t` − `R4` = 0.5185 + 2.049 − 1.1625 = **1.405 mm** behind the apex, i.e. **0.887 mm inside the lens** (the human's `R4` > `t`
  puts it 2 mm in front of the lens's front vertex); `c4` = `D` − 1.405 = **0.310 mm** (0.192 `R`) in front of `B`.
- **`c4 − c1` = 0.126 mm = `Rc` − 1.405** (0.078 `R`); `D` cancels. Its width, from `Rc` 0.049, `a` 0.035, `t` 0.084 and `R4` 0.099 (independent, between-source spread, overstated):
  **± 0.14 mm**. P4 − P1 turns **2.2 µm per degree** before the optics (a rat: 12.5; a scaled Le Grand eye: 14.6; a human: 108).

| Source's own `t`, `R4` (with this page's `Rc`, `a`) | `t` | `R4` | mirror's center behind the apex | `c4 − c1` |
|---|---|---|---|---|
| Pan 2020 (in vivo MRI, 5 mice) | 1.90 | 1.28 | 1.138 | **0.391** |
| Schmucker and Schaeffel (frozen, P100) | 2.049 | 1.081 | 1.487 | 0.042 (**−0.079** with the regression's `t` of 2.17) |
| Bawa 2013 Table 2 (R and H with S and S) | 2.032 | 1.155 | 1.396 | 0.133 |
| Barathi, as Holmgren 2021 | 2.004 | 1.134 | 1.389 | 0.140 |

It is **the difference of two nearly equal depths**, `Rc` = 1.53 and 1.14 to 1.49 mm: 0.1 mm in `t`, `a` or `R4` moves it by 80 %, and the four sources run from −0.08 to
+0.39 mm. Its prior (0.13) **cannot be told from zero at one SD**, so a mouse's P4 − P1 gain should be **fitted per animal**, not taken from the model (as the rat page also
concludes).

**Where the lens depth differs from `a`.** `lens_depth` is the lens's **front vertex** from the corneal apex: corneal thickness + chamber depth, as OCT and MRI measure the
chamber (0.5185 mm, 28 mice: the page's `a`, which was defined as that sum). The page then *read* it as the pupil plane's depth ("the iris lies on the lens"). The two are
the same only for a pupil of zero width: the iris rests on the lens, and the lens's front surface (radius 1.23) rises **in front of** the iris plane by its sag over the
pupil's radius `ρ`, 1.2265 − sqrt(1.2265² − `ρ`²): **0.011 mm** at the smallest real pupil (0.33 mm across), 0.03 mm at 0.55, **0.33 mm** at the largest (1.67 mm). So the pupil
plane is 0.53 to 0.85 mm deep, not 0.52, and the entrance pupil's depth `e` (the README's formula) 0.43 to 0.74 mm, not 0.42: `pupil_distance` is 0.79 `R` for a small pupil and
0.60 `R` for the largest, against the entry's 0.80 (the entry's width, 0.11, covers the first and 1.7 SD of the second). Arithmetic on the page's numbers, **no source measured the
iris plane's depth** [open]; `lens_depth` itself is not affected.

**Against a uniformly scaled Le Grand lens** (scale `R` / 12 = 0.1348; Le Grand's `a` 3.6, `t` 4.0, `R3` 10.2, `R4` 6.0, `Rc` 7.8, over 12):

| | Mouse, mm | over `R` | Le Grand scaled, mm | Le Grand over 12 | mouse / scaled |
|---|---|---|---|---|---|
| lens front `a` | 0.5185 | 0.320 | 0.485 | 0.300 | 1.07 |
| thickness `t` | 2.049 | 1.266 | 0.539 | 0.333 | **3.80** |
| front radius `R3` | 1.2265 | 0.758 | 1.375 | 0.850 | 0.89 |
| back radius `R4` | 1.1625 | 0.718 | 0.809 | 0.500 | **1.44** |
| cornea's radius `Rc` | 1.529 | 0.945 | 1.052 | 0.650 | 1.45 |
| `c4 − c1` | 0.126 | 0.078 | 0.836 | 0.517 | **0.15** |
| `c4 − c1` with the mouse's cornea and `a` and the scaled Le Grand lens | | | 1.280 | | 0.10 |
| lens's equivalent index; cortex | 1.63; 1.38 | | 1.42; 1.386 | | |
| lens as a fraction of `L` | 0.63 | | 0.17 | | 3.8 |

The scaled lens puts P4's mirror center 0.84 mm in front of P1's (1.28 mm with the mouse's own cornea and `a`): **6.6 times** the mouse's 0.126 for the whole scaled eye and 10 times
for the lens alone. The Le Grand fractions the schema offers as fallbacks (thickness 0.333, front radius 0.85, back radius 0.50) would give the mouse a lens **a quarter as thick** and a
mirror **1.4 times as curved** (a radius of 0.50 `R` against 0.718).

**With the refraction: a model, not a measurement.** To see how far the geometric number is from what a camera would see, I traced the ray that the lens's back surface
returns on itself (the one through `c4`) exactly, 2D, through a one-surface-per-interface eye: the cornea (front 1.529, back 1.460, thickness 0.121, index 1.4015), the aqueous
1.3336, and a **uniform** lens with the entry's `t`, `R3`, `R4` at an index (the equivalent one: a gradient lens is **not** modelled). For a distant source and camera on the same
line, P4's apparent place is where that returned ray lies, and `c4` is its offset from `B` over sin(angle). **Check:** the same code on Le Grand's eye (index 1.42, `B` 12.5) gives
`c4` 11.13 and `c4 − c1` **6.43 mm**: his 6.2 geometric and the DPI model's 6.5 used. For the mouse: `c4` 0.40 mm, **`c4 − c1` = 0.22 mm** at 1.605 (0.17 at 1.36, 0.23 at 1.659),
0.10 with Schmucker and Schaeffel's set (index 1.605), 0.25 with the Bawa table's (1.659), 0.23 with Barathi's (1.605), 0.53 with Pan's (1.55: the indices are the sets' own, or my choice for Pan's, who gave none
of an equivalent); a scaled Le Grand eye gives 0.87 mm (so **0.25**). The refraction adds 0.04 to 0.10 mm, as much as the geometric value itself; the mouse lens's gradient, which this does not model, may add more. The same model gives P3 (the lens's front surface: it does
not depend on the lens's inside) `c3` = **−0.12 mm**, so **P1 − P3 turns 0.31 mm per radian, 1.4 times P4 − P1's**, and P4 − P3 0.52.

**Closing the lens.** A renderer that draws the lens as two spheres needs them to meet at an edge: thickness = the two sags at the equatorial radius `ρ`. **The entry's means do not
close**: with radii 1.2265 and 1.1625 the largest thickness two spheres can reach is 1.998 mm (at `ρ` = 1.1625, the back sphere a hemisphere), **2.5 % less than the entry's 2.049**; a
sampler at +1 SD of the thickness or −1 SD of the radii is further out. Source by source: Pan's set closes (equatorial diameter **2.49 mm**, against the measured 2.35), Barathi's
closes (2.26); Schmucker and Schaeffel's (largest `t` 1.75) and the Bawa table's (1.93) **do not**: their radii are smaller than a lens of that thickness and 2.35 mm across has at its
vertices (a half-ellipse of 2.35 mm and `t` 2.05 has a vertex radius of 1.35 mm). The misfit is shown, not absorbed: the entry's radii are means of sources that measured different
things (vertex radii, outline fits, model values), and the core's lens needs either one consistent set (Pan's, in vivo, closing at 2.49 mm) or an aspheric lens.

### The entry's lines

```json
"optics": {
  "lens_depth":        {"mean": 0.320, "sd": 0.023},
  "lens_thickness":    {"mean": 1.266, "sd": 0.060},
  "lens_front_radius": {"mean": 0.758, "sd": 0.172},
  "lens_back_radius":  {"mean": 0.718, "sd": 0.064},
  "lens_index":        {"mean": 1.63},
  "cortex_index":      {"mean": 1.38}
}
```

(lengths over `R` = 1.618 mm, radii positive, indices unitless). **Measured:** `lens_depth` (derived from measured corneal thickness and chamber depth, C, and the page's `a`);
`lens_thickness` (B); `lens_front_radius` and `lens_back_radius` (measured, by MRI in vivo and on frozen sections, but the sources disagree and two are model tables: C; the front's
width is one study of 5 mice). **Not measured:** `lens_index` is a *fitted or derived equivalent* (1.605, calculated; 1.659, from the back-vertex power) and **sits above every measured
peak of the mouse lens's gradient (1.55)**; if the lens is drawn with the entry's radii and thickness as a uniform lens, its power is not established; grade **C**. `cortex_index` 1.38
is a **cortex** value from an in-vivo MRI calibration (5 mice; the same group's 2023 peaks, 1.52 to 1.53, are 0.05 above its 2020 nucleus value of 1.47, after recalibrating by age), *not* the index at the surface; the other
numbers, 1.39 (copied from the rat) and 1.36 (a model's minimum), bracket it: grade **C**, and **D** as the reflecting surface's index. **No number here is a human stand-in.** `D`
(1.06 `R`) stays the page's stand-in and drops out of `c4 − c1`.

### Is P4 plausible in the mouse, and what a tracker would need

**The mirror.** The back surface is convex toward the vitreous with a radius of about 1.2 mm, nearly concentric with the front (`R3` / `R4` = 1.05), so, as in the human, it is a concave
mirror seen from the cornea (its image, in the uniform-lens model below, lies inside the eye, 2.4 to 2.8 mm behind the apex). **Brightness by the model:** the Fresnel step at the surface, ((n₁ − n₂) / (n₁ + n₂))², is **3.0 × 10⁻⁴** for the cortex 1.38 against the
vitreous 1.3329 (Le Grand: 3.4 × 10⁻⁴; 1.0 × 10⁻⁴ for a surface of 1.36, 4.4 × 10⁻⁴ for 1.39), against P1's **2.8 × 10⁻²** (the cornea, 1.4015, against air): **P4 / P1 = 1.1 %**, the
human's 1.3 % (the equivalent 1.6 would give 31 %: it is not the surface's index, and the gradient's smooth edge makes the true step smaller). The paraxial image of the uniform-lens model is
**1.4 to 2.0 times P1's size** (the human's: 0.76), which spreads P4's light over 2 to 4 times the area: **P4's peak against P1's is about one-seventh of the human's** (one twenty-fifth to
one third), so if a human's is 1/100, a mouse's would be about **1/700** (1/300 to 1/2600), before the pupil's aperture cuts it. **No measurement of it exists.** The only reflection-based
evidence in the mouse is for **low-coherence interferometry at normal incidence, the geometry of P4**: the Jackson Laboratory's deposit of the Puk et al. project (850 nm, a Zeiss ACMaster,
4 inbred strains) says the posterior lens surface's peak was detected in only a few measurements and gives no consistent lens thickness, while Puk's abstract lists lens
thickness among its parameters (not reconciled), and Schmucker and Schaeffel's OLCI paper measured axial length, corneal thickness and chamber depth, **not** the lens: consistent with a weak back-surface
return, **not a measurement of it**. OCT images do show both lens surfaces (Chou, Tang).

**Purkinje images in rodents.** **None found that tracked P4 in a mouse or a rat.** P1 only: infrared photorefractors use it for alignment (Sze 2025: P21 to P35 mice), the mouse corneal-reflection
trackers use P1 with the pupil (a June 2026 preprint, Au et al., mentions dual-Purkinje methods only as a primate technique of high precision and narrow range, and has no
rodent P4). The one P4-like use is **a rat abstract**: Mutti, Zadnik and Murphy 1998 took the corneal and lens curvature from Purkinje image photographs in 20 albino rats (the lens's
posterior curvature flattened by 0.21 ± 0.22 equivalent mm after constant light): so the lens's back reflection **exists and can be photographed in a rodent eye** (a dilated, albino eye, I
assume: abstract only). Nothing on its brightness or its size.

**The pupil.** The real pupil is 0.33 to 1.67 mm (0.20 to 1.03 `R`; *Pupil size* above), and the returned ray must enter through it: in the model it crosses the lens's front surface at **0.8 mm
per radian** of the angle between the eye's axis and the camera, so a 0.33 mm pupil passes it to about **±12°**, a 0.55 mm one (the room-light resting pupil, as the camera sees 0.6) **±19°**, a
1.0 mm one ±36°, the largest about 69° (outside the paraxial model's reach). This is **necessary, not sufficient** (the same test for a human gives a range several times the ±10° dual-Purkinje trackers report), and a
dilated mouse pupil is partly covered by the upper lid; the mouse's optic axis is 64° from head-forward, so the camera sits to the side.

**What a DPI tracker would need** (all arithmetic on the models above, not measurements): (1) **a very small signal**: 2 to 4 µm of P4 − P1 per degree (a human: 108), so about 0.4 to 0.8 pixel per
degree at 5 µm per pixel and a centroid good to 0.05 pixel; (2) **a focus problem**: in the uniform-lens model P1's image is 0.76 mm behind the apex and P4's **2.4 to 2.8 mm** (a human's are 0.4 mm
apart), so a depth of field that holds both sharp across 2 mm of a 3.2 mm eye; (3) **P3 comes first**: as bright as P4 (the same Fresnel step), in the model smaller (0.7 against 1.1 to 1.5 mm of
image per radian) and 1.1 mm behind the apex, so the DPI plugin's rules (P4 the brightest pixel in the pupil, a wider spot rejected as P3) would take **P3 for P4**: the mouse needs P3's own rule
and, since P1 − P3 turns more than P4 − P1 and is better in focus, **P3 may be the better partner for P1**; (4) a **fitted per-animal gain** (the prior cannot be told from zero); (5) the camera
and illuminator within the pupil's reach of the optic axis, which for the eyes' 64° means a camera per eye placed to the side; (6) **infrared indices**: none of the indices above is for 850 to 940 nm.
If the PI wants one number: the geometry says **a mouse DPI is possible in principle and a poor bet in practice: the pupil-to-corneal-reflection signal (1.1 mm per radian from the page's own
numbers, 19 µm per degree) is five to nine times larger and is what every mouse tracker uses.**

### [open] and conflicts (the lens)

1. **The radii.** In vivo (Pan, 5 mice) 1.30 and 1.28; frozen 1.21 and 1.08; models 1.25 and 1.16, 1.15 and 1.13: the back radius, P4's mirror, spans 0.2 mm, and `c4 − c1` from −0.08 to
   +0.39. Needed: vertex radii of both surfaces from in-vivo or fresh-lens imaging with their SD and n, in the same animals as the thickness (Pan 2023's Figure 3B has them by age, 4 per age:
   not read). **The lens does not close as two spheres from the entry's means** (above).
2. **The index.** The measured gradient peaks at 1.55 (X-ray) and 1.47 to 1.56 (MRI, calibrated from the X-ray data), the equivalent indices of the optical models are 1.605 and 1.659, the OCT mean
   along the axis 1.42: the equivalent above the peak means the radii and thickness of those models (frozen sections) or the X-ray-to-optical conversion are off by something not resolved here.
   The surface values of the measured profiles: in figures not read.
3. **The lens thickness** by OCT (1.77 to 2.02, index assumed) against the index-free methods (1.90 to 2.12): the entry takes the second.
4. **The posterior surface's index step** (capsule against vitreous): nobody. **P4's size, brightness or position** in a mouse: nobody; every number above is a model's.
5. **The iris plane's depth** against the lens's front vertex (above); **Schmucker and Schaeffel 2004** and **Remtulla and Hallett 1985** only as abstracts (their tables not read: the radii above are
   from the abstract and from secondary tables).
6. **Leads from the brief that did not apply:** Campbell and Hughes (1981) and Campbell (1984) are rat lens papers (the rat page); "Jagger" and "Kaplan": none identified; Zhou and Williams 1999 was not read;
   Tkatchenko 2010's MRI has the lens thickness and **no radii, equatorial diameter or index** (read again here); Hughes 1979 is the rat's (here only as the comparison: the rat page's
   `c4 − c1` is 0.71 mm, 0.24 `R`, against this page's 0.078 `R`).

### Sources (lens and P4)

How each was read: **full text** (read directly), **summarizer** (the page's text through a summarizing fetch), **abstract only**, **citation only**.

- O1. Pan X, Muir ER, Sellitto C, Wang K, Cheng C, Pierscionek B, Donaldson PJ, White TW. 2023. Age-dependent changes in the water content and optical power of the in vivo mouse lens revealed by multi-parametric MRI and optical modeling. *Invest Ophthalmol Vis Sci* 64(4):24. PMID 37079314, PMC10132318. **Full text**; the numbers of Figures 2, 3, 5 to 8 are not in the text and were not read.
- O2. Pan et al. 2020 (the author list was not retrieved; also with Cx50KI46 mice). Multi-parametric MRI of the physiology and optics of the in-vivo mouse lens. *Magn Reson Imaging* 70:145-154. PMC7393690. **Summarizer** (Tables 1 and 2, two passes agreeing).
- O3. Cheng C, Parreno J, Nowak RB, Biswas SK, Wang K, Hoshino M, Uesugi K, Yagi N, Moncaster JA, Lo WK, Pierscionek B, Fowler VM. 2019. Age-related changes in eye lens biomechanics, morphology, refractive index and transparency. *Aging* 11:12497-12531. PMC6949082. **Full text**; the diameters and the profiles are in figures not read.
- O4. Chakraborty R, Lacy KD, Tan CC, Park H, Pardue MT. 2014. Refractive index measurement of the mouse crystalline lens using optical coherence tomography. *Exp Eye Res* 125:62-70. PMID 24939747, PMC4121730. **Abstract**; **summarizer** (the full text).
- O5. Cheheltani S, Islam ST, Malino H, Abera K, Aryal S, Forbes K, Parreno J, Fowler VM. 2025. Comparative analysis of rodent lens morphometrics and biomechanical properties. *Front Ophthalmol* 5:1562583. **Summarizer** (Table 1 and the Methods). The same table has the rat (Long Evans, 7 to 10 weeks): axial 3.76 ± 0.15, equatorial 4.39 ± 0.13 mm (14 lenses).
- O6. Bawa G, Tkatchenko TV, Avrutsky I, Tkatchenko AV. 2013. *Biomed Opt Express* 4:2585-2595 (page source 8): Tables 1 (rat) and 2 (mouse). **Summarizer**.
- O7. Holmgren et al. 2021 (page source 23), Tables 1 and 2 and Methods: **full text**. Barathi VA, Boopathi VG, Yap EP, Beuerman RW. 2008. Two models of experimental myopia in the mouse. *Vision Res* 48:904-916. PMID 18289630. **Abstract only** (BALB/cJ for the myopia models; the optical model's table was not read: the numbers are Holmgren's copy).
- O8. Schmucker and Schaeffel 2004, *Vision Res* 44:1857-1867 (page source 6): **abstract only** (Europe PMC, the full abstract with the radii and indices). Remtulla and Hallett 1985 (page source 7): **abstract only**. Schmucker C, Schaeffel F. 2004. In vivo biometry in the mouse eye with low coherence interferometry. *Vision Res* 44:2445-2456. PMID 15358080. **Abstract only**.
- O9. Tkatchenko 2010 (page source 4), Chou 2011 (source 2): **summarizer** (Table 1; Methods, indices); Tang 2024 (source 3): **full text** (Methods: indices and the OCT conversion).
- O10. Puk O, Dalke C, Favor J, de Angelis MH, Graw J. 2006. Variations of eye size parameters among different strains of mice. *Mamm Genome* 17:851-857. PMID 16897341. **Abstract only**. Jackson Laboratory Mouse Phenome Database, project Puk1, protocol (phenome.jax.org/projects/Puk1/protocol): **summarizer** (the instrument, the peaks, the sentence on the posterior lens peak).
- O11. Mutti DO, Zadnik K, Murphy CJ. 1998. The effect of continuous light on refractive error and the ocular components of the rat. *Exp Eye Res* 67:631-636. PMID 9990328. **Abstract only**.
- O12. Sze YH, Zuo B, Lu DQ, Li KK, Tse DYY, Zhao Q, Lam TC. 2025. Comparative analysis of ocular biometrics using spectral domain optical coherence tomography with Purkinje image and optic nerve head alignments in mice. *Eur J Med Res*, DOI 10.1186/s40001-025-02305-z, PMC11789383. **Full text** (P1 only; mice P21 to P35). Au DD, Melander JB, Weddington JC, Faragalla Y, Alaoui Z, Liu S, Xu Q, Baccus SA. 2026. Single-camera, calibration-free gaze estimation using corneal reflections. bioRxiv 10.64898/2026.06.08.731021 (**not peer reviewed**). **Summarizer**.
- O13. Hughes A. 1979. A schematic eye for the rat. *Vision Res* 19:569-588; Campbell MC, Hughes A. 1981; Campbell MC 1984 (all rat; through the rat page and Bawa's Table 1): **citation only**. "Jagger" (a lead from the brief): not identified.
- Computations: the ray traces (2D, exact, spherical surfaces, Snell's law) and the paraxial matrices of this section were run in Python as scratch scripts, not kept in the repository; the method is in the text and the Le Grand check (6.43 mm against the DPI model's 6.5) is the test of it.

## The orbit's orientation (for orbit_deg)

*Added 2026-11-24 (the PI: "another parameter of the head across species has to be the orientation of the orbit"; the task: the measured value, with
sources, in place of the stand-in "alpha minus 5°"). The orbit is the bony socket the lids and the skin around the eye open on. **It is not the eye's
resting direction**, which is in the alpha rows above (the optic axis 64° lateral and 22° above, Oommen and Stahl 2008): the two are kept apart here.
Angles below are from straight ahead, lateral positive; the human's are the same source's.*

**In short.** The skull measure is **orbital convergence**: the dihedral angle between the orbital margin plane (a plane through three landmarks of
the rim) and the midsagittal plane, so **90° means the plane faces straight ahead** and a smaller angle faces more to the side. Mouse **38.3°**
(the comparative literature, Heesy 2004, **read only in secondary tables**) and **38.85°** (one museum skull measured in a second study, Kopania and
Clark 2025: an independent value 0.55° from the first); the human **79.3°** (Heesy 2004). The margin plane's normal is **51.7° lateral** in the mouse
(51.2° from the second study) and 10.7° lateral in the human (symmetric skull), so the mouse's is **41.0° more lateral than the human's** (40.5°).
**Proposed `orbit_deg`: h = 41.0 under (b) (the human = 0, 0), 51.7 under (a); v = 0, a stand-in: no orbit's vertical angle was found for the mouse.**
Reliability **C** for h (secondary table, n and SD not seen, one skull in the check), **D** for v. Against the current stand-in (h 59°, v 0): (a) is 7.3° less,
(b) 18.0° less.

### The numbers

| Quantity | Value | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|
| **Orbital convergence, *Mus musculus*** (the literature value) | **38.3°** | not seen (a per-species mean; n and SD are not in what was read) | the angle between the plane through the orbital margin (orbitale superius, anterius, inferius) and the midsagittal plane; 3D landmarks from a MicroScribe stylus on skulls (this is how Kopania and Clark describe the studies they compare with: Heesy 2004, 2005, Casares-Hidalgo 2019) | Ng et al. 2010, Table 1 (a pigeon paper's table of mammals; its footnote: the references "were mainly derived from the study by Heesy (2004)"). The same number is the literature axis of Kopania and Clark 2025, Fig. S2 (the mouse's point, read off the plot, ±0.3°) | a secondary table through a page summarizer; the figure viewed. **Heesy 2004 itself not read** (Wiley and ResearchGate return HTTP 403 to automated reads) | C |
| same, **a skull measured in the second study** | **38.85°** | **1 skull** (Carnegie Museum CM:M:19265; one accession per species in Table S1; whether one or both orbits, and the age, sex and strain, are not stated) | a custom dihedral goniometer: three pins touch the rim (orbitale superius, anterius and **posterius**, where Heesy's method uses the inferius) against the sagittal plane (prosthion, inion, basion), digital protractor | Kopania and Clark 2025, Supplementary Table S1 (the *Mus musculus* row) and Methods | the supplement read directly (xlsx), the Methods in full text | C (n = 1, no spread) |
| **The human, the same source as the literature row** | **79.3°** | not seen | as the literature row (orbitale superius, anterius, inferius; MicroScribe) | Heesy 2004, as the "sources" cell of the *Homo sapiens* row of Kopania and Clark's Table S1, and Ng et al. Table 1 | the supplement read directly; Ng's table secondary | C |
| the mouse's orbit as a direction, **as another paper states it** | "mice have pupils that are directed outward at 51.7°"; "a divergence angle of 103.4°" (interocular distance 1 cm, binocular overlap 40°); both attributed to Heesy 2004 | | | Samonds et al. 2019, Introduction and Fig. 1 legend | a PMC page through a page summarizer; the sentences quoted by it, not re-read line by line | C |
| the definition, as used | "the angle between the plane of the orbit and the sagittal plane"; "an angle of 90° indicating that the orbits face directly forward" (Kopania and Clark); "following Hessy (2004), the orbit convergence angle was defined as the dihedral angle formed by the intersection of the ocular orbit plane and the sagittal plane" (Vega-Zuniga et al. 2013, Methods; skulls held in the rat stereotaxic position); the same words in a 2025 preprint (Deichler et al.) | | | | the first two full text; the preprint through a summarizer; Heesy's own text not read | |
| **Orbital frontation** (to the inion-nasion line) **and verticality** (to the palatal plane) | **[open]**. Heesy's 2008 dataset (296 taxa; read as the copy a reanalysis keeps in a GitHub repository, through a summarizer) has 22 rodents, **all squirrel-like (Sciuridae, Anomaluridae): no *Mus*, no *Rattus*, no *Homo*.** Kopania and Clark measured convergence only | | | | | |
| for contrast, **the eye's own direction** | the optic axis 64° lateral, 22° above the earth horizontal (rows above) | 10 mice | head-fixed video oculography | Oommen and Stahl 2008 | full text (second reader: abstract only) | B |
| the palpebral fissure's direction (the lids' own) | **[open]**: no source found | | | | | |

### The arithmetic

**What is measured.** `c`, the dihedral angle between the margin plane and the midsagittal plane. A plane facing straight ahead is perpendicular to the
midsagittal plane (`c` = 90°); one facing straight to the side is parallel to it (`c` = 0°). The plane's normal therefore makes **90° − `c`** with the
midsagittal plane. For a symmetric skull the other orbit is its mirror, and the two normals diverge by 2 (90° − `c`) = 180° − 2 `c`. Check: Samonds's 103.4° is
2 x 51.7° and 51.7° is 90° − 38.3°, so the number in that paper is Heesy's 38.3° read the same way, and the reading (90° = straight ahead) is the one in use. The
human: 79.3° gives a normal 10.7° lateral, the two diverging by 21.4°. (The human's orbit *axis*, from the apex to the middle of the rim, is a different line,
said in the brief to be about 23° lateral; not checked here and not mixed with this one.)

**Horizontal.**

| | Literature (38.3°) | Second study's skull (38.85°) |
|---|---|---|
| (a) the margin plane's normal, 90° − `c` | **51.7°** | **51.15°** |
| the human's, 90° − 79.3° | 10.7° | 10.7° |
| (b) mouse minus human = 79.3° − `c` | **41.0°** | **40.45°** (a goniometer mouse against Heesy's human: the third landmark differs) |

The two methods agree where both were applied: Kopania and Clark measured nine species that also had literature values and report their measurements consistent
(Fig. S2, r² = 0.88); the mouse is +0.55° and the rat −1.3° from the literature value in that plot. The difference between mouse and human, 41°, is large against
that.

**Vertical: a measure that is missing, and that changes the horizontal.** The convergence is an angle to the *midsagittal plane*; if the margin plane's normal
also points up by `v`, then cos `c` = cos `v` sin `h`, where `h` is the normal's azimuth (the angle of its projection on the horizontal plane), the quantity a
renderer that turns by `h` and then by `v` needs. So `h` = asin(cos `c` / cos `v`):

| `v` (the normal's elevation) | 0° | 10° | 20° | 22° | 28° |
|---|---|---|---|---|---|
| `h` for `c` = 38.3° | 51.7° | 52.8° | 56.6° | 57.8° | 62.7° |
| `h` for `c` = 79.3° (the human) | 10.7° | 10.9° | 11.4° | 11.5° | 12.1° |

**Nobody measured the mouse orbit's `v`.** If it rose as the eye's axis does (22° above the horizon, the eye's number, not the orbit's), `h` would be 57.8°,
about 1° from the stand-in's 59°; that is the arithmetic of an unmeasured angle and a coincidence of two stand-ins, not a finding, and it is not used. What it
shows is that **(a) 51.7° is a floor for the azimuth** (it is exact only for a normal in the horizontal plane) and that the human's number hardly moves with `v`
(under 2° up to 28°), so the subtraction in (b) is not changed by the human's unknown `v`, but the mouse's part of it is, by up to about 11°. The skull references
of the vertical (the inion-nasion line, the palatal plane) are not the animal's habitual head posture: the mouse walks with the lambda-bregma axis 29.3 ± 4.6°
nose-down (Oommen and Stahl), so a skull-referenced `v` must be turned by a posture before it is "up positive from the head's horizontal". Which head plane the
renderer's `v` means is [open].

### Proposed `orbit_deg`

| | h (lateral +) | v (up +) | from the stand-in (h 59°, v 0) |
|---|---|---|---|
| **(a)** the bony margin plane's normal (the lids face along the bone) | **51.7** (second skull 51.2) | **0**, a stand-in ([open]) | h −7.3° (−7.8°) |
| **(b)** that minus the human's 10.7° from the same source (the human = 0, 0) | **41.0** (second skull 40.5) | **0**, a stand-in ([open]) | h −18.0° (−18.5°) |

```json
"orbit_deg": {"h": 41.0, "v": 0.0}
```

(b) is the proposal the brief names; (a) would be `{"h": 51.7, "v": 0.0}`. **What (b) assumes:** the lids face along the margin plane's normal offset by the
human's offset, that is, the human's lids open straight ahead (0, 0 by construction) while its margin plane's normal is 10.7° lateral, and the mouse's lids are
taken to sit 10.7° medial of its margin plane's normal. That is a named assumption, untested: no study of the direction of any species' palpebral fissure was
found, and the human's 10.7° is itself a convention (Le Grand's lids face ahead), carried over, so **the offset is a D**. **What (a) assumes:** the lids face along the
bone's normal. Against the eye: the optic axis (64°) is 12.3° (a) or 23.0° (b) more lateral than the lids' axis, where the stand-in (59°) would put it 5° off.
`v` = 0 is the current stand-in kept, **not a measurement**; the only sourced vertical numbers of this page (22° and 29.3°) are the eye's and the head's.

### [open], conflicts, what is not in the number

- **Heesy 2004 itself** was not read: the mouse's 38.3° and the human's 79.3° are in secondary tables (Ng; Kopania and Clark's Table S1 for the human), and the
  mouse's attribution to Heesy 2004 rests on Ng's "mainly derived" footnote and on Samonds's 51.7°. Its n, SD and the animals (wild, laboratory, strain) per species
  are not known.
- **Two values, not averaged:** 38.3° and 38.85° (0.55° apart) differ in method (stylus and inferius; goniometer and posterius) and in kind (a literature mean; one
  skull). The second study's skull has no age, sex or strain given, and none is shown to be C57BL/6; a related rodent's convergence changes with age (Octodon degus, CT:
  20.1 ± 2.7° at P5, n 5; 43.4 ± 2.3° in adults, n 7: a preprint through a summarizer), so an adult laboratory skull is needed.
- **The vertical** (frontation, verticality, or the normal's elevation) for the mouse orbit: not found; the nearest sourced numbers are the eye's (22°, 29.3°). Heesy's
  2008 dataset has no muroid.
- **The palpebral fissure's direction and the lids' offset from the bone**, in any species: not found. Whether the margin plane (three rim landmarks) is a good plane
  for a small rodent's open rim is not shown by any source read.
- **Left and right orbits:** whether the angle is one orbit's, or the mean of two, is not stated in the second study.
- The current stand-in (59°, alpha 64° minus Le Grand's 5°) and the proposal are the same order, but the stand-in ties the orbit to the eye and the proposal does not.

### Sources (orbit)

- **OR1** Kopania EEK, Clark NL. 2025. Mammalian retinal specializations for high acuity vision evolve in response to both foraging strategies and morphological constraints. *Evolution Letters* 9(2), qrae072. doi:10.1093/evlett/qrae072, PMID 40191409, PMC11968189 (a PDF copy at par.nsf.gov/servlets/purl/10576873). **Full text** (Methods); **Supplementary Table S1** (xlsx; the *Mus musculus*, *Rattus norvegicus* and *Homo sapiens* rows) **read directly**; Supplementary Fig. S2 **viewed as an image** (the literature axis read off the plot).
- **OR2** Ng BSW, Grabska-Barwinska A, Güntürkün O, Jancke D. 2010. Dominant vertical orientation processing without clustered maps: early visual brain dynamics imaged with voltage-sensitive dye in the pigeon visual Wulst. *J Neurosci* 30(19):6713-6725. doi:10.1523/JNEUROSCI.4078-09.2010, PMC6632579. **Table 1 read through a page summarizer** (a secondary table of mammals and birds: orbit convergence, binocular overlap; the summarizer reproduced the rows).
- **OR3** Samonds JM, Choi V, Priebe NJ. 2019. Mice discriminate stereoscopic surfaces without fixating in depth. *J Neurosci* 39(41):8024-8037. PMC6786824. **Read through a page summarizer** (the Introduction's sentence and the Fig. 1 legend, quoted).
- **OR4** Heesy CP. 2004. On the relationship between orbit orientation and binocular visual field overlap in mammals. *Anat Rec A* 281:1104-1110. doi:10.1002/ar.a.20116, PMID 15470671. **Abstract only** ("orbit convergence (i.e., facing in the same direction)"; "data on orbit convergence were collected for a representative sample of mammals"); the numbers are **citation only**, through OR1 to OR3.
- **OR5** Vega-Zuniga T, Medina FS, Fredes F, et al. 2013. Does nocturnality drive binocular vision? Octodontine rodents as a case study. *PLoS One* 8(12):e84199. PMC3877236. **Full text** (Methods: the definition, "following Hessy (2004)"; two skulls per species).
- **OR6** Heesy CP. 2008. Ecomorphology of orbit orientation and the adaptive significance of binocular vision in primates and other mammals. *Brain Behav Evol* 71:54-67. doi:10.1159/000108621. **Not read**; its data table read as the CSV copy of Griffin's reanalysis (github.com/rgriff23/Heesy_2008_reanalysis, data/HeesyData.csv; columns Convergence, Frontition, Verticality) **through a summarizer**: a secondary copy, 296 taxa; the definitions (convergence to the sagittal plane; frontation to the inion-nasion line; verticality to the palatal plane) are from Griffin's post; Pilatti and Astúa 2017 (didelphids; convergence as "the dihedral angle between the orbital and sagittal planes", verticality to the frontal plane; PMC5804188, full text) and Gaillard et al. 2023 (frontation to the inion-nasion axis, verticality to the palatal plane; *Commun Biol* 6:257, PMC10030895, full text) say the same, the two sources differing on which skull plane verticality is measured from (the frontal plane in the first, the palatal in the second and in Griffin's post).
- **OR7** Deichler A, et al. 2025 preprint (bioRxiv 10.64898/2025.12.19.695568; since in PNAS 2026, 10.1073/pnas.2537038123, not read). **Through a summarizer** (definition; degu values).
- OR1's Table S1 also lists, for other pages: macaque 73.9° and ferret 35.3° (Heesy 2004), cat 65.4° and marmoset 63.5° (Heesy 2005, the 2008 dataset's numbers), rabbit 29.4° (the study's own skull); Ng's table gives cat 66.3° and marmoset 55° instead: a conflict for those pages, not settled here.

## 9. Second reading (2026-11-24)

An independent reader re-opened the sources. **Confirmed:** Holmgren 2021 (64.3 ± 7.5 and 63.3 ± 9.9 from the optic axis, rotational
angles 126.2 ± 8.9 and −115.7 ± 6.1, mean ± SD, N 3 of 9 mice, 57 sequences, 13,641 frames, the head-frame azimuth and elevation); Park
(n 20 eyes of 17 mice: the SD is across eyes, the two eyes treated as independent); Henriksson Table 1; Tang; Meyer 2020; the Isaacson
legend (n 18). **Oommen and Stahl 2008:** the full text was behind a CAPTCHA and not bypassed; the abstract confirms 29°, 64° and 22°;
second-hand quotes give 10 C57BL/6 aged 5 to 10 months; the paper states no sign convention (so the −22° is the page's reading); the
62° (Walls) and the 18.7° are confirmed. **Unconfirmed:** the h and v split of Holmgren's focus (the paper gives only r and an angle with
no stated zero); the 12.12 mm median (in a figure). **Corrected:** Sterratt's 52° field is for its revised 66° and 25° axis. **Could not
read:** Chou 2011 and Tkatchenko 2010 (the page's "full text" is unconfirmed; a secondary table, Pardue 2013, matches Chou's 3089 ± 45,
1771 ± 23, 586 ± 31 and Tkatchenko's P32 3100).

## Reconciliation with the human page (2026-11-24, later)

The core's `docs/eye-population.md` and its `EyePopulation` (`eye_population.hpp`) moved the entry to the eye's rest center
`B` (12.5 mm behind the apex for the human, 1.06 `R`), `R` 11.8, the vertical-to-horizontal ratio 0.82 ± 0.10 (README, *Reconciled with the human
page*). **This section supersedes the entry above for the fields that depend on them** (`pupil_distance`, `cornea_offset`,
`vertical_to_horizontal_ratio`, the stand-in widths); the measured millimetres and the derivation's measured parts stand. What is below loads
with `EyePopulation::from_json` (every field a number), `D` = 1.06 `R` **[assumed: no species' center is measured]**.

```json
{
  "name": "mouse",
  "description": "An adult C57BL/6J mouse eye (docs/eye-populations/mouse.md). Measured: the globe, the cornea, the entrance pupil, the limbus, alpha as the optic axis's angle from head-forward at rest (64 deg temporal, 22 deg above), the eyes' distance. Stand-ins: B's depth, the vertical-to-horizontal ratio, the widths. A scaled Le Grand eye is not a mouse eye inside.",
  "radius": {"mean_mm": 1.618, "sd_rel": 0.024},
  "pupil_distance": {"mean": 0.797, "sd": 0.11},
  "cornea_offset": {"mean": 0.114, "sd": 0.1},
  "cornea_radius": {"mean": 0.946, "sd": 0.038},
  "iris_radius": {"mean": 0.804, "sd": 0.0},
  "alpha_deg": {"h": 64.0, "v": -22.0, "sd": 10.0},
  "kappa_deg": {"h": 64.0, "v": -22.0, "sd": 10.0},
  "vertical_to_horizontal_ratio": {"mean": 0.82, "sd": 0.1},
  "eye_distance": {"mean": 5.62, "sd": 0.31}
}
```

Measured here: `radius` (B, to the RPE: to the vitreo-retinal surface `R` would be 1.51 mm), `cornea_radius` (B; the studies disagree, 1.41 to 1.57 mm), the `e` inside `pupil_distance` (C), `iris_radius` (C: one fixed-eye caliper study, 3 to 4 mice), `alpha_deg` h and v (B, convention X, 10 mice; the sd is Y's, 3 mice, not X's own), `eye_distance` (C, derived from a measured apex-to-apex distance). **Stand-ins (D):** `B`'s depth (1.06 `R` = 1.72 mm behind the apex; mouse eye trackers assume the center 0.2 mm behind the cornea's center of curvature, which is 1.73 mm behind the apex), the two widths, `vertical_to_horizontal_ratio`. `kappa_deg` (the pupil's axis against the line of sight) is not measured: its stand-in is `alpha_deg`'s numbers, the pupil on the axis.

## Pupil size: minimum and maximum

*Added 2026-11-24 (the PI's request: the pupil's limits as a parameter of the population; for a realistic synthetic eye and for the
pupil finder's limits).* Adults here are 8 weeks and older, as above; the strain is C57BL/6 unless a row says otherwise. `R` = 1.618 mm
(to the RPE, above).

**In short.**

- **Maximum, the dark, undrugged:** **1.82 mm** (diameter), 1.128 `R`, grade **B**: one lab's full text (awake, 27 measurements in 2- and
  4-month-old mice), with a second study (anesthetized, an abstract) at 1.71 mm and a third (an abstract) at 2.3 mm, so the width is
  large: ± 0.25 `R` (22 %).
- **Minimum, saturating light:** **0.36 mm** (the area-equivalent diameter of 0.10 mm²), 0.221 `R`, grade **C**: one study of anesthetized
  mice, **read from its abstract only** (the full text was blocked), its light level and n not in the abstract.
- **Pharmacological maximum** (a mydriatic; **not** in the entry): 2.26 mm (1 % cyclopentolate, 4- to 6-week-old mice, n 17) to 3.0 mm
  (1 % tropicamide, one abstract); a figure of "2 mm" under phenylephrine and tropicamide is a stated value, not a measurement.
- **Shape:** every source treats the pupil as a circle (or the ellipse a circle makes off-axis). **No source gave a width and a height; no
  slit, no measured horizontal-to-vertical oval.** The brief's "oval at some sizes" is not supported by anything I read: **[open]**.
- **Where eye trackers work** (head-fixed, dim infrared): a resting pupil of **0.6 mm** (± 0.17 across 22 mice), the quoted range
  0.4 to 1.6 mm, well **below** the dark maximum: trackers hold the pupil small with a miotic or a little light.
- **Stand-ins:** none; nothing here is a number carried over from another species. **[open]:** the axes, the saturating light's
  luminance, a steady-state minimum in the awake mouse, the resting fluctuation (hippus), the full text of the minimum's study.

### What was measured, and what it means here

- **A video pupil is the entrance pupil**: the pupil's image through the cornea, which is what the pupil finder sees and what the
  entry's `pupil_distance` places. By this page's own numbers (`a` 0.5185 mm, `Rc` 1.529 mm, aqueous 1.336) the image is 0.424 mm behind
  the apex and **1.093 times** the real pupil (m = 1.336 × 0.4243 / 0.5185). The measurements below are video diameters or areas, so
  they are entrance-pupil sizes and **no correction is applied**; the real pupil is 1/1.093 of them (1.67 mm and 0.33 mm for the two
  entry means). Huang 2017's number (below) may be a different object (see its row).
- **Area-equivalent diameter** `d = 2 sqrt(A / pi)`, the diameter of the circle of the same area, as the renderer draws a circle.
  Pennesi 1998 gives areas (so `d` is computed, below); Kircher 2019 and the head-fixed papers give one diameter each
  (taken as the area-equivalent diameter, which cannot be checked: no axes are given); the rest give one diameter.
- **SEM to SD** (README): the page converts, `SD = SEM x sqrt(n)`, and says so in the row. The 2- and 4-month groups of Kircher
  are the same mice measured again, so their pooled n of 27 counts measurements, not animals.

### The numbers

mm unless said. SD is the animals' SD; "(SEM)" where the paper gives a standard error, converted as said. "n" is mice (measurements) as stated.

| Parameter | Mean ± SD | n | Method and light | Source | Read | Rel. |
|---|---|---|---|---|---|---|
| **Maximum: dark-adapted, awake, 2 months** | **1.74** ± 0.31 (SEM 0.08) | 15 | C57BL/6 (males and females together; 15 males, 12 females in all the ages); overnight dark adaptation, tested under mesopic (< 5 lux) red light; **awake, restrained by hand**; Neuroptics A2000 infrared pupillometer, 31 Hz, diameter; the baseline is the mean of the 500 ms before a stimulus | Kircher et al. 2019, Table 3 | full text | B |
| same, 4 months | **1.93** ± 0.17 (SEM 0.05) | 12 | same mice, same method | Kircher 2019, Table 3 | full text | B |
| same, **1 month (not adult)** | 1.11 (SEM 0.07; SD 0.28) | 16 | same | Kircher 2019, Table 3 | full text | not used: growth |
| **pooled 2 and 4 months** (derived) | **1.824**; within-age SD 0.259 (pooled); between the two ages 0.094 | 27 measurements (15 + 12, the same mice) | n-weighted mean of the two rows; arithmetic below | | | B |
| Maximum, dark-adapted, **anesthetized** | area **2.29 ± 0.35 mm²** = **d 1.708** (SD of d about 0.13, by the delta method) | not in the abstract; the ± is not said to be SD or SEM | C57BL/6, **7 to 8 weeks**, in a ganzfeld in darkness; infrared video, area by digital image analysis; the anesthetic is not named in the abstract | Pennesi, Lyubarsky, Pugh 1998 | **abstract only** | C |
| Maximum, dark-adapted, 24 weeks | **2.3** (SD 0.14), female C57BL/6; the range over strains and sexes runs to 2.9 (SD 0.05), male 129SvJ; male C57BL/6 **not in the abstract** | 60 mice in all (30 males; three strains: C57BL/6, 129SvJ, F1): about 10 a cell if balanced, **not stated** | infrared video after 30 min in a ganzfeld; anesthesia not in the abstract; the abstract says all the mice examined were sexually dimorphic | Manno 2009, *Optom Vis Sci* | **abstract only** | C |
| Maximum, "maximally dilated and adynamic in complete darkness" | no number (the paper reports pixels only: 241.8 ± 15.4 px, no scale) | 6 (5 male, 1 female), C57BL/6J, 63-79 days old at surgery | head-fixed awake; infrared at 740 nm; the authors used 3.48 lux because the pupil was maximally dilated and did not move in complete darkness | Lee and Margolis 2016 | full text | (noted, qualitative) |
| Dark, awake, head-fixed | "remains dilated most of the time" (an infrared back-illuminated view in darkness; no awake mm; sleep: REM mostly constricted, NREM oscillating) | 16 sessions (the paper's count for the sleep-state distributions; the mice per state not read) | pupil converted to mm by a 1 mm graph paper, but shown as fractions of the session's maximum | Yüzgeç et al. 2018 | full text | (noted) |
| **Minimum: saturating light, anesthetized** | area **0.10 ± 0.05 mm²** = **d 0.357** (0.25 to 0.44 for 0.05 and 0.15 mm²) | not in the abstract | same animals and method as the maximum; light "at saturating intensity" in a ganzfeld (the paper used 510 nm and white light: which one gave the minimum is not in the abstract); **the luminance is not in the abstract**; half the dark area at 10⁻⁵ and 20 % at about 10⁻³ scotopic cd/m² | Pennesi 1998 | **abstract only** | C |
| Minimum, ratio in awake mice | the wild type reached **relative area <= 0.10** of its dark-adapted area (my reading of the Methods: the sigmoid's floor "constrained to between 0 and 0.10", unconstrained for the genotypes that never reached it) | WT n 6 (the intensity-response curve n = 5) | C57BL/6 x 129 hybrids, 2-8 months, unanesthetized, restrained, daylight-spectrum bulb, tested up to at least 1000 lux; the sustained half-constriction at **7.9 lux**; the absolute dark-adapted area is in a supplementary figure (mm², **not readable here**) | Keenan et al. 2016, eLife | full text | C |
| Room-light pupil (not a minimum) | **1.18** ± 0.22 (SEM 0.06) at 2 months (1 month 0.70 ± 0.09) | 13 (19) | same mice and method, **200 ± 50 lux** white fluorescent room light, 30 min before | Kircher 2019, Table 5 | full text | C |
| Smallest after a 500 ms flash (not steady) | 0.81 (SEM 0.05; SD 0.19), the "high" blue flash, dark-adapted, 2 months; 0.89 (SEM 0.05), "high" red, in 200 lux | 15; 14 | the pupil's minimum diameter in the first 2 s after a flash; **a transient, not a steady state** | Kircher 2019, Tables 3 and 5 | full text | (noted) |
| **Tracker range: rest, head-fixed** | **0.6 ± 0.17** (SD across animals); whisking 0.89 ± 0.17; whisker stimulation 0.75 ± 0.18; NREM 0.35 ± 0.07; **REM 0.26 ± 0.03** | 22 (12 males), C57BL/6J, 3-8 months | head-fixed awake and asleep, pupil lit by 780 nm infrared only, a "faint glow" at the periphery; **diameter computed from the segmented area** (an area-equivalent diameter); **the pupil was "slightly elliptical in appearance" because of the camera's angle**; the authors did **not quantify the dark pupil** (the eyelid hides a dilated pupil); the mm scale is not described in the text read | Turner, Gheres, Drew 2023 (preprint v2) | full text of the bioRxiv v2 **through WebFetch's summarizer**; the J Neurosci version and its Table 1 not seen | C |
| same, quoted ranges | room light 50-100 lux: 0.5 to 1.5 (3 mice); awake head-fixed: 0.4 to 1.6 (as quoted by Meyer 2018) | | | | in the table "Eye distance, pupil, lids" above | C |
| **Pharmacological: cyclopentolate 1 %** | **2.26** ± 0.08 (SEM 0.02, n 17); before the drug 2.16 ± 0.08 (SEM 0.02); the authors' words: complete dilation "~2.2 to 2.4 mm" | 17 | C57BL/6, **4 to 6 weeks (not adult)**, awake, restrained by the neck; 3 drops 5 min apart, 45 min; refraction in a dimmed room (< 2 lux), the lighting for the OCT not stated; **how the diameter was read off is not stated** in the passages I found (an OCT section gives a chord of the pupil, which is a lower bound) | Huang et al. 2017, *Sci Rep* 7:9952, Table 1 | full text | C |
| Pharmacological: tropicamide 1 %, 10 µl | 2.5 (SD 0.16, female F1) to **3.0 (SD 0.13, male C57BL/6)**, 30 min | as above | as above, 24 weeks | Manno 2009 | abstract only | C |
| Pharmacological: pilocarpine 5 % (a miotic) | **2.6 (SD 0.28, female C57BL/6) to 3.2** | as above | **larger than the dark-adapted pupil, which a miotic should not give: the abstract calls it "mydriasis"; unexplained** | Manno 2009 | abstract only | C, flagged |
| Pharmacological: phenylephrine 2.5 % + tropicamide 0.5 % | "a 2 mm pupil" (numerical aperture 0.49 "when the pupil is fully dilated") | 10, C57BL/6J, 2-5 months | anesthetized (ketamine / xylazine); 2 mm is the pupil **sampled** by the wavefront sensor (321 lenslets), **not a measured diameter** | Geng et al. 2011, Table 1 and Methods | full text | D (stated, not measured) |

### What the pupil looks like at each end

Round in every source; **no source gave a width and a height.** Evidence: Turner 2023 calls the head-fixed pupil "slightly elliptical in
appearance due to the angle of the camera and movement of the eye" (a projection effect, not the pupil's shape; it reports the
correlation of the major and minor axes, 0.96 ± 0.02 over 22 mice, not their ratio); Michaiel 2020 (the pupil is circular when the eye
points at the camera axis), Imai 2016 and Sakatani's thesis fit a circle (the page above); Keenan 2016 outlined the pupil with an oval tool (to measure
area, no axes reported); Reimer 2014 marks the pupil with circles. **Horizontal-to-vertical aspect ratio at the minimum and at the
maximum, and the oval's orientation: [open]**; the renderer's circle with the area-equivalent diameter is therefore not corrected for
an oval of unknown size (if the real pupil is, say, 10 % wider than high, its area-equivalent diameter is 5 % off the width; nothing here
measures it). Pennesi's numbers are areas, so for them the equivalent diameter is exact whatever the shape.

### Derivation to the entry's two fields

**`pupil_max`.** The physiological maximum is the dark-adapted pupil. The adult studies with a known n are Kircher's two groups (n 15 and
12): `m` = (15 x 1.74 + 12 x 1.93) / 27 = **1.824 mm**; the pooled within-age SD = sqrt((14 x 0.310² + 11 x 0.173²) / 25) = **0.259 mm**
(from the SEMs: 0.310 = 0.08 x sqrt 15, 0.173 = 0.05 x sqrt 12). Between studies, the three values for the dark-adapted pupil are
1.824 (Kircher, awake), 1.708 (Pennesi, anesthetized, an abstract) and 2.3 (Manno, female only, an abstract); their SD is **0.314 mm**
(mean 1.944). **Left out of the mean:** Pennesi (n not in the abstract) and Manno (n a cell not stated, one sex, and a mm scale larger than
the others: see the conflicts); with a guessed n of 10 each they would move the mean to 1.90 mm, 4 % up. Width: sqrt(0.259² + 0.314²) =
**0.407 mm** (22.3 % of 1.824; the animals' SD alone is 14.2 %). Divided by `R` = 1.618: mean = 1.824 / 1.618 = **1.128**; the relative SD
of `R` (0.024, above) in quadrature: sqrt(0.2229² + 0.024²) = 0.2242; **sd = 1.128 x 0.2242 = 0.253**. (With the animals' SD alone,
sd = 0.162.)

**`pupil_min`.** One measurement of a steady minimum: Pennesi's saturating-light area **0.10 mm²**, `d` = 2 sqrt(0.10 / pi) =
**0.357 mm**. The ± of 0.05 mm² is half the mean; if it is an SD, the diameter's relative SD is half of that, **0.25** (delta method: the
range 0.25 to 0.44 mm for areas of 0.05 to 0.15 mm²); if it were an SEM, with any n >= 5 the SD of the area would exceed its mean, which
no pupil does, so I read it as an SD, **unverified**. Divided by `R`: 0.357 / 1.618 = **0.2205**; with `R`'s 0.024: sqrt(0.25² + 0.024²) =
0.2512; **sd = 0.2205 x 0.2512 = 0.055**. Cross-checks, which are not in the mean: the area ratio min/max in Pennesi's own mice is
0.0437 (diameters 0.209; the authors' own conclusion is a factor exceeding 20 in retinal illumination), and Keenan's awake wild type reached a relative
area at or under 0.10: applied to 1.824 mm that is **<= 0.58 mm**, consistent with 0.357 mm; the head-fixed REM pupil, 0.26 ± 0.03 mm, is
the same order. **What the minimum is not:** the 1.18 mm of a 200 lux room, the 0.8 to 0.9 mm after a 500 ms flash.

**The lines of the entry** (diameters over `R`, as the other fractions):

```json
"pupil_min": {"mean": 0.221, "sd": 0.055},
"pupil_max": {"mean": 1.128, "sd": 0.253}
```

In mm: 0.357 (0.27 to 0.45 within one sd) and 1.824 (1.42 to 2.23). The fractions follow `R`: if the core's owner takes `L` to the
vitreo-retinal surface (`R` = 1.51 mm, above), they become 0.236 and 1.208; the mm do not change. **Grades:** `pupil_max` **B** (one
lab's full text, n >= 10, adult, awake; a second study within its spread, a third 26 % above it; restraint may dilate the pupil);
`pupil_min` **C** (one study, an abstract, anesthetized, the light and n not seen).

For the pupil finder (arithmetic on the table, **not** part of the entry, for the core's session to choose): physiological sizes run
from about 0.25 mm (the minimum's low end) to 2.3 mm (the largest dark-adapted mean, Manno's); a drug-dilated pupil to 3.0 mm; a
pupil in a dim head-fixed rig is 0.4 to 1.6 mm. The finder's pixels follow the camera's mm scale.

### The range where trackers work, and the pupil's fluctuation

- **Dim infrared, head-fixed:** the pupil is 0.6 mm at rest (Turner: SD 0.17 across 22 mice, 28 % of the mean), 0.89 mm while whisking,
  0.4 to 1.6 mm over a session as quoted (Meyer 2018, from McGinley 2015: I could not read the original). The pupil is **smaller**
  than the dark maximum because the mouse is awake, on a ball, with a little light; in complete darkness it dilates until the eyelid
  hides it (Turner, Lee and Margolis) or the tracker fails (the page above: Meyer 2018, Payne and Raymond 2017, who use pilocarpine or
  physostigmine). In `R`: 0.37 at rest, 0.55 whisking, 0.25 to 0.99 over the quoted range of 0.4 to 1.6 mm.
- **Fluctuation at rest (hippus), as a fraction:** **[open]; no figure found.** Reimer 2014 (the full text, from a CDC mirror of the
  manuscript) describes "small spontaneous fluctuations in pupil diameter on a timescale of one to two seconds" in quiet wakefulness,
  in units that are not mm and with no size; Yüzgeç 2018 finds infra-slow oscillations (about 0.01 to 0.02 Hz) in NREM sleep, a state
  effect. What is measured is the **state-driven range within wake**: 0.6 to 0.89 mm from rest to whisking (+ 48 %), and the sleep range
  0.26 to 0.35 mm (Turner); that is not hippus and is not claimed to be.
- **Growth:** the dark-adapted pupil grows with age in the first months: 1.11 mm (1 month), 1.74 (2), 1.93 (4) in Kircher 2019 (+ 55 % and
  + 74 % over the 1-month pupil), faster than the eye (the axial length grows 7 % from 2-3 to 6-7 months, Chou 2011, above); Kircher advises
  normative values from 2 months. Whether it changes after 4 months is [open] (Turner's mice, 3 to 8 months, are not split by age).

### The pupil in relation to the eye

From the entry's own numbers (`L` 3.235 mm, the limbus `W` 2.6 mm): the dark-adapted pupil 1.824 mm is **0.56 of the axial length**, **0.70 of
the limbus's diameter** (the pupil's radius 0.91 mm against the iris's 1.30 mm, 0.564 `R` against 0.804 `R`); the minimum 0.357 mm
is 0.11 of `L` and **0.14** of the limbus. **A source that reports it directly: none** (no paper gave the pupil against the iris,
the cornea, or the axial length).

### Conflicts and [open]

1. **The dark-adapted pupil is not settled:** 1.71 (anesthetized), 1.82 (awake, restrained), 2.16 to 2.3 (a young group; a 24-week
   female group), and 0.6 at rest in a head-fixed rig. The entry's width carries it. Plausible causes, **none shown**: the anesthetic (Lall
   et al. 2010, discussing Pennesi's anesthetized mice, say anesthesia drives partial miosis; which agent and how much is not established
   here), restraint (a sympathetic dilation: Kircher's group notes handling stress cannot be excluded), a different mm scale, sex, age.
2. **Manno's mm scale against the limbus:** a tropicamide pupil of 3.0 mm is wider than the page's limbus (`W` 2.6 mm, fixed eyes, three
   to four mice; an unreferenced 3.1 mm is in the table above). A pupil cannot be wider than the cornea, so either Manno's sizes are too
   large (they are also larger than every other study's, and its miotic gave a larger pupil than the dark) or `W` is too small (fixed eyes
   shrink). Unresolved; Manno is left out of the entry's mean for the first reason and for its missing n.
3. **Holmgren 2021's pupil radius of 594 µm** is described as "the mean of constricted and dilated mouse pupil sizes from Pennesi et
   al., 1998". From the abstract's areas, the mean of the two area-equivalent radii is 0.516 mm (the mean of the two diameters 1.03): it
   **does not reproduce** (the page above has "diameter 1.19" for it). The full text of Pennesi may give diameters; not used.
4. **[open], needs the sources:** the full text of Pennesi 1998 (n, SD or SEM, the anesthetic, the saturating light's luminance,
   the pupil's shape; the IOVS pdf returned 403); Manno 2009's table (male C57BL/6, n a cell, the anesthesia); Keenan 2016's supplement
   figure (the awake dark-adapted area in mm²); Turner's mm calibration and its Table 1; the original McGinley, David and McCormick
   2015 (*Neuron* 87:179), source of the 0.4 to 1.6 mm; any paper with a pupil's width and height. The "Ma" lead of the brief (a mouse
   infrared pupillometry paper) I could not identify.

### Sources (pupil)

How each was read: **full text**, **abstract only**, **citation only**.

1. Pennesi ME, Lyubarsky AL, Pugh EN Jr. 1998. Extreme responsiveness of the pupil of the dark-adapted mouse to steady retinal illumination. *Invest Ophthalmol Vis Sci* 39:2148-2156. PMID 9761294. **Abstract only** (the Europe PMC abstract; the journal's pdf gave 403). The page's earlier citation-only entry is now read to this extent.
2. Kircher N, Crippa SV, Martin C, Kawasaki A, Kostic C. 2019. Maturation of the pupil light reflex occurs until adulthood in mice. *Front Neurol* 10:56. PMID 30778330, PMC6369172, DOI 10.3389/fneur.2019.00056. **Full text** (Tables 3 to 5). Kostic C et al. 2016, *Invest Ophthalmol Vis Sci* (PMC4868103), same lab and method, **full text**: relative values only, no new absolute numbers.
3. Manno FAM. 2009. Pupillometry in mice: sex and strain-dependent phenotypes of pupillary functioning. *Optom Vis Sci* 2009, pp. 895-899. PMID 19525885, DOI 10.1097/OPX.0b013e3181adfde9. **Abstract only** (full text 403).
4. Huang F, Huang S, Xie R, et al. 2017. The effect of topical administration of cyclopentolate on ocular biometry: an analysis for mouse and human models. *Sci Rep* 7:9952. DOI 10.1038/s41598-017-09924-5. **Full text**.
5. Keenan WT, Rupp AC, Ross RA, et al. 2016. A visual circuit uses complementary mechanisms to support transient and sustained pupil constriction. *eLife* 5:e15392. PMC5079752. **Full text**; the supplementary figures (dark-adapted areas in mm²) not readable.
6. Turner KL, Gheres KW, Drew PJ. 2023. Relating pupil diameter and blinking to cortical activity and hemodynamics across arousal states. *J Neurosci* 43:949. PMID 36517240; preprint bioRxiv 10.1101/2022.06.15.496309 v2. **Full text of the preprint, read through a summarizing fetch** (its quotes of the numbers; the J Neurosci Table 1 and the mm calibration not seen).
7. Lee CR, Margolis DJ. 2016. Pupil dynamics reflect behavioral choice and learning in a Go/NoGo tactile decision-making task in mice. *Front Behav Neurosci* 10:200. PMC5088187. **Full text**.
8. Yüzgeç Ö, Prsa M, Zimmermann R, Huber D. 2018. Pupil size coupling to cortical states protects the stability of deep sleep via parasympathetic modulation. *Curr Biol*. PMC5807087. **Full text** (page above has the infrared and tropicamide details).
9. Reimer J, Froudarakis E, Cadwell CR, Yatsenko D, Denfield GH, Tolias AS. 2014. Pupil fluctuations track fast switching of cortical states during quiet wakefulness. *Neuron*, PMC4323337. **Full text** (the author manuscript from a CDC mirror); no mm in the text. McGinley MJ et al. 2015, *Neuron* 87:1143, "Waking state" (review): **full text** of the author manuscript, no mm; McGinley, David, McCormick 2015, *Neuron* 87:179 (PMC4631312): **not read** (no full text through any route available here), so the "0.4 to 1.6 mm" stays a citation through Meyer 2018.
10. Lucas RJ, Hattar S, Takao M, Berson DM, Foster RG, Yau KW. 2003. Diminished pupillary light reflex at high irradiances in melanopsin-knockout mice. *Science* 299:245-247. PMID 12522249. **Abstract only**: the knockout's reflex is "incomplete" at high irradiance, no absolute size; a press report (not a source) says the knockout's smallest pupil was about three times the normal. Hattar S et al. 2003, *Nature* (PMID 12808468): **abstract only**, no size. Lall GS et al. 2010, *Neuron* (PMC2875410): **full text**: relative area; anesthesia-miosis remark only.
11. Geng Y et al. 2011, *Biomed Opt Express* 2:717 (PMC3072116), **full text**, as in the page above. Holmgren et al. 2021 (PMC8547958), **full text**: only the "594 µm" sentence used. Meyer 2018, Payne and Raymond 2017, Michaiel 2020, Imai 2016: as in the page above.
12. **Not found or not used:** a mouse pupil's horizontal and vertical diameters; Sterratt 2013 (retinal mapping, no pupil); the infrared photoretinoscopy paper that a web search said gave pupils of "about 1 mm" at 2 lux and "about 2 mm" under cycloplegia (Schmucker and Schaeffel 2004 or Schaeffel et al. 2004): I could not open it, so the figures stay **[recalled from a search summary, unverified]** and are in no mean.

**Since this section:** the file `populations/species.json` is the source and has the limbus from the *Iris radius and the limbus* section, the pupil range (*Pupil size*), and a `stand_ins` list; read it, not the JSON above.
