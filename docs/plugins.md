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
                              (DPI: pupil.centroid.approx → glints.p1
                               → pupil.hull → dpi.p4)
```

| Plugin | Kind | Reads | Produces |
|---|---|---|---|
| [`face.mediapipe`](#facemediapipe) | frame-set stage | the whole frame | head pose, face, eye regions (four corners) |
| [`pupil.centroid.approx`](#pupilcentroidapprox) | eye stage, slot *pupil approx* | eye image | approximate pupil center |
| [`glints.blob`](#glintsblob) | eye stage, slot *glints* | eye image, approximate pupil | glints |
| [`pupil.centroid`](#pupilcentroid) | eye stage, slot *pupil* | eye image, approximate pupil | pupil center, size, contour |
| [`iris.mediapipe`](#irismediapipe) | eye stage, slot *iris* | eye region from a face stage | iris, eyelids, blink (and the pupil, from the iris) |
| [`glints.p1`](#dual-purkinje-imaging-dpi) | eye stage, slot *glints* | eye image, approximate pupil | P1 (`dpi/p1`), and P1 as the glint |
| [`pupil.hull`](#dual-purkinje-imaging-dpi) | eye stage, slot *pupil* | eye image, approximate pupil | pupil center, size, ellipse |
| [`dpi.p4`](#dual-purkinje-imaging-dpi) | eye stage, slot *extras* | eye image, P1, pupil | P4 (`dpi/p4`), P4 − P1 (`dpi/p4_p1`) |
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
| **Produces** | face: detection score, outline, search region · head: yaw, pitch, roll, position (`oi/head/orientation`, `oi/head/position`) · per eye: the eye's region as four corners, for the eye stages |
| **Settings** | see below |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `pipeline.face.mediapipe.min_score` | 0.5 | 0.05–0.99 | How sure the networks must be that they see a face. |
| `pipeline.face.mediapipe.field_of_view` | 65 deg | 10–170 | The camera's horizontal field of view, for the head position. |
| `pipeline.face.mediapipe.smoothing` | on | | Smooth where the eye regions are, so the eye images stay still (not the measures). |

---

## Eye stages

Run per eye, on the eye's image, in slot order: pupil approx → eyelids/mask → glints → pupil → iris
→ torsion → extras. Empty slots are skipped.

### pupil.centroid.approx

**For users:** a quick first look for the pupil, so the later steps know where to search.

**For developers:** centroid of dark pixels on a coarse grid.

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

---

### Dual Purkinje imaging (DPI)

**For users:** three stages for a DPI tracker, used by the built-in profiles *DPI rig* and
*Synthetic eyes, DPI* (try them with no DPI camera):
`glints.p1` finds P1 (the corneal reflection), `pupil.hull` the pupil, and `dpi.p4` finds P4 (the
dim reflection from the back of the lens, seen through the pupil) and the DPI signal P4 − P1, which
follows the eye's rotation and ignores small shifts. The method is **Ryan Ressmeyer's**
(OpenIrisDPI), re-implemented. Not yet checked on real DPI images.

**For developers:** see [DPI-SPEC](spec/DPI-SPEC.md): the method, how it maps onto the slots, the
`dpi/` outputs, and what differs from Ryan's plugin.

| Stage | Slot | Reads | Produces |
|---|---|---|---|
| `glints.p1` | glints | eye image · approximate pupil center (can use) | `dpi/p1` · `oi/glints/points` (one glint, labeled P1) |
| `pupil.hull` | pupil | eye image · approximate pupil center (can use) | `oi/pupil/center`, `oi/pupil/size`, `oi/pupil/ellipse` |
| `dpi.p4` | extras | eye image · `dpi/p1`, `oi/pupil/center`, `oi/pupil/size` (required) · `oi/pupil/ellipse` (can use) | `dpi/p4`, `dpi/p4_p1` |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `pipeline.pupil.threshold` (**per eye**) | 60 (profile: 30) | 0–255 | The pupil's threshold, and P4's background: brightness above it counts. |
| `pipeline.glints.threshold` (**per eye**) | 230 (profile: 245) | 1–255 | P1's threshold. |
| `pipeline.dpi.search_radius` (**per eye**) | 200 px | 5–1000 | The pupil and P1 are searched this close to the approximate pupil. |
| `pipeline.dpi.blur` | 2 px | 0–10 | Smoothing before the thresholds (binomial kernel). |
| `pipeline.glints.p1.roi_radius` (**per eye**) | 40 px | 1–200 | Half-width of the square where P1 is measured. |
| `pipeline.glints.p1.min_diameter` | 5 px | 0–100 | Narrower spots aren't P1. |
| `pipeline.extras.dpi.p4.roi_radius` (**per eye**) | 15 px | 1–200 | Half-width of the square where P4 is measured. |
| `pipeline.extras.dpi.p4.min_diameter` | 0.5 px | 0–50 | Narrower spots aren't P4. |
| `pipeline.extras.dpi.p4.edge_margin` | 3 px | 0–50 | P4 is searched this far inside the pupil's edge. |
| `pipeline.extras.dpi.p4.p1_exclusion` | 40 px | 0–200 | Pixels this close to P1 are left out of P4's search. |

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

## Sources

Frame sources produce the frames, which camera shows each eye, and their capabilities. Chosen in
Setup or with a remote command.

| Source | Command | Produces | Capabilities |
|---|---|---|---|
| Synthetic eyes | `source.synthetic` | two cameras with exact ground truth (pupil, glint, and P4 with `source.synthetic.p4`, for DPI) | — |
| Sample videos | `source.samples` | the OpenIris sample videos as two live cameras, looping | — |
| Video files | `source.video` | one camera per file | seekable |
| Recorded session | `source.recording` | the recording's cameras | seekable |
| Webcam | `source.webcam` | one camera (both eyes, or a face with `face.mediapipe`) | — |
