# D512. There is no shapes file: geometry a person wants recorded is numbered columns, named in the record list; the rest is recomputed

- **Date:** 2026-11-26
- **Who:** the PI
- **Spec:** [SPEC 15.1](../spec/SPEC.md#151-session-folder), [SPEC 15.3](../spec/SPEC.md#153-data-files), [PLUGINS-SPEC 3.7](../spec/PLUGINS-SPEC.md#37-geometry-types), [PLUGINS-SPEC 3.8](../spec/PLUGINS-SPEC.md#38-consumers-recording-streams-remote-clients), [PLUGINS-SPEC 16.3](../spec/PLUGINS-SPEC.md#163-feature-outputs)

**The question** ([#40](https://github.com/ocular-motor-lab/OpenIris2/issues/40), asked while planning the milestone *0.2: Interfaces frozen*): the format of `_shapes.bin`, a documented binary layout as built (version 2) or Parquet. It held the geometry fields of the recorded outputs: the pupil contour (32 radii per frame and eye), eyelid outlines, face landmarks and network embeddings. It was on by default (`recording.shapes`). Whichever format was chosen would be frozen at 0.2.

**The decision** (the PI, 2026-11-26: *"not sure we need a shape file ... i would consider getting rid of them."*, then *"Yes, remove it"*):

- **There is no shapes file.** Nothing in the program or the clients reads it, and a recording's video, settings and calibration recompute all of it by reprocessing. A file nothing reads is a format to freeze, document and test for no use. Done in [#87](https://github.com/ocular-motor-lab/OpenIris2/issues/87).
- **Geometry stays live** (the overlay marks, the remote's full sample, the field types in the definitions).
- **What a person wants recorded comes as numbered columns, named in the record list** ([#54](https://github.com/ocular-motor-lab/OpenIris2/issues/54), the PI: *"recommendation sounds ok"*): of the field's declared length (the setting that sizes it, else its capacity), with a count of those in use and `NaN` beyond it, as a list of glints already is. A radial is `_origin_x`, `_origin_y`, `_count` and `_radii_1`…; a polygon `_count` and `_1_x`, `_1_y`…; a vector `_count` and `_1`…. What the list does not name is not recorded.

**Named means by its ID.** A radial, a polygon or a vector is tens to hundreds of columns (the contour 35 an eye, the eyelid outline 65, an embedding 257, the face's landmarks 957), so a wildcard (`*`, `oi/pupil/*`) gives an output's status and numbers and not its geometry: the list has to name `oi/pupil/contour`. Without this rule the default record list, `*`, would put every geometry field of every step in every recording. Which outputs the default list names is still the PI's call (the comment on #87).

**What it was.** `OISHP002`: a header, then a record of frame number, shape index and values (float32) for each shape whose count was not 0; the sidecar's `shapes` listed the shapes and `files.shapes` named the file. The `profile` field type of the old tables (N heights at fixed columns) was never built and goes from the tables.

**What it changed.** The writer, the `recording.shapes` setting, the sidecar's `shapes` and `files.shapes` and `ShapeField` are gone; `SampleTable` makes the columns of a geometry field by the same path it makes a list's. SPEC 15.1's open question on the shapes file's format (and SPEC 23.1's, renumbering the questions after it), `docs/file-formats.md`'s *Shapes* section, PLUGINS-SPEC 3.7 and 3.8 and the field types' *Recorded as* in `docs/outputs/README.md` say columns. A recording made before has a shapes file nothing reads: nothing is converted.
