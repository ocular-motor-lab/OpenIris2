# D521. Pixel coordinates: one convention, in the frame the pipeline sees

- **Date:** 2026-11-27
- **Who:** the PI
- **Spec:** [SPEC 9.1](../spec/SPEC.md#91-image-coordinates-raw-data), [file formats](../file-formats.md)
- **Related:** [D519](519-the-pipeline-never-sees-a-mirror.md)

**The decision** (the PI, 2026-11-27, issue [#85](https://github.com/ocular-motor-lab/OpenIris2/issues/85), built in [#96](https://github.com/ocular-motor-lab/OpenIris2/issues/96): "all sounds good"): every pixel position in a file, a stream or a view is **x to the right, y down, the center of the top-left pixel is (0, 0)**, integers are pixel centers, in **the frame the pipeline sees**.

- **The frame is the camera's, turned and flipped.** Since D519 the grab turns each frame clockwise by `rig.camera<N>.rotation` and flips it left to right when `rig.camera<N>.mirror`, before anything sees it, so the spec says that and not "mirrored by the settings": no step, view, model or recording has the sensor's axes or a mirror.
- **The sidecar's `source.cameras[]` records each camera's `rotation` and `mirror`**, so a position maps back to the sensor (undo the flip, then the turn). A session made from a recording has 0 and `false`; the recording's sidecar has the camera's.
- **The face's head pose is centered at ((w − 1) / 2, (h − 1) / 2)** like everything else (it was w / 2, half a pixel off): the focal length stays `w / 2 / tan(fov / 2)`, a width in pixel edges.
- **`roi_x`, `roi_y` of `_frames.tsv`** are the window on the sensor's image as turned and flipped, as the positions are; a Teledyne camera's hardware ROI settings (`source.spinnaker.camera<N>.roi.*`) are in the sensor's own axes.

**Not taken.** Positions in the sensor's own axes (the pipeline would then see a mirror again: D519). A second origin for a view's own image: a view's position is always on the whole frame.
