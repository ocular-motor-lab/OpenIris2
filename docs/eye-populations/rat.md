# Rat (*Rattus norvegicus*)

**Status:** 2026-11-24, draft, **thin**. The rat's optical numbers could be read from **one** secondary table
(a reproduction of Hughes's 1979 schematic eye), the primary papers with adult in-vivo biometry
(Lozano and Twa 2013, Hughes 1979, Chaudhuri et al. 1983) were not readable here (**abstract only** or
not at all), and there is no interocular distance, no angle alpha and no width of any fraction. Every
gap is marked **[open]**; nothing recalled from memory is in the entry. The time-box set for this page
was short (the PI: skip the rat if its data is hard to find), so what is below is "what was found with a
modest effort", not a finished review. Conventions, symbols, derivations and the reliability scale are
those of the [README](README.md).

> **Version 2 (2026-11-24, later).** In this page `R` means half the axial length `L/2` (2.99 mm), the pages' working scale, and every fraction below is over it. The entry in `populations/species.json` (added 2026-11-24, later, on named stand-ins) has, by the same rules, the globe's radius for its scale, **R = 3.07 mm** (the sclera's sphere about B through the limbus), `pupil_offset` −0.74 mm in place of the pupil's distance, and every fraction over that R: [README, Version 2](README.md#version-2-the-scale-is-the-globes-radius-2026-11-24-later). The JSON blocks on this page are earlier versions; the measured millimetres do not change.

Strains: Long-Evans (pigmented, hooded), Brown Norway (pigmented), Sprague-Dawley (albino), Wistar
(albino). The strain is given for every number; where it is unknown the page says so. Strains differ
in the eye (see "Strain" below), so the entry is **not** a population of "the rat".

## In short

- **Entry (mm, from Hughes's schematic eye as reproduced in one table, strain/age/n not read):**
  `L` 5.981, so `R` = **2.99 mm**; `Rc` = **2.965**; the pupil plane (the lens's front) `a` = 0.881, so the
  entrance pupil is `e` = 0.713 mm behind the apex; `W` = **5.1** (a review's table, no primary source
  read) so `iris_radius` = 2.55 mm. All **C** (a table from a secondary source, one source, no spread).
- **Not measured:** the center of rotation (`D`): stand-in **1.125 R = 3.36 mm**, the README's carried-over
  human fraction (**D**); one tracking paper *assumes* the rat's center of rotation is the cornea's center
  of curvature (`D` = `Rc` = 2.965) and measured the pupil's distance from it in **one** pigmented rat: 2.623 mm.
  `alpha` **[open]** (the rat has no fovea; its landmark is a **visual streak** in the dorso-central
  retina); the interocular distance **[open]**; all widths **[open]**.
- **Where the rat does not fit a scaled Le Grand eye** (numbers in "Known"): the cornea's radius is the
  globe's (`Rc/R` 0.99, the human's 0.65); the lens is 62 % of the axial length (the human's 17 %) and
  nearly spherical, with a core index of 1.5 (not a uniform 1.42); the vitreous is 0.23 `L` deep (the human's 0.68);
  the limbus is 59° from the corneal axis (the human's 49°); the eyes are lateral.


![The rat eye model drawn to scale from its entry](../images/eye-populations/rat.svg)

*The rat eye model to scale (`make_figures.py`, from `populations/species.json`; mostly stand-ins): the right eye from above and the two eyes in the head. Orange: stand-ins, the human's numbers carried over. The lids and the iris's root are the renderer's human ones, scaled by R / 12.33, not this species'.*

## The entry

*Superseded in part (2026-11-24, later): the fields that depend on the rest center `B` and the human's vertical-to-horizontal ratio are in the last section, **Reconciliation**; this entry is as first drafted, from the spec of that morning.*

Draft. Unfilled fields are the string `"[open]"`, not a number.

```json
{
  "name": "rat",
  "description": "Rattus norvegicus, a draft from Hughes's (1979) schematic eye as reproduced in one table (strain, age and n not read) and a review's corneal diameter. Not an adult-validated population: every width and alpha and the eyes' distance are open.",
  "radius":         {"mean_mm": 2.99, "sd_rel": "[open]"},
  "pupil_distance": {"mean": 0.887, "sd": "[open]"},
  "cornea_offset":  {"mean": 0.134, "sd": "[open]"},
  "cornea_radius":  {"mean": 0.991, "sd": "[open]"},
  "iris_radius":    {"mean": 0.853},
  "alpha_deg":      {"h": "[open]", "v": "[open]", "sd": "[open]"},
  "kappa_deg":      {"h": "[open]", "v": "[open]", "sd": "[open]"},
  "vertical_to_horizontal_ratio": {"mean": "[open]", "sd": "[open]"},
  "eye_distance":   {"mean": "[open]", "sd": "[open]"}
}
```

If a rendered rat must be drawn before these are filled, the stand-ins would be, each named as one:
`alpha` 0° and 0° (the rat has no fovea; with no landmark chosen, the line of sight is taken as the optic
axis: a convention, not a measurement), and `kappa` (the pupil's axis against the line of sight) takes alpha's numbers, the pupil on the axis; `vertical_to_horizontal_ratio` 1 (the rendered eyes have one center, 8.5.4);
`eye_distance`: **no stand-in from anything read here**: it needs one measurement (a skull or a head
photograph); the widths: the nearest measured spreads are in the table's rows of Wu et al. (juvenile, below).

## The numbers

mm unless said. SD is the animals' SD; "none" where the source gave no spread (the spread was not seen,
not zero). Reliability per the README: **C** includes a table from a secondary source and an abstract only.

| Parameter | Symbol | Mean ± SD (mm or deg) | n (animals / eyes) | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|---|
| Axial length, cornea's apex to the retina | `L` | **5.981** (SD none) | not seen | Hughes's schematic eye (the retina's surface at 5.981 from the anterior corneal surface); strain, age, sex, how measured not seen | Hughes 1979, as Table 1 ("HSRE") of Link et al. 2011 | table from a secondary source | C |
| Axial length to the outer limiting membrane | | 6.111 (SD none) | not seen | same table | same | same | C |
| Axial length, "average eye dimension", rat | `L` | 6.0 (none) | not stated | a review's comparative table; the rat column cites five sources (Vezina 2012; Thomasy et al. 2016; Sebbag and Mochel 2020; Hughes 1979; Lozano and Twa 2013), the number is not tied to one | Loiseau et al. 2023, Table 1 | full text, the table | C |
| Axial length, **juvenile** (5 weeks, **not adult**), Sprague-Dawley, living, Quantel A-B scan, right eye | | male 5.798 ± 0.122; female 5.324 ± 0.176 | 30 + 30 animals | A-B scan, topical anaesthesia | Wu et al. 2023, Table 1 | full text | B (young) |
| same, OD-1 A scan, right eye | | male 5.441 ± 0.073; female 5.173 ± 0.068 | 30 + 30 | A scan | same | full text | B (young) |
| same, vernier caliper on the enucleated eye (outer anterior-posterior diameter), right eye | | male 5.902 ± 0.160; female 5.481 ± 0.135 | 30 + 30 | caliper | same | full text | B (young) |
| Axial length, adult, Brown Norway, in vivo | `L` | **[open]**: numbers not seen | 19 eyes of 19 rats | immersion A-scan ultrasound + videokeratometry | Lozano and Twa 2013 | **abstract only** | (C at best) |
| Axial length, strain | | albino Sprague-Dawley rats "normally had a larger eye" than Long-Evans (strain effect on axial length at P50, F(1,24) = 8.31, P = 0.008); means in a figure only | df 1,24 at ~P50 (that analysis's n not stated; 90 MR images in the whole study, three ages, four groups) | MRI of the living, urethane-anaesthetised eye | Chui et al. 2012, section 3.5 | full text; the figure's numbers not read | B |
| Anterior cornea's radius of curvature | `Rc` | **2.965** (none) | not seen | Hughes's schematic eye | Hughes 1979 via Link et al. 2011, Table 1 | table from a secondary source | C |
| Corneal thickness, Hughes | | 0.260 (none) | not seen | same | same | same | C |
| Corneal thickness, **living** Wistar rats, central | | 0.15908 ± 0.01499 (written as 159.08 ± 14.99 µm) | 8 animals (male), both eyes each | optical low coherence reflectometer on a slit lamp | Schulz et al. 2003 | **abstract only** | C |
| Corneal thickness, a review's rat average | | 0.160 to 0.200 (a range) | not stated | the same table as above | Loiseau et al. 2023, Table 1 | full text, table | C |
| Corneal diameter, horizontal (the limbus, white to white) | `W` | **5.1** (none) | not stated | review's comparative table; its column is headed "µm" but the numbers are plainly mm (the human 11.8, the mouse 3.1) | Loiseau et al. 2023, Table 1 | full text, the table | C |
| Corneal diameter, vertical | | **[open]** | | | | | |
| Pupil plane's depth behind the apex (the front of the lens, where the iris lies) | `a` | **0.881** (none): 0.260 cornea + 0.621 aqueous | not seen | Hughes's schematic eye, the lens's anterior surface at 0.881 | Hughes 1979 via Link et al. 2011, Table 1 | table from a secondary source | C |
| Lens: thickness, 0.881 to 4.591 | | 3.710 (derived, none) | not seen | same | same | same | C |
| Lens, axial length, review | | 3.8 (none) | not stated | review's table (same five sources) | Loiseau et al. 2023 | full text, table | C |
| Lens's surface radii (front, back) | | 2.340 and 2.340 (signs per the table: front −2.340, back +2.340) | not seen | Hughes | Link et al. 2011, Table 1 | secondary table | C |
| Lens core (Hughes's core-lens model) | | surfaces at 1.778 and 3.695 (thickness 1.917), radius 0.958 | not seen | same | same | same | C |
| Vitreous depth: lens back (4.591) to the retina (5.981) | | 1.390 (derived) | not seen | same | same | same | C |
| Refractive indices (Hughes) | | cornea 1.38; aqueous 1.337; lens cortex 1.39, core 1.5; vitreous 1.337; retina 1.351 | not seen | Hughes | same | same | C |
| Center of rotation's distance behind the apex | `D` | **[open]**, none measured; stand-in 1.125 R = **3.364** (README's carried-over human fraction) | none | not measured | | | **D** |
| Same: the tracking paper's assumption | | center of rotation = center of the cornea's curvature, so `D` = `Rc` = 2.965; stated as an assumption "supported by" Hughes 1979 and Remtulla and Hallett 1985 (not read) | | assumption | Zoccolan et al. 2010 | full text | D |
| Pupil's distance from that center (`RP0`) | | **2.623** (SD not given; the paper: "averaging six measurements obtained from one animal") | **1 animal**, pigmented (Long-Evans; two such rats were tracked, one gave the calibrations); a **0.25-inch-radius ceramic-sphere test eye** (6.35 mm) gave 6.438 ± 0.060 mm over 10 calibrations, 0.09 mm (1.4 %) over its radius | the camera is rotated about the eye (corneal reflection marks the center of the cornea's curvature; the pupil's displacement gives the radius), head-fixed, infrared | Zoccolan et al. 2010 | full text | C (one animal) |
| Two centers or a different vertical and horizontal reach | `ρ` | **none found** | | | | | |
| Angle alpha (horizontal, vertical) | `α` | **[open]**; the rat has no fovea | | | | | |
| Interocular distance (eyeballs' centers) | `IED` | **[open]** | | | | | |
| Visible retinal landmark | | a **visual streak** (higher ganglion-cell and L/M-cone density) in the dorso-central retina "above the optic nerve along the naso-temporal axis"; no fovea, no macula | | whole-mount topography, Brn3a-labelled ganglion cells, albino Sprague-Dawley and pigmented PVG | Galindo-Romero et al. 2022 (a review; the primary work: Salinas-Navarro et al. 2009, Ortin-Martinez et al. 2010) | full text read through a page summarizer, the primary papers **citation only** | C |

## Derivation

`R` = `L` / 2 = 5.981 / 2 = **2.9905 mm** (Hughes's retina surface; to the outer limiting membrane it would
be 3.056 mm). `sd_rel` **[open]**: no spread of an adult's axial length was seen. The nearest measured
spread is the juvenile one of Wu et al.: within one sex 1.3 % to 3.3 % of the mean (living A-scan and A-B
scan, 30 animals), and 2.9 % to 5.1 % when the two sexes (whose eyes differ by 0.27 to 0.47 mm) are pooled,
computed here from Table 1 with the sex difference added in quadrature. These are 5-week-old animals,
**not** the adult's; they are not in the entry.

`Rc` = 2.965 mm = **0.991 R**.

`a` = 0.881 mm. The entrance pupil's depth, paraxial, one surface, n = 1.336:
`e = 1 / (n/a − (n−1)/Rc) = 1 / (1.336/0.881 − 0.336/2.965) = 1 / (1.5164 − 0.1133) = 0.713 mm`
(0.238 `R`; with Hughes's own aqueous index 1.337, 0.712).

`D` = 1.125 `R` = **3.364 mm**, [assumed], the README's rule where no center of rotation is measured (a
carried-over human number).

- `pupil_distance` = `D − e` = 3.364 − 0.713 = **2.652 mm** = **0.887 R**.
- `cornea_offset` = `D − Rc` = 3.364 − 2.965 = **0.399 mm** = **0.134 R**.
- `cornea_radius` = `Rc` = **0.991 R**.
- `iris_radius` = `W` / 2 = 5.1 / 2 = 2.55 mm = **0.853 R**.
- Sensitivity, not in the entry: Hughes's cornea is 0.260 mm thick, a living Wistar cornea 0.159 mm. With the
  lens in the same place and the cornea 0.101 mm thinner, `a` = 0.780 mm, `e` = 0.625 mm, and the pupil's
  distance 2.739 mm: 0.09 mm (0.03 R) from the entry's. Whether the lens's front stays put is not known.
- Not in the entry: the sclera's sphere the renderer would need to meet the limbus (centered on the center
  of rotation, the cornea's cap of radius 2.965 centered 0.399 mm in front of it, the limbus 2.55 mm from the
  axis) is 3.19 mm (1.07 R). It is worked out from the entry, not measured; the rat's equatorial diameter was
  not read.

**Two readings of the rotation center, shown, not merged.**

| Center of rotation | `D` (mm) | pupil's distance from it (mm) |
|---|---|---|
| the README's human fraction (the entry) | 3.364 | 2.652, derived (`D − e`) |
| the tracker's assumption, the cornea's center of curvature | 2.965 | 2.253 derived from Hughes (`Rc − e`); **2.623 measured** (one rat) |

If the center of rotation is the cornea's center, the tracker's pupil distance is 0.37 mm (0.12 R) *longer*
than Hughes's geometry gives, i.e. the pupil seen in vivo is 0.34 mm behind the apex where the paraxial
image of Hughes's pupil is 0.71 mm. The entry's 2.652 happens to be 0.03 mm from the tracker's 2.623; that
is **not** a confirmation: the two are about different centers, and the tracker's number is one
animal, with a center assumed. The pupil's distance in a scaled Le Grand eye (0.867 R × 2.99 = 2.59 mm)
is also within 0.03 mm of it.

Widths of the fractions: **[open]** (no part had a spread; one source of one eye).

## Known, noted only (out of scope for the first plugin)

**How the rat's eye differs from a scaled Le Grand eye.** Scale factor 5.981 / 24 = 0.2492 (the rat eye
is "about a quarter the size of the human eye", Link et al.). The renderer draws Le Grand's surfaces
(RENDERED-EYE-SPEC 2) scaled by this number, so:

| | Rat (Hughes, as read) | Le Grand × 0.2492 | The difference |
|---|---|---|---|
| Anterior cornea's radius | 2.965 | 1.944 | rat cornea is 1.5 times flatter, equal to the globe's radius (`Rc/R` 0.99; human 0.65) |
| Limbus's half-angle from the corneal axis (`W/2` over `Rc`) | 59° (2.55 / 2.965) | 49° | the rat's cornea covers a larger cap |
| Corneal thickness | 0.260 (Hughes); 0.159 living Wistar | 0.14 (0.55 × 0.2492) | the rat's is thicker than a scaled one; Hughes's is 0.10 mm thicker than the living measurement |
| Pupil plane `a` (to the lens's front) | 0.881 (0.147 `L`) | 0.897 (0.15 `L`) | **none**: the chamber is not shallower in proportion; the aqueous is 0.621 (0.104 `L`) against the scaled 0.760 (0.127 `L`) |
| Entrance pupil `e` | 0.713 | 0.760 | small |
| Lens thickness | 3.710 (0.62 `L`) | 0.997 (0.17 `L`) | **the rat's lens is 3.7 times thicker in proportion: it fills the globe**; with the "lens axial length" of 3.8 in the review |
| Lens surfaces | 2.340 and 2.340, nearly a sphere | 2.54 and 1.50 (10.2 and 6.0 scaled) | different shape, not a scaled lens |
| Lens's index | cortex 1.39, core 1.5 (a core-lens model; Hughes's abstract says a homogeneous lens "is not satisfactory" for a small eye) | uniform 1.42 | an index the renderer's uniform 1.42 cannot represent; its glints' P3 and P4 would differ |
| Cornea's, aqueous's and vitreous's indices | 1.38, 1.337, 1.337 | 1.3771, 1.3374, 1.336 | none to speak of |
| Vitreous depth | 1.390 (0.23 `L`) | 4.1 (0.68 `L`: 16.4 × 0.2492) | the rat's vitreous is a third of the human's proportion |
| Center of rotation, pupil distance | not measured; the tracker's 2.623 | 3.364; 2.59 | unknown how far the real center is from the cornea's center |

In short: a uniformly scaled Le Grand eye gets the **pupil's depth, the entrance pupil's depth, the
indices of the cornea, aqueous and vitreous** right to within a few hundredths of a millimetre, and gets the
**lens (3.7 times too thin), the cornea's radius (1.5 times too curved), the limbus (a 5.1 mm iris is 1.75
times the scaled 2.92 mm) and the vitreous** wrong. What the renderer's iris and the glints see (the cornea's
radius, the limbus, the pupil's depth) is therefore a rat's own geometry, not a scale of the human's.

**Strain.** Albino (Sprague-Dawley, Wistar) and pigmented (Long-Evans, Brown Norway) eyes differ: SD eyes
are larger and less powerful (Chui et al.: SD eyes "normally had a larger eye"; the SD media "less
powerful" than the Long-Evans'); by retinoscopy hooded rats appear 5 to 15 D more hyperopic than SD (as Chui
et al. report it). In infrared the pigmented rat's pupil is a **dark** circular spot, and the albino rat's
pupil is a **bright pupil**, from the unpigmented retina and light through the unpigmented iris (Zoccolan
et al., Figures 2A and 9A captions): the renderer's "dark pupil, unless a light is near the camera's
axis" holds for the pigmented strains only.

**Pupil shape.** Circular in the infrared images of pigmented rats (Zoccolan et al., Figure 2A caption);
the pupil's margin is "irregular" and "rough" enough to track the eye's torsion (Wallace et al.: torsion of 20
to 30° in freely moving rats). The slit axis: none (a round pupil). **Pupil diameter in light, dark or
infrared: [open]** (no text read gave a number in mm).

**Lid aperture** (palpebral fissure length, height): **[open]**.

**The eye in the head.** Lateral: "laterally facing eyes and a panoramic field of view extending in front,
above and behind the animal's head" (Wallace et al.). The optic axis's azimuth and elevation at rest:
**[open]**. In freely moving rats the eyes move widely and *disconjugately* (differences of the two pupils'
positions have a standard deviation of almost 20°, with the animal pitching and rolling its head, the eyes
countering by vestibular reflexes); in head-restrained rats the eyes are conjugate and move little, with
saccades of about 5° (Wallace et al.; Zoccolan et al., Figure 8). The binocular field's centre is
straight ahead of the animal, narrowing above and below, the overhead part about a quarter
binocular (Meister and Cox 2013, on Wallace et al.'s Figure 5f). The eyes' disconjugacy means a rendered
rat's two eyes are drawn independently, not as a pair at one vergence.

**No fovea.** "Rats have no fovea or pronounced retinal specializations" (Wallace et al., citing their
ref. 13); the landmark is the visual streak (table). The literature does not call it an area centralis in the
review read. The offset of the streak from the optic axis, in degrees: **[open]**, so no alpha.

## [open]

- **Adult biometry with spreads.** Lozano and Twa 2013 (Brown Norway, 19 eyes of 19 rats, in vivo
  A-scan and keratometry) is the paper to read: axial length, anterior chamber depth, lens thickness,
  vitreous depth, corneal curvature, with SDs. Only the abstract was read (PMC and the journal blocked the
  automated fetch; Europe PMC's full-text API returned errors). **The age "older than 8 months" for its
  animals comes from a search-engine summary of the full text, not read by me: unverified.**
- **Hughes 1979**: the number of eyes, the strain (Hughes's animals were not identified in anything read),
  the age or weight, whether the eyes were living or fixed, the spreads. Only the abstract (via a search
  summary) and Link et al.'s table were read.
- **Chaudhuri, Hallett and Parker 1983** (hooded rats, enucleated eyes): a search-engine summary of a
  table on a page that could not be fetched (radioprotection.org, HTTP 403) gave a Long-Evans anterior corneal
  radius of about 3.05 mm and a posterior one of about 2.96 mm, with a lens column that looked
  misaligned. **[unverified, not read: listed for someone to check; not in the table.]**
- **The age at which the adult plateau starts**: not found. Chui et al. call postnatal day 50 "an 'adult' eye" for
  refractive purposes, citing four sources not read; the juvenile data above are one age (5 weeks), so they
  give no growth curve, only that the sexes already differ by 0.27 to 0.47 mm. The entry therefore says
  nothing about age.
- **A corneal radius by keratometry in the living animal** (both meridians), the corneal diameter
  vertical, **the corneal diameter's source**.
- **The center of rotation**: no study found that measured it in the rat, nor a translation of the eye
  during turns, nor different vertical and horizontal reaches. The tracking paper's `RP0` (one animal)
  is the only number tied to rotation. A scleral coil study (Chelazzi et al. 1989, 1990, cited by
  Zoccolan et al.) exists: **citation only**, not read.
- **Angle alpha**: no source relating the visual streak or the retinal landmark to the optic axis.
- **Interocular distance** (eyeballs' centers) and the optic axes' angle in the head: not found; the
  Hughes 1979 paper's visual-field section and Hughes 1977 (the topography of vision) would hold them;
  neither was readable (Hughes 1977 not found).
- **Pupil diameter** and **palpebral fissure**.
- **Widths** of every fraction.
- Leads from the brief not found or wrong: *Block 1969*: not searched for. *Chaudhuri, Hallett and Parker 1983* is not about wide-angle ophthalmoscopy or the visual field;
  it is the optical-constants paper (title below). The pupil-tracking lead "Chelazzi/Zoccolan 2010" is
  Zoccolan, Graham and Cox 2010; Chelazzi et al. are the 1989 and 1990 scleral coil papers. "Hirase's"
  and "Chaplin lab" leads: not checked. Remtulla and Hallett 1985 is the **mouse** eye (C57BL/6J), with
  a comparison to the rat.

## Sources

How each was read: **full text** (read in full or searched in the text I held), **abstract only**,
**a table or figure from a secondary source**, **citation only**.

1. Hughes A. 1979. A schematic eye for the rat. *Vision Research* 19(5):569-588.
   doi:10.1016/0042-6989(79)90143-3, PMID 483586. **Abstract only, through a search-engine summary of the DOI
   landing page; the numbers taken from Link et al.'s reproduction (item 2): a table from a secondary
   source.**
2. Link D, Strohmaier C, Seifert BU, Riemer T, Reitsamer HA, Haueisen J, Vilser W. 2011. Novel non-contact
   retina camera for the rat and its application to dynamic retinal vessel analysis. *Biomedical Optics
   Express* 2(11):3094-3108. doi:10.1364/BOE.2.003094, PMID 22076270 (PMC3207378). **Full text** (Table 1 is
   Hughes's schematic eye in ZEMAX conventions, its "HSRE" column).
3. Zoccolan D, Graham BJ, Cox DD. 2010. A self-calibrating, camera-based eye tracker for the recording of
   rodent eye movements. *Frontiers in Neuroscience* 4:193. doi:10.3389/fnins.2010.00193, PMID 21152259
   (PMC2998901). **Full text.** (Two Long-Evans rats and one Wistar rat, head-fixed; the sex and age were not
   in the text read; the ceramic-sphere test is in the Results.)
4. Wallace DJ, Greenberg DS, Sawinski J, Rulla S, Notaro G, Kerr JND. 2013. Rats maintain an overhead
   binocular field at the expense of constant fusion. *Nature* 498:65 ff. doi:10.1038/nature12153, PMID
   23708965. **Full text of the main article** (a PDF copy at
   cns.nyu.edu/~tony/vns/readings/wallace-etal-kerr-2013.pdf); the **Supplementary Methods were not read**
   (the strain, sex, age, the eyeball model used for the gaze vectors are there). n = 4 animals for the
   averages in Figure 5.
5. Meister M, Cox D. 2013. Rats maintain a binocular field centered on the horizon. *F1000Research*
   2:176 (v1). doi:10.12688/f1000research.2-176.v1, PMC3790602. **Full text.**
6. Lozano DC, Twa MD. 2013. Development of a rat schematic eye from in vivo biometry and the correction of
   lateral magnification in SD-OCT imaging. *Invest Ophthalmol Vis Sci* 54(9):6446-6455.
   doi:10.1167/iovs.13-12575, PMID 23989191 (PMC3787660). **Abstract only** (19 eyes of 19 Brown Norway
   rats; immersion A-scan and videokeratometry).
7. Chaudhuri A, Hallett PE, Parker JA. 1983. Aspheric curvatures, refractive indices and chromatic aberration
   for the rat eye. *Vision Research* 1983, pp. 1351-1363. doi:10.1016/0042-6989(83)90146-3, PMID 6666037.
   **Abstract only** (enucleated eyes; six rats for the chromatic aberration).
8. Remtulla S, Hallett PE. 1985. A schematic eye for the mouse, and comparisons with the rat. *Vision
   Research* 25(1):21-31. doi:10.1016/0042-6989(85)90076-8, PMID 3984214. **Abstract only** (C57BL/6J mice;
   "parallel earlier ones on the hooded rat"; mouse and rat "differ mainly in size, by a linear scale factor
   of 1.9-2.0").
9. Chui TYP, Bissig D, Berkowitz BA, Akula JD. 2012. Refractive development in the "ROP rat". *J Ophthalmol*
   2012:956705. doi:10.1155/2012/956705, PMC3307090. **Full text.** (Albino Sprague-Dawley and
   pigmented Long-Evans; MRI; room-air controls and an oxygen-induced retinopathy model; its axial lengths
   are in Figure 5b only, not read as numbers; it uses Hughes's indices as constants, its Table 1.)
10. Wu Y, Luo X, Feng Y, Yang J, Fan H, Cen X, Li W. 2023. Comparison of the accuracy of axial length
    measurement by different imaging methods in Sprague Dawley rats. *Frontiers in Neuroscience*
    16:1106904. doi:10.3389/fnins.2022.1106904, PMID 36685229 (PMC9854123). **Full text**, Table 1. Juvenile
    (5 weeks), so out of the entry.
11. Schulz D, Iliev ME, Frueh BE, Goldblum D. 2003. In vivo pachymetry in normal eyes of rats, mice and
    rabbits with the optical low coherence reflectometer. *Vision Research*, pp. 723-728 (the Europe PMC record read
    gave no volume or issue). doi:10.1016/s0042-6989(03)00005-1, PMID 12604109.
    **Abstract only.**
12. Loiseau A, Raiche-Marcoux G, Maranda C, Bertrand N, Boisselier E. 2023. Animal models in eye research:
    focus on corneal pathologies. *Int J Mol Sci* 24(23):16661. doi:10.3390/ijms242316661, PMID 38068983
    (PMC10706114). **Full text**, Table 1 (a review: a secondary source; its rat column cites Vezina 2012,
    Thomasy et al. 2016, Sebbag and Mochel 2020, Hughes 1979, Lozano and Twa 2013, none of which separately).
13. Galindo-Romero C, Norte-Munoz M, Gallego-Ortega A, et al. 2022. The retina of the lab rat: focus on
    retinal ganglion cells and photoreceptors. *Front Neuroanat* 2022, article 994890. doi:10.3389/fnana.2022.994890,
    PMID 36213609, PMC9538360. **Full text, read through a page summarizer** (statements quoted by it, not re-read line
    by line); its cited primary papers (Salinas-Navarro et al. 2009, *Vision Research*, a
    computerized analysis of the entire retinal ganglion cell population in adult rats; Ortin-Martinez et
    al. 2010, *IOVS*) are **citation only**.
14. Thomasy SM, Eaton JS, Timberlake MJ, Miller PE, Matsumoto S, Murphy CJ. 2016. Species differences in the
    geometry of the anterior segment differentially affect anterior chamber cell scoring systems in
    laboratory animals. *J Ocul Pharmacol Ther* 32:28-37. doi:10.1089/jop.2015.0071, PMID 26539819.
    **Abstract only** (it compiles "normative anterior segment dimensions"; not a primary measurement).
15. Campbell MCW, Hughes A. 1981. An analytic, gradient index schematic lens and eye for the rat which
    predicts aberrations for finite pupils. *Vision Research* 21(7):1129-1148.
    doi:10.1016/0042-6989(81)90016-X, PMID 7314492. **Citation only** (its reference entry in Link et
    al.).
16. Chelazzi et al. 1989 and 1990 (scleral search-coil recordings of eye movements in the rat, as Zoccolan
    et al. cite them): **citation only**; authors, titles and journals not seen.

## Pupil size: minimum and maximum

*Added 2026-11-24, time-boxed (a modest effort; [open] is an acceptable result). It supersedes the "[open]" for the pupil's diameter
in "Known, noted only" and in the list above; those lines were not edited.* `R` = 2.9905 mm (this page's `L` / 2). All diameters are
**area-equivalent**: the diameter of the circle with the measured area, `d = 2 sqrt(A / pi)`, an equivalent, not a measured diameter
(where a paper gave a diameter it is used as given).

**In short.** The **minimum** (bright light) rests on two living-animal studies, both **anaesthetised** albino rats (n = 5 and 13):
**0.65 ± 0.19 mm**, 0.216 ± 0.063 `R`. The **physiological maximum** (dark-adapted) is **one number without n or spread**: 3 mm
in dark-adapted albino Sprague-Dawley rats (Trejo and Cicerone 1982), 1.00 `R`, width [open]. The **pharmacological maximum**
(topical tropicamide) is 4.17 to 4.28 mm (Pumphrey et al. 2021, n = 12): not what a rat normally reaches, **not in the entry**. No
pigmented rat's pupil size in mm was found, no slit or oval (the pupil is round), no hippus figure for an awake rat.

### The numbers

| Parameter | Mean ± SD (mm, or mm² where said) | n | Method and light | Source | Read | Rel. |
|---|---|---|---|---|---|---|
| **Min**: constricted pupil, saline-fed normal Fischer F344, female, 6 to 8 weeks (young adult), 200-250 g | **0.59 ± 0.09** diameter (SD: Figure 3's caption says "mean ± standard deviation"); area 0.28 ± 0.09 mm², whose equivalent diameter is 0.597 | 5 per group (rats or eyes not said) | video (WinFast PVR) of the pupil, ImageJ; dark-adapted 30 min, then a 10 s halogen light (100 W, 12 V) from a Topcon surgical microscope through an 8x objective, **no lux given**; "maintained under anesthesia" (the drug for the PLR step is not named; ketamine/xylazine is named for the surgery) | Yang et al. 2019, section 3.2, Figure 3e and f | full text | B |
| **Min**: pupil area at its smallest, adult male **Wistar**, 250-350 g, **urethane** 1.5 g/kg, head in a stereotaxic frame | cortical-**deactivation** phase: left eye **0.35 mm²** (SEM 0.07), right **0.35 mm²** (SEM 0.05); **activation** phase: 1.07 (SEM 0.19) and 0.91 (SEM 0.13) mm². The paper says "mean ± S.E.M."; SD = SEM x sqrt(13) | 13 | coaxial halogen light, **10 000 lux at each eye** (lux meter), constant, "aimed at saturating" the photoreceptors; colour CCD video, 10 fps, 1024 x 768; area of an **ellipse fitted** to the pupil's edge (axes not reported) | Blasiak et al. 2013, Results, Figure 4 | full text | B (areas); C (the diameters below, derived) |
| same, as an equivalent diameter | deactivation min **0.668** (SD about 0.24 left, 0.17 right); activation min 1.167 (left), 1.076 (right) | 13 | arithmetic in "Derivation" | derived here | | C |
| Min, a **time average**, not a minimum | **0.8** (SD none) | not stated | albino Sprague-Dawley, dark-adapted, restrained; 30 s of the full output of a 150 W xenon arc in an integrating sphere, 12.36 log quanta mm⁻² at the cornea; "the time-weighted average pupil diameter during the bleach" | Trejo and Cicerone 1982, p. 1164 | full text; read on the page image (the PDF's text layer misread it as "O.Smm") | C |
| Min, an authors' "normal range" | radius 0.3 to 0.5, i.e. diameter 0.6 to 1.0 (range, no mean, no SD) | not stated | an assertion in the Methods ("Based on our assessment"), medium-bright light, USB microscope camera, 12-week male albino Wistar, 6 per group in the study | Kralj et al. 2021 | full text | D (an assertion) |
| **Max, physiological**: the dark-adapted pupil | **3** (SD none, n not stated) | not stated (six albino controls in the paper) | albino **Sprague-Dawley**; dark-adapted at least 12 h, viewed continuously with an infrared television camera (13x); restrained, after mild ether narcosis with 15 to 30 min of recovery; the paper's controls were aged 53 to 705 days (the number is not tied to an age); used as "pupil diameter (3 mm)" in the paper's calculation of the retinal irradiance at threshold | Trejo and Cicerone 1982, p. 1165 | full text; read on the page image | C |
| Max, the span, conscious rats | the pupil's diameter "varied 2 mm in an approximately linear fashion over six log units" of luminance | not stated | infrared television pupillometer; conscious normal and sympathectomised rats; strain not in the abstract | Clarke and Ikeda 1985 | **abstract only** | C |
| **Max, pharmacological**: 0.5 % tropicamide, one drop, at 40 min | **4.17 ± 0.22** (SD or SEM not stated in what was read) | 12 (female Sprague-Dawley, 7 months) | digital caliper held "as close to the ocular surface as possible"; gentle manual restraint, no sedative; room light 510 lx | Pumphrey et al. 2021 | abstract (PubMed record, read); methods through a page summarizer | B |
| same, 1 % tropicamide at 20 and at 40 min | 4.28 ± 0.43; 4.28 ± 0.23 | 12 | same | same | same | B |
| Max, pharmacological, systemic alpha-2 agonists (clonidine, marsanidine, 7-methylmarsanidine), urethane | start **about 0.70 ± 0.5** (as printed; the "0.5" cannot be right for a 0.1 mm instrument, I cannot say what was meant) plus an Emax of 3.52 ± 0.10 (7-methylmarsanidine), 3.63 ± 0.09 (clonidine), 3.97 ± 0.10 (marsanidine) in "mydriatic effect (in millimeters)", so **about 4.2 to 4.7 by my addition** | "mean of 5 experiments", male Wistar 200-300 g | stereomicroscope with a scale, green-filtered light, darkened room, accuracy 0.1 mm "at the maximum width of the pupil" | Raczak-Gutknecht et al. 2017 | full text; the figures not read | C |
| Oscillation of the area (the pupil's spontaneous swings), 10 000 lux, urethane | peak to peak of the short (period 127 s) oscillation: 0.47 ± 0.13 mm² (SEM, deactivation) and 1.67 ± 0.31 (activation), left eye; of the area range min to max, as a diameter: 0.67 to 1.03 mm (deactivation) and 1.17 to 1.86 mm (activation), left eye, i.e. 43 % and 46 % of the mean of the two ends | 13 | as the Blasiak row | Blasiak et al. 2013 | full text | C |

**Shape.** Round: the infrared images of pigmented rats show a circular pupil (Zoccolan et al., already in "Known"); in Yang's
bright-light data the diameter (0.59) and the equivalent diameter of the area (0.597) agree, so the constricted pupil is also close
to round. No slit and no oval, so **no second axis, and no orientation**: the area-equivalent diameter is the diameter. (Blasiak
fitted ellipses but gave no axes.)

**Light stated, strain and sex.** Every number above is from an **albino** (Fischer F344, Sprague-Dawley, Wistar) rat; the
minimum is from **anaesthetised** animals (urethane; ketamine/xylazine named for the surgery, the PLR step's drug unnamed), so an
awake rat's minimum may differ (the direction is not known). Lux are given for Blasiak (10 000) and Pumphrey (510, the room light
for a drug-dilated pupil); luminance in cd/m² was given by none, and Yang gives a lamp, not a lux. The sexes: male Wistar (Blasiak), female F344, female
Sprague-Dawley; no comparison of sexes. Age: no source followed the pupil's size with age; Yang's rats are 6 to 8 weeks old, so
the minimum of an older adult is not read.

**Infrared, dim light, hippus.** The one dark-adapted infrared figure is the 3 mm above (the tracker's typical pupil for an
albino rat in the dark; for a **pigmented** rat, the tracker's rat, **none was read**: Zoccolan's two Long-Evans rats have no pupil
size in mm, nor has the main article of Wallace et al.; the latter's Supplementary Methods were not read). Rats under dim red light (Klemfuss et al. 1979, photographs, albino Sprague-Dawley; Himmel et al. 2019,
a red-light camera setup, abstract: pigmented rats showed both miosis and mydriasis to drugs, albino only mydriasis) were seen as
**abstracts only, without sizes**. A hippus fraction for an awake rat: **[open]**. The nearest is Blasiak's slow oscillation of the
anaesthetised pupil (row above), about 43 to 46 % of the mean diameter peak to peak, at a period of about two minutes, in bright
light under urethane: not hippus, and not a tracker's condition.

**Pupil against the eye** (not reported by any paper; derived here): 3 mm is 0.50 of the axial length (5.981) and 0.59 of the
corneal diameter (5.1); the minimum 0.65 mm is 0.13 of the corneal diameter; the area changes by (3 / 0.646)^2 = 21.6 times from
the dark-adapted pupil to the minimum.

### Derivation (the entry's two fields)

Area to diameter: A = 0.35 mm² gives d = 2 sqrt(0.35 / 3.1416) = 2 x 0.3338 = **0.668 mm**. SD from the SEM: SD of the area = 0.07 x
sqrt(13) = 0.252 mm² (left) and 0.05 x sqrt(13) = 0.180 (right); to first order SD of d = SD of A / sqrt(pi A) = 0.252 / 1.049 = 0.241
and 0.180 / 1.049 = 0.172 mm, the two eyes of the same 13 animals averaged: 0.206 (crude: the area's own relative SD is 52 to 72 %).

**Minimum**, the two studies, n-weighted: mean = (5 x 0.59 + 13 x 0.668) / 18 = **0.646 mm**. Variance within studies, pooled: (4 x 0.09² + 12 x
0.206²) / 16 = 0.0339; the spread between the studies' means, n-weighted: (5 x 0.056² + 13 x 0.022²) / 18 = 0.0012; SD = sqrt(0.0339 +
0.0012) = **0.187 mm** (29 % of the mean). The 0.8 mm time average (Trejo) and the authors' 0.6 to 1.0 mm are left out of the mean (no
spread; an average, not a minimum; an assertion).

Fractions of `R` (2.9905 mm): 0.646 / 2.9905 = **0.216**; SD = 0.187 / 2.9905 = **0.063**. `R`'s own width is [open] on this page; as a
sensitivity only (not in the entry), the juvenile within-sex spread of 3.3 % (Wu et al.) added in quadrature gives 0.216 x
sqrt(0.29² + 0.033²) = 0.0631: no change at this precision, the pupil's own spread is the whole width.

**Maximum**: 3 / 2.9905 = **1.003**, so 1.00 `R`. Its SD is **[open]**: no spread of a dark-adapted pupil was seen. If a loader needs a number, the stand-ins,
named, are the minimum's 29 % (0.29 `R`: the only spread of a physiological rat pupil over 10 animals, Blasiak's 26 to 36 % at the minimum;
bright light, anaesthetised, not the dark-adapted pupil) or the pharmacological maximum's 5.3 % (0.22 / 4.17: Pumphrey, SD or SEM
not stated, which would be 18 % if an SEM); **this page chooses none**. For reference, the pharmacological maximum is 4.17 / 2.9905 = 1.39 `R`
(1 %: 4.28 / 2.9905 = 1.43 `R`), not in the entry; the physiological 3 mm is 0.71 of it. Geometry check: 3 mm against the limbus's 5.1 mm
is a pupil 59 % of the iris's diameter, inside it.

**The entry's lines** (physiological range; the minimum's width measured, the maximum's [open]):

```json
"pupil_min": {"mean": 0.216, "sd": 0.063},
"pupil_max": {"mean": 1.00,  "sd": "[open]"}
```

Reliability: `pupil_min` **C** (derived from two B rows in anaesthetised albino rats; a mean of two studies that differ in light,
strain and anaesthetic); `pupil_max` mean **C** (one number, no n, no spread, albino, restrained), its sd **D** (not measured). The entry
**uses the physiological range**; it is sourced only by one number for the maximum, and says so. A pharmacological maximum alone is
not what the entry carries.

### Conflicts and what is not in the entry

- **0.2 mm** for the pupil in bright light: Yang's own Methods sentence says "The pupil diameter of rat under bright light is around
  0.2 mm" (no citation in that sentence) and a web summary of a page on the rat's eye gives it with Block 1969 (below), yet Yang's own measured
  constricted pupil is **0.59 ± 0.09 mm** and Blasiak's **0.67 mm**: a factor of three. The measured values are used; no measurement of 0.2 mm
  was seen. (Block 1969, Lashley 1932: citation only.)
- **[recalled, unverified; seen only in a search-engine summary of a page I could not open, kept out of every mean]**: a "dim light, up to
  1.2 mm" and "bright light, about 0.2 mm" (Block 1969, as quoted by a website on rat behaviour whose certificate had expired); and a table in a
  radioprotection article (radioprotection.org, HTTP 403) listing 2 mm "normal contraction under dim light", 0.4 mm "extreme contraction
  under bright light" and 5 mm for an atropinised eye. Those 1.2 and 2 mm "dim light" figures are **below** the 3 mm read here, which
  was a dark-adapted pupil; that may be the light (dim is not dark), or a different animal: not settled.
- **Not read** (abstract only, amplitudes not sizes): Trejo, Rand and Cicerone 1989 (five pigmented Long-Evans rats under urethane,
  constriction to a dim ganzfeld 0.78 ± 0.07 mm direct, 0.67 ± 0.06 consensual); Grozdanic et al. 2002 (Brown Norway, n = 27, consensual
  constriction 0.1 to 0.2 mm smaller than the direct one); they give no pupil size.
- **[open]**: a pigmented rat's pupil in mm, dark-adapted and constricted; an awake animal's minimum; the dark-adapted maximum's
  spread and n; luminance in cd/m² for any figure; Hughes 1979 (the schematic eye's own pupil, a "pupil" section in its abstract:
  not read); Block 1969 and Lashley 1932 (not read); Pumphrey's baseline pupil (in a figure only); Himmel et al. 2019's numbers (paywalled).

### Sources for this section

How each was read: **full text** (read in full or searched in the text I held), **abstract only**, **summarizer** (a page read through
a page summarizer, statements not re-read line by line).

- **P1** Yang Y, et al. 2019. Green tea extract ameliorates ischemia-induced retinal ganglion cell degeneration in rats. *Oxid Med Cell
  Longev* 2019:8407206. doi:10.1155/2019/8407206, PMID 31379990 (PMC6652088). **Full text.**
- **P2** Blasiak T, Zawadzki A, Lewandowski MH. 2013. Infra-slow oscillation (ISO) of the pupil size of urethane-anaesthetised rats.
  *PLoS ONE* 8(4):e62430. doi:10.1371/journal.pone.0062430, PMID 23638082 (PMC3637155). **Full text.**
- **P3** Trejo LJ, Cicerone CM. 1982. Retinal sensitivity measured by the pupillary light reflex in RCS and albino rats. *Vision Res*
  22(9):1163-1170. doi:10.1016/0042-6989(82)90081-5 (open: escholarship.org/uc/item/59s181w5, CC BY 4.0). **Full text** (text layer
  plus the page images of pp. 1164 and 1165, where "0.8 mm" and "3 mm" were read).
- **P4** Pumphrey SA, Moon Y, Francis JM, Williams-Fritze MJ, Lee-Parritz D. 2021. Duration of mydriasis produced by 0.5 % and 1 %
  tropicamide in Sprague-Dawley rats. *J Am Assoc Lab Anim Sci* 60(5):576-581. doi:10.30802/AALAS-JAALAS-21-000013, PMID 34253279
  (PMC8603368). **Abstract** (PubMed record, read) and **summarizer** for the methods.
- **P5** Raczak-Gutknecht J, Frackowiak T, Nasal A, Kornicka A, Saczewski F, Kaliszan R. 2017. Are alpha-2D adrenoceptor subtypes involved in
  rat mydriasis evoked by new imidazoline derivatives: marsanidine and 7-methylmarsanidine? *Dose Response* 2017. doi:10.1177/1559325817701213,
  PMID 28491012 (PMC5405787). **Full text**; the figures not read.
- **P6** Clarke RJ, Ikeda H. 1985. Luminance and darkness detectors in the olivary and posterior pretectal nuclei and their relationship to
  the pupillary light reflex in the rat. I. Studies with steady luminance levels. *Exp Brain Res* 57:224-232, PMID 3972027. **Abstract only.**
- **P7** Kralj T, et al. 2021. Stable gastric pentadecapeptide BPC 157 therapy of rat glaucoma. *Biomedicines* 10(1):89.
  doi:10.3390/biomedicines10010089, PMID 35052769 (PMC8773185). **Full text** (an assertion; not a measurement report).
- **P8** Trejo LJ, Rand MN, Cicerone CM. 1989. Consensual pupillary light reflex in the pigmented rat. *Vision Res*, PMID 2773340.
  Grozdanic S, et al. 2002. Characterization of the pupil light reflex, electroretinogram and tonometric parameters in healthy rat eyes.
  *Curr Eye Res* 25:69-78, PMID 12525960. Himmel HM, Eriksson Faelker M. 2019. Pupillary function test in rat. *J Pharmacol Toxicol Methods*,
  PMID 31146024. Klemfuss H, Tallarida RJ, Adler MW. 1979. *J Pharmacol Exp Ther*, PMID 759618. **Abstracts only**, none with a pupil size in mm.
- **P9** Block 1969 (as quoted by ratbehavior.org and, for a posterior nodal distance of 2.97 mm, by Trejo and Cicerone) and Lashley 1932:
  **citation only**; ratbehavior.org and radioprotection.org could not be opened (an expired certificate, an HTTP 403) and were
  not fetched another way.

## Iris radius and the limbus

*Added 2026-11-24, time-boxed (a modest effort; [open] is an acceptable result). It extends the `W` row of "The numbers" and supersedes
its "[open]" for the vertical corneal diameter and the lid aperture; those lines were not edited.* `R` = 2.9905 mm, `Rc` = 2.965 mm (Hughes
via Link et al., as above). Read status per source: **full text**, **abstract only**, **secondary table**, **citation only**.

**In short.** The limbus's diameter has **no solid number**: three readings that do not agree, from three kinds of source. A living
Long-Evans adult plateau of **5.98 mm** (n = 8, no spread, no method), a fixed Brown Norway eye of **4.80 ± 0.28 mm** (n = 4, 7 to 8 weeks old),
and the review's **5.1 mm** that this page's entry uses, for which **no primary measurement exists in what was read**. The 5.1 is not shown
wrong: it lies between the two measured values. But the living value is **not compatible with Hughes's `Rc`** (a chord of a sphere of radius 2.965
mm is at most 5.93 mm; half of 5.98 is 2.99), so the numbers cannot be combined as they stand. The vertical diameter and the lid aperture are
**[open]**; the one fissure number found (6 to 9 mm) is a secondary range whose cited source is a study of killed wild rats (*Rattus rattus*-like), not a laboratory rat. In the pigmented rat the visible eye is a
nearly full disc (height 0.93 to 0.94 of its width) and the sclera holds melanin; in the albino neither iris nor globe is opaque. Whether a
limbus is *seen* in life: no source says; the reasoning is in "Visibility".

### The numbers

mm unless said; SD is the animals' SD ("none" where the source gave no spread). `H` is the horizontal diameter, `V` the vertical.

| Parameter | Mean ± SD | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|
| Corneal diameter, **living**, Long-Evans, the **adult plateau** (12 to 14 weeks) | **5.98** (SD none: "range of measured values too narrow to display error bars") | **8** rats (sex, eyes per rat not stated) | measured **weekly from 3 weeks of age**; the instrument and the direction (`H` or `V`) are **not stated**; the curve is Figure 5A (not read; the text gives the plateau) | Mathew, Livne-Bar, Sivak 2021, Results, "Eye growth does not contribute to increased IOP" | full text; the figure not read | B |
| Corneal diameter, **fixed** (Methacarn 24 h, paraffin, HE), Brown Norway, **7 to 8 weeks**, central sagittal section | **4.80 ± 0.28** (SD: "values are given as means ± SD") | 4 | limbus to limbus on a scanned histological section; **shrinkage** is what the paper's third line of Table 3 is about (below); the section's plane is not tied to a head axis (sagittal: possibly `V`) | Wang et al. 2023, Table 3 | full text | B (fixed, young) |
| same paper's "in vivo" line | 5.50 ± 0.0 | 4 | **no method described**: the Table 3 note calls an uncited number the authors' own measurement, but the Methods say only that in-vivo axial length and retinal thickness were cited from the literature and describe no in-vivo measurement of the corneal diameter; an SD of 0.0 over four animals is no measured spread | same | full text | D |
| Shrinkage ratio the paper derives, fixed over "in vivo" | 0.873 (4.80 / 5.50) | 4 | arithmetic on the two lines above, so exactly as uncertain as the 5.50 | same | | D |
| Corneal horizontal diameter, **review** | **5.1** (none) | not stated | a comparative table; its column is headed "(µm)", the values are mm (human 11.8, mouse 3.1): the unit label is a typo, **confirmed in the table**; no per-cell citation, the rat column's sources are not tied to the number | Loiseau et al. 2023, Table 1 | full text | C |
| Average corneal diameter, Sprague-Dawley, **review statements** | "5 to 6"; "approximately 5" (adult, 8 to 12 weeks, Sprague-Dawley) | not stated | statements: the first cites Stepp et al. 2014 and Li et al. 2014 (**citation only**); the second is a sentence in a Methods section, no measurement | Atalay et al. 2024 (Ophthalmol Ther 13:671); He, Pham, Bazan, Ocul Surf 2021 (PMC8128159) | full text | D |
| Corneal diameter `H` / `V`, rat, a review's table | "2.0 to 6.8 / 2.0 to 6.7" (range, no mean, no SD) | not stated | secondary table citing Finlayson 2016 (no mm in it), Heywood 1973 (no abstract), Hughes 1979. The low ends (2.0) cannot be an adult cornea; the same table's rat corneal area, 0.27 to 0.36 cm² "estimated from corneal radius, assuming a circle", is a circle of **5.9 to 6.8 mm**. Unusable as a mean; kept because it is the only `V` anywhere and says `V` is about `H` | Sebbag and Mochel 2020, Table 1 | secondary table (the author's manuscript PDF, text extracted by hand) | D |
| Corneal diameter, **vertical** `V`, a measurement | **[open]** | | | | | |
| **Globe's diameter**, "nearly spherical" | 5 to 6 (range) | not stated | textbook chapter, strain not said | Dunn, Baker, Sorden 2018 (Boorman's Pathology of the Rat, ch. 16) | full text | C |
| **Palpebral fissure, length** (width) | 6 to 9 (range, no mean, no SD) | not stated | secondary table, cites Odigie et al. 2018: **killed wild peridomestic rats** (close to *Rattus rattus*), Benin City, Nigeria, external measures: **not a laboratory rat, species uncertain**; the table's "interpalpebral fissure area 0.5 cm²" is a circle of 8 mm (π·4² = 50 mm²), **a calculation from an average, not a measurement** | Sebbag and Mochel 2020, Table 1; Odigie et al. 2018 **abstract only** | secondary table | D |
| Palpebral fissure, **height** ("eyelid distance") and length, Sprague-Dawley | **[open]**: measured in mm by DeepLabCut from video (eyelid margins, canthi), baseline vs chlorine-exposed; the **means are in Figure 2 only**, not read; the scale factor is "previously determined", not given | 5 males, 250 to 300 g | video, 1920 × 1080, 30 frames/s, the animals in a tube | Gupta et al. 2025, Mol Pain 22 | full text; figures not read | (C at best) |
| **Visible eye's height over its width** (photographs, face, animal upright) | **0.933 ± 0.012** (positive-treatment photographs), **0.941 ± 0.0089** (contrast treatment); the paper prints SEM of a mixed model; across the 15 animals the SD would be 0.046 and 0.034 **if** they were animal SEMs (the model's may not be) | 15 male **Lister Hooded** (pigmented), 61 to 75 days | hand-held camera, up to 50 cm, ratios only (no mm). "Eye width" is the diameter of "the visible iris" across the eye's horizontal centre and "eye height" its height from bottom to top; **what is measured is the visible eye disc, with no separation of cornea, iris and limbus** (my reading of the method) | Finlayson et al. 2016, Methods and Table 3 | full text | B |
| **Melanin in the sclera**, pigmented | **12 ± 4** µg/mg tissue (choroid-RPE 200 ± 30; retina 3 ± 0.2; none detectable in vitreous, lens, cornea) | not in the abstract | sodium-hydroxide solubilization, Brown Norway rats | Cheruvu, Amrite, Kompella 2008 | **abstract only** | C |
| Same, albino (Sprague-Dawley) | **not detected** in any tissue but the choroid-RPE, there **100-fold less** than the Brown Norway's | same | same | same | abstract only | C |
| Iris pigment, albino | "completely devoid of pigment", loose, highly vascular tissue | none | text | Dunn et al. 2018 | full text | C |
| Iris, in the infrared | pigmented (two Long-Evans): the pupil a **dark** circular spot, the corneal reflection a bright one; albino (one animal): the pupil **bright**, "significant illumination through the unpigmented iris"; light leaks "through the unpigmented iris and globe" | 2 pigmented, 1 albino | head-fixed, infrared camera | Zoccolan et al. 2010, Figures 2A and 9A, Results | full text | C |
| The iris's own width (the visible iris through the cornea; the iris root) | **[open]** | | none read gives it | | | |
| Any angle: the cornea's extent, the visual field through the fissure | **[open]** (Wallace et al.: "panoramic", no numbers for it) | | | | | |

### Derivation

**What a corneal diameter must satisfy.** The limbus is a circle on the cornea's sphere; its radius `r` = `W` / 2 obeys `r` < `Rc`, and its
half-angle about the cornea's own center is asin(`r` / `Rc`); the largest chord is 2 `Rc` = 5.93 mm (a hemisphere). With `R` = 2.9905 and
`Rc` = 2.965 (the page's, Hughes: strain, age and n not read):

| `W` (mm) | source | `r` / `R` | `r` / `Rc` | half-angle at the cornea's center |
|---|---|---|---|---|
| 4.80 | fixed, Brown Norway, 7 to 8 weeks | 0.803 | 0.809 | 54.0° |
| 5.1 | review | **0.853** | 0.860 | 59.3° |
| 5.50 | the paper's "in vivo" line | 0.920 | 0.928 | 68.0° |
| 5.98 | living Long-Evans, adult | 1.000 | **1.008** | **impossible** |
| 6.7 to 6.8 | the table's upper ends | 1.12 to 1.14 | 1.13 to 1.15 | **impossible** |

So the living value and the table's upper ends need either a larger eye than Hughes's (his animals' strain, age and n were not read; Wang's
"in vivo" axial length for the Brown Norway rat is 6.29 mm, from the literature, for comparison), or a cornea flatter at the periphery than a
sphere (Chaudhuri et al. 1983's title says "aspheric curvatures": not read), or a **measurement of the visible opening rather than the
limbus**: an external "corneal diameter" read across the eye with the lids and conjunctiva close to the cornea would give that. Which of the
three is not settled; **no hidden correction is made**: nothing here shrinks or stretches a number to fit.

**Between the sources.** The three diameters read (4.80, 5.1, 5.98) have mean 5.29 and SD 0.61 mm, 11.6 %. The animals' own relative SD, the
only one seen, is Wang's 0.28 / 4.80 = 5.8 % (4 fixed eyes). The radius's width is **[open]** on this page (no adult `L` spread; the juvenile
within-sex 3.3 % of Wu et al. is not in the entry), so the relative SD of `R` is not added; adding it would make 5.8 % into 6.7 %.

**The entry.**
- `iris_radius` mean = 5.1 / 2 / 2.9905 = **0.853** (the page's value, kept: **a stand-in**, a review's number with no primary behind it, that lies
  between the two measured ones; the alternatives are 0.803 and 1.000 above, the latter not loadable with this `Rc`).
- `iris_radius` sd = the between-source spread, 0.61 / 2 / 2.9905 = **0.10** (**stand-in**, reliability D: three unlike sources, a fixed and
  a living eye and a table; the README's rule that the width includes the spread between studies). The animals' own width alone would be 0.05
  (5.8 % × 0.853). A width of 0.10 reaches `Rc` / `R` = 0.991 at +1.4 SD: **a sampler must clamp the limbus below the cornea's sphere**
  (the core's decision; not done here).
- `H` and `V` are not separated by any measurement read; the only pair is the secondary table's ranges (upper ends 6.8 and 6.7) and the visible
  eye's height over width (0.93 to 0.94, **if** its width is the limbus), which weakly suggest an outline **close to a circle**; the vertical
  diameter itself is **[open]**, so "a circle is a good description" is not shown here, only not contradicted.
- For the PI's angles: `H` 5.1 mm (or 4.80 or 5.98 as read above), `V` **[open]**; the fissure's length 6 to 9 mm (D) and its height
  **[open]**. As an **illustration only**: if the visible disc's width were the limbus (an assumption), the eye ratio 0.93 to 0.94 would put the
  lids at a fissure about 4.8 mm high on a 5.1 mm cornea, 0.15 mm of the cornea hidden above and below.

```json
"iris_radius": {"mean": 0.853, "sd": 0.10}
```

Reliability: mean **C** (secondary; the primary readings bracket it, one measured value does not fit the geometry), sd **D**.

### Visibility

The PI's question: is the limbus seen in life, and if not, why not. **No source read says whether a limbus is seen in a rat's image**, either way;
what the sources do give, and what is reasoning:

- **The cornea and the iris fill the opening.** In photographs of pigmented (Lister Hooded) rats the visible eye is a nearly full disc, its height 0.93
  to 0.94 of its width, the quantity the authors call the visible iris's height over its width (Finlayson et al.): the lids trim a few percent of its height. How much
  sclera shows at the corners with the eye open: **[open]**. By this page's own numbers the limbus is 0.85 of the globe's diameter (5.1 over 5.98),
  so even with the globe fully exposed a frontal view has at most a crescent 0.44 mm wide on each side (derived; at the living value of 5.98 none);
  the lids over a bulging globe hide part of that. The white third eyelid at the nasal angle is the one pale structure named (Finlayson et al.'s
  scoring of "the white-coloured nictitating membrane at the front of the eye").
- **The sclera is not white in the pigmented rat.** Brown Norway sclera holds melanin, 12 ± 4 µg/mg tissue (about 6 % of the choroid-RPE's, 200 ± 30),
  none detected in the albino's (Cheruvu et al., abstract only; which part of the sclera, and whether the limbal ring is darker, is not in the
  abstract). The iris of pigmented strains is dark; the albino's "completely devoid of pigment" (Dunn et al.). So in a pigmented rat a dark iris
  meets a pigmented sclera and conjunctiva, and the boundary has little contrast by this reasoning (a reading, **not a measured contrast**).
- **In the infrared.** The pigmented rat's pupil is a dark spot and the tracker found it, and the corneal reflection, by a radial-symmetry
  search; **it does not use or mention an iris or limbus edge, and does not say one cannot be found** (Zoccolan et al.). The albino's iris and globe
  **transmit** the infrared ("leakage of light through the unpigmented iris and globe"), the pupil is bright, and so a bright-on-bright eye would have no
  iris/sclera contrast either (again a reading of that sentence, not a measurement).
- **Strain** matters more than for most species here: pigmented (Long-Evans, Lister Hooded, Brown Norway) and albino (Sprague-Dawley, Wistar) eyes differ
  in the iris, the sclera and the infrared look, and the two primary diameters above are both from pigmented strains (Long-Evans, Brown Norway).
- **[recalled, unverified; not read, kept out of everything above]:** that the rat's thin sclera lets the choroid's pigment show through it; that
  an albino rat's eye looks red or pink in visible light (seen only in a search summary of a rat-behavior website, not opened).

### Sources for this section

- **L1** Mathew DJ, Livne-Bar I, Sivak JM. 2021. An inducible rodent glaucoma model that exhibits gradual sustained increase in intraocular pressure
  with distinct inner retina and optic nerve inflammation. *Sci Rep* 11:22880. doi:10.1038/s41598-021-02057-w, PMID 34819548 (PMC8613281). **Full text**
  (Long-Evans rats, Charles River; Figure 5A not read).
- **L2** Wang J, Baumgarten S, Balcewicz F, Johnen S, Walter P, Lohmann T. 2023. A workflow to visualize vertebrate eyes in 3D. *PLoS One* 18(8):e0290420.
  doi:10.1371/journal.pone.0290420, PMID 37607178 (PMC10443858). **Full text**, Table 3 (four 7 to 8 week old Brown Norway rats).
- **L3** Finlayson K, Lampe JF, Hintze S, Würbel H, Melotti L. 2016. Facial indicators of positive emotions in rats. *PLoS One* 11(11):e0166446.
  doi:10.1371/journal.pone.0166446, PMID 27902721 (PMC5130214). **Full text.**
- **L4** Cheruvu NPS, Amrite AC, Kompella UB. 2008. Effect of eye pigmentation on transscleral drug delivery. *Invest Ophthalmol Vis Sci* 49(1):333-341.
  doi:10.1167/iovs.07-0214, PMID 18172110 (PMC3324932). **Abstract only** (the open copy is an author manuscript whose record holds the abstract).
- **L5** Sebbag L, Mochel JP. 2020. An eye on the dog as the scientist's best friend for translational research in ophthalmology: focus on the ocular
  surface. *Med Res Rev*, PMID 32735080. **Secondary table** (Table 1; the author manuscript in Iowa State's repository, its text extracted by hand
  from the PDF). Its rat entries cite Finlayson 2016 (L3), Heywood 1973, Hughes 1979 and Odigie 2018 (below).
- **L6** Odigie AE, Ekeolu KO, Asemota DO, et al. 2018. Comparative non-metric and morphometric analyses of rats at residential halls of the University
  of Benin campus, Nigeria. *J Infect Public Health* 11:412-417, PMID 28967498. **Abstract only.** Heywood R. 1973. Some clinical observations on the eyes
  of Sprague-Dawley rats. *Lab Anim* 7:19-27, PMID 4685749. **Citation only** (no abstract in PubMed).
- **L7** Gupta, Nasser, Jadhav, et al. Orbital tightening assessment to evaluate pain and physical discomfort in chlorine-exposed rats: a machine learning
  based measurement approach. *Mol Pain* 22, article 17448069251410828 (PMC12812198, PMID 41384611). **Full text**; the figures with the means not read.
- **L8** Dunn DG, Baker JFM, Sorden SD. 2018. Eye and associated glands. In Suttie AW (ed), *Boorman's Pathology of the Rat*, 2nd ed., ch. 16.
  doi:10.1016/B978-0-12-391448-4.00016-2 (PMC7148627). **Full text.**
- **L9** Zoccolan et al. 2010 (page source 3, re-read for "iris", "sclera", "limbus": only the albino and pupil sentences above) and Loiseau et al.
  2023 (page source 12, Table 1 re-read, the unit typo confirmed). Atalay E, et al. 2024. *Ophthalmol Ther* 13(3):671 (PMC10853161), **full text**, a
  review. He J, Pham TL, Bazan HEP. 2021. Neuroanatomy and neurochemistry of rat cornea: changes with age. *Ocul Surf* (PMC8128159), **full text**,
  a Methods sentence only.
- **Not reached** (a recaptcha or a 403, not bypassed): Lozano and Twa 2013 and Yin et al. 2011 (*IOVS* 52:6589, "Corneal complications in
  streptozocin-induced type I diabetic rats", Sprague-Dawley; a search summary quoted 5.79 mm for controls and 5.50 mm at 8 weeks of diabetes,
  **[recalled, unverified]**, not in any table above), and Thomasy et al. 2016 (page source 14, abstract only).

## The lens and the posterior surface (for P4)

*Added 2026-11-24 (the P4 round), time-boxed (a modest effort; [open] is an acceptable result). It touches no other part of the page; where it
supersedes a line above it says so. The PI: "for DPI, we need some geometry relevant to p4." `R` = 2.9905 mm, `Rc` = 2.965 mm, `a` = 0.881 mm (Hughes
via Link et al., as above). Reliability scale and conventions: the [README](README.md). The DPI model: P4 moves with the eye as if its mirror's center of
curvature were `c4` in front of the rest center `B`, P1's being the cornea's `c1`; the signal's sensitivity is `c4 − c1`.*

**In short.**
- **The entry's lens is Hughes's** (a secondary table, **C**; the one set that closes the page's eye: 0.881 + 3.710 + 1.390 = 5.981 = `L`):
  front at 0.881 mm (0.295 `R`), thickness **3.710 mm = 1.241 `R`** (62 % of the axial length), radii **2.340 mm front and back = 0.782 `R`**, a
  biconvex, nearly spherical lens. Its widths are **borrowed** from the one primary study, Lozano and Twa 2013 (older Brown Norway rats, a larger eye:
  see "Conflicts"), so they are stand-ins (**D**).
- **Indices.** Two different numbers are both called "the lens's index" in the rat literature, and the entry's `lens_index` is the **equivalent**
  one, like Le Grand's 1.42 (the uniform index that gives the lens its power): **1.665** (fitted by Link et al. to Hughes's own power) and **1.685**
  at 550 nm (Chaudhuri et al., from the back-vertex power of excised lenses, as tabulated by Bawa et al.). Hughes's **core** index of **1.5** is the
  inner sphere's (radius 0.958 mm) of his core-lens model, not an equivalent (derived: with the 2.34 mm radii and 3.71 mm thickness a uniform 1.5 lens has 127 D, a uniform 1.665 lens 237 D). The `cortex_index` is
  Hughes's **1.39**, **a model number, not a measured surface index; none was found [open]**.
- **`c4 − c1` = 0.71 mm** (geometric, uncorrected; 0.24 `R`), **0.46 of a uniformly scaled Le Grand eye's** 1.55 mm; across the three sources
  0.41 to 0.81 mm. `D` is assumed (1.06 `R` = 3.170 mm, the README's carried-over human fraction) and drops out of `c4 − c1`.
- **P4 in the rat:** nobody tracked with it. One abstract (Mutti et al. 1998) photographed Purkinje images of albino rats to get the lens's
  posterior curvature, so the image exists and is photographable in a dilated, albino eye; the lens surface's index that sets its brightness is **[open]**.

### The numbers

mm unless said. SD is the animals' SD ("none" where the source gave none: not seen, not zero). Lozano and Twa's "±" is not labelled in what I read; the
paper's corneal curvature "3.39 ± 0.03 mm (95 % CI 3.37 to 3.41), n = 8" fits an SD (an SEM would give a CI of ±0.07), so I read their "±" as SD (inferred).

| Parameter | Mean ± SD | n (animals / eyes) | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|
| **Lens thickness** `t`, Hughes | **3.710** (derived: lens front 0.881, back 4.591; SD none) | not seen | schematic eye; strain, age, how measured not seen | Hughes 1979 via Link et al. 2011, Table 1 | secondary table | C |
| `t`, Chaudhuri's | **3.814** (SD none) | not seen (the abstract: enucleated eyes; six rats for the chromatic aberration) | enucleated eyes; the table's footnote says the values "are obtained from Hughes, Campbell and Hughes, and Chaudhuri et al." without saying which is whose; I take this column as Chaudhuri's because the same values (cornea 0.156, indices 1.3838, 1.3346, 1.6854, 1.3349 at 550 nm) are labelled Chaudhuri 1983 in a second table that I saw only through a search summary (radioprotection.org, not opened: HTTP 403) | Chaudhuri et al. 1983, as Bawa et al. 2013 (*Biomed Opt Express* 4:2585), Table 1 | secondary table (full text read through a page summarizer); Chaudhuri **abstract only** | C |
| `t`, **in vivo**, Brown Norway, male | **4.57 ± 0.45** | **33** animals (66 eyes, one eye per animal for the means); 391 ± 64 g, 10 to 28 months | immersion A-scan ultrasound, lens velocity 1641 m/s; "the distance between the positions of the anterior and posterior crystalline lens peaks"; ketamine 50 + xylazine 5 mg/kg, 1 % atropine (pupil dilated), proparacaine | Lozano and Twa 2013, Results | **full text through a page summarizer** (two passes, the sentences quoted by it; the figures and Figure 2's table not read; **supersedes this page's "abstract only"** for these rows) | B |
| Lens's front depth from the apex (anterior chamber plus cornea), `a` | Hughes **0.881** (0.260 + 0.621); Chaudhuri's 0.864 (0.156 + 0.708); Lozano **1.03 ± 0.17** ("peak-to-peak distance between the anterior cornea and anterior crystalline lens", so, a reading, it includes the cornea) | as above | as above | as above | as above | C; C; B |
| Lens's **front radius** `R3` | Hughes **2.340** (the table's signs: front −2.340, back +2.340; read here as a biconvex lens, both magnitudes 2.340); Chaudhuri's 2.535; Lozano **2.42 ± 0.22** | not seen; not seen; **8 eyes** | "measured from digital photographs of excised lenses" (Lozano; strain and age of the 8 not stated) | as above | as above | C; C; B (enucleated, n < 10) |
| Lens's **back radius** `R4` (P4's mirror) | Hughes **2.340**; Chaudhuri's 2.441 (printed −2441 µm); Lozano **2.62 ± 0.15** | same | same | same | same | C; C; B |
| Lens's **equatorial diameter** | **[open]**: nobody's measurement seen. **Derived** from Hughes's two arcs meeting at an edge: 4.58 mm (Chaudhuri's: 4.82). A pharmacological-model compilation (Lamirande et al., arXiv 2404.04086) lists a literature range of 4.23 to 5.10 mm and uses 4.32, its sources not identifiable in what I read | | arithmetic | derived here | | C (derived) |
| Lens's **equivalent** index | **1.665** (the reduced schematic eye's lens, optimised to the power 299.995 D against Hughes's core-lens eye's 300.705 D, "the major difference" from Hughes's 1.5; **fitted**, not measured); **1.6854** at 550 nm (1.6974 at 475, 1.6761 at 650), Chaudhuri's, from "photography of light beams passing through the crystalline lens immersed in albumin", "the 'equivalent' refractive index" **assuming homogeneity** (the abstract) | not seen | fitted (Link); derived from the back-vertex power of excised lenses (Chaudhuri) | Link et al. 2011 (full text: Section 2.3); Chaudhuri et al. 1983 abstract, values from Bawa et al. 2013, Table 1 | full text; abstract + secondary table | C |
| Lens's **core and cortex** (Hughes's core-lens model) | core **1.5** in an inner sphere of radius 0.958 mm (surfaces at 1.778 and 3.695 mm), cortex **1.39** | not seen | Hughes's model | Link et al. 2011, Table 1 (as above in this page) | secondary table | C |
| Lens's **gradient**, measured | Campbell (1984): "the rat crystalline lens has a smooth and almost parabolic distribution of refractive index": **no centre or surface values read** [open]. Campbell and Hughes (1981), the analytic gradient-index rat lens: **citation only** | | a nondestructive refractive-index measurement of intact lenses (Campbell 1984) | Campbell 1984 *Vision Res* 24:409 (PMID 6740962); Campbell and Hughes 1981 | **abstract only**; **citation only** | C |
| Indices of the cornea, aqueous, vitreous | Hughes 1.38, 1.337, 1.337; Chaudhuri's at 550 nm 1.3838, 1.3346, 1.3349 (at 475 to 650 nm: 1.3882 to 1.3804, 1.3381 to 1.3315, 1.3379 to 1.3319) | not seen | | Hughes via Link; Bawa et al. Table 1 | secondary tables | C |
| Posterior cornea's radius | **2.959** (anterior 3.051, the same table) | not seen | | Bawa et al. 2013, Table 1 (Chaudhuri's) | secondary table | C |
| Central corneal thickness | Hughes 0.260; Chaudhuri's 0.156; **living Wistar 0.159 ± 0.015** (n = 8; the page's earlier row) | | | as above | as above | C |
| For the comparison: axial length, vitreous depth, corneal curvature | `L` **6.91 ± 0.44**; vitreous chamber **1.32 ± 0.25** (the unit not printed, read as mm: 1.03 + 4.57 + 1.32 = 6.92); `K` **3.39 ± 0.03** (n = 8, videokeratography) | 33; 33; 8 | as the lens row | Lozano and Twa 2013 | as above | B |

**Which is best.** Lozano and Twa is the only primary text, in living adult animals, with an SD, but its rats are old (10 to 28 months; 14 months for the
imaged subset) and their eyes are 15 % longer than Hughes's (6.91 against 5.981), its lens radii are from 8 excised lenses (not the animals of the
A-scans, as far as I read), and a lens that grows is a different lens. Hughes's set is a secondary reproduction with no n, strain or spread, but it
is **one consistent eye**: the page's `R`, `Rc` and `a` are his, and his lens closes it. Divided by each source's own `R` (Chaudhuri's: the table's thicknesses summed to the retina's front, 6.087 mm, over 2: derived; Lozano's: 6.91 / 2), the three agree (thickness 1.241, 1.253,
1.323 `R`; depth 0.295, 0.284, 0.298 `R`) to within 7 %, though in millimetres the thickness differs by 23 %. The entry therefore takes Hughes's means and
Lozano's spreads, and says so; it is **not** an n-weighted mean (two of the three sources give no n).

### Derivation

Fractions over `R` = 2.9905 mm: depth 0.881 / 2.9905 = **0.2946**; thickness 3.710 / 2.9905 = **1.2406**; front and back radius 2.340 / 2.9905 = **0.7825**.
Widths (the README's rule): the part's relative SD in quadrature with `R`'s. The parts' relative SDs are Lozano's animals' (depth 0.17 / 1.03 =
0.165; thickness 0.45 / 4.57 = 0.098; front radius 0.22 / 2.42 = 0.091; back radius 0.15 / 2.62 = 0.057), and `R`'s is **0.064** (Lozano's axial length, 0.44 / 6.91: the only
adult axial-length spread in this page's sources, from older, larger eyes; the page has no `sd_rel` of its own). Independent parts are assumed, which
**overstates** the widths (a longer eye has a thicker lens); the widths are **stand-ins** (D), borrowed from another cohort. SDs: depth 0.2946 × 0.177 = **0.052**;
thickness 1.2406 × 0.117 = **0.146**; front radius 0.7825 × 0.111 = **0.087**; back radius 0.7825 × 0.086 = **0.067**. The between-source spread of the fractions
(thickness 0.043 `R`) is smaller than these, so the widths include it. A sampler must keep depth + thickness < 2 (now 1.536; 1.73 at +1 SD of both) and
the lens's two arcs able to meet (thickness no more than the radii allow).

**Positions** (mm, geometric and uncorrected: the refraction through the lens's front, the aqueous and the cornea shifts where P4's image appears, and
this does not include it). `D` = 1.06 `R` = **3.170 mm [assumed]** (README; no center of rotation measured for the rat, the page's Reconciliation):
- `c1` = `D` − `Rc` = 3.170 − 2.965 = **0.205 mm** (0.069 `R`: the page's `cornea_offset`).
- the mirror's center is `a` + `t` − `R4` = 0.881 + 3.710 − 2.340 = **2.251 mm** behind the apex, so `c4` = `D` − 2.251 = **0.919 mm** (0.307 `R`) in front of `B`.
- **`c4 − c1` = 0.714 mm = `Rc` − 2.251** (0.239 `R`); `D` cancels. About 12.5 µm of P4 − P1 per degree of rotation, before the optics (a scaled Le Grand eye: 27 µm).

| Source's own numbers | `a` | `t` | `R4` | mirror's center behind the apex | `Rc` | `c4 − c1` |
|---|---|---|---|---|---|---|
| Hughes | 0.881 | 3.710 | 2.340 | 2.251 | 2.965 | **0.714** |
| Chaudhuri's (Bawa Table 1) | 0.864 | 3.814 | 2.441 | 2.237 | 3.051 | 0.814 (0.728 with this page's `Rc`) |
| Lozano and Twa (A-scans with radii of 8 excised lenses and `K` of 8) | 1.03 | 4.57 | 2.62 | 2.980 | 3.39 | 0.410 (**−0.015** with this page's `Rc`) |

It is the **difference of two nearly equal depths**, 2.965 and 2.25 to 2.98 mm: an error of 0.1 mm in `t`, `a` or `R4` moves it by 14 %. With Lozano's
spreads (0.17, 0.45, 0.15 mm, independent, overstated) the mirror's center is uncertain by about 0.50 mm, so the sensitivity's prior, 0.71 mm, cannot be told from
zero at one SD: the P4 − P1 gain of a rat should be **fitted per animal**, not taken from the model.

**Against a uniformly scaled Le Grand lens** (scale `R` / 12 = 0.2492; Le Grand's `a` 3.6, `t` 4.0, `R3` 10.2, `R4` 6.0, `Rc` 7.8, over 12):

| | Rat (Hughes), mm | over `R` | Le Grand scaled, mm | Le Grand over 12 | rat / scaled |
|---|---|---|---|---|---|
| lens front `a` | 0.881 | 0.295 | 0.897 | 0.300 | 0.98 |
| thickness `t` | 3.710 | 1.241 | 0.997 | 0.333 | **3.72** |
| front radius `R3` | 2.340 | 0.782 | 2.542 | 0.850 | 0.92 |
| back radius `R4` | 2.340 | 0.782 | 1.495 | 0.500 | **1.57** |
| cornea's radius `Rc` | 2.965 | 0.991 | 1.944 | 0.650 | 1.53 |
| `c4 − c1` | 0.714 | 0.239 | 1.545 | 0.517 | **0.46** |
| `c4 − c1` with the rat's cornea and `a` and the scaled Le Grand lens | | | 2.566 | | 0.28 |
| equivalent index; cortex | 1.665; 1.39 | | 1.42; 1.386 | | |

The scaled lens puts P4's mirror center 2.566 mm in front of P1's: **3.6 times** the rat's 0.714 (the lens alone), and 2.2 times it for the whole scaled
eye (1.545 against 0.714: the cornea's radius is also off). The Le Grand fractions used as fallbacks (thickness 0.333, front radius 0.85, back radius 0.50) would
give the rat a lens a quarter as thick and a mirror 1.6 times as curved as the measurements.

### The entry's lines

```json
"optics": {
  "lens_depth":        {"mean": 0.295, "sd": 0.052},
  "lens_thickness":    {"mean": 1.241, "sd": 0.146},
  "lens_front_radius": {"mean": 0.782, "sd": 0.087},
  "lens_back_radius":  {"mean": 0.782, "sd": 0.067},
  "lens_index":        {"mean": 1.665},
  "cortex_index":      {"mean": 1.39}
}
```

(lengths over `R` = 2.9905 mm, radii positive, indices unitless). **Measured, as far as the sources go:** nothing of this is a measurement of one eye of this
page's animals: the five lengths are a schematic eye's (Hughes: what was measured in his animals and what was fitted I could not see), cross-checked by
Chaudhuri's table and by Lozano's living and excised eyes. **Stand-ins:** the four widths (Lozano's relative spreads, older Brown Norways, with `R`'s from the
same cohort: **D**); `cortex_index` as the **surface** index (Hughes's cortex 1.39, a model value; it is close to the human's 1.386 but nobody
measured the rat lens's surface; **D**); `D` (assumed, 1.06 `R`). **Fitted:** `lens_index` 1.665 (Link's, to Hughes's power; Chaudhuri's measured-derived 1.685 is within 1.2 %).
**Reliability:** the lengths' means **C** (a secondary table, cross-checked by a primary study within 7 % of `R`); widths **D**; `lens_index` **C**; `cortex_index` **D**.

### Is P4 plausible in the rat, and what a tracker would need

**The mirror:** the lens's back surface is convex toward the vitreous with a radius of 2.3 to 2.6 mm (less than half Le Grand's 6.0 mm in millimetres, but 1.57 times
the scaled Le Grand radius: flatter in units of `R`), so, as in the human, it is a concave mirror seen from the cornea and makes a real, inverted P4; the lens is a nearly spherical ball
of about 4.6 mm across (derived), 62 % of the axial length. **Brightness by the model:** the surface reflectance is ((n₁ − n₂) / (n₁ + n₂))²: cortex 1.39 against vitreous
1.337 gives **3.8 × 10⁻⁴** (Le Grand's 1.386 against 1.336: 3.4 × 10⁻⁴), against P1's 2.5 × 10⁻² (the cornea, 1.38 against air; Le Grand's 2.5 × 10⁻²): **P4 / P1 = 1.5 %** (Le Grand 1.3 %), before the optics, which this page
did not trace. If the surface index were the equivalent 1.665 the reflectance would be 1.2 × 10⁻² (32 times more): that is the number nobody measured, and a smooth,
nearly parabolic gradient (Campbell 1984) means the surface index is lower than the equivalent one, so the model's 1.39 is a guess within a factor of 30.
**The pupil:** the page's physiological range, 0.65 mm (bright, anaesthetised albino) to 3 mm (dark-adapted albino, one number), is as seen from outside, so the entrance pupil
(the real one is 1 / 1.08 of it, `M` = 1.081 from `a` and `e`: 0.60 to 2.77 mm); the real pupil lies at the lens's front, 3.7 mm in front of
the mirror. P4's light passes the pupil twice, so, roughly, its power scales with the pupil's area, 21.6 times between the two ends: P4 is **much dimmer in bright light**, and a
tracker would be designed for the dark-adapted or drug-dilated eye (4.2 mm with tropicamide, the page). **Sensitivity:** 0.71 mm
(12.5 µm of P4 − P1 per degree, geometric), half a scaled primate's, with a prior that includes zero. **A tracker would need:** a dilated or dark-adapted pupil of 2 mm or
more, an infrared source and a camera that resolves a few micrometres in the eye plane (the P4 − P1 distance changes by 12.5 µm per degree), a **ray trace of the schematic eye**
(Hughes's, or Link's reduced eye with the 1.665 lens) for P4's real position and size (the geometry here is not), and a per-animal calibration of the gain. The plugin's Le
Grand gain (6.5 mm) would be 9 times too large in absolute terms. Albino and pigmented strains differ (the infrared pupil is bright in the albino, dark in the pigmented:
above), so a P4 detector is a different problem in each.

**Purkinje images in the rat.** **No tracker or study of P1 to P4 tracking was found in the rat.** One abstract: Mutti, Zadnik and Murphy 1998 (albino rats, 10 exposed to 19 days of continuous light and 10 controls)
"corneal curvature and lens curvature by Purkinje image photography", with a **posterior lens curvature** that flattened by 0.21 ± 0.22 equivalent mm in the exposed rats and did not change in the
controls: a posterior lens curvature from a Purkinje photograph can only be P4's (a reading; the abstract does not say which image), so P4 of the albino rat was photographed. The baseline radii,
the pupil and whether it was dilated are not in the abstract. Zoccolan et al. (above) use the corneal reflection (P1) with the pupil; **nothing read states P4's size, brightness or position in a rat**. Europe PMC's abstract search for "Purkinje" with rat, rats or rodent found only this and a mouse paper that uses P1 for OCT alignment.
Three ARVO abstract books (IOVS supplements of 1983, 1984, 1993) contain "Purkinje", "rat" and "lens curvature"; their text could not be opened (the full-text service returned errors): **not read, [open]**.

### Conflicts and [open]

- **Thickness 3.71 against 4.57 mm** (Hughes and Lozano and Twa): a 23 % difference in the lens, 15 % in the eye; as fractions of `R` it is 7 %. Age is the likely reason (10 to 28 months against Hughes's unknown age)
  but nothing read says the age of Hughes's animals: **[open]**.
- **Lozano's lens is not two spherical arcs**: with front and back radii of 2.42 and 2.62 mm two arcs meeting at an edge are at most 4.03 mm thick (derived), and the A-scan thickness is 4.57 mm: the in vivo thickness
  and the excised lenses' radii are not one lens, or the lens has a belt of parallel side: another reason the radii and thickness of this section are Hughes's.
- **Corneal radius 3.39 (Lozano's `K`, older Brown Norway) against 2.965 (Hughes) and 3.051 (Chaudhuri's)**: outside this section, but `c4 − c1` moves with it one to one (the table: 0.41 or −0.015 for Lozano's lens).
- **Lens index:** 1.5 (Hughes's core) and 1.665 to 1.685 (the equivalent) are two quantities, not a conflict; the **surface index**, the **gradient's centre and surface values** (Campbell 1984, Campbell and Hughes 1981), and the lens's **measured equatorial diameter** are **[open]**; Campbell and Hughes (1981) is a citation only.
  The nearest sourced stand-ins, named: cortex 1.39 (Hughes's model); diameter 4.58 mm (derived from Hughes's arcs).
- Not found: the posterior cornea's radius in Hughes's own eye (not in what I read of Link's table), a living-eye radius of either lens surface (Scheimpflug, OCT or MRI), the lens's age growth curve, Philipson's (1969) rat lens
  protein and index distribution (searched; not found as text), Cheng's rat lens work (no rat paper found).

### Sources for this section

How each was read: **full text** (read in full, or through a page summarizer that quoted it: said), **abstract only**, **secondary table**, **citation only**.

- **O1** Lozano DC, Twa MD. 2013. Development of a rat schematic eye from in vivo biometry and the correction of lateral magnification in SD-OCT imaging. *IOVS* 54(9):6446-6455.
  doi:10.1167/iovs.13-12575, PMC3787660. **Full text through a page summarizer** (Methods and Results passages quoted by it, two passes; Figure 2 and the tables not read; the publisher
  does not allow the XML download). Page source 6, which this supersedes.
- **O2** Bawa G, Tkatchenko TV, Avrutsky I, Tkatchenko AV. 2013. Variational analysis of the mouse and rat eye optical parameters. *Biomed Opt Express* 4(11):2585-2595.
  doi:10.1364/BOE.4.002585, PMC3829552. **Full text through a page summarizer; Table 1 (the rat) quoted: a secondary table** of values "obtained from Hughes, Campbell and Hughes, and Chaudhuri et al.".
- **O3** Link D, et al. 2011 (page source 2), the **full text read again through a page summarizer** for Section 2.3: the reduced schematic eye (rSRE), lens index 1.665 against Hughes's 1.5, power 299.995 against 300.705 D, "the small spherical
  inner-core structure (radius of 0.958 mm)". Its Table 1 was not re-opened (a browser check); the Hughes numbers are the page's earlier reading.
- **O4** Chaudhuri A, Hallett PE, Parker JA. 1983 (page source 7), abstract read again from Europe PMC (PMID 6666037): thicknesses and curvatures of enucleated eyes, indices at eight wavelengths, "equivalent" lens index from the back-vertex power assuming homogeneity, six rats. **Abstract only.**
- **O5** Campbell MC. 1984. Measurement of refractive index in an intact crystalline lens. *Vision Res* 24(5):409-415. PMID 6740962. **Abstract only** (Europe PMC). Campbell MC, Hughes A. 1981 (page source 15): **citation only**.
- **O6** Mutti DO, Zadnik K, Murphy CJ. 1998. The effect of continuous light on refractive error and the ocular components of the rat. *Exp Eye Res* 67(6):631-636. PMID 9990328. **Abstract only** (Europe PMC).
- **O7** Lamirande P, Gaffney EA, Gertz M, Maini PK, Crawshaw JR, Caruso A. A first passage model of intravitreal drug delivery and residence time, in relation to ocular geometry, individual variability, and injection location. arXiv 2404.04086.
  **Secondary compilation** (its rat table's lens diameter and thickness ranges; the citing numbers did not match its reference list in the HTML read): used only as the range above.
- Hughes 1979 (page source 1): **abstract only through a search summary**, unchanged. Mouse comparison, Remtulla and Hallett 1985 (page source 8): abstract only, not used here.

## The orbit's orientation (for orbit_deg)

*Added 2026-11-24, time-boxed (the PI: "another parameter of the head across species has to be the orientation of the orbit"; the task: the measured value, with
sources, in place of the stand-in "alpha minus 5°"). The orbit is the bony socket the lids and the skin around the eye open on; it is **not the eye's resting
direction**, which this page does not have ("The eye in the head" above: [open]). Angles are from straight ahead, lateral positive. The method, the definition and
the arithmetic are the mouse page's section of the same name; here only what the rat has.*

**In short.** Orbital convergence (the dihedral angle between the orbital margin plane and the midsagittal plane; 90° = the plane faces straight ahead): rat
**32°** (the comparative literature, Heesy 2004, in a secondary table, there named *Rattus rattus*) and **30.725°** (one Norway rat skull, measured in a second study);
the human **79.3°** (Heesy 2004). The margin plane's normal is **58.0° lateral** (59.3° from the second study), the human's 10.7°, so the rat's is **47.3° more lateral
than the human's** (48.6°), and 6.3° (8.1°) more lateral than the mouse's. **Proposed `orbit_deg`: h = 47.3 under (b), 58.0 under (a); v = 0, a stand-in: no orbit's
vertical angle was found.** Reliability **C** for h, **D** for v. Against the current stand-in (h 59°, which is the *mouse's* alpha of 64° minus 5°, v 0): (a) is 1.0° less, (b) 11.7° less.

### The numbers

| Quantity | Value | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|
| **Orbital convergence, rat** (the literature value) | **32°** | not seen | the angle between the plane through the orbital margin (orbitale superius, anterius, inferius) and the midsagittal plane; 3D landmarks from a MicroScribe stylus on skulls (as Kopania and Clark describe the studies they compare with) | Ng et al. 2010, Table 1, where the row is ***Rattus rattus*** (its footnote: the references "were mainly derived from the study by Heesy (2004)"); the same ≈32° is the literature axis of Kopania and Clark 2025, Fig. S2, where the point is labelled ***Rattus norvegicus*** (read off the plot, ±0.3°) | a secondary table through a page summarizer; the figure viewed. **Heesy 2004 itself not read** | C |
| same, **a skull measured in the second study** | **30.725°** | **1 skull**, Norway rat (Carnegie Museum CM:M:18603; one accession per species in Table S1; whether one or both orbits, and the age, sex and strain, are not stated) | a custom dihedral goniometer: three pins on the rim (orbitale superius, anterius, **posterius**, where Heesy's method uses the inferius) against the sagittal plane, digital protractor | Kopania and Clark 2025, Supplementary Table S1 (*Rattus norvegicus* row), Methods | the supplement read directly (xlsx), the Methods full text | C (n = 1, no spread) |
| **The human, the same source as the literature row** | **79.3°** | not seen | as the literature row | Heesy 2004, as the "sources" cell of the *Homo sapiens* row of Kopania and Clark's Table S1, and Ng et al. Table 1 | the supplement read directly; Ng's table secondary | C |
| **Orbital frontation and verticality** | **[open]**: Heesy's 2008 dataset (296 taxa, read as a GitHub copy through a summarizer) has no *Rattus*, no *Mus* and no *Homo*: its 22 rodents are squirrel-like. Kopania and Clark measured convergence only | | | | | |
| the eye's own direction, for contrast | **[open]** for the rat. The nearest sourced number is the azimuth of 62° "tabulated for rats and mice" (Walls 1942, from Johnson 1901) as the mouse page records it from Oommen and Stahl 2008: a citation of a citation, and the optic axis, not the orbit | | | the mouse page's rows | **citation only** | C |
| the palpebral fissure's direction | **[open]**: no source found | | | | | |

### The arithmetic

With `c` the convergence, the margin plane's normal is **90° − `c`** from the midsagittal plane (symmetric skull; the two orbits' normals diverge by 180° − 2 `c`):

| | Literature (32°) | Second study's skull (30.725°) |
|---|---|---|
| (a) 90° − `c` | **58.0°** (the two normals diverge by 116°) | **59.3°** (118.6°) |
| the human's, 90° − 79.3° | 10.7° | 10.7° |
| (b) rat minus human = 79.3° − `c` | **47.3°** | **48.6°** (a goniometer rat against Heesy's human) |

The rat's `c` is smaller than the mouse's (38.3° and 38.85°), so its orbit faces more to the side: by 6.3° (literature) or 8.1° (second study). Each is a single
value of a different kind (a literature mean, n unknown; one skull) and the mouse's has the same limits, so a difference of that size between the two species
is **a hint, not a result**. As on the mouse page, the azimuth `h` of the normal is larger than 90° − `c` when the normal also points up by `v`
(cos `c` = cos `v` sin `h`); the rat's, being the more lateral, is the more sensitive:

| `v` (the normal's elevation) | 0° | 10° | 20° | 22° | 28° |
|---|---|---|---|---|---|
| `h` for `c` = 32° | 58.0° | 59.4° | 64.5° | 66.2° | 73.8° |

Nobody measured the rat orbit's `v`, so (a) 58.0° is a floor for the azimuth and the table is a sensitivity, not a range of the rat.

### Proposed `orbit_deg`

| | h (lateral +) | v (up +) | from the stand-in (h 59°, v 0) |
|---|---|---|---|
| **(a)** the bony margin plane's normal | **58.0** (second skull 59.3) | **0**, a stand-in ([open]) | h −1.0° (+0.3°) |
| **(b)** that minus the human's 10.7° (the human = 0, 0) | **47.3** (second skull 48.6) | **0**, a stand-in ([open]) | h −11.7° (−10.4°) |

```json
"orbit_deg": {"h": 47.3, "v": 0.0}
```

(b) is the proposal the brief names; (a) would be `{"h": 58.0, "v": 0.0}`. **What (b) assumes** is what the mouse page says: the lids face along the margin plane's normal
offset by the human's 10.7° (the human's lids open straight ahead while its margin plane's normal is 10.7° lateral): a named assumption, untested, the offset a carried-over
human number (**D**). **(a)** assumes the lids face along the bone's normal. (a) is within 1° of the stand-in **by coincidence of sources**: the stand-in is the mouse's
optic axis (itself the rat's stand-in) minus 5°, and (a) is a skull measure of the rat; that is not a confirmation of either. `v` = 0 is the stand-in kept, not a measurement.
The rat's entry loads whichever is chosen: `orbit_deg` is its own key and does not depend on the page's stand-in alpha.

### [open], conflicts

- **Heesy 2004 itself** was not read; the rat's 32° rests on one secondary table (Ng) and on one plot's literature axis (Kopania and Clark). Its n, SD, and the animals are not known.
- **The species:** Ng's table names the row *Rattus rattus*; Kopania and Clark's plot labels the literature point *Rattus norvegicus*. Which species (and strain) Heesy measured is not known from what was read; the second study's skull is a Norway rat, 1.3° from the literature value.
- The 32° and 30.725° are shown, not averaged: a literature mean and one skull, different third landmark (inferius, posterius), no age, sex or strain for the skull.
- **The vertical** (frontation, verticality, the normal's elevation): not found; Heesy's 2008 data have no muroid. **The head plane** the renderer's `v` means is [open] (the mouse page).
- **The palpebral fissure's direction and the lids' offset from the bone**, and the rat's own eye direction at rest: not found. Hughes 1979 (the rat's visual field and eye position) and Hughes 1977 were not readable; Hughes 1979's abstract, seen through a search summary, says it covers the extent of the uniocular and binocular visual fields, with no numbers.

### Sources (orbit)

Read states as on the mouse page's *Sources (orbit)*, where the full citations are: OR1 Kopania and Clark 2025 (full text; Supplementary Table S1 read directly: *Rattus norvegicus* 30.725°, CM:M:18603,
orbitale posterius; *Homo sapiens* 79.3°, "Heesy 2004"; Fig. S2 viewed); OR2 Ng et al. 2010, Table 1 (*Rattus rattus* 32°, human 79.3°, through a page summarizer: secondary); OR4 Heesy 2004 (abstract only; the
numbers by citation only); OR5 Vega-Zuniga et al. 2013 (the definition, full text); OR6 Heesy 2008 dataset (a GitHub copy, through a summarizer: no *Rattus*). Not read: Hughes A. 1979 (above, source 1),
Hughes A. 1977, The topography of vision in mammals of contrasting life style: comparative optics and retinal organisation, in Crescitelli F (ed.), *The Visual System in Vertebrates*, Springer, pp. 613-756 (citation only, through OR1's supplementary reference list).

## 8. Second reading (2026-11-24)

An independent reader re-opened the sources. **All confirmed:** Link Table 1 (5.981, 2.965, 0.881); Loiseau Table 1; Wu Table 1
(5 weeks old); Zoccolan (2.623 mm from one animal; 6.438 ± 0.060); Schulz; the abstract of Lozano and Twa; Chui's F = 8.31.

## Reconciliation with the human page (2026-11-24, later)

The core's `docs/eye-population.md` and its `EyePopulation` (`eye_population.hpp`) moved the entry to the eye's rest center
`B` (README, *Reconciled with the human page*): `D` = 1.06 `R`, so with `R` 2.99 mm and `Rc` 2.965 mm (`cornea_radius`
0.991 `R`), `cornea_offset` is 0.069 `R` (0.21 mm), the cornea's center almost at `B`, and `pupil_distance` is
1.06 − 0.713 / 2.99 = 0.82 `R` (the two readings of the center of rotation above are both inside the width). **This entry is not
loadable, and its profile should be held back:** it has no `eye_distance` (nothing read gives one; a stand-in from the human's
5.34 `R` would be a made-up 16 mm), no `alpha_deg` (nor `kappa_deg`), no widths, and every number it has is reliability C or D.

**Superseded (2026-11-24, later; the PI: ship all six profiles with visible stand-ins).** The paragraph above says this entry should not be loadable; the PI decided otherwise, so the entry is in
`populations/species.json` and loads, **every number this page lacks a named stand-in** (`stand_ins` in the file, and the description). The rat's iris width (5.1 mm, three sources disagree), eyes' distance (the human's 5.51 `R` = 16.9 mm) and alpha (the mouse's 64° temporal, 22° above: the nearest sourced relative) are stand-ins, all widths the human's. Its `kappa_deg` (the pupil's axis against the line of sight) is not measured: the stand-in is `alpha_deg`'s numbers, the pupil on the axis. It is not a measured eye: the sourced numbers are in this page's table, and the file does not make a stand-in a measurement.
