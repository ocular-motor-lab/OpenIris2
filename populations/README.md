# The eye model database

`eye-models.json` is the database that ships with OpenIris: the kinds of eye (populations, PLUGINS-SPEC 8.5.4,
[docs/eye-population.md](../docs/eye-population.md)) that Settings · Profile · **Eye model** chooses from. Every `*.json` file of
this folder is read (in the installed copy too, and in each plugin's `populations/` folder), the first entry of a name winning.

A file is `{"openiris2_eye_models": 1, "populations": [ entry, ... ]}`. An entry holds the eyeball's radius in mm and every other
part as a fraction of it, each with a mean and a width:

| Key | Holds |
|---|---|
| `name`, `description` | what it is called, a sentence |
| `radius` | `mean_mm`, `sd_rel` (a fraction of the mean) |
| `pupil_distance`, `cornea_offset`, `cornea_radius`, `iris_radius`, `eye_distance` | `mean`, `sd`: in units of the radius, from the eye's rest center (the eye distance: between the eyeballs' centers) |
| `reach_ratio` | `mean`, `sd`: the pupil's reach up and down over its reach aside, no unit |
| `kappa_deg` | `h` (nasal), `v`, `sd` |
| `pupil_min`, `pupil_max` | the pupil's smallest and largest diameter over the radius (`sd` 0 where unknown) |
| `optics` | the lens, for the P4 image of DPI: `lens_depth` (the lens's front, behind the cornea's apex), `lens_thickness`, `lens_front_radius`, `lens_back_radius`, each `mean`, `sd` as a fraction of the radius; `lens_index` and `cortex_index`, `mean` only. **Required**: an entry without it is refused. The surfaces need not close into a lens; both radii must clear half the largest pupil's diameter. Nothing reads it yet: the renderer and DPI still use Le Grand's numbers |

**What a profile keeps.** The name chosen (`subject.population`). If a person changed any number in Settings · Eye model, the
profile keeps the whole edited copy (`subject.population_edited`, the same entry, `based_on` naming its source), so it opens the same
wherever the profile goes, whether or not this database changes. What a person sees there is millimeters and degrees; what is kept is the
fractions, so changing the radius changes every part with it.
