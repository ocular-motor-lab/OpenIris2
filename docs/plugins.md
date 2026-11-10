# Plugins

Every plugin in this build of OpenIris 2: what it does, what it reads (inputs), what it produces
(outputs), and its settings.

> **Written by hand** from the code on 2026-11-08. The same information comes from the code itself
> through the `plugins.describe` command (and the app's Help), which reads each plugin's own
> declarations ([PLUGINS-SPEC 3.10](spec/PLUGINS-SPEC.md#310-at-run-time-the-sample)) and is
> always current; this page will later be generated from it.

Output IDs (`oi/pupil/center`…) refer to the [output definitions](outputs/README.md). Settings
marked **per eye** have a value for each eye and appear in Adjust; the others are under Advanced
settings.

## Overview

The order a frame goes through:

```
source ─► frame-set stages ─► eye stages, per eye, in slot order ─► analysis (both eyes)
          face.mediapipe      pupil.centroid.approx → glints.blob    saccades.velocity
          (webcam profiles)   → pupil.centroid                       blinks.status
                              (webcam: iris.mediapipe)
```

| Plugin | Kind | Reads | Produces |
|---|---|---|---|
| [`face.mediapipe`](#facemediapipe) | frame-set stage | the whole frame | head pose, face, landmarks, eye regions (four corners) |
| [`eyes.saccadejs`](#eyessaccadejs) | frame-set stage | the whole frame, face landmarks | eye embedding (128 numbers, both eyes), frame usability |
| [`gaze.ridge`](#gazeridge) | calibration | eye embedding, targets | gaze on the screen, both eyes (mm) |
| [`pupil.centroid.approx`](#pupilcentroidapprox) | eye stage, slot *pupil approx* | eye image | approximate pupil center |
| [`glints.blob`](#glintsblob) | eye stage, slot *glints* | eye image, approximate pupil | glints |
| [`pupil.centroid`](#pupilcentroid) | eye stage, slot *pupil* | eye image, approximate pupil | pupil center, size, contour |
| [`iris.mediapipe`](#irismediapipe) | eye stage, slot *iris* | eye region from a face stage | iris, eyelids, blink (and the pupil, from the iris) |
| [`saccades.velocity`](#saccadesvelocity) | analysis | pupil center, timestamps | saccade events |
| [`blinks.status`](#blinksstatus) | analysis | pupil status | blink events |
| [Sources](#sources) | frame sources | cameras, files | frames, eye regions |

---

## Frame-set stages

Run once per frame, on the whole image, before the eyes are processed.

### face.mediapipe

**For users:** finds the face in a camera that sees it (a webcam): how the head is turned, and where
each eye is. Use it with an eye stage, such as [`iris.mediapipe`](#irismediapipe), that measures
inside each eye's region. Needs a build with OpenCV's DNN module.

**For developers:** MediaPipe's face detection and face landmark networks, run with OpenCV DNN.
The detector runs only when the face is lost; otherwise the mesh looks where the face was in the
previous frame. Head pose from six landmarks and the camera's field of view. Each eye's region is
**four corners** in the camera image ([PLUGINS-SPEC 4.1](spec/PLUGINS-SPEC.md#41-views)): a square
level with the eye's corners, 2.3 eye widths wide, smoothed with a One Euro filter.

| | |
|---|---|
| **Reads** | the whole frame of the eye camera |
| **Produces** | face: detection score, outline, search region · the face mesh's 468 landmarks (`oi/face/landmarks`) · head: yaw, pitch, roll, position (`oi/head/orientation`, `oi/head/position`) · per eye: the eye's region as four corners, for the eye stages |
| **Settings** | see below |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `pipeline.face.mediapipe.min_score` | 0.5 | 0.05–0.99 | How sure the networks must be that they see a face. |
| `pipeline.face.mediapipe.field_of_view` | 65 deg | 10–170 | The camera's horizontal field of view, for the head position. |
| `pipeline.face.mediapipe.smoothing` | on | | Smooth where the eye regions are, so the eye images stay still (not the measures). |

### eyes.saccadejs

**For users:** webcam gaze with [SaccadeJS](https://saccade.jspsych.org)'s eye network (de Leeuw et
al.): a picture of both eyes becomes 128 numbers that describe how they look, and a calibration on
targets ([`gaze.ridge`](#gazeridge)) turns them into where the subject looks on the screen. Comes
after [`face.mediapipe`](#facemediapipe), which finds the eyes. The profile **Webcam (SaccadeJS)**
has both. Needs a build with ONNX Runtime (the default) and OpenCV.

**For developers:** a 144 × 36 strip spanning both eyes, cut by the face mesh's points 226, 446,
27, 257, 23 and 253 (1% padding), resized and equalized (CLAHE) exactly as the network was trained,
in OpenCV's x86 arithmetic, checked byte for byte against SaccadeJS's reference images; then
SaccadeJS's eye-embedding 1.0.0 (`models/saccadejs/`, MIT) with ONNX Runtime. The file's SHA-256,
release and runtime are recorded with every session (`model_files`). About 30 ms per frame with 4
threads on an M2 Pro (PLUGINS-SPEC 16).

| | |
|---|---|
| **Reads** | the whole frame of the face camera, `oi/face/landmarks` |
| **Produces** | `oi/eyes/embedding`: 128 numbers per frame (both eyes together), with the network's rating of the frame (0 to 1, low in a blink) as its quality |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `pipeline.eyes.saccadejs.threads` | 4 | 1–16 | Processor cores the network may use. |
| `pipeline.eyes.saccadejs.runtime` | CPU | CPU, CoreML | What runs the network: the CPU gives the same numbers everywhere; CoreML (macOS) may use the GPU, in lower precision. |
| `pipeline.eyes.saccadejs.model_file` | (the shipped file) | | Another network taking the same input. |

---

## Eye stages

Run per eye, on the eye's image, in slot order: pupil approx → eyelids/mask → glints → pupil → iris
→ torsion → extras. Empty slots are skipped.

### pupil.centroid.approx

**For users:** a quick first look for the pupil, so the later steps know where to search.

**For developers:** a blob detector on a coarse grid of the pixels darker than the pupil
threshold. The reflections in the pupil (bright spots up to 32 px across, enclosed by dark cells)
count as dark. The pupil is the blob that holds the widest dark disc (centered on the cell farthest
from any brighter one, by a chamfer distance), so a band along the lid or the wedge of a shaded eye
corner loses to it even when it has more pixels. One erosion (a cell stays if its eight neighbors
are dark too) cuts off what's under three cells thick (eyelashes, mascara, the lid's crease); the
pupil's blob is grown back by that cell, and the result is its centroid and area. It takes about
twice as long as a plain centroid of dark pixels: 13 µs for a 320 × 240 region (M2 Pro), a small
part of the refined pupil's time. A dark area wider than the pupil (a background as dark as the
pupil) still wins: set the eye's region or the threshold to leave it out.

| | |
|---|---|
| **Reads** | eye image |
| **Produces** | approximate pupil center and size (`oi/pupil_approx/center`, `oi/pupil_approx/size`) |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `pipeline.pupil_approx.step` | 4 px | 1–16 | Grid step of the quick first search. |

It also uses the pupil threshold (`pipeline.pupil.threshold`, below).

### glints.blob

**For users:** finds the bright reflections of the lights near the pupil.

**For developers:** bright connected regions within a search radius of the approximate pupil,
filtered by area, with sub-pixel centers; keeps the ones closest to the pupil.

| | |
|---|---|
| **Reads** | eye image · approximate pupil center and diameter, to limit the search (`oi/pupil_approx/center`) |
| **Produces** | glints: position and size (`oi/glints/points`) |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `pipeline.glints.threshold` (**per eye**) | 230 gray level | 1–255 | Pixels at least this bright can be glints. |
| `pipeline.glints.min_area` | 2 px² | 1–1000 | Smallest bright region accepted as a glint. |
| `pipeline.glints.max_area` | 300 px² | 1–10 000 | Largest bright region accepted as a glint. |
| `pipeline.glints.max_count` | 2 | 0–max | How many glints to keep (the closest to the pupil). |
| `pipeline.glints.search_radius` | 1.5 pupil radii | 0.5–10 | Search within this many pupil radii of the pupil. |

### pupil.centroid

**For users:** finds the pupil: its center, its size and its outline, with gaps where an eyelid or
a reflection hides it.

**For developers:** soft-threshold area centroid (sub-pixel), then rays from the center to find the
edge at N angles; an edge-weighted second pass. Pixels brighter than `glint_level` are treated as
glints and their part of the edge as unseen.

| | |
|---|---|
| **Reads** | eye image · approximate pupil center (**required**: `oi/pupil_approx/center`) |
| **Produces** | pupil center (`oi/pupil/center`), area and diameter (`oi/pupil/size`), radial contour (`oi/pupil/contour`) |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `pipeline.pupil.threshold` (**per eye**) | 60 gray level | 0–255 | Pixels darker than this are pupil. |
| `pipeline.pupil.softness` (**per eye**) | 8 gray levels | 0–50 | Width of the soft edge around the threshold, for sub-pixel accuracy. |
| `pipeline.pupil.min_area` (**per eye**) | 50 px² | 1–100 000 | Smallest area accepted as a pupil. |
| `pipeline.pupil.max_radius` (**per eye**) | 80 px | 5–400 | Largest pupil radius searched. |
| `pipeline.pupil.angles` | 32 | 4–max | Number of angles of the radial shape. |
| `pipeline.pupil.glint_level` | 230 gray level | 0–256 | Pixels this bright are glints: the pupil edge behind them is unseen. |

> **Could use the glints:** it runs after `glints.blob` but finds glint pixels with its own
> brightness level instead of reading `oi/glints/points`.

---

### iris.mediapipe

**For users:** finds the iris and the eyelids in each eye's region, and whether the eye is closed (a
blink). In visible light the pupil is rarely visible, so the iris can stand in for it. Needs eye
regions from a face stage ([`face.mediapipe`](#facemediapipe)); does nothing without them.

**For developers:** MediaPipe's iris landmark network, run with OpenCV DNN on the eye's region
resampled to 64 × 64 (mirrored for the right eye: the network was trained on left eyes). Iris
radius from its four edge points; eyelid outline from the first 16 contour points.

| | |
|---|---|
| **Slot** | iris |
| **Reads** | the eye's region as four corners (from a face stage) |
| **Produces** | iris center and radius (`oi/iris/center`, `oi/iris/ellipse`), eyelid outline and the lids at the iris's column (`oi/eyelids/outline`, `oi/eyelids/opening`); the iris's status says blink · **pupil center and size, the iris's** (`oi/pupil/center`, `oi/pupil/size`, with `iris_as_pupil`) |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `pipeline.iris.blink_ratio` | 0.15 | 0–1 | Below this eye opening (fraction of the eye's width), the eye counts as closed. |
| `pipeline.iris.eye_image_size` | 128 px | 32–512 | Size of the eye images shown (display only; the network works on 64 × 64). |
| `pipeline.iris.iris_as_pupil` | on | | Use the iris center and size as the pupil's (visible light). Can't change while tracking: it decides what the stage provides. |

> **The pupil from the iris:** with `iris_as_pupil` the stage declares `oi/pupil/center` and
> `oi/pupil/size` as its own outputs, so a profile can't also have a pupil stage (the load check
> says so). An explicit "pupil from iris" stage in the extras slot would be cleaner
> ([PLUGINS-SPEC 3.5](spec/PLUGINS-SPEC.md#35-small-outputs-facets)).

## Analysis

Run on samples (both eyes), live or offline, in the order the profile lists them.

### saccades.velocity

**For users:** detects saccades from how fast the eye moves, live, so a stimulus program can react
to them.

**For developers:** causal velocity threshold on the pupil center; onset walked back to where speed
rose above the recent baseline. In pixels until calibration exists.

| | |
|---|---|
| **Reads** | pupil center per eye (`oi/pupil/center`), hardware timestamps |
| **Produces** | events: saccade start and end, with amplitude and peak speed |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `analysis.saccades.threshold` | 300 px/s | 10–100 000 | Speed above which the eye is in a saccade. |
| `analysis.saccades.min_duration` | 0.006 s | 0–0.1 | Shorter movements above the threshold are discarded as noise. |
| `analysis.saccades.window` | 0.003 s | 0.0005–0.05 | Time over which speed is measured. |

### blinks.status

**For users:** detects blinks from the pupil disappearing for a short while.

**For developers:** causal; a blink is a run of samples whose pupil status isn't good, between a
minimum and a maximum duration.

| | |
|---|---|
| **Reads** | pupil status per eye |
| **Produces** | events: blink start and end |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `analysis.blinks.min_duration` | 0.02 s | 0–2 | The pupil must be lost this long to count as a blink. |
| `analysis.blinks.max_duration` | 1.0 s | 0.05–10 | Longer losses aren't reported as blinks. |

---

## Calibration

### gaze.ridge

**For users:** where the subject looks **on the screen**, from [`eyes.saccadejs`](#eyessaccadejs)'s
numbers, after they look at 13 targets (Calibrate tab). No model of the eye: it's valid for the
screen distance (`calibration.display.distance`) and while the head stays where it was during the
calibration. The calibration says its error on targets left out of the fit: the one to report.

**For developers:** SaccadeJS's fit: ridge regression from the embedding to the targets' positions
on the screen (mm from its center), no intercept, every frame one example weighted by its quality
(`weighting`: model or uniform), penalty `lambda` (3). Model `oi/model/gaze_ridge`, which records
the network's SHA-256 and isn't applied to another network's numbers. Errors: RMS over the frames,
and leave-one-target-out, mm and degrees.

| | |
|---|---|
| **Reads** | `oi/eyes/embedding`; during the procedure, the targets |
| **Produces** | `oi/gaze/binocular_screen_point`: one point for both eyes, mm from the screen's center (x right, y up) |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `calibration.ridge.targets` | 13 | 9, 13, 25 | 3 × 3, 3 × 3 and 4 between (SaccadeJS), or 5 × 5. |
| `calibration.ridge.amplitude` | 10 deg | 1–40 | How far the outer targets are from the center. |
| `calibration.ridge.settle` | 1.0 s | 0.05–5 | After a target appears, before collecting. |
| `calibration.ridge.collect` | 0.5 s | 0.05–10 | Collected per target. |
| `calibration.ridge.lambda` | 3 | 0.001–1000 | Ridge penalty. |
| `calibration.ridge.weighting` | model | model, uniform | Weight frames by the network's rating, or equally. |

---

## Sources

Frame sources produce the frames, which camera shows each eye, and their capabilities. Chosen in
Setup or with a remote command.

| Source | Command | Produces | Capabilities |
|---|---|---|---|
| Synthetic eyes | `source.synthetic` | two cameras with exact ground truth | — |
| Sample videos | `source.samples` | the OpenIris sample videos as two live cameras, looping | — |
| Video files | `source.video` | one camera per file | seekable |
| Recorded session | `source.recording` | the recording's cameras | seekable |
| Webcam | `source.webcam` | one camera (both eyes, or a face with `face.mediapipe`) | — |
