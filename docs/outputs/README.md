# Output definitions

Each file here defines one **output**: a small, named piece of data that components produce and use,
such as the pupil's center or the glints. Producers and consumers refer to it by its ID, never to
each other. The rules are in [PLUGINS-SPEC.md](../spec/PLUGINS-SPEC.md) (sections 3 and 10).

**Status: in use.** The build generates the C++ structs components write through, and the layout of
each sample, from these files ([PLUGINS-SPEC 3.10](../spec/PLUGINS-SPEC.md#310-at-run-time-the-sample));
recordings take their column descriptions from them. The outputs marked `draft` may still change
with the calibration design.

**Where they are:** the core's library (`oi/`), the face's (`face/`: MediaPipe's, read by two plugins) and
the images and regions the sources and the face steps hand on (`frame/`, `image`, `color`, `views`) are
here, compiled into the core. A plugin's own outputs,
in a library of its own that no other plugin shares, go in its folder,
`plugins/<name>/outputs/<library>/…`: the build generates their C++ types with the plugin
(`<name>/outputs.hpp`), and the module registers them when it loads. A module whose definition
of an ID differs from one already registered is refused, and a module can't define `oi/` IDs.
Recordings and calibration records carry the definitions they use, so they read without the plugin
([PLUGINS-SPEC 18.10](../spec/PLUGINS-SPEC.md#1810-output-definitions-load-with-their-module)).

## Core outputs (`oi/`)

Defined and maintained by OpenIris 2: standard columns in every recording, built-in support in the
interface and calibration ([PLUGINS-SPEC 3.6](../spec/PLUGINS-SPEC.md#36-core-outputs)).

| ID | Name | Fields |
|---|---|---|
| [`oi/pupil_approx/center`](oi/pupil_approx/center.json) | Approximate pupil center | center (point) |
| [`oi/pupil_approx/size`](oi/pupil_approx/size.json) | Approximate pupil size | area, diameter |
| [`oi/pupil/center`](oi/pupil/center.json) | Pupil center | center (point) |
| [`oi/pupil/size`](oi/pupil/size.json) | Pupil size | area, diameter |
| [`oi/pupil/contour`](oi/pupil/contour.json) | Pupil contour | contour (radial, 32 angles) |
| [`oi/pupil/ellipse`](oi/pupil/ellipse.json) | Pupil ellipse | ellipse |
| [`oi/glints`](oi/glints.json) | Glints | list of: position, size, light, Purkinje image |
| [`oi/eyelids/opening`](oi/eyelids/opening.json) | Eye opening | upper, lower, opening |
| [`oi/eyelids/outline`](oi/eyelids/outline.json) | Eye outline | outline (polygon), width, height |
| [`oi/eyelids/landmarks`](oi/eyelids/landmarks.json) | Eye landmarks | inner and outer corner, lid extremes (points) |
| [`oi/iris/center`](oi/iris/center.json) | Iris center | center (point) |
| [`oi/iris/ellipse`](oi/iris/ellipse.json) | Iris ellipse | ellipse |
| [`oi/torsion/angle`](oi/torsion/angle.json) | Torsion | angle (raw, image coordinates) |
| [`oi/head/orientation`](oi/head/orientation.json) | Head orientation | quaternion; Euler angles (yaw, pitch, roll) |
| [`oi/head/position`](oi/head/position.json) | Head position | position (vector) |
| [`oi/gaze/eye_orientation`](oi/gaze/eye_orientation.json) | Eye orientation | quaternion; Euler angles (Fick by default) *(draft)* |
| [`oi/gaze/direction`](oi/gaze/direction.json) | Gaze direction | direction (unit vector) *(draft)* |
| [`oi/gaze/screen_point`](oi/gaze/screen_point.json) | Gaze on the screen | point in mm and px *(draft)* |
| [`oi/eyes/embedding`](oi/eyes/embedding.json) | Eye embedding | values (vector, up to 256): a network's feature vector, both eyes; quality = the frame's usability *(draft)* |
| [`oi/gaze/conjugate_angles`](oi/gaze/conjugate_angles.json) | Gaze (both eyes) | h, v (deg), from gaze.embedding *(draft)* |
| [`oi/torsion/iris_pattern`](oi/torsion/iris_pattern.json) | Iris pattern | an image (one frame, never in the sample): the iris unwrapped around the pupil, as torsion compares it; what a torsion reference is made of *(draft)* |
| [`oi/model/gaze_pupil`](oi/model/gaze_pupil.json) | Gaze from the pupil (model) | gaze.pupil's inputs, fits per eye (with the glint and without), drift checks *(draft)* |
| [`oi/model/gaze_embedding`](oi/model/gaze_embedding.json) | Gaze from the eye embedding (model) | gaze.embedding's fit for both eyes, the network it belongs to, drift checks *(draft)* |
| [`oi/gaze/reference`](oi/gaze/reference.json) | Reference gaze | left h, v; right h, v; both h, v (deg, eye in head): another eye tracker's gaze given with each frame (OMLab Mobile: ARKit's), to compare and to teach a calibration *(draft)* |
| [`oi/target`](oi/target.json) | Target | h, v (deg from the screen's center): the target the subject is asked to look at, from a stimulus that recorded it *(draft)* |
| [`oi/gaze/conjugate_screen_point`](oi/gaze/conjugate_screen_point.json) | Gaze on the screen (both eyes) | point (mm from the screen's center), from a map with no eye model *(draft)* |

## Face (`face/`)

Not core: MediaPipe's, so not among the `oi/` IDs that are promised as standard columns
([PLUGINS-SPEC 3.6](../spec/PLUGINS-SPEC.md#36-core-outputs), D508). A library of its own that two
plugins read, `webcam` (which makes them) and `sam` (which reads them), so it is here and not in either
plugin's folder: compiled into the core like `frame/` and `views`, generated into `oi::out::face`
(`out::face::Detection`, `out::face::Landmarks`). Marked `draft`: they may change.

| ID | Name | Fields |
|---|---|---|
| [`face/detection`](face/detection.json) | Face | camera, score, outline (polygon), search region, time *(draft)* |
| [`face/landmarks`](face/landmarks.json) | Face landmarks | points (polygon, up to 478, MediaPipe's numbering) *(draft)* |

## Dual Purkinje imaging (`dpi/`)

Not core: a library of its own ([PLUGINS-SPEC 3.6](../spec/PLUGINS-SPEC.md#36-core-outputs)), for
DPI trackers ([DPI-SPEC](../spec/DPI-SPEC.md), after Ryan Ressmeyer's OpenIrisDPI). The definitions
live with the `dpi` plugin, in `plugins/dpi/outputs/`, generated with it into `oi::out::dpi`
(`dpi/outputs.hpp`) and registered when its module loads.

| ID | Name | Fields |
|---|---|---|
| [`dpi/p4`](../../plugins/dpi/outputs/dpi/p4.json) | P4 (lens back reflection) | p4 (point), size *(draft)* |
| [`dpi/p4_p1`](../../plugins/dpi/outputs/dpi/p4_p1.json) | P4 − P1 | p4_p1 (point): the DPI signal *(draft)* |

## Iris in videos (`sam/`)

Not core: the `sam` plugin's own ([plugins/sam](../../plugins/sam/README.md)), in
`plugins/sam/outputs/`, generated with it into `oi::out::sam` (`sam/outputs.hpp`) and registered
when its module loads.

| ID | Name | Fields |
|---|---|---|
| [`sam/skin`](../../plugins/sam/outputs/sam/skin.json) | Skin around the eye | center (point, px), roll (deg), scale: how the skin around the eye moved since the first frame, per view; quality = how alike it is once aligned *(draft)* |
| [`sam/model/gaze_iris`](../../plugins/sam/outputs/sam/model/gaze_iris.json) | Eye angles from the iris (model) | gaze.iris's straight ahead, scale and the head's place at the reference, per eye *(draft)* |

## What sources and the core hand on

Not measures: the images and timing every component works from. A source produces them according
to what each camera sees (`rig.camera<N>.sees`); the core makes eye images from eye regions and
shows calibration targets. The diagram in Settings · Data pipeline draws them like any output.

| ID | Name | Produced by |
|---|---|---|
| [`image`](image.json) | Eye image | a camera that sees an eye; or the core, from eye regions |
| [`frame/face`](frame/face.json) | Whole frame (face) | a camera that sees the face |
| [`frame/scene`](frame/scene.json), [`frame/retina`](frame/retina.json) | Whole frame | a camera that sees the scene, the retina |
| [`color`](color.json) | Color | a camera that gives color (video files, webcams), kept when a step reads it |
| [`views`](views.json) | Eye regions | a face stage |

## File format

```json
{
  "id": "oi/pupil/center",
  "name": "Pupil center",
  "kind": "measure",
  "scope": "view",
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
| `id` | Unique and stable: `library/family/facet` (`oi/pupil/center`), or `library/family` for a family with one output (`oi/glints`). Changing the fields means a new ID. |
| `name` | Display name, for people; can be reworded freely. |
| `kind` | `measure` (numbers, kept every sample), `model` (fitted now and then by a procedure, PLUGINS-SPEC 3.3; kept by the core, not in the sample: its fields describe its values), `image` (pixels for one frame, never in the sample: a camera's frame, an eye's image, its colors), `region` (where each eye's image is in a whole frame, for one frame). Every kind becomes a C++ type, declared, provided and connected alike (`oi::out::PupilCenter`, `oi::out::ModelEye`, `oi::out::Image`, `oi::out::FrameFace`); only measures have fields and a scope. |
| `quality` | Optional: what the output's quality (0 to 1) means, when its producers give one; the recording then has a quality column for it. |
| `scope` | Measures: where the output lives, so how many there are in each sample (PLUGINS-SPEC 3.10). `view`: one per view, in that camera's image coordinates (pupil, glints, iris, eyelids, raw torsion). `eye`: one per eye (gaze). `frame`: one per frame set (head). |
| `status` | `draft` (still being designed), `proposed` (ready for review), `stable` (in use; fields frozen). |
| `user` | What it is, in plain words, for users. |
| `developer` | The exact definition, conventions and references, for plugin authors. |
| `fields` | The data, each with `id`, `name`, `type`, and optional `units` and `help`. |

**Every output also has a status and a quality** (SPEC 10.7), added by the core; they're not
listed as fields. A recording has a status column for each output, and a quality column for those
whose definition says what their quality means (`quality`).

### Field types

| Type | Contents | Recorded as |
|---|---|---|
| `number` | one value | one column |
| `label` | a short text from an optional list of `values` | one column, or the sidecar when fixed for the session |
| `point` | x, y | `_x`, `_y` columns |
| `vector3` | x, y, z | `_x`, `_y`, `_z` columns |
| `quaternion` | w, x, y, z (unit) | `_w`, `_x`, `_y`, `_z` columns |
| `euler` | three angles, about the z, y and x axes, applied in the order of the `sequence` | `_z`, `_y`, `_x` columns |
| `ellipse` | center, major and minor axes (full lengths), angle | 5 columns |
| `radial` | origin and N radii at equally spaced angles, NaN where unseen | `_origin_x`, `_origin_y`, `_count` and N numbered columns `_radii_1`…, when the record list names the output |
| `vector` | up to N numbers and a count, no geometry: a feature vector such as a network's embedding, whose meaning comes from the model that made it | `_count` and N numbered columns, when the record list names the output |
| `polygon` | up to N points and a count | `_count` and `_1_x`, `_1_y`, `_2_x`… for N points, when the record list names the output |
| `list` | up to `max` items, each with the `item` fields | numbered columns (`glint1_x`…), NaN when unused |

### Euler angles

An `euler` field holds three angles, **each named by the axis it rotates about**: `z`, `y`, `x` in
the frame of SPEC 9.2 (x forward, y left, z up). Never by its place in the order: "the first
angle" means horizontal in one convention and vertical in another.

- **`sequence`** says the order, in the standard notation (SciPy, MATLAB): three axis letters,
  uppercase for intrinsic rotations (each about the axes after the previous one, like a gimbal),
  lowercase for extrinsic (about the fixed axes).

  | Convention | `sequence` | Order |
  |---|---|---|
  | Fick (default for eyes) | `ZYX` | horizontal (z), then vertical (y), then torsion (x) |
  | Helmholtz | `YZX` | vertical (y), then horizontal (z), then torsion (x) |
  | Yaw, pitch, roll (default for heads) | `ZYX` | yaw (z), then pitch (y), then roll (x) |

  The column `_z` is the horizontal angle in both Fick and Helmholtz; only its value differs, at
  large eccentric positions.
- A profile can choose the sequence (the setting named in the file); the recording's sidecar
  states it. The quaternion is always there too, so readers can convert to any other sequence.
- **`signs`:** `subject` (positive = rightward, upward and clockwise as seen by the subject, SPEC
  9.3) or `right_hand` (the right-hand rule about each axis). They differ for z and y: a
  right-handed rotation about z (up) turns the eye to the subject's left.
- **`axis_names`** give the display names, such as Horizontal, Vertical, Torsion, or Yaw, Pitch, Roll.

Sizes and choices that depend on a setting (`length` for radial and vector, `max` for lists and
polygons, `sequence` for Euler angles) name the setting and its default. A size also gives its
`capacity`, the most a sample has room for (and the size of the generated C++ type):
`{"setting": "angles", "default": 32, "capacity": 128}`. They're fixed for a whole session.

### Columns

In recordings, a field's columns are named from its output's ID (decided 2026-11-09): the eye
(`left_`, `right_`) for per-view and per-eye outputs, the ID without `oi/`, then the field and its
part; a field named like its facet or family is left out, list items are numbered from 1:
`left_pupil_center_x`, `left_pupil_size_area`, `left_glints_2_position_x`,
`head_orientation_euler_z`. When several steps produce an output, the first in the order they run
keeps the plain names and the others' end in their step
(`left_glints_1_position_x__glints_blob_2`). See
[file-formats.md](../file-formats.md#samples-_samplestsv).
**[open]** names with several views per eye: for now the second view of an eye is `left_2_…`.

## Not here yet

- **Images** (masks, eye crops) and **models** (calibration, eye model, torsion reference):
  their definition format comes later.
