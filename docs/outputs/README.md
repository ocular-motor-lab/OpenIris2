# Output definitions

Each file here defines one **output**: a small, named piece of data that components produce and use,
such as the pupil's center or the glints. Producers and consumers refer to it by its ID, never to
each other. The rules are in [PLUGINS-SPEC.md](../spec/PLUGINS-SPEC.md) (sections 3 and 10).

**Status: in use.** The build generates the C++ structs components write through, and the layout of
each sample, from these files ([PLUGINS-SPEC 3.10](../spec/PLUGINS-SPEC.md#310-at-run-time-the-sample));
recordings take their column descriptions from them. The outputs marked `draft` may still change
with the calibration design; the ones marked `stable` only grow ([docs/interfaces.md](../interfaces.md)).

**An ID is `<library>/<family>/<what>`** ([PLUGINS-SPEC 25.2](../spec/PLUGINS-SPEC.md#252-the-form-of-an-id)):
the library says who defines it (`oi`: the core), the family is a declared function of the tracker
(`pupil`, `gaze`, `image`: [25.1](../spec/PLUGINS-SPEC.md#251-families)), and a family's one output in a
library may stop at two parts (`oi/glints`). A file is at its ID's path. What an output is (a measure, a
model, an image, a region) is its `kind`, never its ID: the family `eye` has the eye's angles and its
model, `image` the pictures steps read. An ID of another form, or of a family nobody declared, is
refused: by the build for its form, and when the output is registered for its family. A library and a
family start with a letter (they name a C++ namespace and type), and two IDs of a library may not
differ only by a slash for an underscore (`x/a_b`, `x/a/b`: one type name).

**Where they are:** the core's library (`oi/`: the measures, the models, the pictures and the eyes'
regions the sources and the face steps hand on) and MediaPipe's (`mediapipe/`: the face's, read by two
plugins) are here, compiled into the core. A plugin's own outputs,
in a library of its own that no other plugin shares, go in its folder,
`plugins/<name>/outputs/<library>/…`: the build generates their C++ types with the plugin
(`<name>/outputs.hpp`), and the module registers them when it loads, after the families it declares. A module whose definition
of an ID differs from one already registered is refused before it registers anything, and a module can't define `oi/` IDs.
Recordings and calibration records carry the definitions they use, so they read without the plugin
([PLUGINS-SPEC 18.10](../spec/PLUGINS-SPEC.md#1810-output-definitions-load-with-their-module)).

## Core outputs (`oi/`)

Defined and maintained by OpenIris 2: standard columns in every recording, built-in support in the
interface and calibration ([PLUGINS-SPEC 3.6](../spec/PLUGINS-SPEC.md#36-core-outputs)).

| ID | Name | Fields |
|---|---|---|
| [`oi/pupil_approx/center`](oi/pupil_approx/center.json) | Approximate pupil center | center (point) |
| [`oi/pupil_approx/size`](oi/pupil_approx/size.json) | Approximate pupil size | area, diameter |
| [`oi/pupil/center`](oi/pupil/center.json) | Pupil center | center (point) *(stable)* |
| [`oi/pupil/size`](oi/pupil/size.json) | Pupil size | area (px² of the original image) *(stable)* |
| [`oi/pupil/contour`](oi/pupil/contour.json) | Pupil contour | contour (radial, 32 angles) |
| [`oi/pupil/shape`](oi/pupil/shape.json) | Pupil shape | center (point), radius, cosines and sines (vectors: harmonics of the radius, orders 2 up), gap (deg): the edge fitted as a closed curve, D534 |
| [`oi/pupil/ellipse`](oi/pupil/ellipse.json) | Pupil ellipse | ellipse |
| [`oi/glints`](oi/glints.json) | Glints | list of: position, size (area, px²); one for each light that reaches the eye, slot k is light k when the lights are known *(stable)* |
| [`oi/eyelids/opening`](oi/eyelids/opening.json) | Eye opening | upper, lower, opening |
| [`oi/eyelids/outline`](oi/eyelids/outline.json) | Eye outline | outline (polygon), width, height |
| [`oi/eyelids/landmarks`](oi/eyelids/landmarks.json) | Eye landmarks | inner and outer corner, lid extremes (points) |
| [`oi/iris/center`](oi/iris/center.json) | Iris center | center (point) *(stable)* |
| [`oi/iris/ellipse`](oi/iris/ellipse.json) | Iris ellipse | ellipse |
| [`oi/torsion/angle`](oi/torsion/angle.json) | Torsion | angle (raw: the camera's, deg, clockwise as the subject sees): its one field *(stable)* |
| [`oi/head/orientation`](oi/head/orientation.json) | Head orientation | quaternion: the head in the world *(stable)* |
| [`oi/head/angles`](oi/head/angles.json) | Head angles | h, v, t (Fick, deg: yaw, pitch, roll): the head in the world *(stable)* |
| [`oi/head/position`](oi/head/position.json) | Head position | position (vector) *(stable)* |
| [`oi/eye/angles`](oi/eye/angles.json) | Eye angles | h, v, t (Fick, deg), listing_torsion (deg): the eye in the head *(stable)* |
| [`oi/eye/orientation`](oi/eye/orientation.json) | Eye orientation | quaternion: the eye in the head *(stable)* |
| [`oi/eye/model_angles`](oi/eye/model_angles.json) | Eye model's own angles | h, v (Fick, deg): the eye model's gaze before its optional second stage, D547 *(draft)* |
| [`oi/gaze/screen_point`](oi/gaze/screen_point.json) | Gaze on the screen | point in mm from the screen's center, x right, y up *(stable)* |
| [`oi/eyes/embedding`](oi/eyes/embedding.json) | Eye embedding | values (vector, up to 256): a network's feature vector, both eyes; quality = the frame's usability *(draft)* |
| [`oi/gaze/conjugate_angles`](oi/gaze/conjugate_angles.json) | Conjugate angles | h, v, t (Fick, deg), listing_torsion (deg): both eyes' half-way rotation, in the head; quality: the lowest of the eyes' *(stable)* |
| [`oi/torsion/rings`](oi/torsion/rings.json) | Torsion's iris rings | inner, outer (polygons: the ring of iris `oi.torsion.iris` read), wedges (polygon) and wedge_size (vector): the 12 wedges the torsion was fitted from and their weights; this one method's, apart from the angle, D548 *(draft)* |
| [`oi/torsion/iris_pattern`](oi/torsion/iris_pattern.json) | Iris pattern | an image (one frame, never in the sample): the iris unwrapped around the pupil, as torsion compares it; what a torsion reference is made of *(draft)* |
| [`oi/eye/model`](oi/eye/model.json) | Eye model (model) | the eye in 3D, per eye: where it is in the head, its shape, how far the line of sight is from the pupil's axis, and the camera that sees it *(draft)* |
| [`oi/head/model`](oi/head/model.json) | Head model (model) | where this subject's eyes are in the head, as a calibration found them, and where the head was then *(draft)* |
| [`oi/head/reference`](oi/head/reference.json) | Head reference (model) | where a head tracker's head was at rest, looking at the center target *(draft)* |
| [`oi/torsion/reference`](oi/torsion/reference.json) | Torsion reference (model) | what the iris looks like at zero torsion, per eye: torsion is measured against it *(draft)* |
| [`oi/gaze/regression_model`](oi/gaze/regression_model.json) | Gaze from the pupil (model) | oi.gaze.regression's inputs, fits per eye (with the glint and without), drift checks *(draft)* |
| [`oi/gaze/embedding_model`](oi/gaze/embedding_model.json) | Gaze from the eye embedding (model) | webcam.gaze.embedding's fit for both eyes, the network it belongs to, drift checks *(draft)* |
| [`oi/eye/reference`](oi/eye/reference.json) | Reference eye angles | h, v (deg, eye in head), per eye: another eye tracker's, given with each frame (OMLab Mobile: ARKit's), to compare and to teach a calibration that has no targets *(draft)* |
| [`oi/target`](oi/target.json) | Target | h, v (Fick deg from the screen's center, as the calibration's targets and gaze are): the target the subject is asked to look at, from a stimulus that recorded it *(draft)* |
| [`oi/gaze/conjugate_screen_point`](oi/gaze/conjugate_screen_point.json) | Gaze on the screen (both eyes) | point (mm from the screen's center): the mean of the eyes' points, or fitted directly by a calibration with no eye model *(stable)* |
| [`oi/gaze/vergence`](oi/gaze/vergence.json) | Vergence | h, v, t (Fick, deg), listing_torsion (deg): the eyes' relative rotation, left against right, in head axes *(stable)* |

## Face (`mediapipe/face/`)

Not core: MediaPipe's, so not among the `oi/` IDs that are promised as standard columns
([PLUGINS-SPEC 3.6](../spec/PLUGINS-SPEC.md#36-core-outputs), D508). A library of its own that two
plugins read, `webcam` (which makes them) and `sam` (which reads them), so it is here and not in either
plugin's folder: compiled into the core and no plugin's, generated into `oi::out::mediapipe`
(`out::mediapipe::FaceDetection`, `out::mediapipe::FaceLandmarks`). Their family is the core's `face`.
Marked `draft`: they may change.

| ID | Name | Fields |
|---|---|---|
| [`mediapipe/face/detection`](mediapipe/face/detection.json) | Face | camera, score, outline (polygon), search region, time *(draft)* |
| [`mediapipe/face/landmarks`](mediapipe/face/landmarks.json) | Face landmarks | points (polygon, up to 478, MediaPipe's numbering) *(draft)* |

## Dual Purkinje imaging (`dpi/`)

Not core: a library of its own ([PLUGINS-SPEC 3.6](../spec/PLUGINS-SPEC.md#36-core-outputs)), for
DPI trackers ([DPI-SPEC](../spec/DPI-SPEC.md), after Ryan Ressmeyer's OpenIrisDPI). The definitions
live with the `dpi` plugin, in `plugins/dpi/outputs/`, generated with it into `oi::out::dpi`
(`dpi/outputs.hpp`) and registered when its module loads.

| ID | Name | Fields |
|---|---|---|
| [`dpi/p4`](../../plugins/dpi/outputs/dpi/p4.json) | P4 (lens back reflection) | position (point), size (area, px²: a glint's format), level *(draft)* |
| [`dpi/p4/minus_p1`](../../plugins/dpi/outputs/dpi/p4/minus_p1.json) | P4 − P1 | minus_p1 (point): the DPI signal *(draft)* |

## Iris in videos (`sam/`)

Not core: the `sam` plugin's own ([plugins/sam](../../plugins/sam/README.md)), in
`plugins/sam/outputs/`, generated with it into `oi::out::sam` (`sam/outputs.hpp`) and registered
when its module loads.

| ID | Name | Fields |
|---|---|---|
| [`sam/head/skin`](../../plugins/sam/outputs/sam/head/skin.json) | Skin around the eye | center (point, px), roll (deg), scale: how the skin around the eye moved since the first frame, per view; quality = how alike it is once aligned *(draft)* |
| [`sam/gaze/iris_model`](../../plugins/sam/outputs/sam/gaze/iris_model.json) | Eye angles from the iris (model) | sam.gaze.iris's straight ahead, scale and the head's place at the reference, per eye *(draft)* |

## What sources and the core hand on

Not measures: the pictures every component works from (the family `image`, kind `image`) and where the
eyes are in a whole frame (`oi/eyes/regions`, kind `region`). A source produces the pictures according
to what each camera sees (`rig.camera<N>.sees`); the core makes eye images from eye regions and
shows calibration targets. The diagram in Settings · Data pipeline draws them like any output.

| ID | Name | Produced by |
|---|---|---|
| [`oi/image/eye`](oi/image/eye.json) | Eye image | a camera that sees an eye; or the core, from eye regions. One eye's luminance image, its depth what its source gives (8 bits from every source today, which is said and not promised, D548) *(stable)* |
| [`oi/image/face`](oi/image/face.json) | Whole frame (face) | a camera that sees the face |
| [`oi/image/scene`](oi/image/scene.json), [`oi/image/retina`](oi/image/retina.json) | Whole frame | a camera that sees the scene, the retina |
| [`oi/image/color`](oi/image/color.json) | Color | a camera that gives color (video files, webcams), kept when a step reads it |
| [`oi/eyes/regions`](oi/eyes/regions.json) | Eye regions | a face stage |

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
| `id` | Unique and stable: `<library>/<family>/<what>` (`oi/pupil/center`), or `<library>/<family>` for a family's one output in a library (`oi/glints`); each part lowercase letters, digits and underscores, the family a declared one. Changing the fields means a new ID. |
| `name` | Display name, for people; can be reworded freely. |
| `kind` | `measure` (numbers, kept every sample), `model` (fitted now and then by a procedure, PLUGINS-SPEC 3.3; kept by the core, not in the sample: its fields describe its values), `image` (pixels for one frame, never in the sample: a camera's frame, an eye's image, its colors), `region` (where each eye's image is in a whole frame, for one frame). Every kind becomes a C++ type, declared, provided and connected alike (`oi::out::PupilCenter`, `oi::out::EyeModel`, `oi::out::ImageEye`, `oi::out::EyesRegions`: the ID after its library, in camel case); only measures have fields and a scope. The kind is said here and nowhere else: nothing reads it from the ID. |
| `quality` | Optional: what the output's quality (0 to 1) means, when its producers give one; the recording then has a quality column for it. |
| `scope` | Measures: where the output lives, so how many there are in each sample (PLUGINS-SPEC 3.10). `view`: one per view, in that camera's image coordinates (pupil, glints, iris, eyelids) or its frame (raw torsion). `eye`: one per eye (gaze). `frame`: one per frame set (head). |
| `status` | `draft` (still being designed), `proposed` (ready for review), `stable` (in use; fields frozen). |
| `user` | What it is, in plain words, for users. |
| `developer` | The exact definition, conventions and references, for plugin authors. |
| `fields` | The data, each with `id`, `name`, `type`, `units` (one for every column, or by part: below), `signs` (one for each column: below) and optionally `help` and `"monitor": false` (the Monitor does not offer the field as a panel: a status, a drawing or a detail nobody plots; the field is still an output, recorded and read as any other). |

**Every output also has a status and a quality** (SPEC 10.7), added by the core; they're not
listed as fields. A recording has a status column for each output, and a quality column for those
whose definition says what their quality means (`quality`).

**A recording carries beside the values only what needs the frame's images or the live run**
(SPEC 10.7, D520): the status, and a quality that says something. What is fixed for a calibration or
a session is said once, in the calibration record or the sidecar, not in every row; what is
arithmetic on recorded columns, the record or a constant is not recorded (a list's count is its items
that are not NaN). So a definition does not add a label that repeats a fact of the setup: a label is
for what the images decide, and none of the core's outputs has one. A label's values, when it has
them, are lowercase snake_case.

### Units and signs

Every column of a measure says what it is in, and what its sign means: the definition says it, the sidecar's `columns` carry it,
and a test checks it ([D524](../decisions/524-every-column-says-its-unit-and-its-sign-and-a-test-checks-the-sign.md)).

- **`units`** is a string (`px`, `px²`, `mm`, `deg`, `s`, `gray level`, or none for a unit vector, a score, a count), or an object by part when
  a field's columns differ: an `ellipse` is `{"center": "px", "major": "px", "minor": "px", "angle": "deg"}`, a `radial`
  `{"origin": "px", "radii": "px"}`. The parts are named as the columns are (below).
- **`signs`** has an entry for every column: `"+ <the direction the value grows toward>"` or `"none"`. A string for a field of one column
  (`"+ right"`), an object by part for the others (`{"x": "+ right", "y": "+ down"}`). The words after the `+` are the subject's own for an
  eye, the head, a camera and the world (`right`, `up`, `down`, `forward`, `clockwise`: right ear down, SPEC 9.3), the image's for a position or an angle
  in an image (`right`, `down`, `clockwise` as displayed, SPEC 9.1), the screen's (`right`, `up`), or a word for what grows
  (`converge`, `open`, `left higher`, `incyclovergence`). `none` is a size, a count, a time or a rating: no direction. A count (a radial's,
  a vector's or a polygon's) is never signed.
- **The parts** of a field, as `units` and `signs` name them: `x`, `y` (a point; a vector's `z`); `w`, `x`, `y`, `z` (a quaternion: the
  turn about each axis, when `w` is positive); `z`, `y`, `x` (Euler: yaw or horizontal, pitch or vertical, roll or torsion); `center.x`,
  `center.y`, `major`, `minor`, `angle` (an ellipse); `origin.x`, `origin.y`, `radii` (a radial); `values` (a vector); `points.x`, `points.y`
  (a polygon). A list's fields are its items' own.
- **A definition without them is refused when the build generates its type**, a plugin's too: no sign is left to the reader's guess.

### Field types

| Type | Contents | Recorded as |
|---|---|---|
| `number` | one value | one column |
| `label` | a short text from an optional list of `values`, lowercase snake_case like the status words (`no_pupil`: no spaces, commas, hyphens, capitals or brackets) | one column |
| `point` | x, y | `_x`, `_y` columns |
| `vector3` | x, y, z | `_x`, `_y`, `_z` columns |
| `quaternion` | w, x, y, z (unit) | `_w`, `_x`, `_y`, `_z` columns |
| `euler` | three angles, about the z, y and x axes, applied in that order (Fick, intrinsic) | `_z`, `_y`, `_x` columns |
| `ellipse` | center, major and minor axes (full lengths), angle | 5 columns |
| `radial` | origin and N radii at equally spaced angles, NaN where unseen | `_origin_x`, `_origin_y`, `_count` and N numbered columns `_radii_1`…, when the record list names the output |
| `vector` | up to N numbers and a count, no geometry: a feature vector such as a network's embedding, whose meaning comes from the model that made it | `_count` and N numbered columns, when the record list names the output; a vector that says `"small": true` (the pupil shape's harmonics, up to 7 numbers) goes with a wildcard too |
| `polygon` | up to N points and a count | `_count` and `_1_x`, `_1_y`, `_2_x`… for N points, when the record list names the output |
| `list` | up to `max` items, each with the `item` fields | numbered columns (`glints_1_position_x`…), NaN when unused |

### Euler angles

An `euler` field holds three angles, **each named by the axis it rotates about**: `z`, `y`, `x` in
the frame of SPEC 9.2 (x forward, y right, z down). Never by its place in the order: "the first
angle" means horizontal in one convention and vertical in another.

- **Fick `ZYX`, always:** horizontal (z), then vertical (y), then torsion (x), applied about the axes after the
  previous one (intrinsic, like a gimbal). It is the only system: no setting, no Helmholtz, no Hess. The
  quaternion is always recorded too, so readers can convert to any other sequence.
- **The plain conversion of the quaternion**, with no negation, for eyes, head, cameras and trackers alike.
  Because the frame is x forward, y right, z down, the right-hand rule is the subject's: z is positive to the
  right (yaw, horizontal), y positive up (pitch, vertical), x positive clockwise as the subject sees (right ear
  down: roll, torsion; SPEC 9.3).
- **`axis_names`** give the display names, such as Horizontal, Vertical, Torsion, or Yaw, Pitch, Roll.

Sizes and choices that depend on a setting (`length` for radial and vector, `max` for lists and
polygons) name the setting and its default. A size also gives its
`capacity`, the most a sample has room for (and the size of the generated C++ type):
`{"setting": "angles", "default": 32, "capacity": 128}`. They're fixed for a whole session.

**A list with an item per light** (`oi/glints`) has no number of its own for its capacity: `"capacity": "lights"` is the rig's limit, the most lights a rig
has (`kMaxLights`, 32: `rig.lights` takes no more, and `rig.light1` to `rig.light32` are all there are), since a sample has room for an item per light. Its `by_light` says which setting of the producing
step tells that the lights are known, and its value: `{"setting": "search", "value": "model"}`. While the step's setting has that value, the list has an
item for each light of the rig that **reaches the eye** (the eye is within the light's beam: `lights_reaching` in `rig.hpp`): the item numbered *n* in the columns is
light `rig.light<n>` (the first is 1), so an eye's first column can be light 3, and a light that doesn't reach the eye has no column;
the `max` setting does not apply. Otherwise the items are the ones the `max` setting says (`{"setting": "max_count", "default": 2, ...}`), numbered 1, 2, 3…
in the order the producer gives them.

### Columns

In recordings, a field's columns are named from its output's ID (decided 2026-11-09): the eye
(`left_`, `right_`) for per-view and per-eye outputs, the ID without `oi/`, then the field and its
part; a field named like its ID's last part or its family is left out, list items are numbered from 1:
`left_pupil_center_x`, `left_pupil_size_area`, `left_glints_2_position_x` (an item of a list is numbered from 1: for `oi/glints` with the lights known, light 2),
`head_angles_h`. When several steps produce an output, the first in the order they run
keeps the plain names and the others' end in their step
(`left_glints_1_position_x__glints_blob_2`). See
[file-formats.md](../file-formats.md#samples-_samplestsv).
**[open]** names with several views per eye: for now the second view of an eye is `left_2_…`.

## Not here yet

- **Images** (masks, eye crops) and **models** (calibration, eye model, torsion reference):
  their definition format comes later.
