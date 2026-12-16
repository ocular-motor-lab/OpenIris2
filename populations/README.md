# The eye model database

`eye-models.json` is the database that ships with OpenIris: the kinds of eye (populations, PLUGINS-SPEC 8.5.4,
[docs/eye-population.md](../docs/eye-population.md)) that Settings · Profile · **Eye model** chooses from. Every `*.json` file of
this folder is read (in the installed copy too, and in each plugin's `populations/` folder), the first entry of a name winning.
`eye-models.json` has the human and Le Grand's eye, `berkeley-eye-models.json` two human eyes with the optics of the Berkeley eye models
(made by `scripts/berkeley_populations.py`, docs/eye-population.md section 8), `species.json` the animals'.

A file is `{"openiris2_eye_models": 3, "populations": [ entry, ... ]}` (version 1, which had half the axial length for the radius and the
pupil's distance as a number, and version 2, which called alpha kappa and had the pupil's decentration as an entry of its own, are refused with a message in the log). An entry holds the scale in mm and every other part as a fraction of
it, each with a mean and a width. **The scale is the globe's radius** (the sclera's sphere about the eye's rest center, without the cornea; the
sphere through the limbus's ring), to the digits the entry has; **the limbus's plane, which holds the iris, the pupil's distance and the globe's radius
follow from the cornea, the iris and the pupil's offset** (PLUGINS-SPEC 8.5.4):

| Key | Holds |
|---|---|
| `name`, `description` | what it is called, a sentence |
| `radius` | the scale: `mean_mm`, `sd_rel` (a fraction of the mean) |
| `cornea_radius`, `iris_radius`, `pupil_offset`, `eye_distance` | `mean`, `sd`: in units of the scale. The cornea's radius; half the iris's width (white to white: the limbus's ring); how far behind the limbus's plane the pupil as the camera sees it is; the eyes' distance (between the eyeballs' centers) |
| `cornea_offset` | `sd` only: how far a calibration may move the cornea's center from the rest center. Its mean **follows** from the scale (the globe's radius), the cornea's radius and the iris's width, so that the cornea's sphere goes through the iris's ring on the globe: `sqrt(1 − w²) − sqrt(rc² − w²)` in units of the scale, `w` the iris's half width (an entry that gives a `mean` has it checked, within 0.0001) |
| `vertical_to_horizontal_ratio` | `mean`, `sd`: the pupil's excursion up and down over its excursion aside, no unit |
| `alpha_deg` | `h` (nasal), `v`, `sd`: the line of sight from the optical axis (the cornea's and lens's, the one P1 and P4 follow) |
| `kappa_deg` | `h` (nasal), `v`, `sd`: the line of sight from the pupil's axis; where it is not measured, alpha's (the pupil on the axis). The pupil's decentration is alpha less kappa |
| `orbit_deg` | `h`, `v`: the direction the orbit (the lids and the face) opens in the head, degrees from straight ahead, temporal and up positive; 0, 0 where it opens ahead (the human, Le Grand). No width. Required |
| `pupil_min`, `pupil_max` | the pupil's smallest and largest diameter over the radius (`sd` 0 where unknown) |
| `optics` | the lens, for the P4 image: `lens_depth` (the lens's front, behind the cornea's apex), `lens_thickness`, `lens_front_radius`, `lens_back_radius`, each `mean`, `sd` as a fraction of the radius; `lens_index` and `cortex_index`, `mean` only. **Required**: an entry without it is refused. The surfaces need not close into a lens; both radii must clear half the largest pupil's diameter. Read by DPI (P1 and P4's optics, `EyePopulation::purkinje`) and, for the iris plane, the renderer; the renderer's lens surfaces are still Le Grand's scaled. The `le-grand` entry's lens is 4.0 mm thick, as the renderer draws it |

**What a profile keeps.** The name chosen (`subject.population`). If a person changed any number in Settings · Eye model, the
profile keeps the whole edited copy (`subject.population_edited`, the same entry, `based_on` naming its source), so it opens the same
wherever the profile goes, whether or not this database changes. What a person sees there is millimeters and degrees; what is kept is the
fractions, so changing the radius changes every part with it.
