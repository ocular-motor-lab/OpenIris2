# Ferret (*Mustela putorius furo*), adult

**Status:** 2026-11-24, draft, **thin**. Written from a time-boxed search (PubMed, Europe PMC, PMC full texts,
web search): the ferret's optics are sparsely published and most of the entry is [open]. A gap here means
*not found in this search*, not *known not to exist*; the unread leads are listed at the end. Conventions,
symbols (`L`, `Rc`, `a`, `D`, `W`, `α`, `IED`, `ρ`) and the reliability scale are the
[README](README.md)'s; the schema is
PLUGINS-SPEC 8.5.4.

> **Version 2 (2026-11-24, later).** In this page `R` means half the axial length `L/2` (3.5 mm), the pages' working scale, and every fraction below is over it. The entry in `populations/species.json` (added 2026-11-24, later, on named stand-ins) has, by the same rules, the globe's radius for its scale, **R = 3.39 mm** (the sclera's sphere about B through the limbus), `pupil_offset` +0.35 mm in place of the pupil's distance, and every fraction over that R: [README, Version 2](README.md#version-2-the-scale-is-the-globes-radius-2026-11-24-later). The JSON blocks on this page are earlier versions; the measured millimetres do not change.

## 1. In short

What has a measurement behind it (all in mm, the eye's own axes from the corneal apex):

- **`L` = 7.0** (SD 0.24, 22 ferrets, 44 eyes, B-mode ultrasound, anesthetized adults), so **`R` = 3.5 mm**,
  `sd_rel` 0.034. One paper, **abstract only: reliability C**. A second paper's eyeball diameter of 8 mm
  (an assumption in an eye-tracking analysis, no source given) disagrees: 8 mm against 7 mm.
- **`a` ≈ 1.31** (SD 0.16): the corneal surface to the lens's front, which contains the cornea's 0.34 mm
  and the anterior chamber; the pupil plane is taken at the lens's front (not stated in the abstract). **C.**
  Lens thickness 3.42 and lens-to-retina 2.26 (same paper). **The lens is 49 % of the axial length**
  (Le Grand's: 17 %).
- **Central corneal thickness 0.337** (±0.020, 8 ferrets, ultrasonic pachymetry), abstract only. **C.**
- **`IED` ≈ 22 mm**: two eye positions 1.1 cm to each side of a headset's center in two 56-day-old males
  (a constant in a tracking analysis; no n, no SD for it). **C.** It is 6.3 `R` (human 5.25).

What is a stand-in or [open]:

- **`Rc` [open]**: no keratometry or corneal curvature found. **`W` [open]**: no corneal diameter found.
- **`D` [open]**: no center of rotation, no two centers, no vertical/horizontal ratio found. The README's
  rule: `D` = 1.125 `R` = 3.94 mm, **[assumed], D**, the human's fraction carried over.
- **`e`** (entrance pupil's depth) is **1.15 mm** with the human's `Rc` fraction as a stand-in
  (`Rc` 2.28 mm), but it moves only from 1.07 to 1.15 mm for any `Rc` from 4 mm down to that, because the
  anterior chamber is so shallow. **Pupil distance `D − e` = 2.79 mm (0.80 `R`)**, resting on the assumed `D`.
- **`α` [open]**: the ferret has an area centralis and a visual streak, no fovea; the area centralis lies
  about 2.5 mm temporal to the optic disk, but where the eye's optic axis meets the retina was not found.

Where the ferret does not fit the model (each said again in section 5):

1. **Lateral eyes**: the eyes look about 45 to 54° to the side of a target in front of the nose, the
   binocular overlap is 64°, the blind area behind the head 89°.
2. **A lens that is half the eye**: 3.42 mm thick in a 7.0 mm eye, a scaled Le Grand lens would be 1.17 mm;
   Le Grand's lens (surfaces, index 1.42) does not scale to it, and the center of rotation (assumed 3.94 mm
   behind the apex) would lie inside the lens.
3. **An elliptical (horizontally ovoid) pupil**, a **tapetum** (eyeshine, not Le Grand's dark fundus), and
   **no fovea**.
4. The human fractions carried over for `Rc` and `W` are likely too small here (`W` = 3.4 mm beside a
   3.42 mm thick lens); they are named stand-ins, not estimates.

Nothing in the entry reaches A or B: the only biometry paper is paywalled and was read as an abstract.


![The ferret eye model drawn to scale from its entry](../images/eye-populations/ferret.svg)

*The ferret eye model to scale (`make_figures.py`, from `populations/species.json`; mostly stand-ins): the right eye from above and the two eyes in the head. Orange: stand-ins, the human's numbers carried over. The lids and the iris's root are the renderer's human ones, scaled by R / 12.33, not this species'.*

## 2. The entry (draft)

*Superseded in part (2026-11-24, later): the fields that depend on the rest center `B` and the human's vertical-to-horizontal ratio are in the last section, **Reconciliation**; this entry is as first drafted, from the spec of that morning.*

Fields with no measurement are the string `"[open]"` (not valid JSON on purpose); the stand-ins a renderer
would need are in the table after it. `radius`, `pupil_distance` and `eye_distance` are measured or derived
from measured numbers (C), `pupil_distance` also leans on the assumed `D`.

```json
{
  "name": "ferret",
  "description": "An adult domestic ferret (Mustela putorius furo). Draft: the radius, the pupil plane and the eyes' distance have a measurement behind them (reliability C); everything else is [open] or a named stand-in.",
  "radius":         {"mean_mm": 3.5, "sd_rel": 0.034},
  "pupil_distance": {"mean": 0.80, "sd": "[open]"},
  "cornea_offset":  {"mean": "[open]", "sd": "[open]"},
  "cornea_radius":  {"mean": "[open]", "sd": "[open]"},
  "iris_radius":    {"mean": "[open]"},
  "alpha_deg":      {"h": "[open]", "v": "[open]", "sd": "[open]"},
  "kappa_deg":      {"h": "[open]", "v": "[open]", "sd": "[open]"},
  "vertical_to_horizontal_ratio": {"mean": "[open]", "sd": "[open]"},
  "eye_distance":   {"mean": 6.3, "sd": "[open]"}
}
```

**Stand-ins**, if a renderer must have a value (all **D**: not measured for this species; `R` = 3.5 mm):

| Field | Stand-in | In mm | Why / source | Caution |
|---|---|---|---|---|
| `D` (apex to center of rotation) | 1.125 `R` | 3.94 | README rule: the human's fraction | [assumed]; Rc must stay below it for the cornea's center to be in front of the center of rotation |
| `cornea_radius` | 0.65 `R` | `Rc` 2.28 | the human's fraction (7.8/12) | no ferret number; may be too small |
| `cornea_offset` | 0.475 `R` | `D − Rc` 1.66 | follows from the two above | only while `Rc` < `D` |
| `iris_radius` | 0.49 `R` | `W/2` 1.72 (`W` 3.43) | the human's fraction | likely too small: see section 5 |
| `alpha_deg` | 5 nasal, 0 up, sd 2 | | the human's | not supported for this species |
| `kappa_deg` (the pupil's axis against the line of sight) | `alpha_deg`'s numbers | | the pupil on the axis; kappa is not measured for this species | |
| `vertical_to_horizontal_ratio` | 0.91, sd 0.04 | | the human's draft (itself unmeasured) | |
| widths of the fractions | 0.083 `R` (cornea offset, pupil distance) | | the human's drafts | |
| `eye_distance` sd | 0.30 `R` | 1.0 | 4.7 % relative SD of the *intranodal* distance (19.3 ± 0.9 mm, 4 ferrets) times 6.29 `R` | a different quantity; 4 young animals |

## 3. The numbers

Reliability per the README. **Read**: full text, abstract only, or citation only. Sources are in section 7.
Where a paper prints "±" without saying SD or SEM, the cell says so.

| Parameter | Symbol | Mean ± SD (mm or deg) | n (animals / eyes) | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|---|
| Axial length, anterior cornea to retina (M4) | `L` | **7.0 ± 0.24** (range 6.4 to 7.7) | 22 / 44 | B-mode ultrasound, anesthetized adults; sex, age, strain, sound speed not in the abstract | HG07 | abstract only | C |
| Axial length, "about 7 mm" | `L` | about 7 | none given | a book chapter's abstract, as reported by a search tool; probably HG07 restated | BSAVA09 | citation only | C, **not counted as a second study** |
| Eyeball diameter | 2 `R` | 8 (no SD) | 2 / 4 | **assumed** to place isodensity contours on a sphere; no source in the text | W25 | full text | D, **not used**; conflicts with `L` (see 6) |
| Corneal surface to anterior lens surface (M1) | `a` (approx.) | **1.31 ± 0.16** (1.0 to 1.7) | 22 / 44 | as above; includes the cornea's thickness | HG07 | abstract only | C |
| Axial lens thickness (M2) | | **3.42 ± 0.15** (3.2 to 3.7) | 22 / 44 | as above | HG07 | abstract only | C |
| Posterior lens surface to retina (M3) | | **2.26 ± 0.11** (2.1 to 2.5) | 22 / 44 | as above | HG07 | abstract only | C |
| Central corneal thickness | | **0.337 ± 0.020** (± as printed; if SEM, SD = 0.057) | 8 of 15 ferrets (aged 1.5 to 6 y, no sex or age effect) | ultrasonic pachymeter (Sonomed Micropach 200P+), living | MF06 | abstract only | C |
| Anterior corneal radius (both meridians) | `Rc` | **[open]** | | none found | | | |
| Corneal diameter, horizontal and vertical | `W` | **[open]** | | none found | | | |
| Anterior chamber depth alone | | **[open]** (only M1 above) | | | | | |
| Lens radii, lens index, aqueous index | | **[open]** | | none found | | | |
| Center of rotation | `D` | **[open]**; [assumed] 3.94 (1.125 `R`) | | none measured; a tracker fits a "pupil rotation radius" per animal but the text read does not report it | W25 | full text | D |
| Two centers, vertical to horizontal reach | `ρ` | **[open]** | | none found | | | |
| Retinal landmark: area centralis against the optic disk | | about 2.5 temporal to the disk (no SD) | 48 adult females, >20 weeks | flat-mounted retinas, ganglion cell density | I09 | full text | B |
| Angle alpha | `α` | **[open]** | | not measured; see 5 and 6 | | | |
| Interocular distance, between the eyes' positions | `IED` | **22** (2 x 1.1 cm from the headset's center; no SD) | 2 males, 56 d at start | "direct measurement" of the eyes' positions on a headset; whether eyeball center or apex is not stated | W25 | full text | C |
| Distance between the two optic nerve heads (intranodal) | not `IED` | 19.3 ± 0.9 (18.5 to 20.6) | 4 females, 66.5 ± 0.6 d, 521 ± 14 g | estimated from the perimetry set-up; **a different quantity** | M25 | full text | B |
| Horizontal visual field, resting head position | | binocular 63.7 ± 5.1°; each monocular 103.6 ± 2.7°; blind area behind 89.0 ± 2.9°; total 271.0 ± 3.9° | 4 / 8 (females, 66 d, anesthetized, atropine) | ophthalmoscopic reflex perimetry | M25 | full text | B |
| Resting direction of the eye (optic axis) | | target in front of the nose at 54.2 ± 6.3° (left eye), 44.8 ± 13.9° (right eye) from the eye's optical axis, on the horizontal | 5 datasets / 2 males | eye tracking, freely pursuing; circular median ± SD over datasets | W25 | full text | C |
| Retinal area (fixed, not corrected for shrinkage) | | 64 mm² | not stated | serial sections, solid geometry | H88 | full text | C, not used |
| Retina's diameter (flat) | | about 12.5 | not stated | HRP-filled retinas | V85 | abstract only | C, not used |
| Ganglion cell peak density, total | | 3300 to 5200 cells/mm²; 74,000 to 88,000 cells | 5 retinas for the totals; ranges only | Nissl, HRP | H85 | abstract only | C, not used |
| Eye saccade amplitude in freely moving ferrets | | median 11.76 ± 4.12° (left), 11.46 ± 5.65° (right); range 3.05° to 30.80° | 111 saccades, 5 datasets, 2 males | video pupil tracking | W25 | full text | C |

## 4. Derivation

Formulas as in the README. `n` = 1.336.

- **`R`** = `L`/2 = 7.0/2 = **3.5 mm**. `sd_rel` = 0.24/7.0 = **0.034**. The SD is across 44 eyes of 22
  animals, not a standard error; the paper (abstract) does not separate the two eyes of an animal, so the
  between-animal SD may differ a little.
- **`a`** = M1 = **1.31 mm** (0.374 `R`; human 0.30). It is the apex to the lens's front; if the iris sits
  a little in front of the lens, `a` is a little smaller. Width of the fraction, the relative SDs of the
  part (0.16/1.31 = 0.122) and of `R` (0.034) in quadrature: 0.127, so 0.374 × 0.127 = **0.048 `R`**;
  overstated if M1 and `L` correlate (same eyes). Sum check: 1.31 + 3.42 + 2.26 = 6.99 mm, the paper's M4.
- **Entrance pupil `e`** = 1 / (n/`a` − (n − 1)/`Rc`) with `Rc` unknown, so over a range:

  | `Rc` (mm) | `e` (mm) | `D − e` (mm), `D` = 3.94 | `D − e` in `R` |
  |---|---|---|---|
  | 2.28 (the human's fraction) | 1.147 | 2.79 | 0.797 |
  | 3.0 | 1.102 | 2.84 | 0.810 |
  | 4.0 | 1.069 | 2.87 | 0.820 |
  | flat | 0.981 (= `a`/n) | 2.96 | 0.845 |

  So `pupil_distance` = **0.80 `R`** (the first row) is set by the assumed `D` and by `a`, and hardly at all
  by the unknown `Rc`. The measured part of its width is only `a`'s: about 0.04 `R`; `D`'s own width is
  unknown, so `sd` stays [open].
- **`D`** = 1.125 `R` = **3.94 mm** [assumed, D]. The lens then spans 1.31 to 4.73 mm behind the apex, so
  the assumed center of rotation lies **inside** the lens; there is no measurement to say whether it does.
- **`cornea_offset` = `D − Rc`**: [open] with `Rc`; with the stand-in 1.66 mm (0.475 `R`). It is negative
  for `Rc` above 3.94 mm, which the data cannot exclude; `D` and `Rc` need measuring together.
- **`W`** [open]. **`α`** [open]; the only geometry is that the area centralis is about 2.5 mm temporal to
  the disk. *If* the optic axis met the retina at the disk (Wallace et al. assume this to place the
  ganglion-cell map: the optical axis of the lens through the center of the optic disc), 2.5 mm on a
  3.5 mm radius is 41° (36° on their 4 mm), not an alpha anyone would call small. That is an assumption
  chained to a stand-in, **not used**.
- **`IED`** = 22 mm / 3.5 = **6.29 `R`** (human 5.25 `R`). The 22 mm is my doubling of the paper's 1.1 cm
  lateral offset of each eye's position. Width [open]; the intranodal 19.3 mm is smaller than this IED, as
  it should be if the optic discs lie nasal to the eyes' centers or the eyes turn out, but the offset
  between the two quantities is unmeasured.
- **`ρ`** [open].

## 5. Known, noted only (out of scope for the first plugin)

- **Pupil:** horizontally ovoid (Holmberg et al. 2008; "decreasing light exposure and bleaching of the rod
  photopigment during daylight hours"); the normal ferret eye's photograph is captioned "elliptical pupil
  and domed cornea" (Myrna and Di Girolamo 2019). The slit's axis is **horizontal**; its dimensions in
  light and dark, and the pupil in infrared or dim light, are **[open]**. Wallace et al. found the pupil
  edge smooth (no ruff) and, in their infrared eye videos, the pupil-iris contrast too low for automatic
  boundary finding, so the boundary was marked by hand in every analyzed frame (their eye-camera images; the text does not
  say what light was used).
- **Lids:** palpebral fissure length and height **[open]**.
- **Eyes in the head:** "laterally placed in a deep, open orbit approximately 32 degrees off midline, ...
  a visual field of about 270 degrees, stereopsis limited to about 40 degrees" (Holmberg et al., a
  textbook, no primary source cited there). Measured: field of 271° and a binocular overlap of 63.7°
  (Morris et al. 2025, atropinized anesthetized 66-day-old females). From those means, each eye's
  horizontal field is 63.7 + 103.6 = 167.3° wide and its center is 51.8° lateral of the midline (my
  arithmetic; the field's center, not the optic axis). The eye tracking of Wallace et al. puts a target in
  front of the nose at 45 to 54° from the eye's optical axis. The two measures agree with each other
  (about 45 to 54°) and not with the textbook's 32°. Elevation of the optic axis: **[open]**; the head's
  resting position in the perimetry had the nasal bones' dorsal bridge pointing down about 40° from
  horizontal.
- **Retina:** an area centralis and a prominent horizontal **visual streak** (Henderson 1985, Vitek et al.
  1985, Isayama et al. 2009), **no fovea**: the retinal landmark a gaze model would use is the area
  centralis, 2.5 mm temporal to the disk; the streak is a horizontal band in the nasal retina that
  grazes the disk and crosses the area centralis (Isayama et al.). The ferret's retinal magnification is
  lower than the cat's (Isayama et al.); no number found.
- **Fundus:** the ferret has a tapetum (Holmberg et al.: "similar to that in the dog"), so a ferret pupil
  may show eyeshine (my inference, not stated in a source); Le Grand's dark fundus would be wrong for it.
- **Eye movements:** saccades in the freely moving ferret are small (median about 11.5°, up to 31°) and
  come with head turns, followed by counter-rotation (Wallace et al. 2025). Ferret OKN gain is about twice
  the cat's at 100°/s (Hein et al. 1990, abstract).
- **How the ferret eye differs from a scaled Le Grand eye** (R = 3.5 mm, scale 3.5/12 = 0.29):

  | Part | Ferret (mm, % of `L`) | Le Grand scaled (mm) | Note |
  |---|---|---|---|
  | cornea + anterior chamber (`a`) | 1.31 (19 %) | 1.05 | slightly deeper |
  | lens thickness | 3.42 (49 %) | 1.17 | 2.9 times thicker |
  | lens to retina (vitreous) | 2.26 (32 %) | 4.78 | half |

  The renderer's lens (radii 10.2 and 6.0 mm at human size, index 1.42) scaled by 0.29 gives a 1.17 mm
  lens; it cannot also be made 3.42 mm thick without new surfaces, and the ferret lens's radii and index
  are **[open]**. The renderer's cornea (index 1.3771) and aqueous (1.3374) are Le Grand's; none is
  measured for the ferret. A refraction check exists only as a textbook line, "moderately hyperopic
  (approximately 7 D)" (Holmberg et al.; **citation only**, no primary source there, in no mean here): a
  model eye built from the numbers above should be tested against it.

## 6. [open]

1. **`Rc`** (both meridians) and **`W`** (corneal diameters): nothing found. Candidates unread: Miller 1997,
   Good 2002, Montiani-Ferreira 2009 (BSAVA), Williams' exotic-pet ophthalmology, Banks 2015's supplement.
2. **Center of rotation, two centers, `ρ`:** nothing found. The tracker of Wallace et al. fits a rotation
   radius per animal from landmarks (its method is in the supplement of an earlier rat paper), and its
   values for the ferret are not in the text read.
3. **`α`:** the optic axis's retinal point against the area centralis. Nothing found.
4. **Conflict, eyeball size:** `L` 7.0 mm (ultrasound, cornea to retina) against 8 mm "eyeball diameter"
   (Wallace et al., an assumption, no source in the text read). An outer diameter (sclera, 0.3 to 0.5 mm
   per wall) could explain part of it, but this is a guess; `R` = 3.5 stays, 4.0 is the alternative.
5. **`IED`:** one headset constant from two 56-day-old males; the eyes' centers in adults, and their SD,
   are **[open]**. The intranodal 19.3 mm is not an `IED`.
6. **Age:** HG07's animals are "adult" (age not in the abstract); the perimetry (66 d) and the
   eye-tracked animals (56 d at the start) are young, though Morris et al. call theirs adults. At what age the
   ferret eye stops growing was not found. Strain and sex of HG07's ferrets: not in the abstract.
7. **Method details of the abstract-only papers:** the sound speed used by HG07 (A- or B-mode readings in a
   small eye depend on it, and on whether M4 ends at the retina's inner or outer surface), SD against SEM
   for MF06.
8. **Pupil** in infrared, dim light and light; **lid aperture**; **elevation** of the optic axis; the lens's
   and aqueous's refractive indices; the posterior cornea.
9. **Leads from the brief that found nothing:** a ferret form-deprivation or emmetropization myopia paper
   (PubMed and Europe PMC searches returned none; the search was not exhaustive); a ferret schematic eye
   or retinal magnification factor; a Chapman/Stryker or Law/Constantine-Paton paper with eye position or
   the visual axis; a scleral-coil or video estimate of the ferret's center of rotation.

## 7. Sources

1. **HG07.** Hernández-Guerra AM, Rodilla V, López-Murcia MM (2007) Ocular biometry in the adult
   anesthetized ferret (*Mustela putorius furo*). *Vet Ophthalmol* 10(1):50-52.
   doi:10.1111/j.1463-5224.2007.00500.x, PMID 17204128. **Read: abstract only** (the PubMed record).
2. **MF06.** Montiani-Ferreira F, Mattos BC, Russ HH (2006) Reference values for selected ophthalmic
   diagnostic tests of the ferret (*Mustela putorius furo*). *Vet Ophthalmol* 9:209-213.
   doi:10.1111/j.1463-5224.2006.00475.x, PMID 16771755. **Read: abstract only.**
3. **W25.** Wallace DJ, Voit KM, Martin Machado D, Bahadorian M, Sawinski J, Greenberg DS, Stahr P,
   Holmgren CD, Bassetto G, Rosselli FB, Koseska A, Fitzpatrick D, Kerr JND (2025) Eye saccades align
   optic flow with retinal specializations during object pursuit in freely moving ferrets. *Curr Biol*
   35:761-775.e10. doi:10.1016/j.cub.2024.12.032, PMID 39909033 (author manuscript PMC13644646).
   **Read: full text** (the author manuscript, methods and table of statistics).
4. **M25.** Morris JM, Fernández-Juricic E, Plummer CE, Moore BA (2025) Visual field of the ferret
   (*Mustela putorius furo*), rat (*Rattus norvegicus*), and tree shrew (*Tupaia belangeri*). *J Vis*
   25(13):8. doi:10.1167/jov.25.13.8, PMID 41235870 (PMC12629130). **Read: full text** (the supplement
   not read).
5. **I09.** Isayama T, O'Brien BJ, Ugalde I, Muller JF, Frenz A, Aurora V, Tsiaras W, Berson DM (2009)
   Morphology of retinal ganglion cells in the ferret (*Mustela putorius furo*). *J Comp Neurol*
   517:459-480. doi:10.1002/cne.22145, PMID 19790267 (PMC3371377). **Read: full text.**
6. **H85.** Henderson Z (1985) Distribution of ganglion cells in the retina of adult pigmented ferret.
   *Brain Res* 358:221-228. doi:10.1016/0006-8993(85)90966-7, PMID 4075115. **Read: abstract only.**
7. **H88.** Henderson Z, Finlay BL, Wikler KC (1988) Development of ganglion cell topography in ferret
   retina. *J Neurosci* 8(4):1194-1205, PMID 3357016. **Read: full text** (the authors' PDF,
   finlay.psych.cornell.edu/files/2015/06/HendersonJN88-1gkakgb.pdf); only the retinal area was used.
8. **V85.** Vitek DJ, Schall JD, Leventhal AG (1985) Morphology, central projections, and dendritic field
   orientation of retinal ganglion cells in the ferret. *J Comp Neurol* 241:1-11.
   doi:10.1002/cne.902410102, PMID 4056111. **Read: abstract only.**
9. **HMM08.** Holmberg BJ, Maggs DJ, Miller PE (2008) Ophthalmology of exotic pets. In: Maggs DJ, Miller PE,
   Ofri R (eds) *Slatter's Fundamentals of Veterinary Ophthalmology*. Saunders/Elsevier.
   doi:10.1016/B978-072160561-6.50023-X (PMC7149741). **Read: full text** (the ferret section). A textbook:
   the orbit's 32°, the 270° field, the ovoid pupil, the tapetum and the 7 D are stated without a primary
   citation in the passage.
10. **MG19.** Myrna KE, Di Girolamo N (2019) Ocular examination and corneal surface disease in the ferret.
    *Vet Clin North Am Exot Anim Pract* 22:27-33. doi:10.1016/j.cvex.2018.08.004 (PMC7110472).
    **Read: full text** (a review; it repeats MF06's Schirmer and IOP values, gives no dimensions).
11. **B15.** Banks MS, Sprague WW, Schmoll J, Parnell JAQ, Love GD (2015) Why do animal eyes have pupils of
    different shapes? *Sci Adv* 1(7):e1500391. doi:10.1126/sciadv.1500391 (PMC4643806). **Read: main text
    only**; it does not mention the ferret; the species table in the supplement was **not read**
    **[open]** whether it lists the ferret.
12. **BSAVA09.** Montiani-Ferreira F (2009) chapter 29 of *BSAVA Manual of Rodents and Ferrets*,
    doi:10.22233/9781905319565.29. **Read: citation only**, a search tool's summary of its abstract (the
    ferret globe is small, axial length about 7 mm); the page returned HTTP 403, so the chapter was not opened.
13. Hein A, Courjon JH, Flandrin JM, Arzi M (1990) Optokinetic nystagmus in the ferret. *Exp Brain Res*
    79:623-632. doi:10.1007/BF00229330. **Read: abstract only**; no eye geometry.
14. Checked, nothing for the model: Zahs KR, Stryker MP (1985) *J Comp Neurol* 241:210-224 (LGN map,
    abstract only); Calderone JB, Jacobs GH (2003) *Vis Neurosci* 20:11-17 (ferret cones, abstract only);
    Ye Y et al. (2020) *Transl Vis Sci Technol* 9(3):1 (clearing intact ferret eyes, full text, no
    dimensions).

*Unread leads:* Miller PE (1997) Ferret ophthalmology, *Semin Avian Exotic Med* 6:146 (cited in HMM08);
Good KL (2002) Ocular disorders of pet ferrets, *Vet Clin North Am Exot Anim Pract* 5:325; Williams DL,
*Ophthalmology of Exotic Pets* (2012).

## Pupil size: minimum and maximum

*Added 2026-11-24, from the pupil-size brief; a time-boxed search (PubMed, Europe PMC, PMC full texts, web search).*
**Result: no ferret minimum or maximum pupil size, in millimetres or in any other unit that a fraction of `R` can be made
from, was found. Both are [open].** What is sourced is the shape (horizontally oriented, an oval or slit, no axes), one
spread of the pupil's size in millimetres in awake head-fixed ferrets (an SD, no mean), and the name of the mydriatic (1 %
tropicamide, no size). The entry's two lines below hold **the human's fractions as a named stand-in (D)**, because the
README's rule gives a field with no source the human's value; they are not a ferret estimate.

### The numbers

Reliability per the README. **Read** says how each source was read. Sources are at the end of this section.

| Parameter | Mean ± SD | n (animals) | Method and light | Source | Read | Rel. |
|---|---|---|---|---|---|---|
| Pupil shape, at rest or in light | horizontally oriented oval or slit ("horizontally ovoid", "horizontal slit that quickly responds to light", "elliptical pupil"); **no axes, no size** | none given | descriptive text and a photograph; light not stated | HMM08, vdW20, MG19 | full text (all three; textbooks and a review, no primary source cited for the shape) | C |
| Pupil shape "when in miosis" | "oval, horizontally oriented", a brown-eyed ferret (a figure caption) | 1 photograph | clinical photograph | a Springer chapter, doi 10.1007/978-3-030-81273-7_14 | **citation only**: a search tool quoted the caption; the chapter is paywalled and was not opened; the book is not identified | C, not counted |
| Pupil shape fully dilated | **[open]** | | | none found | | |
| **Minimum**: fully constricted, bright light | **[open]** | | | none found | | |
| **Maximum, physiological**: dark | **[open]** | | | none found | | |
| **Maximum, pharmacological** | size **[open]**; the drug: topical 1 % tropicamide ("for mammals", and for the ferret's fundus examination), no ferret size or time course | none | clinical examination | HMM08, vdW20 | full text | C (the drug), size [open] |
| Spontaneous pupil spread, awake head-fixed | SD of the pupil's size during a recording, **median 0.4 mm** over 79 neurons whose activity depended on the pupil and **0.2 mm** over 35 that did not (rank-sum p = 1e-5); a median over neurons of a within-recording SD, **not an SD across animals** | the 114 neurons (79 + 35) are from 3 ferrets by my reading of the paper's n (5 young adult ferrets in all: 4 males, 1 female, Marshall Farms) | infrared video of one eye, CCD camera 10 cm from the eye; pupil = the **minor axis** of an ellipse fitted to the pupil, in mm from each animal's eye width (the width in mm and the factor are not given); constant ambient light, a ring light set each day to about **1500 lux at the eye** to give the largest dynamic range, plus infrared LEDs | S20 | full text of the bioRxiv v1 **through a fetch tool's extraction** (the numbers 0.4, 0.2, 79, 35 and 1500 lux came twice, consistently); the published version was not opened | C |
| Pupil size, freely moving | "mean ± SD" in a figure file (Extended Data Fig. 4-2); **unit not seen**; text says larger during the task than hand-held | 5 adults (3 males, 2 females, 1 to 5 y), 2 with eye cameras | head-mounted infrared cameras at 80 Hz, pupil ellipse by DeepLabCut; room light not stated | Z26 | full text without the extended data | D, **not used** (no number seen) |
| Pupil in infrared | the pupil-iris contrast too low for automatic finding; boundary drawn by hand in each frame | 2 | head-mounted infrared eye cameras (850 nm LEDs) | W25 | full text | C (as in section 5) |
| Pupil under anesthesia | larger with a higher isoflurane dose; **no values in the abstract** | 8 ferrets (and 8 rats) | isoflurane at 0.8, 1.0, 1.5 and 2.0 MAC | I99 | abstract only | C, **not used** (anesthetized: neither end of the physiological range) |
| Pupil relative to the eye (iris, cornea, axial length) | **[open]** | | none found | | | |
| Hippus as a fraction of the pupil | **[open]**; S20's 0.2 to 0.4 mm is a spread in mm with no mean to divide by | | | | | |

**The shape, checked.** The brief asked whether the constricted pupil is a vertical slit, as in the cat. **No text read says
so.** The three read say horizontal (an oval or slit), and the one caption that says "in miosis" (citation only) says
horizontal too. Nothing read gives a width and a height in either light, so the area-equivalent diameter below cannot be
computed; S20's "minor axis" would be the pupil's **height** if the pupil is horizontally oval in their image (my
inference), and it is a spread, not a size. M25 atropinized its ferrets (0.2 mg/kg subcutaneous, with ketamine) and says it
did not measure the pupil's diameter, so the field results say nothing of it. **Growth:** not found; S20's animals were
young adults, Z26's 1 to 5 years, neither gives a pupil size.

**A trap for the next reader.** A search tool's summary attributed a baseline "about 4.5 mm" pupil to a ferret
pupillometry paper (Montes-Lourido et al. 2021, *Sci Rep*, PMC7862232). The full text, read, is about **guinea pigs**
(the word ferret is not in it); the 4.5 mm is theirs and is **not** a ferret number.

### Derivation to the entry

- **Area-equivalent diameter** (README): `d_eq = sqrt(width × height)`, the diameter of the circle with the pupil's area
  (for an ellipse of axes `w` and `h`, area `π w h / 4` = `π d_eq² / 4`). It needs both axes at the same light; none
  was found, so **no equivalent is computed**, and when one is, it is an equivalent of an oval, said as such.
- **Fraction:** `pupil_min` or `pupil_max` = `d_eq / R`, `R` = 3.5 mm; its width the relative SD of the pupil's
  measurement and `sd_rel` of `R` (0.034) in quadrature, `fraction × sqrt((sd_d / d)² + 0.034²)`. No `d` and no
  `sd_d` exist for the ferret, so none is computed.
- **The stand-in (the README's rule, D):** the human's `pupil_min` 0.169 and `pupil_max` 0.678 with the human's width, 0
  (`docs/eye-population.md`: 2 mm and 8 mm over `R` = 11.8 mm, 2 / 11.8 = 0.169 and 8 / 11.8 = 0.678, "the usual
  textbook range; no source read yet"). On the ferret's `R`: 0.169 × 3.5 = **0.59 mm** and 0.678 × 3.5 = **2.37 mm**,
  diameters of a circle. A width of 0 means **none known**, as on the human's page. **Caution:** this is a scaled human
  pupil range, itself a textbook figure, on an eye whose pupil is a horizontal oval and whose lens is half the globe
  (section 5). **No source read says whether 0.59 and 2.37 mm are too small, too large or about right**; the entry
  gives no ferret information through them. If a human range on a ferret is not wanted, the fields stay [open] and
  the entry stays unloadable, as the Reconciliation section already says it is.

```json
"pupil_min": {"mean": 0.169, "sd": 0.0},
"pupil_max": {"mean": 0.678, "sd": 0.0}
```

(Stand-ins, D: the human's; the pupil finder's limits derived from them would be 0.59 and 2.37 mm of diameter, which is
not a ferret finding.)

### [open] and where to look

1. **A ferret pupil in millimetres at each end**, in light and in the dark: not found. **Nearest relatives read: none.**
   The cat page had no pupil-size section when I looked; the sea otter, a mustelid
   (Strobel et al. 2020, *J Comp Physiol A* 206:767, PMID 32666146, "pupil size range in two living sea otters",
   **abstract only, no numbers in it**) has a very different eye, and is no stand-in.
2. **Leads, unread, most promising first:** (a) the **published** Schwartz et al. (J Neurophysiol, doi
   10.1152/jn.00595.2019, PMC6985860, not open for XML) whose Figure 6A shows the pupil-size distribution of three
   recordings (the preprint legend names it, gives no values) and whose eye widths set the mm scale; (b) Zhu et al.
   2026, Extended Data Fig. 4-2 (pupil size mean ± SD, unit unseen); (c) Imai et al. 1999 full text (the pupil's
   diameter against isoflurane dose, anesthetized, may be in mm); (d) Banks et al. 2015's **supplement** (a species
   table; HTTP 403 from the publisher and not reachable through PMC; unknown whether it lists the ferret);
   (e) Lu et al. 2018 (*J Neurosci*, doi 10.1523/JNEUROSCI.2118-18.2018, ferret pupillometry, not open); (f)
   Montiani-Ferreira 2009 (BSAVA chapter), Miller 1997, Good 2002, Williams 2012, as in section 6; (g) a ferret
   chromatic or light-reflex pupillometry paper, if one exists: none surfaced in PubMed (7 hits for ferret with pupil,
   pupillary, mydriasis or miosis in the title or abstract, none reporting a size in mm) or Europe PMC.
3. **The slit's two axes at each end and whether it stays horizontal as it narrows:** only the caption
   (citation only) says it does.

### Sources for this section

- **HMM08, MG19, W25, M25:** as in section 7.
- **vdW20.** van der Woerdt A (2020) Ophthalmologic diseases of small mammals. In: *Ferrets, Rabbits, and Rodents*,
  Elsevier. doi:10.1016/B978-0-323-48435-0.00040-X (PMC7258699). **Full text** (the ferret paragraph: horizontal slit,
  1 % tropicamide).
- **S20.** Schwartz ZP, Buran BN, David SV (2019 preprint; published 2020) Pupil-associated states modulate excitability but
  not stimulus selectivity in primary auditory cortex. bioRxiv 10.1101/619619 v1; *J Neurophysiol* 2020,
  doi:10.1152/jn.00595.2019. **Full text of the preprint through a fetch tool**, not a raw read; the published version
  not opened. The same lab's description of the ring light, about 1500 lux at the eye, is also in Saderi D, Schwartz ZP,
  Heller CR, Pennington JR, David SV (2021) *eLife* 10:e60153 (PMC7909948), **full text**, which gives no pupil size in mm.
- **Z26.** Zhu et al. (2026) Heading and then saccades predict visual discrimination decisions in freely moving ferrets.
  *eNeuro*, doi:10.1523/ENEURO.0124-26.2026 (PMC13197153). **Full text, extended-data legends only.**
- **I99.** Imai A, Steffey EP, Farver TB, Ilkiw JE (1999) Assessment of isoflurane-induced anesthesia in ferrets and
  rats. *Am J Vet Res* 60:1577-1583, PMID 10622172. **Abstract only.**
- Read and found to hold no ferret pupil size: Klaver et al. 2023 (*Cereb Cortex*, ferret arousal by pupil, pupil in
  pixels, PMC10267643, full text); Nature Commun 2018 on pupil-linked arousal and the ferret's pulvinar (PMC6018110, full
  text, no mm); Montes-Lourido et al. 2021 (guinea pig, see above).

## Iris radius and the limbus

*Added 2026-11-24 from the iris-radius brief; a time-boxed search (PubMed and Europe PMC queries, PMC full texts, web
search). **Result: no ferret corneal (limbal) diameter, horizontal or vertical, and no palpebral fissure length or
height was found, so `W` is still [open].** What was found concerns the lids and the sclera: no number for the first,
one photographic measurement for the second. The page's `W` row was not wrong (it said [open]); the stand-in `iris_radius`
of 0.49 `R` in section 2 is the human's old fraction, superseded by the Reconciliation section's current one (0.50 `R`);
neither was changed.*

### The numbers

Reliability per the README. **Read** says how each source was read; sources are at the end of this section.

| Parameter | Mean ± SD | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|
| Corneal (limbal) diameter, horizontal | **[open]** | | none found | | | |
| Corneal (limbal) diameter, vertical | **[open]** | | none found | | | |
| Palpebral fissure, length (canthus to canthus) and height | **[open]** | | none found | | | |
| Iris's own width (the iris root to the pupil) | **[open]** | | none found | | | |
| Corneal size, qualitative | "large" against dog and cat, as in species adapted to night vision; **no number** | none given | a textbook chapter's sentence, as quoted by a search tool; a second search-tool summary of the BSAVA chapter says a relatively large lens and a wide cornea | Springer chapter doi 10.1007/978-3-030-81273-7_14; BSAVA09 | **citation only** (both chapters paywalled or HTTP 403; not opened) | D, not counted |
| Upper lid margin against the limbus | rests "at the level of the superior perilimbal cornea" (methods) and "just rostral to limbus" (limitations): a **position, no distance**; one sentence for tree shrews, rats and ferrets together; the lower lid was left alone, its position not given | 4 ferrets in the study (the sentence is not per species) | ophthalmoscopic reflex perimetry, **anesthetized, atropinized**, the upper lids positioned by hand | M25 | full text | C |
| Exposed sclera, ferret and polecat | the authors' words: "barely exposed scleral portions" (the smallest eyes of their sample); **no fraction, no mm** | 15 photographs per taxon | discussion text of a photographic study (below) | C23 | full text (the PMC text; the 2024 correction read separately) | C |
| Scleral brightness (visible sclera with its conjunctiva), grey levels (8-bit, my reading) | **128.3** domestic ferret (**corrected value**; the printed Table 1 says 107.9); polecat 146.93 (printed 124.6). No SD for the species | 15 photographs of adult-looking domestic ferrets (albinos and brachycephalic breeds left out; one eye per photograph; polecat photographs pooled over *M. putorius* and *M. eversmanni*) | ImageJ grey-level profiles of web photographs in visible light; the mean of the lowest and highest grey value of the sclera per photograph; limbus, reflections and shadows avoided | C23, C24 | full text of both | C |
| Highest iris-to-sclera contrast (HC), grey levels | **113.07** domestic ferret (polecat 133.34, corrected from 132.67). No SD for the species | same photographs | the greatest grey-level contrast between visible sclera and iris, per photograph (the formula is not spelled out in the text read; my reading: a difference of grey levels, since the rabbit's 184.5 sits beside its brightness of 205) | C23, C24 | full text of both | C |
| The same two, for comparison (printed, uncorrected table, other taxa) | cat 161.4 and 49.9; wildcat 169.3 and 56.9; dog 171.9 and 122.2; wolf 142.4 and 84.3; rabbit 205.0 and 184.5 (brightness, then HC) | 15 to 25 photographs each | as above | C23 | full text | C |
| Iris colour | "heavily pigmented" in most ferrets, thin; red-pink in albinos (a figure legend and text of a chapter, as quoted by a search tool) | none given | clinical description | Springer chapter doi 10.1007/978-3-030-81273-7_14 | **citation only** | D, not counted |
| Iris against sclera, **infrared** | **[open]**. The one infrared statement found is about the pupil: in the ferret eye videos (850 nm LEDs) the pupil-iris contrast was too low for automatic boundary finding, so the boundary was drawn by hand; the text read says **nothing about the limbus or the sclera** | 2 ferrets | head-mounted infrared eye cameras | W25 | full text (section 5), re-checked in part through a fetch tool (the first 100,000 of 188,300 characters) | C |
| Ocular (axial) diameter, secondary | 7.5 (no SD) | none given | a species mean from a compilation, printed in Table 1 of C23 | H04 via C23 | **citation only** (H04 not opened) | C, **not used**: HG07's 7.0 mm (22 ferrets) stays; 3.75 mm as `R` would make every fraction below 7 % smaller |

### Derivation

`iris_radius` = (`W` / 2) / `R`, its SD the relative SD of `W` and of `R` (0.034) in quadrature, `fraction × sqrt((sd_W / W)² + 0.034²)`.
**With no `W`, neither is computed.** Checks the brief asks for, and what they come to:

- **Limbus against `Rc` and `R`:** needs `W` and `Rc`, both [open]; the only bound that holds without them is `W` < 2 `R` = 7.0 mm.
- **Horizontal against vertical:** no vertical diameter, so whether a circle describes the ferret's cornea is **[open]**; the pupil is a horizontal oval (section 5), and
  a horizontally oval cornea would not be a surprise, but no source read says so.
- **Angles** (the README's `φ` about the cornea's center and `θ` from the rest center, and the fissure in degrees): none can be
  computed without `W`, `Rc` and the fissure's length and height. No source gave an angle for the cornea or the fissure.
  The only angular figures on this page are the visual-field widths of M25 (section 5: 63.7° binocular, 103.6° monocular per side): they are the **retinal
  field through a dilated pupil with the upper lid held at the limbus**, an upper bound on what the opening lets in, **not** the fissure in degrees.
- **The stand-in** (README rule, **D**): the human's 0.50 `R` (`W` = 3.5 mm on `R` = 3.5 mm), with its width 0 meaning *none known*. It is not a ferret
  estimate. What little is said about the ferret's cornea points the other way (large against dog and cat; the lid at the
  perilimbal cornea), but **by how much is unknown**, and nothing here corrects the stand-in; section 5 already calls it likely too small.

```json
"iris_radius": {"mean": "[open]", "sd": "[open]"}
```

(Loadable stand-in, D, not a ferret finding: `"iris_radius": {"mean": 0.50, "sd": 0.0}`.)

### Visibility

**Is the limbus visible in a living ferret, and if not, why?** The evidence is thin and indirect; what it supports:

1. **The limbus exists** (the conjunctiva ends at the corneal limbus; the cornea has a limbal edge, as in every mammal); only its size is [open].
2. **The lids leave little sclera.** The one sentence that bears on it from the ferret's own anatomy is a methods sentence: in an anesthetized ferret the
   upper lid margin was set at the perilimbal cornea, i.e. the sclera above the cornea is not exposed with the lid there (M25; shared with the rat
   and tree shrew; the lower lid unmeasured, the corners unmeasured). The photographic study says the sclera is barely exposed in ferrets and polecats (C23).
   No fissure length or height and no mm of exposed sclera exist in what was read, so *how much* shows at the corners and below the cornea is **[open]**.
3. **The sclera is not white.** What does show is mid-grey: 128 on the study's grey scale (8-bit, my reading: its values stay below 255) against 161 to 172 for the cat and dog in the same study, and the iris
   of a non-albino ferret is heavily pigmented (citation only). In visible light an iris-to-sclera step of about 113 grey levels exists where sclera shows (C23), so
   the contrast is **not** missing in visible light; it is that little sclera is there to meet the iris. The authors suggest the sclera's thinness over
   the dark uvea as a reason for the darkness (their hypothesis, no data); the conjunctiva's pigment is the other candidate they name for mammals in
   general. Which of the two darkens the ferret's, no source says.
4. **In infrared** (where trackers work) the only statement is about the pupil: its edge against the iris was too faint for automatic detection in the
   ferret's eye videos (W25), so a dark iris against a dark pupil; whether the iris-to-sclera boundary is visible in infrared is **[open]**, and so is
   whether a pupil-only tracker is the right choice for the ferret.

The PI's two guesses, the cornea and iris filling the opening (lids covering the limbus) and a sclera that is not white, are therefore both supported,
and **their shares cannot be separated from what was read**: that needs a photograph with a scale, or a fissure length and height in millimetres, from living ferrets. The PI's guess that the
sclera is not always white holds for this species (mid-grey in the one study; the albino's iris is pink instead, a different problem).

### [open] and where to look

1. `W` (both axes), the fissure's length and height, the sclera's exposure at the corners, the iris's width: **nothing found.** Leads, unread, most promising first:
   (a) the data sets behind **H04** (Howland et al. 2004, axial and corneal diameters of vertebrate eyes) and **Hall et al. 2012** (*Proc R Soc B*,
   PMC3497252; its species table is in the supplement, which I could not open: the page text says its eye measurements are all taken from the literature);
   (b) the unread ferret chapters in section 6 (Miller 1997, Good 2002, Williams 2012, and the BSAVA chapter, HTTP 403);
   (c) a ferret eye-tracking paper with a scale in its eye-camera frames (Z26 fits ellipses to the pupil and the eyelids of each animal; no size in the legends read).
2. **A trap:** a search tool's summary attributed "horizontal corneal diameter 25.05 ± 2.18 mm, vertical 17.95 ± 1.68 mm, horizontal palpebral fissure 34.8 ± 3.12 mm" to the
   ferret biometry paper, and in another run "5.138 ± 0.346 mm" as its corneal diameter. The first three are the **Barbary sheep's** (read in the full text of
   Fornazari et al.'s paper on the aoudad's eye, Open Vet J 2016, 6(2), doi 10.4314/ovj.v6i2.6, PMC4935764); **HG07's abstract (read) contains no corneal diameter at all**, and the
   5.138 mm appears in no text I read: **[unverified, not used]**.
3. **The correction:** the printed Table 1 of C23 (the text I read) gives the domestic ferret's brightness as 107.9 and the polecat's 124.6; the authors' 2024 correction (C24, read) gives 128.3 and
   146.93, and says the original article was updated. I used the corrected numbers. The "ferrets are outliers" discussion I read quotes the old data; the correction says the
   interpretation is unaffected, but I could not open the updated article to see whether that paragraph changed.

### Sources for this section

- **C23.** Caspar KR, Hüttner L, Begall S (2023) Scleral appearance is not a correlate of domestication in mammals. *Zool Lett* 9:12.
  doi:10.1186/s40851-023-00210-z (PMC10228120). **Full text** (Europe PMC XML; the Table 1 printed there has the uncorrected ferret values).
- **C24.** Correction: Scleral appearance is not a correlate of domestication in mammals. *Zool Lett* 10:19 (2024). doi:10.1186/s40851-024-00242-z
  (PMC11520866). **Full text** (a one-page erratum; its numbers replace the ferret and polecat brightness values).
- **H04.** Howland HC, Merola S, Basarab JR (2004) The allometry and scaling of the size of vertebrate eyes. *Vision Res* 44(17):2043-2065, PMID 15149837.
  **Citation only** (the 7.5 mm is as printed in C23's Table 1; the paper was not opened).
- **M25** (section 7): the lid sentences, **full text** (Methods and Study limitations).
- **W25** (section 7): the infrared pupil-iris statement, full text; re-checked in part through a fetch tool.
- **Z26** (section 6): eyelid and pupil ellipses, **full text, extended-data legends only**; no dimensions.
- **Springer chapter** doi:10.1007/978-3-030-81273-7_14 and **BSAVA09**: **citation only** (sentences as quoted by a search tool; the book is not identified here).
- **PMC4935764**, Barbary sheep eye biometry: full text, read only to identify the numbers in item 2 above.
- Hall MI, Kamilar JM, Kirk EC (2012) Eye shape and the nocturnal bottleneck of mammals. *Proc R Soc B*, 2012, pp. 4962-4968 (PMC3497252): the main text through a fetch tool;
  **no ferret in the text**; the supplement was not opened.

## The lens and the posterior surface (for P4)

*Added 2026-11-24 from the lens-optics brief (the PI: "for DPI, we need some geometry relevant to p4"); a time-boxed search (web search,
Europe PMC titles and abstracts, the PMC texts already on this page). **Result: the lens's thickness and depth are measured (one paper, an
abstract, reliability C); its radii, equatorial diameter, indices, any ferret schematic eye and any ferret study of Purkinje images were not
found, and are [open].** The entry's block below holds the human's (Le Grand's) fractions for everything that has no ferret source, named
as stand-ins (D). **A finding the core's session should see first: the stand-in radii and the measured thickness do not make a lens** (below).*

### The numbers

Reliability per the README. **Read** says how each source was read; sources are at the end of this section. `R` = 3.5 mm.

| Parameter | Mean ± SD (mm) | n (animals / eyes) | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|
| **Lens thickness**, axial (M2) | **3.42 ± 0.15** (3.2 to 3.7); 0.977 `R`; 49 % of `L` | 22 / 44 (the SD is over eyes) | B-mode ultrasound, living, anesthetized adults. Sex, age, strain, accommodation or cycloplegia, and the sound speed are **not in the abstract** | HG07 | abstract only (re-read this session in the Europe PMC record of PMID 17204128: the four means, SDs and ranges match the page's) | C |
| **Lens depth**, corneal surface to the lens's front (M1) | **1.31 ± 0.16** (1.0 to 1.7); 0.374 `R` | 22 / 44 | as above; includes the cornea's thickness (0.337 mm in MF06: the chamber alone is [open]) | HG07 | abstract only | C |
| Back of the lens to the retina (M3); axial length (M4) | 2.26 ± 0.11 (2.1 to 2.5); 7.0 ± 0.24 (6.4 to 7.7); M1 + M2 + M3 = 6.99 | 22 / 44 | as above | HG07 | abstract only | C |
| Central corneal thickness | 0.337 ± 0.020 (± as printed: SD or SEM not said) | 8 of 15 ferrets | ultrasonic pachymetry, living | MF06 | abstract only | C |
| **Lens front (anterior) radius** `R3` | **[open]**: no measurement of a ferret lens by any method (Scheimpflug, OCT, MRI, shadowgraphy, an optical model) found | | | | | |
| **Lens back (posterior) radius** `R4`: P4's mirror | **[open]**: same | | | | | |
| Lens equatorial diameter | **[open]**: none found (only a derived bound, below) | | | | | |
| Lens index (equivalent), the core-to-cortex gradient, and the cortex's | **[open]**: none found | | | | | |
| Cornea, aqueous, vitreous indices; the posterior cornea's radius | **[open]**: none found | | | | | |
| A ferret schematic eye | **[open]**: none found (web search, Europe PMC titles and abstracts: ferret with lens, biometry, OCT, schematic, myopia, nodal distance, retinal magnification: only HG07 matched). Isayama et al. 2009 say the ferret has a "lower retinal magnification" than the cat and give no number. Hughes 1977 (the comparative optics chapter, in the reference list of M25) may hold one: **citation only, not opened, [open]** | | | | | |
| Purkinje images in the ferret | **none found**: Europe PMC (ferret or Mustela with Purkinje and reflection, image or tracker) returned 25 records, all about cerebellar Purkinje cells; the ferret eye trackers on this page (W25, Z26) are head-mounted infrared pupil videos with the pupil marked by hand, no corneal reflection and no P3 or P4. No statement of P4's size, brightness or position for the ferret | | | | | |
| Stand-ins for the block (D) | `R3` 0.85 `R` (2.975 mm), `R4` 0.50 `R` (1.75 mm), lens index 1.42, cortex index 1.386: Le Grand's eye (10.2, 6.0, 4.0 mm over his `R` of 12; the brief's numbers and the web summary of the model agree; his primary text was not read) | | | | | | D |

**What is measured and what is not.** Measured (C): the lens's depth and thickness. Everything else in the block, the two radii and the two
indices, is the human's, carried over. **The best lens thickness is HG07's 3.42 mm**: it is the only one; the two search-tool summaries that
call the ferret's lens "relatively large" (BSAVA09 and the Springer chapter, citation only: sources 12 and the iris section's) are in no mean. **Caution on the
thickness:** an ultrasound lens thickness depends on the sound speed the instrument assumed and on the lens's, which the abstract does not
give; if one speed was used for all media, the lens's reading is off by the ratio of the speeds, and the size of that is [open]. A living,
anesthetized eye may be partly accommodated or not: [open].

### Derivation

**The lengths over `R`** (the README's rule: the SD of a fraction is the relative SDs of the part and of `R`, 0.034, added in quadrature;
overstated if the part and `L` correlate, which they do, being the same eyes):

- `lens_depth` = 1.31 / 3.5 = **0.374 `R`**; relative SD sqrt(0.122² + 0.034²) = 0.127; SD 0.374 × 0.127 = **0.048 `R`** (the same number as `a`, section 4).
- `lens_thickness` = 3.42 / 3.5 = **0.977 `R`**; relative SD sqrt(0.0439² + 0.034²) = 0.0555; SD **0.054 `R`**.
- `lens_front_radius` 0.85 `R` = 2.975 mm and `lens_back_radius` 0.50 `R` = 1.75 mm: **stand-ins (D)**, the human's fractions, no ferret number. Width 0 means *none known*, as on the pupil rows above.

**Positions, in mm** (the formulas of the brief: `c1 = D − Rc`, `c4 = D − (a + t − R4)`, `a` the lens's depth). The page's `D` and `Rc` are
themselves stand-ins (section 2 and Reconciliation): `D` = 1.06 `R` = **3.71 mm** and `Rc` = 0.66 `R` = **2.31 mm** (the human page's current
fractions; section 2's older 0.65 `R` = 2.28 mm differs by 0.03 mm), **both assumed, not measured**. With the stand-in `R4` = 1.75 mm:

- `c1` = 3.71 − 2.31 = **1.40 mm** in front of `B` (0.40 `R`, the human's by construction).
- `c4` = 3.71 − (1.31 + 3.42 − 1.75) = 3.71 − 2.98 = **0.73 mm** in front of `B`: the back surface's center of curvature is 2.98 mm behind the apex, inside the lens.
- **`c4 − c1` = −0.67 mm** (−0.19 `R`). `D` cancels: `c4 − c1` = `Rc` + `R4` − (`a` + `t`) = 2.31 + 1.75 − 4.73. The measured part of it, 4.73 mm (the lens's back vertex), has an SD of sqrt(0.16² + 0.15²) = 0.22 mm if M1 and M2 are independent (not given). This is the **geometric, uncorrected** value: the light's refraction through the cornea, aqueous and the lens's front half moves where P4's image appears, and for an eye with a power near 200 D and a lens this thick the shift is large, so it is a number for comparing eyes, not the signal's gain (which the DPI fit finds).

Le Grand's human eye on the same formulas: `c1` 4.7, `c4` 10.9, `c4 − c1` **6.2 mm** (0.52 of his `R`).

**Against a uniformly scaled Le Grand lens** (factor 3.5 / 12 = 0.2917, the page's own in section 5):

| | Ferret | Le Grand scaled | Ferret / scaled |
|---|---|---|---|
| lens depth `a` | 1.31 mm (0.374 `R`; measured) | 1.05 (0.300 `R`) | 1.25 |
| lens thickness `t` | 3.42 (0.977 `R`; measured) | 1.17 (0.333 `R`) | **2.93** |
| the lens's back vertex, `a + t` | 4.73 (1.351 `R`) | 2.22 (0.633 `R`) | 2.13 |
| `R3`, `R4` | [open]; stand-in 2.975, 1.75 | 2.975, 1.75 | 1 by construction |
| `c4 − c1` | **−0.67** (−0.19 `R`; stand-in radii) | **+1.81** (0.52 `R`) | the sign differs |

The misfit is **−2.48 mm** in `c4 − c1`: the back vertex lies 2.51 mm deeper than a scaled Le Grand lens would put it, and the two `Rc`
stand-ins (2.31 against 2.275) give back 0.03. It is the lens's position: 2.25 mm of the 2.51 is its thickness and 0.26 mm its depth: **by this geometry the center of curvature of the ferret's P4 mirror lies 0.67 mm behind
the cornea's, where the human's lies 6.2 mm in front of it.**

**The stand-in radii and the measured thickness are inconsistent (my geometry: two spherical caps meeting at the lens's equator).** A lens 3.42 mm
thick with a front radius of 2.975 mm and a back radius of 1.75 mm closes only with an equatorial radius of 0.78 mm: a lens **1.57 mm across and 3.42 mm
thick**, more than twice as thick as wide. A lens at least as wide as it is thick (a ball is the limit) needs, with the human's ratio `R3 / R4` = 1.7,
`R4` ≥ 1.97 mm and `R3` ≥ 3.35 mm (0.56 and 0.96 `R`); with equal radii `R` ≥ 1.71 mm (0.49 `R`, the ball). So the stand-in `R3` is too flat
for the stand-in `R4` at this thickness; the equatorial diameter itself is [open] (the "at least as wide as thick" rule is my assumption, not a source).

**What `c4 − c1` is, if `R4` is unknown** (`Rc` 2.31, `a + t` 4.73; each line is arithmetic on an assumed `R4`, not a measurement):

| `R4` (mm) | 1.71 (ball) | 1.97 | 2.42 | 3.0 | 3.5 |
|---|---|---|---|---|---|
| `c4 − c1` with `Rc` 2.31 | −0.71 | −0.45 | **0.00** | +0.58 | +1.08 |
| the same with `Rc` 3.0 | −0.02 | +0.24 | +0.69 | +1.27 | +1.77 |

For any `R4` from the ball's 1.7 mm to 3.5 mm and `Rc` from 2.3 to 3.0 mm, `c4 − c1` is **between −0.7 and +1.8 mm: 3 to 9 times smaller than
Le Grand's 6.2 mm at its largest, and of either sign**; it passes through zero at `R4` = 4.73 − `Rc` (2.42 mm for `Rc` 2.31).

**A paraxial check of the stand-in indices** (a model: one corneal surface at `Rc` 2.31 with the page's `n` 1.336, `a` and `t` as measured, a uniform lens,
the retina 2.26 mm behind its back vertex; a fit, not a measurement, and it leans on the unmeasured `Rc`). With the human's equivalent index 1.42 the focus falls
behind the retina in every lens shape tried: 3.14 mm behind the lens's back for the stand-in radii, 3.26 mm for `R3` 3.35 and `R4` 1.97, 2.61 mm for a ball (R = 1.71 mm), 3.30 mm for
equal radii of 3.0 mm, against the retina's 2.26 mm (a 7 D hyperope, HMM08's textbook figure, citation only, would be about 0.2 mm behind the retina by my rough
conversion of 0.03 mm per diopter). The equivalent index that puts the focus on the retina is **1.45 to 1.55 for `Rc` 2.31** (1.52 to 1.68 for `Rc` 3.0), the shapes above. So the human's 1.42 is
not a number the ferret's measured thickness supports (a thick, small lens needing a higher equivalent index would resemble the mouse's and rat's gradient-index ball lenses, as the brief describes them; not checked here); **the
entry keeps 1.42 as the stand-in, named**, and this check is not in it.

### The entry's lines (draft)

Lengths over `R` = 3.5 mm, the indices unitless:

```json
"optics": {
  "lens_depth":        {"mean": 0.374, "sd": 0.048},
  "lens_thickness":    {"mean": 0.977, "sd": 0.054},
  "lens_front_radius": {"mean": 0.85,  "sd": 0.0},
  "lens_back_radius":  {"mean": 0.50,  "sd": 0.0},
  "lens_index":        {"mean": 1.42},
  "cortex_index":      {"mean": 1.386}
}
```

**Measured (C):** `lens_depth` and `lens_thickness`, one paper, an abstract. **Stand-ins (D), the human's from Le Grand's eye:** `lens_front_radius`, `lens_back_radius` (width 0 = none
known), `lens_index`, `cortex_index`. **The block as it stands describes a lens 1.57 mm wide and 3.42 mm thick** (above): if the renderer builds the lens from the two radii and the
thickness, it will draw that, or fail to close it; it should not be read as the ferret's. Positions with the stand-ins (and the assumed `D`, `Rc`): `c1` 1.40 mm, `c4` 0.73 mm,
`c4 − c1` −0.67 mm; with `R4` open the honest statement is `c4 − c1` between about −0.7 and +1.8 mm. Nothing was changed to make it look better.

### Is P4 plausible in the ferret

**The mirror.** Nothing found says the ferret's posterior lens surface is not a usable mirror: the lens capsule against the vitreous is an index step in any mammal. With the stand-in indices its
Fresnel reflectance is ((1.386 − 1.336) / (1.386 + 1.336))² = 3.4e-4, against P1's ((1.3771 − 1) / (1.3771 + 1))² = 2.5e-2: a ratio of 75 before the losses
through the front of the eye, about the brief's "100 times dimmer". These are the human's indices (D): the ferret's cortex index, and so P4's brightness, are [open]. **The ferret has a tapetum**
(HMM08: "similar to that in the dog"): a bright diffuse fundus behind a point reflection 1e-4 of the light is a harder background than Le Grand's dark one, in the near infrared if the tapetum reflects there (my
inference, not a source; [open]).

**The pupil.** The pupil plane is the lens's front, 3.42 mm in front of the mirror, and the pupil is a horizontal oval or slit. The pupil's range is [open]; the page's stand-in is the human's range scaled
to 0.59 to 2.37 mm (real pupil, not a ferret finding). The reflected beam must pass the pupil twice, so a constricted slit may hide P4: a tracker needs a wide pupil (dim light; topical 1 %
tropicamide is the ferret's mydriatic, HMM08, vdW20, size [open]). **The signal:** with `c4 − c1` of the order of ±0.1 to 1 mm, P4 − P1 moves by (`c4 − c1`) sin θ in the eye's own units (the stand-in −0.67 mm gives 0.12 mm at 10°, the
human's 6.2 mm gives 1.08 mm), several times less, of either sign, and the geometric gain passes through zero for `R4` near 2.4 mm. The DPI spec's start value (6.5 mm) is wrong by a factor of 3 or more for
the ferret, and the slip step's weights (the spec's 5.7 / 6.5 = 0.88 for the human: P1's motion over the gain) have the gain in the denominator and are ill-conditioned where it is small.

**What a ferret DPI would need:** (1) the ferret's `R3`, `R4`, indices, and `Rc` and `D` (a ferret lens measured by OCT, MRI, Scheimpflug, or shadowgraphy of an excised lens; keratometry), so
`c4 − c1` is known with its sign, or a grid calibration that fits the gain per animal and does not start from Le Grand's; (2) a dilated or dim-light pupil that keeps P4 inside the aperture,
and a camera that resolves a 0.1 mm shift; (3) a P4 detector that works on a tapetal (bright) pupil; (4) a first look at whether P4 is seen at all in a ferret: **no ferret P1 to P4 study exists in what was found**.

### [open], this section

1. `R3`, `R4`, the lens's equatorial diameter and its core and cortex indices: **nothing found.** Nearest sourced numbers: none for the ferret; the human's (Le Grand) are the named stand-ins, and
   the cat's (another carnivore, with a lens 39 % of `L`) were [open] on its own page when read (Vakkur and Bishop 1963 and Hughes 1976 were not readable there).
2. The sound speed, age, sex, strain and accommodation state of HG07's animals, and whether M2 is the capsule-to-capsule thickness (abstract only).
3. A ferret schematic eye or retinal magnification: Hughes 1977 (Handbook of Sensory Physiology VII/5, pp. 613 to 756), Henderson 1985, Vitek et al. 1985, Zahs and Stryker 1985 are the places to look
   (abstracts or citations only here; Isayama 2009's text states a lower retinal magnification than the cat's without a number); the ferret chapters listed in section 6.
4. Any ferret Purkinje-image or corneal-reflection measurement.

### Sources for this section

- **HG07, MF06, W25, M25, I09, HMM08, vdW20, Z26, BSAVA09:** as in section 7 and the pupil section. HG07's four dimensions were re-read in the Europe PMC record (abstract only). W25 and Z26: head-mounted pupil videos, no corneal-reflection or Purkinje-image use.
  M25 (the full text in the Europe PMC XML) was searched for nodal, lens, refractive index, schematic and axial length: it holds only the intranodal distance (19.3 ± 0.9 mm) and cites Hughes 1977 and Hughes 1979 (a rat schematic eye).
  I09 (the PMC page through a fetch tool, the first 100,000 of 123,336 characters): the statement of a "lower retinal magnification", no number, no lens.
- **Le Grand's eye:** the brief's numbers (lens 4.0 mm, 10.2 and 6.0 mm, indices 1.42 and 1.386, cornea 7.8 and 6.5 mm, 1.3771, aqueous 1.3374, vitreous 1.336) and the human page; a web summary of the model agrees; the primary text was not read.
- The searches: web (ferret lens radius, refractive index, schematic eye, optical quality, retinal magnification, nodal distance, keratometry, OCT or MRI of the ferret eye, myopia models, Purkinje images) and Europe PMC (title and abstract:
  ferret with lens, biometry, optical coherence, refraction, myopia, schematic: 17 records, HG07 and Ye 2020 the only eye-measurement ones; ferret with nodal distance or retinal magnification: 40 records, none about eye optics; ferret or Mustela with Purkinje: 25 records, all cerebellar). Not exhaustive.

## The orbit's orientation (for orbit_deg)

*Added 2026-11-24, from the orbit-orientation brief (the PI: "another parameter of the head across species has to be the orientation of the orbit"); time-boxed, and the
ferret's entry here is **one number in a secondary compilation**. Nothing else on this page was edited. Heesy 2004 was **not read** (closed); the cat page's section of the same name has the
definitions and the sources in full, and this section uses them.*

**In short.** Heesy's "orbital convergence" is the dihedral angle between the orbital margin plane (orbitale superius, anterius, inferius) and the midsagittal plane: **90° is a plane
facing straight ahead, and the plane's normal looks `90° − C` lateral of straight ahead.** The one *Mustela putorius* entry found is **C = 35.3°**, so the margin plane faces **54.7° lateral**;
the human's `C` in Heesy 2004 (n = 2 skulls) is **79.3°**, **10.7°** lateral; **species minus human: 44.0°**. Proposed `orbit_deg`, definition (b): **h = 44.0, v [open]** (0 stays as the stand-in);
(a): h = 54.7, v [open]. Reliability **C** for the number, and it rests on a **named assumption**: that Heesy's *M. putorius* stands for the domestic ferret (*M. p. furo*). The current stand-in is
h 44.5 (alpha 49.5° minus 5°), v 0: **(b) is 0.5° from it, which is a coincidence of two different quantities, not a confirmation** (the stand-in comes from where a target falls from the optic axis).

### The numbers

| Quantity | Value | n | Method | Source | Read | Rel. |
|---|---|---|---|---|---|---|
| Convergence `C`, *Mustela putorius* | **35.3°** (the only mustelid in Heesy's column) | [open] | orbital plane against the midsagittal plane on dry skulls (Heesy's landmarks: cat page); species value; **subspecies not stated** (polecat or ferret) | Heesy's database (column "H05", the 2005 paper and thesis) as compiled in Gaillard et al. 2023, Supplementary Data 1 | **secondary compilation**: the xls parsed locally from the Europe PMC supplement; one cell, no second copy found | C |
| Same entry in Heesy 2008's public data file | **absent**: no Mustelidae among its 296 taxa (the reanalysis kept 296 of 331 taxa, those with a phylogeny) | | | Griffin's reanalysis data, through a fetch tool | fetch tool | |
| Frontation `F`, verticality `V`, orbitotemporal | **[open]**: the row has only `C` | | | | | |
| **Human `C`** (the reference) | **79.3°** (the "equivalent" 100.7° = 180° − 79.3°) | **2 skulls** | as above | Heesy 2004, as printed in Denion et al. 2015, Table 3 (the cat page has the full account, and a second human value on another plane: Denion's own 98.1°, n = 100, which is 81.9° on Heesy's scale) | full text of Denion, a secondary report | C |
| *Mustela nigripes* (black-footed ferret, a close relative) on **another plane** | `C` 49.2°, orbitotemporal 26.4°, frontation 49.2° | [open] | Casares-Hidalgo's landmarks (orbitale superius, anterius, posterius), **not Heesy's plane** | Casares-Hidalgo et al. 2019 via Gaillard 2023 Supplementary Data 1 | secondary | C, **not comparable** |
| Textbook: the orbit "approximately 32 degrees off midline" | 32° (the quantity is not stated: an axis, a plane's normal or the orbit's position) | none given | none cited | Holmberg et al. 2008 | full text (section 5 above) | C, not used |
| Direct, **gaze and field, not the orbit**: the target in front of the nose falls 44.8 to 54.2° from the eye's optical axis; the field's center lies 51.8° lateral (derived in section 5 from the 63.7° binocular and 103.6° monocular fields) | 45 to 54° | 5 datasets from 2 males; 4 females | eye tracking in freely pursuing ferrets; perimetry under anesthesia and atropine | Wallace et al. 2025; Morris et al. 2025 | full texts (section 3) | C; B |
| Head posture in the perimetry | the nasal bones' dorsal bridge pointing down about 40° from horizontal | 4 females, anesthetized | as above | Morris et al. 2025 | full text | C (not a resting posture) |
| Lids, fissure's orientation | **[open]** (length and height too, section 5) | | | | | |

### The arithmetic

Symmetric skull assumed; `α = 90° − C` as on the cat page (the plane's normal at `α` lateral makes `90° − α` with the midsagittal plane's normal).

| | `C` | (a) `α` lateral | `2 α` between the two normals |
|---|---|---|---|
| *Mustela putorius*, Heesy's database | 35.3° | **54.7°** | 109.4° |
| Human, Heesy 2004 (n = 2) | 79.3° | **10.7°** | 21.4° |

**Horizontal.** (a) **54.7°**. (b) species minus human, **54.7° − 10.7° = 44.0°** (identically 79.3° − 35.3°). The polecat entry is from Heesy's database and the human from Heesy 2004: the same author,
the same plane definition and landmarks, but I cannot show they are one table, so (b) is "within one author's method", the weaker form of what the brief asks. **Vertical:** no `F` or `V` for the ferret, and none
for the human on Heesy's scale (cat page): **[open]**. The only posture datum is the 40° nose-down head of an anesthetized, atropinized perimetry set-up, which is not a resting posture and carries no orbit angle.

### The proposed `orbit_deg`

| | h (lateral +) | v (up +) | What it assumes |
|---|---|---|---|
| **(b), proposed** | **44.0** | **[open]**: stays the stand-in 0 | the lids face along the margin plane's normal offset by the human's 10.7° (a **named assumption**, untested on a ferret); the symmetric skull; that Heesy's *M. putorius* is the domestic ferret |
| (a) | 54.7 | [open] | the lids face along the bony margin plane's normal |
| current stand-in | 44.5 (alpha 49.5° minus 5°), v 0 | | the lids open along the optic axis offset by Le Grand's 5° |
| (b) minus the stand-in | **-0.5°** | | |
| (a) minus the stand-in | +10.2° | | |

```json
"orbit_deg": {"h": 44.0, "v": 0.0}
```

(h from definition (b), reliability C; **v is the unchanged stand-in**, not a finding.) The alpha of 49.5° is the middle of 45 to 54°, a target-based number (README), the margin plane's 54.7° a skull
number: they land near each other and near the visual field's center (51.8°), three different quantities for one animal that the eyes look about 50° out. The textbook's 32° is further from all three and
unexplained: whichever it measures, it is 12° below (b) and 22° below (a).

### What is [open], and the conflicts

1. **Whether 35.3° is right.** It is one cell in a compilation, with no n, no SD and no frontation; Heesy's own tables were not read, and the 2008 data file does not carry it. **Conflict, not averaged:** on
   Casares-Hidalgo's plane the black-footed ferret (49.2°) is *more* convergent than the lynx (43.8 to 45.1°) and the wolf (46.0°), while on Heesy's plane the polecat (35.3°) is *less* convergent than the
   lynx (59.6 to 65.0°) and the wolf (50.7°). The two planes are not monotone in each other (the cat page shows the two lynxes 16 to 21° apart between them, the wolf only about 5°), so this may be the plane and not the animal, but a
   second *Mustela* on Heesy's plane is needed to say so.
2. **Domestic ferret or polecat**, and the animals' sex and age: not in the compilation.
3. **The human's frontation and verticality, the ferret's frontation and verticality, the ferret's habitual head posture, the lids' direction against the bony plane**: [open] (cat page, same items).
4. **The bony axis** (a line through the orbit's apex) is the brief's alternative to the margin plane: no source read gives it for the ferret.
5. Ferret orbit CT or morphometry in the veterinary literature: one web search, nothing with an orbit angle (a ferret brain atlas that positions the skull from CT, a few skull-lesion reports); not exhaustive.

### Sources for this section

- **Gaillard C, MacPhee RDE, Forasiepi AM (2023).** Seeing through the eyes of the sabertooth *Thylacosmilus atrox* (Metatheria, Sparassodonta). *Commun Biol*, doi:10.1038/s42003-023-04624-7, PMC10030895. **Supplementary Data 1** (xls, parsed locally from the Europe PMC supplement; the *Mustela putorius* row, column H05, and the *M. nigripes* row, column CH19) and **Supplementary Information** (Table S2, the landmarks) read; main text full text.
- **Heesy CP (2004).** *Anat Rec A* 281:1104-1110, doi:10.1002/ar.a.20116. **Citation only.** **Heesy CP (2005).** *J Morphol* 264:363-380. **Citation only.** **Heesy 2008 data file** (Griffin's reanalysis, GitHub `Heesy_2008_reanalysis`), through a fetch tool: checked for *Mustela* (none).
- **Denion E et al. (2015).** Unique human orbital morphology compared with that of apes. *Sci Rep* 5:11528, doi:10.1038/srep11528, PMC4480145. **Full text**, Table 3 (the human, Heesy 2004, n = 2).
- **Casares-Hidalgo C et al. (2019).** *J Anat* 234:622-636. **Citation only**; its values through Gaillard's Supplementary Data 1.
- The others of this page: Holmberg et al. (HMM08), Wallace et al. (W25), Morris et al. (M25), section 7.

## 8. Second reading (2026-11-24)

An independent reader re-opened the sources. **All confirmed:** the Hernández-Guerra and Montiani-Ferreira abstracts; Morris 2025
(63.7 ± 5.1, 103.6 ± 2.7, 19.3 ± 0.9, n 4 females); Wallace 2025 (eyes 1.1 cm lateral of the headset's center; 54.18 ± 6.28 and
44.83 ± 13.85, 5 datasets from 2 animals; the 8 mm eyeball an assumption); Isayama (about 2.5 mm temporal, n 48).

## Reconciliation with the human page (2026-11-24, later)

The core's `docs/eye-population.md` and its `EyePopulation` (`eye_population.hpp`) moved the entry to the eye's rest center
`B` (README, *Reconciled with the human page*): `D` = 1.06 `R` and the stand-ins are the human's current numbers (`vertical_to_horizontal_ratio`
0.82 ± 0.10). **This entry is not loadable, and its profile should be held back:** `EyePopulation::from_json` wants a number for
`cornea_radius`, `iris_radius`, `alpha_deg` and `kappa_deg`, and this page has none sourced for them: a loadable entry would be the
human's cornea, iris and alpha on a 3.5 mm globe with a 1.15 mm entrance pupil, a scaled human eye, not a ferret's. What is sourced
(`radius` 3.5 mm, the pupil plane `a` 1.31 mm, `eye_distance` 22 mm from a headset constant) is above.

**Superseded (2026-11-24, later; the PI: ship all six profiles with visible stand-ins).** The paragraph above says this entry should not be loadable; the PI decided otherwise, so the entry is in
`populations/species.json` and loads, **every number this page lacks a named stand-in** (`stand_ins` in the file, and the description). The ferret's cornea radius (2.31 mm) and iris width (3.5 mm) are the human's fractions of half the axial length, its alpha 49.5° the middle of 45 to 54° (target-based), the pupil range, the lens radii and indices and all widths the human's: a scaled human cornea on a ferret's globe. Its `kappa_deg` (the pupil's axis against the line of sight) is not measured: the stand-in is `alpha_deg`'s numbers, the pupil on the axis. It is not a measured eye: the sourced numbers are in this page's table, and the file does not make a stand-in a measurement.
