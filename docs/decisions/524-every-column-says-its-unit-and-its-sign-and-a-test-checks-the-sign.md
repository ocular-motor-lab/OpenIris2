# D524. Every column says its unit and its sign, and a test checks the sign

- **Date:** 2026-11-27
- **Who:** the PI
- **Spec:** [outputs README](../outputs/README.md), [file formats](../file-formats.md), [PLUGINS-SPEC 3.7](../spec/PLUGINS-SPEC.md#37-fields)

**The decision** (the PI, 2026-11-27, issue #85: "units per part and a `signs` entry per column in every definition, with a test of each stated sign: agreed"):

- **`units` is per part.** A field's `units` is a string, or an object by part when its columns differ: an ellipse is `{"center": "px", "major": "px", "minor": "px", "angle": "deg"}` (the sidecar said `px` for the angle).
- **`signs` has an entry for every column** of a measure's field: `"+ <the direction the value grows toward>"` (`+ right`, `+ down`, `+ up`, `+ forward`, `+ clockwise`: as the subject sees for an eye's or head's angle, as displayed for an angle in an image; a word for what grows, `+ converge`, `+ open`, `+ left higher`), or `"none"` for a size, a count, a time or a rating. A quaternion's `x`, `y`, `z` say the sign of the turn about that axis when `w` is positive. A count column is never signed. The generator refuses a measure's field with no sign for a column, so a definition (a plugin's too) cannot leave one to the reader's guess.
- **The sidecar's `columns[]` carry `units` and `signs` per column,** the polygon's points by x and y.
- **A test checks each stated sign** (`tests/test_conventions.cpp`): the signs of the Euler and quaternion columns against the Euler module, the frame's axes, Fick angles, the eye's and head's torsion, the slip's moves and the image's x right, y down against the pupil's center and the ellipse's angle; those it cannot work out in one place name the test that does (vergence, the screen point, the lids) or say why not, and a sign with neither fails.

**Not taken.** Signs for the models' values (they are no columns; their help says them). A sign vocabulary a program parses: the phrase is for people, the test is its reader.
