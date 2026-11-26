# OpenIris 2: eyes of other species (the `other-eyes` plugin)

**Status:** 2026-11-24, **the PI approved the design and decided its open questions** (section 10). **Built (uncommitted, 2026-11-24):** the renderer's `EyeSurfaces` and the lids' orbit frame (section 6, 1), the source's `source.rendered.population`
setting (6, 3), the wider ranges (6, 4), the `other_eyes` plugin with its six profiles (section 4), tests. **Not built:** the drawable check beyond the loader's, the rigs (6, 5), the Settings listing of stand-ins (section 4). The numbers come from the species pages in [docs/eye-populations](../eye-populations/README.md), which are
sourced and still being checked; the geometry's wording is being revised by the session that owns the core's eye
model (PLUGINS-SPEC 8.5.3, 8.5.4), so this page uses the entry's fields and says where it leans on that revision.

The PI: *"lets start a different thread building the same for different animals and creating our database and a
plugin that would have profiles with realistic rendered eyes for the different species. They should reuse the
same rendering code. For now don't change textures or eyelashes. But future versions will have some parameters to
adjust the texture of the iris to better fit the different species and also the eyelashes. Maybe something else
also about the eyelids. Not sure. But for now I am ok, just changing the geometry of the globe and using the same
rendering engine for all of them."*

## Contents

1. [What it is](#1-what-it-is)
2. [What the renderer takes from a population](#2-what-the-renderer-takes-from-a-population)
3. [What changes in the picture, and what does not](#3-what-changes-in-the-picture-and-what-does-not)
4. [The profiles](#4-the-profiles)
5. [Extension points for later](#5-extension-points-for-later)
6. [What has to change in the core](#6-what-has-to-change-in-the-core)
7. [What the plugin does not do](#7-what-the-plugin-does-not-do)
8. [Tests](#8-tests)
9. [Where each species stands](#9-where-each-species-stands)
10. [Decisions and open questions](#10-decisions-and-open-questions)

## 1. What it is

A plugin of **data and profiles**, with no renderer of its own:

- **The database:** one eye population (PLUGINS-SPEC 8.5.4) per species, made from that species' page in
  `docs/eye-populations` and **already shipped as data**: `populations/species.json` beside the core's `eye-models.json` (the
  PI wanted the eye model selector to read a database file; the loader reads every `populations/*.json` and each plugin's
  `populations/` folder, 2026-11-24), so the species are choosable in Settings, Eye model today. The file **stays in the core's `populations/` folder** (the PI, 2026-11-24), not the plugin's; the entry: the globe's radius `R` (the sclera's sphere about `B` through the limbus, without the cornea), the parts as fractions of it, kappa, the eyes' distance, the
  reach ratio and **the pupil's smallest and largest size** (the PI, 2026-11-24: *"max and min pupil size should be a
  parameter here too"*), each with a mean and a width. The human's stays the core's.
- **Profiles:** for each species, a profile of the core's `source.rendered` (RENDERED-EYE-SPEC 10) with that species'
  population, so its realistic rendered eye is drawn with the species' globe, in a camera rig that suits its size.
- **No code that draws:** the plugin's `plugin.cpp` only registers its populations (and the profiles load as every
  plugin's do, PLUGINS-SPEC 22.4). **It must not fork the renderer** (the PI: *"They should reuse the same
  rendering code"*): the core's ray tracer draws every species, with the geometry read from the population
  instead of from constants (section 6).

**Name: `other-eyes`** (the PI, 2026-11-24); its id is `other_eyes` because a plugin's id is an identifier (its generated C++ names are made from it). The folder `plugins/other_eyes`, the module `openiris-other_eyes`, the title *Other eyes*,
**off by default** (the PI), turned on in Settings, Plugins (like `dpi` and `sam`; the species' populations are the core's file, so they are
choosable in Settings, Eye model with the plugin off or on: what the plugin adds is the profiles).

## 2. What the renderer takes from a population

The renderer draws Le Grand's eye (RENDERED-EYE-SPEC 2): spheres and planes along the optic axis, origin at the
center of rotation, in millimetres, as constants in `rendered_eye.cpp` (`kR1`, `kC1`, `kR2`, `kC2`, `kIrisX`,
`kR3`, `kC3`, `kR4`, `kC4`, `kLimbusR`, `kIrisR`, `kEntrancePupilX`, `kLidR`, `kFaceX`: dozens of uses in that file, none
elsewhere). **The proposal: those become one `EyeSurfaces` in millimetres, built from a population, and the numbers are what
the core's `le-grand` entry builds** (the entry the rendered and synthetic sources name today, `FrameSource::eye_population()`:
one center of rotation 13.5 mm behind the apex, `R` 12.33 mm: the sclera's sphere about it through the limbus), so the rendered eye is drawn as it is now, to the same pixels.
The core's session notes the one wrinkle: **a population's fractions are measured from `B`, the eye's rest center** (the
center the vertical turns are about: 12.5 mm behind the apex for the `human` entry, `R` 11.44), not from Le Grand's 13.5
mm center, so `EyeSurfaces`' origin is `B` and moves with the population (1 mm between the human and Le Grand); the
renderer's own two-centers law (`Scene::shift`, the reach ratio) is the core's.

**Version 2 of the database (2026-11-24, the PI's decision to the core's session; PLUGINS-SPEC 8.5.4):** `R` is the **globe's radius**, the sclera's sphere about `B` through the
limbus, not half the axial length, and the pupil is a `pupil_offset` behind the limbus's plane in place of a `pupil_distance`. For an entry with radius `R` (mm), `Rc` = `cornea_radius` × `R`,
`C1` = `cornea_offset` × `R` (the cornea's center in front of `B`), `D` = `C1` + `Rc` (the apex), `W/2` = `iris_radius` × `R` (the limbus's radius), the limbus's plane
`x_l` = `C1` + sqrt(`Rc`² − (`W/2`)²) from `B`, the pupil's distance `x_l` − `pupil_offset` × `R`, `e` = `D` minus that (the entrance pupil's depth behind the apex), and `s` = `R` / 12.33 mm
(12.33 is `le-grand`'s `R`):

| Part of the drawn eye | Taken from | How |
|---|---|---|
| Anterior cornea: radius, center | `cornea_radius`, `cornea_offset` | `Rc` and `D − Rc` (`le-grand` 7.8 and 5.7; `human` 7.8 and 4.7) |
| The limbus, the iris's visible edge | `iris_radius` | a circle of radius `W/2` where the cornea's sphere meets the sclera's: the sclera's sphere about `B` of radius `R` is what meets it, by construction (`le-grand` 12.33 mm) |
| The iris's plane | `optics.lens_depth` | **the renderer draws the iris at the lens's front vertex**, `lens_depth` behind the apex (the chamber's depth: Le Grand's 3.6 mm, the cat's 4.51), and sees the pupil through the cornea, so the entrance pupil follows by refraction. The fit's model puts the iris in the limbus's plane (version 2, the core's decision); the two differ where the sphere through the limbus is deeper than the chamber (README, *Version 2*) |
| The camera's aim | `pupil_offset` | the entrance pupil, `x_l` − `δ` from `B`, as now (`le-grand` 10.4 mm from its center, `human` 9.44 from `B`) |
| The posterior cornea | the cornea, the iris | Le Grand's thickness scaled with the cornea, and **the sphere that meets the iris's plane at the iris's root** (0.94 of the limbus's radius), as Le Grand's does: otherwise a deep cornea (the cat's) would stop the iris short and draw a limbus where there is none |
| The lens's two surfaces and indices | `optics` | **from the entry (built 2026-11-24, at the core session's request: DPI traces P1 and P4 through each population's lens and the renderer's truth must agree)**: the front surface at the iris's plane with `lens_front_radius`, the back vertex `lens_thickness` behind it with `lens_back_radius`, and the two indices `lens_index` (refraction) and `cortex_index` (the surfaces P3 and P4 reflect from) in `EyeSurfaces::r3`, `c3`, `r4`, `c4`, `n_lens`, `n_cortex`; `le-grand` gives the old constants back (c4 11.9) |
| The refractive indices | none | Le Grand's, unchanged |
| The eyelids' sphere, the face's plane | `D`, `R`, `orbit_deg` | the sphere 0.3 `s` outside the apex (`le-grand` 13.8 = 13.5 + 0.3), the face plane 7.5 `s` behind the apex (`le-grand` 6.0 from `B`), **both in the orbit's frame: turned to the direction the orbit opens (below)** |
| Kappa | `kappa_deg` | as the `kappa` setting does now (the optic axis against the line of sight) |
| The eyes' distance | `eye_distance` | `ipd` for a camera that sees both eyes (63 mm now; `human` 5.51 `R` = 63 mm) |
| The pupil's size | `pupil_min`, `pupil_max` | the limits of the drawn pupil: the renderer's `pupil_diameter` and its hippus stay as they are and are bounded by the range (how the range is used beyond that, say a pupil that follows the light, is **[open]**; the setting's range, 1 to 9 mm now, is the human's); a slit or oval pupil is drawn as its area-equivalent circle, said on the page |
| The two centers | `reach_ratio` | by the law of 8.5.3, the same function in the renderer and in the model (the core's, built: `Scene::shift`, the `reach_ratio` setting) |

So **the globe's geometry is what changes**: its size, the cornea's radius and place, the limbus, where the pupil's
plane is, kappa, the eyes' distance and the reach ratio, the PI's list. Everything else is the human's eye drawn at
the species' scale `s`.

Two things this makes visible, said now:
- **A population has to be drawable.** The limbus must fit on the cornea (`W/2` < `Rc`), the cornea's center in front of the center of rotation, the pupil's distance 0.4 to 1.4 `R`.
  `EyeShape::plausible` and `pupil_in_range` (the core's) are where this is checked, and a population that fails refuses to load, with the reason; the six species'
  entries pass (checked with the real loader, version 2). **What the loader does not check** and version 2 makes visible (README, *Version 2*): the iris is in the limbus's plane, and for every
  species here the sphere of the cornea's central radius is deeper at the limbus than the measured chamber allows or the cornea's image can explain, so `pupil_offset` is **negative** in
  all four (−0.44 mm rhesus, −0.15 marmoset, −1.54 cat, −0.30 mouse, and the rat's −0.74 on stand-in numbers: the pupil as the camera sees it lies in front of the limbus's plane). The cat's cornea is almost a hemisphere (the limbus's half-chord is 92 % of its radius)
  and the rat's is about the globe's radius: they test the model. A negative offset is accepted today; whether the renderer and the fit are right with it is for the core's session (section 10).
- **A scaled Le Grand eye is not each species' optics.** The lens is 17 % of the human eye's axial length; the cat's
  is about 39 %, the rat's 62 %, the ferret's 49 % (the pages); the mouse's fills most of the globe. The renderer
  draws the human proportions at the species' scale for the lids, the lashes, the face and the posterior cornea, so what it gets right is the **outside** (the globe, the
  cornea, the limbus, where the entrance pupil is, the glints on the cornea, P1) and, **since 2026-11-24, the lens's surfaces and indices from the entry's `optics`** (P3 and P4 where the
  entry's lens puts them: most of those numbers are stand-ins, the ferret's and rat's radii and the mouse's and cat's back radius among them, so the pages' reliability applies). What it still gets wrong is the **inside**
  that the entry does not say (the posterior cornea, a ball lens's gradient: the uniform `lens_index` refracts for it). Each species page says by how
  much its eye differs; the profile's description says it plainly. It is "just changing the geometry of the globe"
  and no more.

**The orbit's orientation (the PI, 2026-11-24, later): *"another parameter of the head across species has to be the orientation of the orbit"*.** Kappa is the optic axis against the line of sight, an angle in the eye; the orbit is in the head, and its lids and face open
in a direction that varies by species: straight ahead in Le Grand's eye and the human's, tens of degrees to the side in a mouse. A mouse's optic axis points 64° sideways while the renderer's lids open straight
ahead and hide its pupil, so the lids and the face must be in the orbit's frame. **A population gets one more required key**, `orbit_deg: {h, v}`: the direction the orbit opens, in degrees from straight ahead
(temporal and up positive; 0, 0 for `human` and `le-grand`, so nothing existing changes). *Built (2026-11-24): the core session added it (`EyePopulation::orbit_h_deg`, `orbit_v_deg`, required) and the renderer reads it (`EyeSurfaces::orbit_h`, `orbit_v`).* **The per-species values (researched 2026-11-24; [docs/eye-populations/README.md](../eye-populations/README.md), *The orbit's orientation*, has the table):** horizontal from skull measures, **`orbit_deg.h` = the human's 79.3° minus the species' Heesy orbital convergence *c***, i.e. the orbit's margin-plane normal (90° − *c* to the side) minus the human's 10.7°, so that the human stays at 0: rhesus 5.4°, marmoset 15.8°, cat 13.9°, ferret 44.0°, mouse 41.0°, rat 47.3°. **That rests on an assumption, named in every description:** the lids face as much less to the side than the bony rim as the human's do (no source measures a species' lid direction). Every *c* is a secondary reading of Heesy 2004 (reliability C), the ferret's one cell of unknown n, the rat's the black rat's row. **Vertical: [open], 0 is a named stand-in** (`orbit_v` in `stand_ins`): Heesy's frontation is against a skull plane, not the head's posture, and the human has none to subtract. The orbit is no longer coupled to kappa. *A check still to make: the lids open 41° to the side in the mouse while its pupil looks 64°; whether the lids clip the pupil at the camera's view is a render test (6, 3).*

## 3. What changes in the picture, and what does not

**Unchanged for every species** (the PI: *"For now don't change textures or eyelashes"*, then, 2026-11-24, *"do a bit of work to try to make it look more like the other species. Sclera color, iris texture, eyelashes. Whatever is simple"*): the iris's pattern
(drawn in rubber-sheet coordinates, so it fills whatever iris radius it is given), the lashes' curl, thickness and shape, the lids' shape (the canthi at ±55°, the margins' curves), the skin (**no fur**: a mouse's face is the human's skin), the lights' physics, the
sensor's noise, the pupil's dynamics (**and its shape**: a slit or an oval pupil is a circle of its equivalent diameter, below), the eye's movements (±12°, ±7° at `motion` 1).

**The look: six numbers, a first simple pass (built 2026-11-24).** `RenderedEyeParams::look` (`EyeLook`, settings `source.rendered.sclera_albedo`, `iris_albedo`, `iris_contrast`, `upper_lashes`, `lower_lashes`, `lash_length`; the human's are 0.74, 1, 1, 140, 40, 1 and
draw exactly what the renderer always drew): the sclera's brightness, the iris's brightness and its texture's contrast about its own mean, the number of lashes on each lid and their length. They are **not in the eye population** (the core's schema, a fit's prior) but in the profiles:
`plugins/other_eyes/looks.json` holds each species' six numbers and a sentence of basis, and `make_profiles.py` writes them into the profile and says in its description that **the look is chosen, not measured**. Every number there is a stand-in made to show the *direction* of each difference (a darker, flatter iris in the rodents and
the ferret; none of a rodent's lashes drawn; the cat's coarse iris and its few upper lashes; a pigmented, dimmer sclera in the primates), from general descriptions recalled and not checked against a text. A researched look (infrared reflectance of each sclera and iris, lash counts and lengths) replaces them species by species. **Not done:** fur, a slit or an oval pupil's shape, the third eyelid, iris pattern per species (only its brightness and contrast change), the sclera's pigment patches.

**Scaled with the eye by `s` = `R` / 12.33 mm**, so it is the same eye drawn smaller or larger, not a different one:
the lids' sphere and the face's plane (above), the lashes' lengths and thickness (a lash is 3 to 7.5 mm on the
human's upper lid), the lights' discs and distances, the camera's distance (section 4). The alternative, leaving
the lashes and lids in absolute millimetres, would put human-sized lashes on a mouse's 1.7 mm globe, covering it.
**Decided (the PI: *"do what you think is best for scale lids as long as it is very simple"*):** scale **everything** by `s`: one rule for the whole scene, lids and lashes
included (`lashes` stays the setting it is). A species' own lash length is what a later version adds (section 5).

**The pupil's size is a parameter of the population** (the PI: *"max and min pupil size should be a parameter here too"*): `pupil_min`
and `pupil_max`, diameters over `R` (the globe's) with a mean and a width, shown in mm (README). The rendered source then keeps the subject's
pupil between them (how it moves inside the range is [open]), and a species' profile sets the pupil finder's limits (`pipeline.pupil.min_radius` and `max_radius`, in pixels)
from them and the camera's scale, so a mouse's 1 mm pupil and a cat's slit are searched for at their size. Where a page has no sourced
range it says [open] and the entry's number is a named stand-in (the human's range in `R`, as for every other missing number). A slit or
oval pupil (the cat's, the ferret's, the rodents') is drawn as a circle of its **area-equivalent diameter**, an equivalent, not the
shape; the shape and its orientation stay **noted on each page only**.

## 4. The profiles

One profile per species, **all six** (the PI, 2026-11-24), named
*Realistic synthetic eyes, <species>* and listed under the plugin's title, each:

- `source.rendered` with the species' population **[open: the setting's name, the core's `subject.population`]**, the
  rig `one per eye` (a camera on each eye), the standard infrared pipeline (`pupil.centroid.approx`, `glints.blob`,
  `pupil.centroid`, `torsion.iris`, `eyelids.edges`) and the `gaze.eye_model` calibration, **the same steps as the
  core's human profile**, so a species' profile differs from it by its population and its rig;
- **a rig that is the goggles' scaled by `s`** (the `custom` setup: the camera's distance 70 `s` mm and the LED's
  distance and disc by `s`, with the goggles' lens and pixels): the **same image** of a
  smaller or larger eye, so every threshold in pixels of the core's profile is right and the pupil is the
  same number of pixels. **Decided (the PI: very simple):** one scale for the whole scene. A real rodent rig is closer and magnified; this is a
  deliberate simplification, a general rule that is not fitted to the images, said so in each profile's README;
- **kappa is the laterality, nothing else** (the PI: *"just kappa"*; the README's convention **X**): the entry's `kappa_deg` is the optic axis's whole angle from the line of
  sight, so a lateral eye has a large one and the eye model has no resting azimuth. **For the rig and for the eye model the line of sight points to infinity**
  (the PI): at rest each eye's line of sight is straight ahead and the two are parallel, no convergence, so the eye model's rest gaze and the rig's fixation targets are
  at infinity in the head's frame. The optic axis is kappa from it, so **a camera that faces the pupil** (its azimuth the pupil's direction, as a real rig puts it beside a mouse's head);
  **no `both eyes` rig:** a camera that sees both eyes can't see eyes that look in opposite directions, so the core refuses the combination, naming the population.

**The ferret and the rat ship with stand-ins** (the PI: *"all six"*, and the ones the pages could not source are named, not held back): both are in `populations/species.json` with every
missing number a **named stand-in** (the human's fraction or width; the ferret's cornea and iris are the human's fractions of half its axial length; the rat's eyes' distance is the human's fraction
of `R`; the rat's kappa is the mouse's, the nearest sourced relative; the ferret's 49.5° is the middle of 45 to 54°, where a target in front of the nose falls from the optic axis, target-based).
Each profile's description says plainly that it is *mostly stand-ins: a scaled human cornea on a ferret's globe*, and Settings shows each stand-in as one.

**What a person sees:** in millimetres and pixels, never ratios (the PI): Settings lists each population's numbers
in mm for its `R`, with the reliability letter of each (A to D, the pages') and a line saying which are the human's
numbers carried over. A stand-in is shown as one, not as a measurement.

## 5. Extension points for later

No code now. Each is a block that an entry may carry **in addition**, absent meaning the human's, so adding one
later breaks no entry and no renderer (the human is the default of each):

| Block | What a species would change | Where the renderer reads it |
|---|---|---|
| `iris` | the pattern's parameters (the pupillary ruff, the collarette's radius and zigzag, the fibres' count, the crypts' number, the furrows, the periphery's darkness), the albedo (infrared reflectance); and the **pupil's outline** (a slit's axis and aspect, an oval) | the iris table's generator (`rendered_eye.cpp`, per seed) and the pupil's edge function; the rubber-sheet coordinates already stretch to any iris radius |
| `lashes` | count and rows on each lid, length range, thickness, curl, direction, albedo; none (a species without) | the lashes' generator (the margin's roots, 12-segment curves); `lashes` and `mascara` are the switches that exist |
| `sclera` | the sclera's albedo and color (white now: albedo 0.74), pigmented or dark in some species, so iris and sclera may not differ; whether a limbus ring is drawn | the albedo constants (`kAlbedoSclera`, `kAlbedoLimbus`) and the limbus's shading |
| `lids` | the aperture (the canthi's azimuths and heights), the margins' curve (`U`, `L`, the exponent), how the upper lid follows the eye, the lid sphere's clearance, a third eyelid | the `Lids` structure (RENDERED-EYE-SPEC 4); PLUGINS-SPEC 24.10 for what the eyelid step reads |
| `optics` | **what DPI needs for P4 (the PI, 2026-11-24: "for DPI, we need some geometry relevant to p4")**: the lens's thickness and its two surfaces' radii (the posterior one is P4's mirror), the lens's index and its cortex's (P4's brightness), then the cornea's, aqueous's and vitreous's indices and the posterior cornea | the surfaces and indices in section 2's `EyeSurfaces`; the DPI plugin's P4 constants (below) |
| `fundus` | a tapetum (the cat's and ferret's eyeshine, a bright pupil in infrared) | the fundus's reflectance (the dark pupil now) |
| `movements` | the oculomotor range, a saccade's amplitude and speed, the head-eye coupling | `rendered_eye_state` |

Each page of `docs/eye-populations` already has a section *Known, noted only* with what a source says about these
for its species, so a later version starts from sourced notes. **[open]** whether these blocks live in the
population's file or in a second file beside it (the PLUGINS-SPEC 8.5.4 line: *"that is its own, beside the entry"*).

**What DPI takes from it** (DPI-SPEC 9; **updated 2026-11-24 by the core session**): DPI no longer uses fixed human numbers (6.5 mm for `R`, 1.73 for the P4-against-P1 coefficient): **`EyePopulation::purkinje()`** traces P1 and P4 paraxially
through the population's cornea and lens (PLUGINS-SPEC 8.5.4 has the derivation) and gives the sphere P4 − P1 turns on (`turn_radius_mm`) and the coefficient. For `le-grand` 6.43 mm and 1.76; for the species (sphere / coefficient): rhesus 5.8 / 1.92,
marmoset 2.6 / 1.75, cat 2.1 / 1.84, rat 1.0 / 2.68, mouse 0.2 / 2.86, ferret −0.9 / 2.77. Where the sphere is near zero DPI cannot tell the eye's turn from P4 − P1; that follows from the lens numbers, which are stand-ins. **The renderer now reads the same
`optics`** (section 2), so its truth and DPI's model agree for each species. The geometric `c4 − c1` of the pages (the paragraph below) is the first-order geometry, not the number DPI uses.
**Researched 2026-11-24** (README, *The lens and P4*; the core's schema: `lens_depth`, `lens_thickness`, `lens_front_radius`, `lens_back_radius`, `lens_index`, `cortex_index`):
`populations/species.json` carries the `optics` block for the six species it holds (its stand-ins listed). `c4 − c1`: 5.8 mm in the rhesus, 2.5 in the marmoset, 1.6 in the cat
(its back radius a stand-in), 0.1 in the mouse, 0.7 in the rat, −0.7 in the ferret (stand-in radii: the page's range is −0.7 to +1.8); so DPI is plausible in the primates and the cat and **not in the mouse, rat or ferret**.

## 6. What has to change in the core

Coordinate with the session that owns the eye model **before** any of it (it is renaming `Eye3D::center`, adding the
reach ratio and the kinematics now, and rewriting the renderer's motion by the same law); until it says its changes
have landed, none of this is touched. In order:

1. **`EyeSurfaces`** (named so because `EyeGeometry` is the image model's, `eye_model.hpp`): the constants of section 2 in one struct built from a population (`EyeSurfaces::from_population`; its defaults are today's constants, so the
   default draws as before), origin at `B`, used by every function of `rendered_eye.cpp`, the truth and the simple model alike, with the lids and the face in the orbit's frame. **Built (2026-11-24):** `src/core/include/openiris/eye_surfaces.hpp`, `src/core/eye_model/eye_surfaces.cpp`,
   `RenderedEyeParams::geometry`. The `le-grand` population draws the default's picture (a test: fewer than 1 pixel in 1000 differs by more than 8 gray levels).
2. **The registry and the database exist** (the core's `populations/` folder, read at start, a plugin's `populations/` folder too;
   `EyePopulation::from_json` wants every field a number, so a page's [open] fields are named stand-ins in the file, section 4): nothing to build for
   the plugin's data, only where the file lives. And
   `oi_add_plugin`'s `GIVES`, which today names components, accepts populations.
3. **The setting** that selects a population. **Built, and changed 2026-11-25 (the PI):** one setting, the subject's, `subject.population` (and its edited copy, Settings · Eye model), which the renderer reads to set its `EyeSurfaces`: what is
   calibrated and what is drawn are one choice, changed live. `source.rendered.population` and the renderer's `FrameSource::eye_population()` are gone; a rendered profile says which eye it is (`subject.population`, `le-grand` for the
   eye the renderer has always drawn). The basic synthetic source, which draws Le Grand's eye only, still says so. Not built: the population's draw by seed for a subject (the mean is drawn).
4. **Human-sized ranges.** **Built:** the rendered source's `pupil_diameter` limit is 0.2 to 12 mm (was 1 to 9), the `kappa` limit ±80° (was ±10°), a custom camera's and LED's distance 5 mm at the least (was 20 and 15), so a mouse's rig exists. **Not built:** the pupil finder's smallest
   radius is 4 px by default (`stages_pupil.cpp`), which the species' profiles do not hit (their pupils are the human's size in pixels at the scaled rig); a vertical kappa (the renderer has the horizontal part only); the fit's kappa prior is 2° (the entry's `kappa_deg.sd`
   is read, so a species' own width is used).
5. **The rigs:** `both eyes` refuses a population whose eyes look sideways **[not built]**; the profile's scaled `custom` setup is built (`plugins/other_eyes/make_profiles.py`).
6. **A check at load** that a population is drawable (section 2): the loader's (the limbus on the cornea, the pupil's distance a share of `R`) is built; `tests/test_eye_surfaces.cpp` checks every population's surfaces are ordered and the posterior cornea meets the iris's root.

## 7. What the plugin does not do

- No renderer, no ray tracer, no second iris generator, no species-specific branch in the core's code. A `switch` on a
  species' name anywhere in the renderer is the failure this design exists to avoid.
- No change of the iris's pattern, the lashes' shape or the lids' shape, no fur, no pupil shape (section 3): the look is six numbers (brightness, contrast, lash count and length), chosen, not measured.
- No claim that a drawn eye is that species' eye inside (section 2): the globe and cornea, nothing more.
- No fit of a species' parameters from images: a population is a prior (PLUGINS-SPEC 8.5.3).

## 8. Tests

- **Every population draws:** loads, passes the drawability check, renders, and the renderer's own tests that do not
  depend on the human's numbers (repeatable, pupil, glints P1, torsion) pass on it, one run per species.
- **The picture has the numbers the entry says:** from the truth (RENDERED-EYE-SPEC 9), the limbus's width in pixels
  against `W` through the camera, the entrance pupil's depth against `e`, the cornea's glint against `Rc`, the
  eyes' distance against `ipd`, at one camera and gaze, within a pixel.
- **The `le-grand` entry reproduces today's pixels** (the first change of section 6): byte for byte.
- **The plugin:** its `GIVES` match what it registers; every profile loads and checks; a population with a field out
  of range is refused.
- **A scale test:** a species' image at the scaled rig is the human's image with the globe's differences: the limbus,
  the pupil, the lids in the same pixels where the entries agree.

## 9. Where each species stands

Millimetres, from each page's measured numbers and the file's **version 2** (README, *Version 2*: `R` is the globe's radius; `D` is `B`'s distance behind the apex, 1.06 `L/2`
where no center is measured; the human, for scale, is the core's `human` entry). **Checked 2026-11-24:** an independent reader
re-opened the sources of each page's headline numbers; they match, with a few labels corrected and some sources it could not
read, listed in each page's second-reading section. Read the pages for their reliability letters (A: living animals, ten or
more, full text; D: a stand-in).

| Species | `L/2` | `R` (globe) | `Rc` | apex `D` from `B` | entrance pupil `e` | `pupil_offset` `δ` | chamber `a` (measured) | limbus `W/2` | kappa (h) | eyes' distance | Loadable | Page |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Human (the core's) | 11.8 | 11.44 | 7.79 | 12.51 | 3.07 | +0.36 | 3.6 | 5.9 | 5° | 63 | yes | [docs/eye-population.md](../eye-population.md) |
| Rhesus macaque | 9.85 | 9.03 | 6.44 | 10.44 (assumed) | 2.98 | −0.44 | 3.45 | 5.69 (11.4 mm, B) | 5° (stand-in) | 32.5 | yes | [rhesus](../eye-populations/rhesus-macaque.md) |
| Common marmoset | 5.13 | 4.84 | 3.56 | 5.43 (assumed) | 1.49 | −0.15 | 1.74 | 3.00 (6.0 mm post-mortem, 5 eyes) | 5° (stand-in) | 13 (doubtful) | yes | [marmoset](../eye-populations/common-marmoset.md) |
| Domestic cat | 10.32 | 9.89 | 8.93 | 10.94 (assumed) | 3.87 | −1.54 | 4.51 | 8.20 (16.4 mm, two studies) | 15° (area centralis) | 34.7 (stand-in) | yes | [cat](../eye-populations/domestic-cat.md) |
| Mouse (C57BL/6J) | 1.62 | 1.64 | 1.53 | 1.72 (assumed) | 0.43 | −0.30 | 0.52 | 1.30 (one caliper study, 3 to 4 mice) | 64° h, −22° v (X, 10 mice) | 9.1 | yes | [mouse](../eye-populations/mouse.md) |
| Ferret | 3.5 | 3.39 | 2.31 (stand-in) | 3.71 (assumed) | 1.15 | +0.35 | 1.31 | 1.75 (stand-in) | 49.5° (target-based) | 22 (a headset constant) | yes, mostly stand-ins | [ferret](../eye-populations/ferret.md) |
| Rat | 2.99 | 3.07 | 2.97 | 3.17 (assumed) | 0.71 | −0.74 | 0.88 | 2.55 (a stand-in: three sources disagree) | 64° h, −22° v (the mouse's, a stand-in) | 16.9 (the human's fraction of `R`, a stand-in) | yes, mostly stand-ins | [rat](../eye-populations/rat.md) |

![All the eye models at one scale](../images/eye-populations/comparison.svg)

*The eye models to scale (`docs/eye-populations/make_figures.py`, from `populations/species.json`); each species' page has its own figure.*

**"Loadable"** is the core's `EyePopulation::from_json`: every field a number. **The ferret and the rat load only because their missing fields are stand-ins** (the PI chose to ship all six, section 4): a scaled human
cornea and iris on a ferret's globe, the human's eyes' distance on a rat's. Their pages say which numbers are sourced and which are not; the file's `stand_ins` and each description say it too.

**What the core's changes do to a species' eye here:** the rest center moved from Le Grand's 13.5 mm to `B`, 12.5 mm
(1.06 `L/2`), so every stand-in `D` is 1.06 `L/2` (it was 1.125), the reach-ratio stand-in 0.82 ± 0.10 (it was 0.91 ± 0.04);
and **version 2 (2026-11-24):** the scale is the globe's radius, **as typed** (the PI, later that day: *"R should not change"*; the core's cornea center follows R, the cornea's radius and the iris's width: `derive_cornea_center()`, so `cornea_offset` has a width only in the file), and the entrance pupil is a `pupil_offset` behind the limbus's plane (README, *Version 2*). The numbers in `species.json` were worked out once from `D` assumed 1.06 `L/2`, so they inherit `D`'s stand-in (a 10 % error in `D` is 9 % in `R` for the primates,
6 % for the cat and mouse); they are no longer derived from it.

**Where the core refuses an entry:** `EyeShape::plausible` bounds the pupil's distance to 0.4 to 1.4 of `R` (`kMinPupilShare`,
`kMaxPupilShare`, `pupil_in_range`): the rhesus's 0.83 `R`, the marmoset's 0.82, the cat's 0.71 and the mouse's 0.79 pass (version 2's `R`). `from_json` requires
`pupil_min`, `pupil_max` and `optics` (all in the file). **The four load** (checked with the core's own loader on the rewritten file, 2026-11-24, `R` equal to the globe's radius the cornea and iris make to four decimals).

The mouse's kappa is the only one with both conventions sourced: **X** (the optic axis from head-forward at rest) 64° and
−22° from Oommen and Stahl 2008 (10 mice, a spread not given; its full text could not be re-read, its abstract
confirms 64° and 22°, and it states no sign convention, so the −22 is the page's reading, and the head frame is to be
confirmed); **Y** (where a pursued prey falls on the retina, from the optic axis) 64.3 ± 7.5° and 63.3 ± 9.9°
(Holmgren 2021, 3 mice): in the head's frame that focus is 1 to 4° from straight ahead and about 5° up, so the two
agree because the mouse aims its head at the prey, not its eyes. The ganglion cells' density peak is not where the
prey falls.

Where the numbers come from, in one line each: the human's centers of rotation are measured (four studies); **no species' is**
(every `D` here is the human's 1.06 `R`, marked assumed) and **no species has a measured reach ratio** (the human's 0.82 ± 0.10 is
carried over and the entry says so); the marmoset's, cat's, rhesus's and mouse's globe and cornea are living-eye measurements
(reliability A or B); the ferret's and rat's are one abstract or a review's table each (C).

## 10. Decisions and open questions

**Decided by the PI (2026-11-24):**
1. **The name:** `other-eyes`.
2. **Scale:** everything by `R` / 12.33 (lids, lashes, face, lights, camera), the simplest rule ("as long as it is very simple").
3. **The rig by the same scale:** yes (section 4).
4. **Profiles:** all six, the ferret's and rat's on named stand-ins (section 4).
5. **Laterality:** just kappa (convention X), and for the rig and the eye model the line of sight points to infinity (section 4).
6. **Off by default.**
7. **The file stays in the core's `populations/` folder.**

For the core's session:
- **A negative `pupil_offset`** (version 2; README, *Version 2*): five of the six species have the entrance pupil in front of the limbus's plane (−0.15 to −1.54 mm; the ferret's, on stand-in cornea and iris, is +0.35), because the cornea
  is not a sphere of its central radius out to the limbus. Is an offset below zero allowed by the fit and the renderer (the file loads), and should the limbus's ring be placed from a
  measured cornea height rather than the sphere through it? The numbers are the formula's, not adjusted.
- **`R` was worked out from `B`'s depth** (assumed 1.06 `L/2` for every species) and is typed now: a measured center of rotation, or a different rule for `D`, would mean recomputing every species' `R` once (the cornea's center then follows).
- **`EyeSurfaces`** and its origin at `B` (section 6), the lids' sphere and the face plane's reference point with it.
- **Kappa's range** (±10° in the rendered source) and prior (2°) and the rendered source's pupil range (1 to 9 mm): human-sized
  (sections 6 and 9). *Done:* the pupil-distance bound is now a share of `R`.
- **Whether a profile may change a population's widths**, and whether a plugin's entries may carry optional blocks (section 5).
- *Answered since the first draft:* the registry (`EyePopulations::add`), the setting (`subject.population`), the fractions
  measured from `B`, the scale as the globe's radius and `pupil_offset` (version 2); the pages and the file are reconciled to them.

Not decided: how much of Le Grand's inner optics moves into the entry (8.5.4's open item), whether a pupil's
diameter belongs to a population, the species' eye movements.
