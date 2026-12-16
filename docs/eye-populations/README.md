# Eye populations for other species

**Status:** 2026-11-24, draft. One page per species here (`<species>.md`), each a sourced set of
eye-model statistics and a draft **eye population** entry in the schema of
PLUGINS-SPEC 8.5.4. The human reference
is the core's ([docs/eye-population.md](../eye-population.md), written by the session that owns the core's eye model);
these pages follow its conventions, so a species' entry is read exactly as the human one is.

**Reconciled with the human page (2026-11-24, later).** The core's session wrote the human reference,
[docs/eye-population.md](../eye-population.md), and the program's `EyePopulation`
(`src/core/include/interface/openiris/eye_population.hpp`). Three things in it change these pages' conventions, and the
pages' older entries (first drafted from the spec's 8.5.4 as of that morning) are superseded by each page's last
section, *Reconciliation*: (1) **the fractions are measured from `B`**, the center the vertical turns are about
(`Eye3D::rest_center`), not from a single center of rotation: the human's `B` is **12.5 mm behind the apex**
(1.06 `R`), where the old single center was 13.5; (2) the human's numbers moved: `R` 11.8 mm, vertical-to-horizontal ratio 0.82 ±
0.10, pupil 0.80 `R`, cornea 0.40 and 0.66 `R`, iris 0.50 `R`, the eyes 5.34 `R` apart; (3) an entry must **load**:
`EyePopulation::from_json` wants every field a number (a mean and a width, alpha's and kappa's h, v and sd, the vertical-to-horizontal ratio, the
eyes' distance), so a field with no source cannot be the string "[open]" in a file the program reads: it holds
a named stand-in, and the page keeps saying it is one. The measured numbers in millimetres on every page do not
change.

**Version 2 of the file (2026-11-24, later; the PI's decision to the core's session).** The scale `radius` is now **the globe's radius `R`**,
not half the axial length, and `pupil_distance` is replaced by `pupil_offset`; the species file was rewritten that way and the full account,
with the conversion table, is the section *Version 2* below. **In every species page below, `R` still means half the axial length `L/2`**
(the pages' arithmetic is in the numbers the literature gives, and each page says so in a banner); in this README, the figures, the file and
SPECIES-SPEC, `R` is the entry's. The measured millimetres on every page do not change.

**The database file** (2026-11-24, the PI: the eye model selector pulls from a database file shipped with OpenIris): the species
entries are **[populations/species.json](../../populations/species.json)**, read with the core's `populations/eye-models.json` (the
human and Le Grand) by every OpenIris program and chosen in Settings, Eye model. Format and keys:
[populations/README.md](../../populations/README.md); the loader ignores two extra keys the file carries here, `page` (this folder's
page for the species) and `stand_ins` (which numbers are the human's, carried over). Rhesus, marmoset, cat and mouse load (checked with
the program's own loader, version 2, 2026-11-24: each is plausible and its pupil distance in range, and its `radius` is the globe's radius its cornea and iris make); the ferret and rat load too, **mostly on named stand-ins** (the PI, 2026-11-24: ship all six, with visible stand-ins; each description says which), so all six are in it.
**The file is the source**: the *Reconciliation* JSON at the end of each page is a copy from earlier that day, and
[make_figures.py](make_figures.py) draws each species' to-scale diagram (`docs/images/eye-populations/`) from the file.

The PI: *"lets start a different thread building the same for different animals and creating our
database and a plugin that would have profiles with realistic rendered eyes for the different
species."* The plugin that uses these entries is designed in
PLUGINS-SPEC (the section on the species plugin, once approved).

| Species | Page | Status |
|---|---|---|
| Rhesus macaque (*Macaca mulatta*) | [rhesus-macaque.md](rhesus-macaque.md) | Sourced, second-read; alpha a stand-in |
| Common marmoset (*Callithrix jacchus*) | [common-marmoset.md](common-marmoset.md) | Sourced, second-read; limbus, alpha, eyes' distance doubtful |
| Domestic cat (*Felis catus*) | [domestic-cat.md](domestic-cat.md) | Sourced, second-read; alpha in the area-centralis convention |
| Ferret (*Mustela putorius furo*) | [ferret.md](ferret.md) | Thin; in the file on named stand-ins (cornea, iris, alpha, ...) |
| Mouse (*Mus musculus*, mostly C57BL/6) | [mouse.md](mouse.md) | Sourced, second-read; alpha in both conventions |
| Rat (*Rattus norvegicus*) | [rat.md](rat.md) | Thin: reliability C and D; in the file on named stand-ins (eyes' distance, alpha, iris width) |

![All the eye models at one scale](../images/eye-populations/comparison.svg)

*All the eye models at one scale (`make_figures.py`): the sclera (the sphere about B through the limbus, radius R, the entry's scale; what the renderer draws), the cornea out to the limbus, the lens, the iris in the limbus's plane and the entrance pupil.*

## Version 2: the scale is the globe's radius (2026-11-24, later)

The core's session changed the database file (PLUGINS-SPEC 8.5.4, [populations/README.md](../../populations/README.md), the PI's decision; a version 1 file
is refused, and until this rewrite the species were left out of the Kind of eye list). **What changed:**

1. **`radius` is `R`, the globe's radius:** the sclera's sphere about `B` (the center the vertical turns are about) **through the limbus's ring, without the
   cornea.** It is not measured; it follows: `R = hypot(x_l, W/2)`, `x_l = C1 + sqrt(rc² − (W/2)²)`, `C1` the cornea's center from `B`
   (`cornea_offset`), `rc` its radius, `W` the limbus's width (white to white), `x_l` the limbus's plane's distance from `B`. Human 11.44 mm, Le Grand 12.33.
2. **`pupil_distance` is gone.** `pupil_offset` is how far behind the limbus's plane the pupil as the camera sees it (the entrance pupil) is:
   `δ = x_l − (D − e)` = `e` − (the cap's depth `D − x_l`), `D` the apex's distance from `B`, `e` the entrance pupil's depth behind the apex (the formula below).
   The iris is in the limbus's plane; the pupil's distance is `x_l − δ`.
3. **Every other fraction** (`cornea_offset`, `cornea_radius`, `iris_radius`, `eye_distance`, `pupil_min`, `pupil_max`, the `optics` lengths) **is over the new `R`:** each
   old fraction times `(L/2) / R`. The millimetres are what the pages researched and did not change.
4. `"openiris2_eye_models": 2`. The loader checks that the iris is narrower than the cornea's sphere and the pupil's distance 0.4 to 1.4 `R`.

**The conversion** (`D` is not measured in any species: it is 1.06 `L/2`, the human's fraction, as before; all in mm; `e` the entrance pupil's depth of the page, `a` the
chamber depth of the page, measured from the apex):

| | `L/2` | `D` (assumed) | `rc` | `W/2` | `C1` = `D` − `rc` | `x_l` | **`R`** | `(L/2)/R` | cap depth `D` − `x_l` | `e` | **`δ`** (± spread) | `a` (measured) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Rhesus macaque | 9.850 | 10.44 | 6.44 | 5.69 | 4.00 | 7.01 | **9.03** | 1.090 | 3.43 | 2.98 | **−0.44 ± 0.57** | 3.45 |
| Common marmoset | 5.125 | 5.43 | 3.56 | 3.00 | 1.87 | 3.79 | **4.84** | 1.060 | 1.64 | 1.49 | **−0.15 ± 0.26** | 1.74 |
| Domestic cat | 10.320 | 10.94 | 8.93 | 8.20 | 2.01 | 5.53 | **9.89** | 1.043 | 5.41 | 3.87 | **−1.54 ± 1.02** | 4.51 |
| Mouse | 1.618 | 1.72 | 1.53 | 1.30 | 0.18 | 0.99 | **1.64** | 0.989 | 0.72 | 0.43 | **−0.30 ± 0.17** | 0.52 |
| Ferret (stand-in `rc`, `W`) | 3.5 | 3.71 | 2.31 | 1.75 | 1.40 | 2.91 | **3.39** | 1.031 | 0.80 | 1.15 | **+0.35 ± 0.12** (the human's width) | 1.31 |
| Rat (stand-in `W`) | 2.99 | 3.17 | 2.97 | 2.55 | 0.20 | 1.72 | **3.07** | 0.973 | 1.45 | 0.71 | **−0.74 ± 0.11** (the human's width) | 0.88 |

(Human, the core's: `D` 12.51, `rc` 7.79, `W/2` 5.90, `x_l` 9.80, `R` 11.44, cap depth 2.70, `e` 3.07, `δ` +0.36, the chamber's `a` 3.6.) The file's numbers are these
millimetres over `R`; the widths follow the rules below. Read what the table says before using an entry:

- **`R` was worked out from `B`'s depth, which no species has measured, and is typed now** (since 2026-11-24, later: the PI's *"R should not change"*; the core derives the cornea's center from R instead). The file's `R = hypot(D − cap depth, W/2)` was computed once, so an error `dD` moved `R` by `(x_l / R) dD`: **a 10 % error in `D` is 9 % in `R`**
  for the rhesus and marmoset and **6 % for the cat and mouse**. The figure and the file say `D` is assumed; the scale is only as good as that stand-in.
- **Five of the six offsets are negative** (the ferret's, on the human's cornea and iris as stand-ins, is positive): the entrance pupil is in front of the limbus's plane, not behind it** (the human's is 0.36 mm behind). Two different reasons, from the table, not
  corrected: (1) **rhesus and marmoset:** the measured chamber `a` puts the iris on the limbus's plane (`a` − cap depth = +0.02 and +0.10 mm), so the offset is the cornea's image
  of the iris alone, brought forward by 0.44 and 0.15 mm: the model is consistent with them. (The human's iris is 0.9 mm behind its limbus's plane, which the model does not have.)
  (2) **cat and mouse:** a sphere of the cornea's central radius reaches the limbus at a depth (5.41 and 0.72 mm) **greater than the measured chamber plus cornea** (4.51 and
  0.52 mm): the iris would be 0.90 and 0.20 mm *in front of* the limbus's plane. **The sphere through the limbus is deeper than the real cornea**, whose periphery is flatter than its center: the limbus's half-chord is 92 % of the
  cat's `rc`, 85 % of the mouse's, 76 % of the human's, 88 % of the rhesus's. The offsets the formula gives (−1.54 and −0.30 mm, the cat's with a spread of 1.0 mm) are not an anatomy
  but the size of that misfit; I have not moved the cornea's radius or the limbus to hide it. **The loader accepts every one of them** (plausible, pupil's distance 0.71 to 0.83 `R`).
  **For the core's session:** whether an offset below zero (or this much of it) is allowed in a fit and in the renderer, which draws the iris in the limbus's plane and the pupil
  `δ` behind it; and whether the limbus's ring should be placed from a measured cornea height instead of the sphere.
- **Widths.** `radius.sd_rel` is the **axial length's** relative SD (the only between-animal spread of size the sources give; the globe's own has no sample). `cornea_offset`'s width is the
  human's 0.1031 `R` for every species, a stand-in: it is where `B` sits. `pupil_offset`'s is `e`'s spread (from the SD of `a` through `∂e/∂a`) and the cap's (from the SDs of `Rc` and `W`
  through its derivatives), added in quadrature, the parts taken as independent, which overstates it where a larger eye has a larger cornea. The other fractions' widths are the pages' times `(L/2)/R`.
- **The stand-in lens radii** (`lens_front_radius`, `lens_back_radius`) are Le Grand's fractions of `L/2` (10.2 / 12 and 6.0 / 12, 0.85 and 0.50) times the species' `L/2`, in mm as before, then over the new `R`: they are
  not the human entry's fractions of its own `R`.

## What an entry says, and in what units

The eye is **one scale and fractions of it** (PLUGINS-SPEC 8.5.3, 8.5.4, version 2): `R`, **the globe's radius** (above: the sclera's sphere about the eye's rest center `B` through the limbus's ring), and every
other part of the eye a fraction of `R` with a prior mean and a width, **measured from `B`**. What a person sees is in millimetres and pixels, never ratios,
so **every page gives the measured numbers in mm first** and the fractions as the derived entry. The literature's size is the axial length `L` (corneal apex to the retina), and
the pages' arithmetic is in `L/2`, which they call `R`; the entry's `R` is the globe's radius, typed (the cornea's center follows it: `derive_cornea_center()`), worked out once from the page's numbers.

Quantities measured, in mm (the eye's own axes, all from the corneal apex unless said otherwise):

| Symbol | What | Human (docs/eye-population.md) |
|---|---|---|
| `L` | axial length, corneal apex to the retina (the vitreous-retina surface; say which if a study measured to the RPE or the sclera) | 23.6 ± 1.0 |
| `Rc` | the anterior cornea's radius of curvature, the central cornea, the mean of the two principal meridians (keratometry, photokeratoscopy, OCT; not the posterior surface) | 7.8 ± 0.25 |
| `a` | the pupil plane's depth behind the apex: the anterior chamber's depth plus the corneal thickness (to the front of the iris, or of the lens where the iris lies on it) | 3.6 (Le Grand); 3.8 ± 0.26 the chamber |
| `D` | `B`'s distance behind the corneal apex: the vertical center of rotation (the human's horizontal one is about 2 mm deeper) | 12.5 |
| `W` | the visible iris's width, white to white: the horizontal corneal (limbal) diameter | 11.8 ± 0.45 |
| `α` | angle alpha: the line of sight against the eye's optic axis (the axis of the cornea and lens), horizontal (+ nasal) and vertical (+ up), deg | 5 nasal, 0, ± 2 |
| `κ` | angle kappa: the line of sight against the pupil's axis (the clinical angle); the pupil sits off the optic axis by the derived decentration, alpha minus kappa. Not measured for any species here: the entry's kappa is alpha's numbers (the pupil on the axis) | 5 nasal, 0, ± 2 (docs/eye-population.md, section 5) |
| `IED` | the distance between the two eyeballs' centers (`B` of each) | 63 ± 3.7 |
| `ρ` | the vertical-to-horizontal ratio (8.5.3) | 0.82 ± 0.10 |
| `P_min`, `P_max` | the pupil's smallest and largest diameter (the physiological range, bright light to darkness: see below) | 2 and 8, from the literature the human page does not yet cite |

Derived, **the same way for every species** (the arithmetic is shown on each page, in `L/2`; the entry's version 2 numbers are the conversion above):

- `L/2`, and the width of the size `sd_rel` = the SD of `L` over its mean (the between-animal SD, **never a standard error**).
- **The entrance pupil's depth** `e`: the pupil plane's image through the anterior cornea, paraxial, one
  surface, the aqueous's index n = 1.336: `e = 1 / (n / a − (n − 1) / Rc)`. For Le Grand's eye (`a` 3.6,
  `Rc` 7.8) it gives 3.05 mm, his number. Its image of the iris is magnified by `M = 1 + (n − 1) e / Rc`.
- **The entry's geometry** (version 2): `C1 = cornea_offset = D − Rc` (the cornea's center in front of `B`; human 4.7 mm), `cornea_radius = Rc`, `iris_radius = W / 2`
  (the limbus's radius), the limbus's plane `x_l = C1 + sqrt(Rc² − (W/2)²)`, **`R = hypot(x_l, W/2)`**, **`pupil_offset = x_l − (D − e)`** (the entrance pupil behind the limbus's plane), `eye_distance = IED`.
  Every one over `R`.
- The apex's distance `D` is `cornea_offset + cornea_radius`: **1.06 `L/2` for the human** (12.5 over 11.8). Almost no species has a
  measured center of rotation; **where none is, `D` = 1.06 `L/2`, the human's fraction, and the page says so:
  [assumed], a carried-over human number, not a measurement.** The same rule, one for every number a species lacks: **the human's
  value and the human's width, named as a stand-in** (`vertical_to_horizontal_ratio` 0.82 ± 0.10, alpha 5° nasal and 0 ± 2° (kappa takes alpha's numbers, the pupil on the axis), the
  iris 0.50 `L/2`, `cornea_offset`'s width 0.1031 `R`, the size's 0.04): not a
  measurement, not "to look right", and each is listed on its page. A species with no number for something the
  program cannot do without (the eyes' distance) was **not loadable** until it had one; **since 2026-11-24 the PI's decision (all six profiles) overrides this for the ferret and rat:** the number is a stand-in, named in the file's
  `stand_ins` and the entry's description: the rat's eyes' distance is the human's fraction of `R`, its alpha the mouse's (the nearest sourced relative), the ferret's cornea and iris the human's fractions of `L/2`, its alpha 49.5°, the middle of 45 to 54° (target-based).
- **The pupil's range** (the PI, 2026-11-24: *"max and min pupil size should be a parameter here too"*): `pupil_min` and
  `pupil_max`, **diameters over `R`** (the globe's) with a mean and a width like the other fractions, shown in mm. **Minimum:** the
  fully constricted pupil in bright light; **maximum:** the fully dilated pupil in darkness (the physiological range,
  not a mydriatic's, which is larger: a page gives it separately and the entry uses the physiological one, or says it
  is the pharmacological one when that is all there is). The renderer draws a circle, so a slit or an oval pupil is
  its **area-equivalent diameter** (`sqrt(width × height)`), said on the page as an equivalent, with both axes
  given. **The entry's fields are the real pupil** (the spec's, and the renderer's `pupil_diameter`), but every video,
  photograph or caliper measurement of a living eye is of the **entrance pupil**, the real one seen through the cornea,
  magnified by `M = n e / a` (the lateral magnification of the same one-surface refraction as `e`: 1.13 for Le Grand's
  eye, the renderer's "13 % bigger"; 1.15 for the rhesus from its own `a` and `Rc`). A page gives the measured size, then
  `M`, then the real pupil `P_real = P_measured / M`, and the entry holds `P_real / R`: the conversion is shown, and it
  is the species' own `M`, not a corrected number. They are used to bound the subject's drawn pupil, and the pupil steps take their smallest
  pupil from `pupil_min` (as the cornea shows it, halved for a scale that is off, in mm at the eye; D595). The core's `EyePopulation` reads them (`pupil_min`, `pupil_max`).
- Widths of fractions: from the paper's own per-animal ratios when it gives them; otherwise the relative
  SDs of the part and of the size added in quadrature (assuming they are independent, which overstates the
  width of a fraction whose part and size correlate: said where used). A fraction with one study of a few
  animals gets the width of the measured spread, and the page says how few. `cornea_offset` carries the human's width (0.1031 `R`: where `B` sits, which no species has
  measured); `pupil_offset`'s is derived (Version 2, above).

The **entry** (version 2) has the shape of 8.5.4:

```json
{
  "name": "…", "description": "…",
  "radius":         {"mean_mm": …, "sd_rel": …},
  "vertical_to_horizontal_ratio": {"mean": …, "sd": …},
  "cornea_offset":  {"mean": …, "sd": …},
  "cornea_radius":  {"mean": …, "sd": …},
  "iris_radius":    {"mean": …, "sd": …},
  "pupil_offset":   {"mean": …, "sd": …},
  "alpha_deg":      {"h": …, "v": …, "sd": …},
  "kappa_deg":      {"h": …, "v": …, "sd": …},
  "eye_distance":   {"mean": …, "sd": …},
  "pupil_min":      {"mean": …, "sd": …},
  "pupil_max":      {"mean": …, "sd": …},
  "optics":         {"lens_depth": …, "lens_thickness": …, "lens_front_radius": …, "lens_back_radius": …, "lens_index": …, "cortex_index": …}
}
```

Fractions' `mean` and `sd` are in units of `R` (the globe's); the radius's width is a fraction of its mean. `alpha_deg` is the line of sight against the optic axis and `kappa_deg` the line of sight against the pupil's axis (the pupil sits off the optic axis by their difference); no species here has a measured kappa, so its entry is alpha's numbers, the pupil on the axis.

## How lateral the eye looks: alpha (decided 2026-11-24)

The PI: *"By laterality I meant how lateral the optical axis point in different species. That's not the
same as primary position at all. Kappa may already be capturing that"*, and, deciding: *"just kappa"*, and *"for the rig and for the eye model make the vision axis point to infinity"*.
**Laterality is alpha** (convention **X** below), the entry gets no new field, **and the line of sight points to infinity**: at rest each eye's line of sight is straight ahead and the
two are parallel (no convergence), in the rig and in the eye model; the optic axis is alpha from it. (The PI's word was *kappa*: the angle the model then called kappa, the line of sight against the optic axis, is now called alpha, and kappa now means the line of sight against the pupil's axis, which no species here has measured.) (A first draft of this section proposed a per-eye primary position with an azimuth,
which would put the same angle in two places; the PI chose against it.)

- **Alpha already is it.** Alpha is the angle between the eye's optic axis (the axis of its cornea and lens) and its line of sight, a
  turn fixed in the eye. The human's is about 5°, the optic axis temporal of the line of sight (the human's angle kappa, against the pupil's axis, has the same numbers here). The same
  quantity for an eye that looks sideways is just larger, **the same sign (the optic axis temporal of the
  line of sight), with a vertical part too** (`alpha_deg: {h, v, sd}` in the entry). A mouse's is large; that
  is right, not a defect of the model.
- **The line of sight must be defined for every species (the PI, 2026-11-24: *"a mouse has no fovea ... it
  kinda does, at least they do align the eyes sometimes to look at something. So we have to define
  something. It's ok if sometimes they do not converge the eyes on the same target. Maybe different species
  deal with diplopia differently"*).** Each eye has its own line of sight, as the engine already has it (each
  eye is fitted on its own direction to a target; conjugate gaze and vergence are derived), so the two need
  not meet and nothing here asks them to. What has to be chosen is the axis in the eye that counts as *where
  it looks*. Two ways, which describe **the same observable**, the optic axis's direction in the head at rest
  (the line of sight's resting direction composed with alpha), and differ only in where the angle is kept:
  - **X, the convention: the line of sight is the direction the eye sees straight ahead in the head at
    rest.** Alpha is then the optic axis's whole angle from it, horizontal and vertical, large for a lateral
    eye (the human's 5° is the same quantity), and nothing else is needed: no new field, the primary position
    stays as it is. Alpha is a convention, not a retinal landmark; its number comes from where the optic axis
    points in the head (the orbit's axis, the eye's resting direction).
  - **Y, the anatomical or behavioral axis: the line of sight is the eye-fixed axis the animal looks with**
    (the fovea; the cat's area centralis; for a species without one, where fixated targets fall on the retina,
    if measured, as in prey capture). Alpha is then a landmark's angle from the optic axis, measured on retinas
    or in behavior, and **how lateral the eye is lives in the line of sight's resting direction in the head**
    (a primary position with an azimuth): the two numbers the PI named, which the engine has one half of
    (`Eye3D::primary_pitch_deg`).
  - Either way nothing is lost: X's alpha is Y's alpha plus Y's resting azimuth, so a page given in X can be
    moved to Y when a species' fixation axis is sourced. **Decided: X**; the pages give
    what a source gives (an angle from a retinal landmark, the optic axis's resting direction in the head,
    where fixated targets fall on the retina) and say which convention each number is in. The primates have a
    fovea: Y is X for them, within a few degrees. A source that says where the eye points while the animal
    looks at a target (the ferret's 45 to 54°) is target-based, not a resting direction: the page says so.
- **The primary position stays as it is** (`Eye3D::primary_pitch_deg`: Listing's reference, a pitch from
  straight ahead), the line of sight's, not a species' laterality. What it is for a species is [open].
- **Gaze stays in the head's frame** (PLUGINS-SPEC 8.11, decision 1: zero is straight ahead along x). With alpha
  carrying the laterality, a lateral-eyed animal at rest reads 0 and its pupil faces alpha to the side.
- **What this costs the model** (said now, for the core's session):
  - The fit's alpha prior is 2° (8.5.3); a species whose alpha is tens of degrees needs its own mean and a
    width that is the spread of that direction in the animals (and of the head's posture), not 2°.
  - The rendered source's `alpha` setting is limited to ±10° today (`rendered_eye.cpp`, `declare_double`), and
    its optical frame is a plain rotation (`R_ho = R_he · rot_z(alpha)`), so a large alpha works once the
    range is lifted; and a camera placed straight ahead of the eye would see the pupil alpha off its axis, as
    a real rig sees a mouse from the side: a species' profile places its camera by it.
  - A camera that sees both eyes at once makes no sense for eyes that look in opposite directions: those
    species get a camera on each eye.
  - Vergence (left minus right of the eyes' angles) keeps its meaning: alpha is inside each eye, not in the angles.

## The orbit's orientation (2026-11-24, later: the PI, *"another parameter of the head across species has to be the orientation of the orbit"*)

Alpha is an angle in the eye (the optic axis against the line of sight). **The orbit is in the head**, and the direction it opens (where the lids and the skin around the eye face) varies by species: straight
ahead for Le Grand's eye and the human's, tens of degrees to the side in the mouse. It is **a second angle beside alpha, not the same one**: a mouse's optic axis is 64° sideways and so, by this table, is its orbit
(about 52° by the bony rim, below), but a species could have one without the other. The renderer's lids and face are in the orbit's frame (`EyeSurfaces::orbit_h`, `orbit_v`, deg from straight ahead: temporal and up positive; 0 for Le Grand and the human); without it the
pupil of a laterally-eyed animal sits outside a lid opening that faces forward. **A population has one required key, `orbit_deg: {h, v}`** (built by the core session, 2026-11-24).

**The definition (decided here, by the data's reach: the PI may change it).** What is measured on skulls is the orbit's **margin plane** (the plane through the rim: orbitale superius, anterius and inferius), and **Heesy's
orbital convergence *c*** is the dihedral angle between that plane and the midsagittal plane: a plane facing straight ahead is 90°, so **the plane's normal is 90° − *c* to the side** (not *c*/2; checked in the definitions
of Cartmill, Kopania and Clark 2025, Denion et al. 2015 and Pilatti and Astúa 2017, all read). The human's lids face about 0° while its margin plane faces 10.7° to the side (*c* 79.3°, n = 2 skulls), so the **lids
are taken to face as much less to the side than the bony rim as the human's do: `orbit_deg.h` = (the species' 90° − *c*) − the human's 10.7° = 79.3° − *c***. That is **an assumption**, named in every description: no source measures any species'
lid direction (the palpebral fissure's), and the human's own rim offset varies by method (8.1° to 17° in the sources the primate pages read), so a few degrees of every value is the method's, not the animal's.

| | *c* (Heesy's convergence) | the rim's normal, to the side | **`orbit_deg.h`** = 79.3° − *c* | cross-check |
|---|---|---|---|---|
| human | 79.3° (n = 2) | 10.7° | 0 (by construction) | the lids, 0°; Shigehara 1996: rim 14.5°, axis 20.8° (46 skulls) |
| rhesus macaque | 73.9° | 16.1° | **5.4°** | Shigehara 1996 (6 skulls, the human in the same table): +4.2° by the rim |
| common marmoset | 63.5° | 26.5° | **15.8°** | Shigehara 1996 (16 skulls): +17.2°; the page's old lead, 55°, is contradicted (below) |
| domestic cat | 65.4° | 24.6° | **13.9°** | Heesy 2004's own table is quoted at 66.3° (+13.0°) |
| ferret | 35.3° (*M. putorius*, polecat-ferret hybrid, one cell; n not known) | 54.7° | **44.0°** | none |
| mouse | 38.3° | 51.7° | **41.0°** | one museum skull, 38.85° (+40.45°); Samonds 2019 quotes "pupils directed outward at 51.7°" from Heesy |
| rat | 32° (the black rat's row, *R. rattus*) | 58.0° | **47.3°** | one Norway rat skull, 30.7° (+48.6°) |

The values for the human, rhesus, marmoset, cat and ferret are **one table's column** (Kopania and Clark 2025, Supplementary Table S1, *orbit_convergence*, read in the spreadsheet; its source column says Heesy 2004 or Heesy 2005 for each); the mouse's and rat's are
Heesy's as quoted in Ng et al. 2010, Table 1 (the page's agent read the quote, not Heesy), the two single skulls being that supplement's own measures (a different landmark, orbitale posterius for inferius). **Heesy 2004 itself was read by no one** (closed): every *c* is a secondary
reading of it, said so on each page. Reliability **C** for all six (the primates' Shigehara cross-check is **B**).

**Vertical, `orbit_deg.v`: [open] for every species, 0 is a named stand-in** (`orbit_v` in each `stand_ins`). Heesy's dataset has a frontation (the cat's 56.9°, the marmoset's 83.5°) and a verticality, but against skull reference planes (the palate, the
Frankfurt plane), not the animal's habitual head posture, and no human value to subtract: a vertical `orbit_deg` would need both. For the mouse, the page's eye axis is 22° above horizontal and the orbit's normal is higher still if it points up (the horizontal part of a rim normal that points 22° up is larger than 90° − *c*: 57.8° for the mouse, 66.2° for the rat,
so the values above are a floor for *h*).

**What the pages say** (each has `## The orbit's orientation (for orbit_deg)`): the table of numbers, the arithmetic, what each source's definition is, the leads checked (Heesy's 73.9° for the rhesus is now seen in a table; the marmoset's old lead of 55° is not found in Heesy's data, which says 63.5°; the page it was
attributed to, PMC6632579, is a pigeon paper). The pages' own proposals differ from the table above for the **rhesus (4.2°), marmoset (17.2°) and cat (13.0°)** by 1.4°, 1.4° and 0.9°: they use Shigehara's primate skulls (the human in the same table) and Heesy 2004's 66.3° for the cat, and the file uses
one source for all six so that the species share a scale.

## The iris radius: the limbus, in millimetres and in degrees (draft, 2026-11-24)

The PI: *"In many animals I can't see a clear distinction between iris and sclera, no limbus. Not sure if it is because the iris is
just that big and no sclera is seen through the eyelids"*, *"or maybe it is that the sclera is not always white? I actually don't
know"*, and on the parametrization: *"Not sure what the best parametrization of iris is. In a case like that it may be degrees? how many
degrees of the circumference is iris?"*

- **What the field is.** `iris_radius` is the **limbus's radius** over `R` (half the corneal diameter, white to white): where the cornea's
  sphere meets the sclera's. It is an **anatomical** size and exists where an image doesn't show it: the cornea always ends, and
  calipers, OCT and histology find its edge. What can be missing is **contrast**, three ways, each documented per species on its page
  (*Iris radius and the limbus*): (1) **the lids cover it:** the cornea and iris fill, or overfill, the lid opening, so no sclera shows;
  (2) **the sclera is not white:** pigmented, or dark like the iris, so the two don't differ in light or in infrared; (3) the iris is
  dark and low in contrast in the infrared band too. A visible iris circle (the way *placing by hand* sets `R`, 8.8.1) can then not be drawn.
- **In degrees.** The limbus's size as an angle is dimensionless, can't contradict the cornea (a limbus wider than the cornea's radius is
  impossible in degrees, and just a wrong number in millimetres), and says directly how much of the globe the iris covers. Two angles,
  worked out from the measured diameter `W`, `Rc` and `D` (not new measurements):
  - **`φ` = asin((`W` / 2) / `Rc`)**, the cornea cap's half-angle **about the cornea's own center**: the angle the core already uses for the
    glints' validity (`cornea_cap_rad`: 48.6° for the default eye);
  - **`θ` = atan((`W` / 2) / `x`)**, `x` = `x_l` = (`D` − `Rc`) + sqrt(`Rc`² − (`W` / 2)²) (the limbus's plane), the limbus's half-angle **as seen from the eye's rest
    center** (human 31°, the spec's "limbus 31° off the pupil's axis"), whose double, 2 `θ`, is **how many degrees of the globe's circumference the
    iris spans**, and is the number to hold against the lids: the renderer's lids are in degrees from that center (the corners at ±55°,
    the margins at 18° and −22° at the middle), so the iris is visible beyond the lids' margins exactly where `θ` is outside them.

  | | `W` (limbus, mm) | `W/2` over `R` (globe) | `φ` (about the cornea's center) | `θ` (from the rest center) | iris arc 2 `θ` |
  |---|---|---|---|---|---|
  | Human (`human` entry) | 11.8 | 0.52 | 49° | 31° | 62° |
  | Le Grand | 11.7 | 0.47 | 49° | 28° | 57° |
  | Rhesus macaque | 11.39 | 0.63 | 62° | 39° | 78° |
  | Common marmoset | 6.0 | 0.62 | 57° | 38° | 77° |
  | Domestic cat | 16.4 | 0.83 | 67° | 56° | 112° |
  | Mouse | 2.6 | 0.80 | 58° | 53° | 105° |
  | Rat (a stand-in: three sources disagree) | 5.1 | 0.83 | 59° | 56° | 112° |
  | Ferret | [open] | | | | |

  The iris takes about 60° of the human's globe, 77° to 78° of the rhesus's and marmoset's, and **more than 100° of a cat's, mouse's or rat's**: the cornea spans most of the front of
  the eye, and with the renderer's (human) lids opening about 110° across and 40° high, a face like that has little or no room for sclera. The first of the three reasons.
- **What the species pages found** (each page's *Iris radius and the limbus*; the PI's three possible reasons):

  | | Cornea against the lid opening | Sclera | Infrared iris against sclera |
  |---|---|---|---|
  | Rhesus | about 2 mm of sclera shows at each corner; the top and bottom of the limbus sit at or under the lids (fissure 16.9 mm long) | pigmented: iris against conjunctiva differs 7 to 14 of 100 in photographs, 36 in humans | [open] |
  | Marmoset | the cornea fills the opening (iris over outline 0.745), the lids cover it above and below | not pigmented, among the brightest of 15 primates (secondary sources) | [open] |
  | Cat | cornea 82 % of the fissure's length; most of the limbus hidden, little sclera | bright (161 of 255), but iris against sclera only 50 grey levels (dog 122) | [open] |
  | Mouse | the lids sit at the limbus (fissure 2.3 to 2.6 mm high against a 2.6 mm limbus); at most 0.35 to 0.65 mm of sclera per side, at the corners | pigmented, dark grey | iris and rim the same grey; none of nine rodent trackers finds an iris edge, all use the pupil |
  | Rat | no source | pigmented rats: melanin in the sclera, an almost fully dark eye disc; albino: none | the pupil and the corneal reflection only |
  | Ferret | the lids at the perilimbal cornea; sclera "barely exposed" | dark grey (brightness 128; cat and dog 161 to 172) | poor pupil-to-iris contrast; iris against sclera [open] |

  **So both of the PI's guesses hold, and differ by species:** the lids cover the limbus in every one of them (most completely in the
  mouse, cat and ferret), and the sclera is not white in the pigmented species (mouse, rat, ferret, rhesus), so the boundary is weak
  even where the sclera shows. Nothing was found for infrared except that rodent trackers use the pupil only.
- **The entry keeps `iris_radius`** (the core's loader, the by-hand placement, today's tests); the pages give `W` in mm and both angles. An
  angle as the stored field (`φ`, with `W/2` = `Rc` sin `φ`) is the core's decision **[open]**; the pages' lean is `φ`, because it can't
  produce an undrawable eye and it is what the glints already use.

## The lens and P4 (2026-11-24)

**Updated (2026-11-24, later; the core session, at the PI's request: *"DPI should use the current eye model lenses"*).** DPI no longer starts from a fixed 6.5 mm and 1.73: **`EyePopulation::purkinje()`** traces P1 and P4 paraxially through the population's cornea and lens and gives
the sphere P4 − P1 turns on (`turn_radius_mm`) and the P4-against-P1 coefficient (PLUGINS-SPEC 8.5.4 has the derivation). Per eye (sphere / coefficient): le-grand 6.43 / 1.76, rhesus 5.8 / 1.92, marmoset 2.6 / 1.75, cat 2.1 / 1.84, rat 1.0 / 2.68, mouse 0.2 / 2.86, ferret −0.9 / 2.77.
**The pages' "6.5 mm start" and geometric `c4 − c1` below are the first-order geometry the pages derived, not the number DPI uses now**; where they quote DPI's start value they are outdated. **The renderer now draws the same lens** (`EyeSurfaces` reads `optics`: SPECIES-SPEC 2), so its truth agrees with DPI's model for each species.

The PI: *"for DPI, we need some geometry relevant to p4."* P4 is the reflection from the lens's posterior surface, so each entry gets an
**`optics` block** (the core session's schema; every key required, lengths over `R`, the radius a positive length):
`lens_depth` (the lens's front surface from the apex: the anterior chamber plus the cornea), `lens_thickness`, `lens_front_radius`,
`lens_back_radius` (P4's mirror), `lens_index` and `cortex_index` (the lens's equivalent index, and the cortex's that reflects P3 and P4;
a mean only). The mirrors' centers of curvature follow from the entry: `c1 = D − cornea_radius` (= `cornea_offset`) and
`c4 = D − (lens_depth + lens_thickness − lens_back_radius)`, **`c4 − c1` is the DPI signal's sensitivity** (P4 − P1 turns with the eye in
proportion to it; the DPI plugin's `R`: 6.5 mm for Le Grand's eye, 6.1 fitted). A number with no source is the human's (Le Grand's lens over 12 mm: thickness
0.333, front radius 0.85, back radius 0.50 of `L/2`, so times the species' `L/2` in mm, then over the new `R` in the file; indices 1.42 and 1.386), named a stand-in as everywhere else.

| | lens thickness | over the axial length | front / back radius (mm) | indices (equivalent / cortex) | `c4 − c1` (mm, geometric) | P4 in the species |
|---|---|---|---|---|---|---|
| Human (Le Grand) | 4.0 | 17 % | 10.2 / 6.0 | 1.42 / 1.386 | 6.2 (6.5 used, 6.1 fitted) | the method |
| Rhesus macaque | 3.31 | 17 % | 9.32 / 6.13 (two small Purkinje studies, 6 animals) | 1.447 / 1.386 (stand-in) | 5.81 ± 0.87 | imaged in three studies; awake rhesus: the brightest spot in the pupil, visible to about 10° |
| Common marmoset | 1.93 | 19 % | 4.36 / 2.56 (stand-ins) | 1.42 / 1.386 (stand-ins) | 2.45 (2.14) | only P1 (EyeLink); plausible by the model |
| Domestic cat | 8.0 | 39 % | 8.77 / 5.16 (stand-ins) | 1.42 / 1.386 (stand-ins; the power budget says about 1.54) | 1.57; 0.4 to 5.4 for a back radius of 4 to 9 mm | P1 and P4 tracked in awake cats with a DPI (Körding 2001) |
| Mouse | 2.05 | 63 % | 1.23 / 1.16 (reliability C) | 1.63 / 1.38 | 0.13 ± 0.14 (−0.08 to +0.39): zero | no study; P3 would be easier than P4 |
| Rat | 3.71 | 62 % | 2.34 / 2.34 (Hughes, a secondary table) | 1.665 / 1.39 (stand-in) | 0.71 (0.41 to 0.81) | no tracker; Purkinje images photographed in albino rats for the lens (Mutti 1998, abstract) |
| Ferret | 3.42 | 49 % | stand-ins | stand-ins | about −0.7 to +1.8 | none found |

So DPI should work in the primates and the cat in principle, and **in a mouse P4 and P1 move together as the eye turns, so P4 − P1 carries
almost no rotation**. Two caveats the pages state. **A lens that does not close:** two spheres of the entry's radii cannot make a lens as thick
as the entry's (the cat's stand-in radii: the thickest lens they allow is 6.8 mm against 8.0; the mouse's, 2.00 against 2.05, which is inside
the radii's own spread). Real lenses are not spheres and the rays that matter go through the pupil, so the figures draw such a lens dashed and say
so; whether a loader should refuse it is the core session's call (the proposal made to it: require only that both radii exceed the largest
pupil's radius). **The stand-in radii of the thick-lens species are not a lens** and the pages say what they would need.

## What a page contains

1. **In short:** the entry's numbers in mm and what is solid, what is a stand-in, what is [open].
2. **The entry** (JSON as above), draft.
3. **The numbers:** one table, a row per parameter: `parameter · symbol · mean ± SD (mm or deg) · n
   (animals / eyes) · method · source · read · reliability`.
4. **Derivation:** the arithmetic from the measured numbers to the entry (the formulas above, with the
   species' numbers).
5. **Known, noted only (out of scope for the first plugin):** pupil shape and orientation (shape in
   light and dark; the slit's axis), the lid aperture (palpebral fissure, mm), the resting direction of
   the eye in the head (azimuth, elevation of the optic axis), the typical pupil diameter, how the eye
   differs from the schematic (Le Grand's) eye the renderer draws: said plainly.
6. **[open]:** what no source gave, what one source gave and another contradicts.
7. **Sources:** the full citation (authors, year, title, journal, DOI or PMID or URL), and for each,
   **how it was read: *full text*, *abstract only*, *a table or figure from a secondary source*, or
   *citation only* (someone else's report of it)**.

**Reliability**, a letter per row:

| | Means |
|---|---|
| **A** | measured in living animals of the species, n of 10 or more, the method stated, the primary text read, adult; another study agrees within its spread |
| **B** | the same with n under 10, or post-mortem or enucleated eyes (shrinkage said), or one study alone, or the animals young or of one strain, or a review's summary of the primary data read |
| **C** | derived (a number worked out from other measured ones, the arithmetic shown), indirect, or read only from an abstract or a secondary source |
| **D** | not measured for this species: a stand-in (named, with its source) or the human's fraction carried over |

**Rules for the numbers** (the PI's *"no hidden corrections"* and *"don't hardcode to look good"* apply
as they do in the code):

- A number appears only if it was **seen in a text that was read**; one recalled from memory is marked
  **[recalled, unverified]**, is not in the entry's means, and is listed for someone to check.
- Mean ± SD of **animals**, with `n`; if a paper gives a standard error, convert it and say so; if it
  gives a range only, say so and do not invent an SD.
- Adults, with the strain, sex and age said. Where growth makes an adult's number different, the page
  says at what age it stops changing.
- Where two studies disagree, both are in the table; the entry takes the n-weighted mean of the adult
  studies, and its width includes the spread between studies. Say which one was left out and why.
- Living-eye measurements (A-scan ultrasound, OCT, keratometry) are preferred over fixed or enucleated
  eyes; say which each study used.
- Never invent, round to look right, or smooth a conflict away. Write **[open]** and say what is needed.
