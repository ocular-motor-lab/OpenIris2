# Output definitions

Each file here defines one **output**: a small, named piece of data that plugins produce and use,
such as the pupil's center or the glints. Producers and consumers refer to it by its ID, never to
each other. The rules are in [PLUGINS-SPEC.md](../PLUGINS-SPEC.md) (sections 3 and 10).

**Status: proposed.** These are the first drafts of the core outputs. The code doesn't read them
yet; the build will generate C++ structs and recording column descriptions from them. The gaze
outputs are marked `draft`: they depend on the calibration design.

## Core outputs (`oi/`)

Defined and maintained by OpenIris 2: standard columns in every recording, built-in support in the
interface and calibration ([PLUGINS-SPEC 3.6](../PLUGINS-SPEC.md#36-core-outputs)).

| ID | Name | Fields |
|---|---|---|
| [`oi/pupil_approx/center`](oi/pupil_approx/center.json) | Approximate pupil center | center (point) |
| [`oi/pupil/center`](oi/pupil/center.json) | Pupil center | center (point) |
| [`oi/pupil/size`](oi/pupil/size.json) | Pupil size | area, diameter |
| [`oi/pupil/contour`](oi/pupil/contour.json) | Pupil contour | contour (radial, 32 angles) |
| [`oi/pupil/ellipse`](oi/pupil/ellipse.json) | Pupil ellipse | ellipse |
| [`oi/glints/points`](oi/glints/points.json) | Glints | list of: position, size, light, Purkinje image |
| [`oi/eyelids/opening`](oi/eyelids/opening.json) | Eye opening | upper, lower, opening |
| [`oi/eyelids/profile`](oi/eyelids/profile.json) | Eyelid shape | upper, lower (profiles, 16 columns) |
| [`oi/eyelids/landmarks`](oi/eyelids/landmarks.json) | Eye landmarks | inner and outer corner, lid extremes (points) |
| [`oi/iris/center`](oi/iris/center.json) | Iris center | center (point) |
| [`oi/iris/ellipse`](oi/iris/ellipse.json) | Iris ellipse | ellipse |
| [`oi/iris/contour`](oi/iris/contour.json) | Iris contour | contour (radial, 32 angles) |
| [`oi/torsion/angle`](oi/torsion/angle.json) | Torsion | angle (raw, image coordinates) |
| [`oi/head/orientation`](oi/head/orientation.json) | Head orientation | quaternion; yaw, pitch, roll |
| [`oi/head/position`](oi/head/position.json) | Head position | position (vector) |
| [`oi/gaze/eye_orientation`](oi/gaze/eye_orientation.json) | Eye orientation | quaternion; Fick angles *(draft)* |
| [`oi/gaze/direction`](oi/gaze/direction.json) | Gaze direction | direction (unit vector) *(draft)* |
| [`oi/gaze/screen_point`](oi/gaze/screen_point.json) | Gaze on the screen | point in mm and px *(draft)* |

## File format

```json
{
  "id": "oi/pupil/center",
  "name": "Pupil center",
  "kind": "measure",
  "status": "proposed",
  "user": "Where the center of the pupil is in the image.",
  "developer": "Area centroid of the pupil region (SPEC 10.2), image coordinates (SPEC 9.1).",
  "fields": [
    {"id": "center", "name": "Pupil center", "type": "point", "units": "px"}
  ]
}
```

| Key | Meaning |
|---|---|
| `id` | Unique and stable: `library/family/facet`. Changing the fields means a new ID. |
| `name` | Display name, for people; can be reworded freely. |
| `kind` | `measure` (numbers, kept). Images and models will have their own kinds. |
| `status` | `draft` (still being designed), `proposed` (ready for review), `stable` (in use; fields frozen). |
| `user` | What it is, in plain words, for users. |
| `developer` | The exact definition, conventions and references, for plugin authors. |
| `fields` | The data, each with `id`, `name`, `type`, and optional `units` and `help`. |

**Every output also has a status and a quality** (SPEC 10.7), added by the core; they're not
listed in the files.

### Field types

| Type | Contents | Recorded as |
|---|---|---|
| `number` | one value | one column |
| `label` | a short text from an optional list of `values` | one column, or the sidecar when fixed for the session |
| `point` | x, y | `_x`, `_y` columns |
| `vector3` | x, y, z | `_x`, `_y`, `_z` columns |
| `quaternion` | w, x, y, z (unit) | `_w`, `_x`, `_y`, `_z` columns |
| `ellipse` | center, major and minor axes (full lengths), angle | 5 columns |
| `radial` | origin and N radii at equally spaced angles, NaN where unseen | the shapes file |
| `profile` | N heights at fixed columns, NaN where unseen | the shapes file |
| `polygon` | up to N points and a count | the shapes file |
| `list` | up to `max` items, each with the `item` fields | numbered columns (`glint1_x`…), NaN when unused |

Sizes that depend on a setting (`length` for radial and profile, `max` for lists) name the setting
and its default: `{"setting": "angles", "default": 32}`. They're fixed for a whole session.

### Columns

In recordings, a field's columns are named from IDs: eye (or view), family, facet field, part. For
example `left_pupil_center_x`, `right_glints_glint2_size`. **[open]** the exact rule, and names
with several views per eye ([PLUGINS-SPEC 14](../PLUGINS-SPEC.md#14-open-questions)).

## Not here yet

- **Face** (`face/box`, `face/landmarks`) for the webcam case: not decided whether these are core.
- **Images** (masks, eye crops) and **models** (calibration, eye model, torsion reference):
  their definition format comes later.
