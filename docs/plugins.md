# Plugins

Every plugin of OpenIris 2 and the components it gives: what each does, what it reads (inputs),
what it produces (outputs), and its settings.

**The words** ([PLUGINS-SPEC 18.1](spec/PLUGINS-SPEC.md#181-the-words)): a **plugin** (`webcam`,
`events`) is what's turned on or off, as a whole, in Settings · Plugins. It gives **components**,
each with an ID (`<who>.<family>.<method>`: `oi` for the core or the plugin's name, the family of
what it does, and its method, [PLUGINS-SPEC 25](spec/PLUGINS-SPEC.md#25-names)) and a kind: sources, file readers, stages (on the whole frame or on each eye),
calibrations, analysis, and profiles. A **step** is a component in use in a profile. **The core**
isn't a plugin: it's always there, with the engine and the components every build has.

> **Written by hand** from the code, and checked on 2026-11-15 against the code and `openiris2 --describe`,
> which prints the same information from the components' own declarations
> ([PLUGINS-SPEC 3.10](spec/PLUGINS-SPEC.md#310-at-run-time-the-sample)) and is always current; so
> do the `components.describe` command and the app's Help. This page will later be generated from it.
> Each component says which plugin gives it: the core, or a plugin
> ([plugins/README.md](../plugins/README.md)).

Output IDs (`oi/pupil/center`…) refer to the [output definitions](outputs/README.md). Settings
marked **per eye** have a value for each eye; those that draw a preview on the eye appear in
the Eyes tab, and every setting of what's in use is in Settings · Tracking.

**On at first** are the core, `webcam` (MediaPipe's components and SaccadeJS's), `events`,
`spinnaker`, `omlab` and `eyelink`; `sam`, `smoothing` and `varjo` are off until turned on in
Settings · Plugins, and their components aren't offered until then
([PLUGINS-SPEC 21](spec/PLUGINS-SPEC.md#21-turning-plugins-on-and-off)).

## Overview

The order a frame goes through:

```
source ─► frame-set stages ─► eye stages, per eye, in run order ──► analysis (both eyes)
          webcam.face.mediapipe      oi.pupil_approx.blob → oi.glints.blob    events.saccades.velocity
          → webcam.eyes.mediapipe    → oi.pupil.centroid                       events.blinks.status
          (or webcam.eyes.saccadejs) (webcam: webcam.iris.mediapipe; videos: sam.iris.segment,
                               close-ups also sam.head.skin)
                              (with P4: oi.pupil_approx.blob → oi.glints.blob
                               → oi.pupil.centroid → oi.p4.blob)
```

A profile lists the components it uses as **steps**; each input is connected to a step that
produces it, and the order follows from those connections
([PLUGINS-SPEC 18](spec/PLUGINS-SPEC.md#18-steps-and-connections)). Several steps may
produce the same output, and a stage can be used twice (`oi.glints.blob-2`).

Each plugin's components, the core first, then the plugins by name; within each, in the order a
frame goes through them, then its profiles.

| Component | Kind | Reads | Produces |
|---|---|---|---|
| **The core** · always on | | | |
| [Sources](#sources): synthetic and rendered eyes, the demo video, video files, recordings, webcams (`oi.cameras.*`) | sources | cameras, files | frames |
| [`oi.head.fixed`](#oiheadfixed) | frame-set stage | the eye model (where it found the head) | the head in the world: a head-fixed setup's (a chin rest) |
| [`oi.head.sensor`](#oiheadsensor) | frame-set stage | a head tracker's pose, or the face's from a camera; the head's reference | the head in the world: a head-free setup's |
| [`oi.head.slip`](#oiheadslip) | frame-set stage | each eye's center in the frames before, the eye model | how far the head moved against its cameras since calibration (the slip) |
| [`oi.pupil_approx.blob`](#oipupil_approxblob) | eye stage | eye image | approximate pupil center |
| [`oi.glints.blob`](#oiglintsblob) | eye stage | eye image, approximate pupil | glints |
| [`oi.pupil.centroid`](#oipupilcentroid) | eye stage | eye image, approximate pupil | pupil center, size, contour |
| [`oi.p4.blob`](#p4-the-fourth-purkinje-image) | eye stage | eye image, P1, pupil | P4 (`oi/p4`), where it should be (`oi/p4/predicted`), P4 − P1 (`oi/p4/minus_p1`) |
| [`oi.eye.center`](#p4-the-fourth-purkinje-image) | eye stage | P1, P4 (and the eye model, if there) | the eye's center in the image from P1 and P4: the slip |
| [`oi.eyelids.edges`](#oieyelidsedges) | eye stage | eye image, pupil (glints, iris and the eye model, if there) | the lids, how open the eye is, the eye's corners |
| [`oi.torsion.iris`](#oitorsioniris) | eye stage | eye image, pupil, eye model, torsion reference | torsion |
| [`oi.gaze.eye_model`](#oigazeeye_model) | calibration | pupil (or pupil-glint), the rig (and its screen for the targets), or a frame placed on by hand | gaze angles, eye orientation, the point on the rig's screen (each eye's and both eyes'); the torsion reference |
| [`oi.gaze.regression`](#oigazeregression) | calibration | pupil (and a glint, if there), the rig (and its screen for the targets) | gaze angles, screen point |
| [`oi.head.reference_fit`](#oiheadreference_fit) | calibration | a head tracker's pose | the head at rest (its heading and position), with a gaze calibration's one target |
| [Profiles](../src/core/profiles/README.md): basic synthetic eyes (two), realistic synthetic eyes (five rigs), the demo video | profiles | | |
| **Saccades and blinks** ([`events`](../plugins/events/README.md)) · on at first | | | |
| [`events.saccades.velocity`](#eventssaccadesvelocity) | analysis | both eyes' gaze, timestamps | saccade events |
| [`events.blinks.status`](#eventsblinksstatus) | analysis | pupil status | blink events |
| **OMLab Mobile recordings** ([`omlab`](../plugins/omlab/README.md)) · on at first | | | |
| [`omlab.cameras`](#sources) | source (a file reader) | an OMLab Mobile recording's folder | the phone's front camera, ARKit's gaze, the demos' targets, ARKit's blend shapes and look-at point |
| **EyeLink eye images** ([`eyelink`](../plugins/eyelink/README.md)) · on at first | | | |
| [`eyelink.cameras.eyelink3`](#sources), [`eyelink.cameras.glasses`](#sources) | source (file readers) | a folder of an EyeLink 3's or an EyeLink Glasses' eye images (JPEGs) | one camera that sees both eyes, each frame on the device's clock and numbered by the device's own number |
| Profiles *EyeLink 3*, *EyeLink Glasses* | profiles ([D615](decisions/615-the-eyelink-profiles-are-on-the-standard-cameras-with-the-pictures-own-size-and-one-assumed-scale.md)) | the pipeline for such pictures, on the standard cameras that stand in for the file | the device's picture size and rate, one assumed scale at the eye, no lights |
| **Iris in videos (SAM 2.1)** ([`sam`](../plugins/sam/README.md)) · off at first | | | |
| [`sam.iris.segment`](#samirissegment) | eye stage | eye image (a region, or four corners from a face stage) | iris center, circle, size (and the pupil, from the iris) |
| [`sam.head.skin`](#samheadskin) | eye stage | eye image and the frame around it | how the skin around the eye moved: shift, roll, scale (`sam/head/skin`) |
| [`sam.gaze.iris`](#samgazeiris) | calibration | iris center and size, the rig | rough gaze angles relative to straight ahead |
| [Profiles](../plugins/sam/profiles/README.md): a video of an eye close up, a video of the face | profiles | | |
| **Smoothed gaze** ([`smoothing`](../plugins/smoothing/README.md)) · off at first | | | |
| [`smoothing.gaze.smooth`](#smoothinggazesmooth) | eye stage that reads ahead | gaze angles, 20 ms before and after | smoothed gaze (`smoothing/gaze`), 20 ms late |
| **Teledyne cameras** ([`spinnaker`](../plugins/spinnaker/README.md)) · on at first | | | |
| [`spinnaker.cameras`](#sources) | source | Teledyne cameras (Spinnaker SDK) | frames, from one camera or up to eight |
| [Profiles](../plugins/spinnaker/profiles/README.md): one camera per eye, one for both eyes, one on one eye, five cameras | profiles | | |
| **Varjo headsets** ([`varjo`](../plugins/varjo/README.md)) · off at first | | | |
| [`varjo.cameras`](#sources) | source | a Varjo headset's eye cameras, or a simulated headset | frames, the headset's pose, Varjo's gaze and pupil |
| [Profiles](../plugins/varjo/profiles/README.md): the headset, a simulated headset | profiles | | |
| **Webcam** ([`webcam`](../plugins/webcam/README.md)) · on at first | | | |
| [`webcam.face.mediapipe`](#webcamfacemediapipe) | frame-set stage | the whole frame | head pose, face, landmarks |
| [`webcam.eyes.mediapipe`](#webcameyesmediapipe) | frame-set stage | face landmarks | each eye's image (its region as four corners) |
| [`webcam.eyes.saccadejs`](#webcameyessaccadejs) | frame-set stage | the whole frame, face landmarks | one image of both eyes (the strip), eye embedding (128 numbers), frame usability |
| [`webcam.iris.mediapipe`](#webcamirismediapipe) | eye stage | eye region from a face stage | iris, eyelids, blink (and the pupil, from the iris) |
| [`webcam.gaze.embedding`](#webcamgazeembedding) | calibration | eye embedding, the rig (and its screen for the targets) | gaze on the screen, both eyes (angles and mm) |
| [Profiles](../plugins/webcam/profiles/README.md): MediaPipe, SaccadeJS | profiles | | |

---

## Frame-set stages

Run once per frame, on the whole image, before the eyes are processed.

### webcam.face.mediapipe

**For users:** finds the face in a camera that sees it (a webcam): its outline, its mesh of
landmarks, and how the head is turned. The eyes' images are the next step's:
[`webcam.eyes.mediapipe`](#webcameyesmediapipe) gives each eye its image, [`webcam.eyes.saccadejs`](#webcameyessaccadejs)
one image of both eyes. Needs a build with OpenCV's DNN and calib3d modules (the `webcam` plugin).

**For developers:** MediaPipe's face detection and face landmark networks, run with OpenCV DNN.
The detector runs only when the face is lost; otherwise the mesh looks where the face was in the
previous frame. Head pose from six landmarks of a generic face and an assumed field of view of the
camera (a webcam doesn't report its own), so its distance is approximate. Runs on the first camera
that sees the face.

| | |
|---|---|
| **From** | the [webcam](../plugins/webcam/README.md) plugin |
| **Reads** | the whole frame of the camera that sees the face |
| **Produces** | face: detection score, outline, search region · the face mesh's 468 landmarks (`mediapipe/face/landmarks`) · the head relative to the camera: yaw, pitch, roll, position (`oi/head/camera_pose`; [`oi.head.sensor`](#oiheadsensor) puts it in the world) |
| **Settings** | see below |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `pipeline.webcam.face.mediapipe.min_score` | 0.5 | 0.05–0.99 | How sure the networks must be that they see a face. |
| `pipeline.webcam.face.mediapipe.field_of_view` | 65 deg | 10–170 | The camera's horizontal field of view, assumed: a webcam doesn't report its own, so the default is a typical one. A wrong value scales the head's distance and position, not its angles: with 65, a camera of 60 reads about 10 % too far and one of 70 about 9 % too near. |

### webcam.eyes.mediapipe

**For users:** *Eye regions (MediaPipe).* Gives each eye its image, cut from the camera that sees
the face where the face mesh puts the eye: the eye steps (such as
[`webcam.iris.mediapipe`](#webcamirismediapipe)) then run on each eye's image, both eyes at the same time.
Comes after [`webcam.face.mediapipe`](#webcamfacemediapipe). The profile **Webcam (MediaPipe)** has them.

**For developers:** from the face mesh's two corners of each eye, a square level with them, 2.3 eye
widths wide, as **four corners** in the camera image
([PLUGINS-SPEC 4.1](spec/PLUGINS-SPEC.md#41-views)), smoothed with a One Euro filter. It gives a
view of each eye on the camera that sees the face
([PLUGINS-SPEC 19.4](spec/PLUGINS-SPEC.md#194-cameras-and-views)); without a face, no regions,
and the eye steps say so.

| Setting | Default | What it does |
|---|---|---|
| `pipeline.webcam.eyes.mediapipe.smoothing` | on | Smooth where the eye regions are, so the eye images stay still (not the measures). |

### webcam.eyes.saccadejs

**For users:** webcam gaze with [SaccadeJS](https://saccade.jspsych.org)'s eye network (de Leeuw et
al.): a picture of both eyes becomes 128 numbers that describe how they look, and a calibration on
targets ([`webcam.gaze.embedding`](#webcamgazeembedding)) turns them into where the subject looks on the screen. Comes
after [`webcam.face.mediapipe`](#webcamfacemediapipe), whose landmarks say where to cut. The eyes aren't split:
it gives **one image of both eyes** (the strip it cuts, shown in the Eyes tab as *Both eyes*), no
eye steps run on it, and its gaze is both eyes together. The profile **Webcam (SaccadeJS)** has
both steps and no eye steps. Part of the `webcam` plugin; needs ONNX Runtime (the default) as
well: without it the plugin has only MediaPipe's steps.

**For developers:** a 144 × 36 strip spanning both eyes, cut by the face mesh's points 226, 446,
27, 257, 23 and 253 (1% padding), resized and equalized (CLAHE) exactly as the network was trained,
in OpenCV's x86 arithmetic, checked byte for byte against SaccadeJS's reference images; then
SaccadeJS's eye-embedding 1.0.0 (`models/saccadejs/`, MIT) with ONNX Runtime. The file's SHA-256,
release and runtime are recorded with every session (`model_files`). About 30 ms per frame with 4
threads on an M2 Pro (PLUGINS-SPEC 16).

| | |
|---|---|
| **From** | the [webcam](../plugins/webcam/README.md) plugin |
| **Reads** | the whole frame of the face camera, `mediapipe/face/landmarks` |
| **Produces** | `oi/eyes/embedding`: 128 numbers per frame (both eyes together), with the network's rating of the frame (0 to 1, low in a blink) as its quality |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `pipeline.webcam.eyes.saccadejs.threads` | 4 | 1–16 | Processor cores the network may use. |
| `pipeline.webcam.eyes.saccadejs.runtime` | CPU | CPU, CoreML | What runs the network: the CPU gives the same numbers everywhere; CoreML (macOS) may use the GPU, in lower precision. |
| `pipeline.webcam.eyes.saccadejs.model_file` | (the shipped file) | | Another network taking the same input. |

## Eye stages

Run per eye, on the eye's image, each after the steps it reads, otherwise in the profile's order
([PLUGINS-SPEC 18.4](spec/PLUGINS-SPEC.md#184-the-order-steps-run-in)). A step's own settings are
named after it (`pipeline.glints.blob.max_area`; a second copy's `pipeline.glints.blob-2.max_area`);
shared ones keep the name of what they describe (`pipeline.pupil.threshold`).

### oi.pupil_approx.blob

**For users:** a quick first look for the pupil, so the later steps know where to search.

**For developers:** a blob detector on a coarse grid of the pixels darker than the pupil
threshold. The reflections in the pupil (bright spots up to 32 px across, enclosed by dark cells)
count as dark. One erosion (a cell stays if its eight neighbors are dark too) cuts off what's under
three cells thick (eyelashes, mascara, the lid's crease); each dark region's blob, around its widest
dark disc (the cell farthest from any brighter one, by a chamfer distance), is grown back by that
cell. The pupil is, of the blobs a pupil's size and shape (a diameter from 3 % to half of the
picture's width, a round blob down to half of that and of the smallest pupil below, D618; the
moments' major axis at most three times the minor, ElSe's limit; thick enough
to survive the erosion, which a speck of mascara or a lash's tip is not), the one most
darker than the ring of cells around it (within two cells), all around: the ring's mean level less
the blob's (its cells darker than the threshold), times the share of the ring that is not dark
(PuRe's test: a pupil is darker than the iris all around, a clump of lashes or a brow's tip only
where it ends on the skin). Hair, a brow, a shadow in a wide picture can hold a wider dark disc than
the pupil; they are longer, wider, or not darker than everything around them. A blob counts only if
its ring is more than 1.3 times as bright as it (the shade of a closing lid, a lash's shadow and a
closed eye's lashes are not that much darker than what is around them; `find_pupil`'s own limit) and
the edge of the eye's region does not cut it off (a headset's dark rim, the lid's shadow at the
side: the pupil may go on outside the region, and a blob the picture cuts off is not measured). When
no blob counts there is no pupil: the step says so, with no fill-in (D605; before it took the blob
that held the widest dark disc, D457). A threshold at the pupil's own level, which leaves only a
piece of it dark, finds no pupil in the frames where that piece is small: set it at the pupil's level
(Auto, in the Eyes view, writes one). The sizes are shares of the picture's width
(D583) where the camera is not known (typed in, fitted to a board or by the iris): the step needs no
scale and no iris. Where it is, the subject's kind of eye's pupil sizes in mm at the eye apply too
(D606): no pupil smaller than its smallest (a round blob may be smaller, down to half of it, by how
round it is: all of it from an elongation of 1.4, D618) or wider than its largest, as the cornea shows them, the
scale being off by 2 for a camera typed in or fitted to a board (a typed number may be a default or an
exact one, and the subject's distance is not known), and by three widths of the iris's spread and of
the depth the rig allows (`rig.head_tolerance.x`) where it was measured at the eye (the camera
known by the iris, or an eye model calibrated on the eye). And with a calibrated eye model, the
pupil's center lies within the pupil's distance from the globe's center, plus three times how far
the rig lets the eye be from where it was put (`rig.head_tolerance`: 10 mm by default, which leaves
the whole picture in reach). The default eye, where the rig expects one, narrows nothing. On a recording with the brow,
the cheek and the nose in view (720 × 450, the pupil 6 to 12 % of the width), it found the pupil in
100 % and 99.6 % of the two eyes' frames, against 47 % and 82 % for the widest dark disc (D594). It
walks every dark region, about 1.5 times the widest disc's time: 0.2–0.26 ms for 720 × 450 at the
default step on the Windows machine. A pupil as dark as a shadow it sits in is one blob with it: set
the eye's region or the threshold to leave the shadow out.

| | |
|---|---|
| **From** | the core |
| **Reads** | eye image · the pixel size at the eye (can use: the eye model, the head and the slip; the rig's before a calibration): the smallest pupil is in mm |
| **Produces** | approximate pupil center and size (`oi/pupil_approx/center`, `oi/pupil_approx/size`) |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `pipeline.pupil_approx.blob.step` | 4 px | 1–16 | Grid step of the quick first search. |

It also uses the pupil threshold and its smoothing (`pipeline.pupil.threshold`, `pipeline.pupil.blur`,
below): with smoothing, each cell reads the smoothed image at its point. Its smallest pupil is the
pupil step's (below), and no setting.

### oi.glints.blob

**For users:** finds the bright reflections of the lights near the pupil: the corneal reflections (P1), for the pupil-to-glint vector, the slip and P4. One detector for the core and for P4's P1 (the PI, 2026-11-25: "there is no reason for them to be different").

**For developers:** Ryan Ressmeyer's P1 method (OpenIrisDPI), re-implemented and kept whole (`glint_find.hpp`): the image smoothed (`blur`), its bright blocks grouped into regions a lash apart (so a lash across lit skin does not cut it into pieces), the regions reaching into the search no wider than the widest glint kept (the lid's skin and the sclera are wider), each glint measured on its own region's pixels by centroid and second moments (its size is the area of the moments' ellipse, π/4 × major × minor, in px² of the sensor's frame). With `search = model` the lights' glints are found together (`glint_pattern.hpp`): the model's arrangement of the reflection of each light that reaches the eye (the eye is within its beam: `lights_reaching`; a light that does not is not looked for) is laid on the regions, the whole pattern shifted as far as the head or the eye is from where the model has it; each region that fits is the glint of its light, in its light's slot, and an eye has columns for those lights only. Otherwise (no light known) the first glint is chosen by `pick`, and the other bright regions follow, nearest the pupil first, up to `max_count` (what torsion and the eyelids mask); where the model can't place the lights in a frame, those bright regions fill the columns from the first, one for each light that reaches the eye. **Overlay:** each glint a ring its size, labeled P1; a cross where the eye model puts the reflection of each of the rig's lights and, when the search is by the model, a circle of the search radius round it, worked out where it is drawn, even on a frame with no glint found (move a light in Rig and the cross follows); the same marks as P4's, in violet (P4's are pink). A step that wants one point reads `glints_center`: the mean of the labeled glints, else the first (with one light, its one reflection's center).

| | |
|---|---|
| **From** | the core |
| **Reads** | eye image · approximate pupil center, to limit the search (`oi/pupil_approx/center`) · the eye model (the globe), the head and the slip (can use) · the rig's lights and camera |
| **Produces** | glints: position and size (area, px²), one for each light that reaches the eye, slot k the k-th light's when the model's arrangement is used (`oi/glints`) |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `pipeline.glints.threshold` (**per eye**) | 230 gray level | 1–255 | Pixels at least this bright can be glints. |
| `pipeline.glints.blob.blur` | 0 px | 0–10 | Smoothing before the threshold (binomial kernel; none by default, a small glint is a few pixels and smoothing takes its peak below the threshold; Ryan's plugin smooths by 2, as DPI's real rig's profile does). |
| `pipeline.glints.blob.min_diameter`, `max_diameter` (**per eye**, one range: *Glint size*) | 0.06705–1.788 mm | 0–5, 0.05–5 | Narrower spots aren't glints; nor are wider bright regions (the lid's skin, the sclera, lit by the light): widths, not areas (the glints' recorded size is the area, px² of the frame). In mm at the eye, as the globe in view scales them (1.5 and 40 px at 0.0447 mm a pixel, the rendered camera's, the scale the defaults were made at). P1 on the DPI camera is large (the P4 profiles say 0.05 to 1.8 mm or so); the Varjo's are 1 to 3 px at its rig's default scale (its profile says 0.026 mm at least: 1.5 px there). |
| `pipeline.glints.blob.max_count` | 2 | 0–32 | How many glints to keep when no light is known (the first, then the closest to the pupil); with `search = model` and lights in the rig that reach the eye the glints are those lights', however many, and this does not apply. 1: P1 alone, as DPI's profiles say. 0: none. |
| `pipeline.glints.blob.pick` | nearest | nearest, largest, all | Which bright region is the first glint when the model's arrangement does not place several lights: the nearest where the search is centered (of those with a quarter of the most light there), the largest (the most light, so another bright reflection can't pull it off P1), or the centroid of all of them (Ryan's rule). |
| `pipeline.glints.blob.search` (*Glint search*) | pupil | model, pupil, anywhere | Where a glint is looked for: around where the eye model puts the reflection of each of the rig's lights (the model's, or before a calibration the default eye's, where the head and the slip have put it), within the search radius of it; where it puts none, or finds nothing there, around the pupil. pupil: around the pupil. anywhere: in the eye's whole region. DPI's profiles say `model`. |
| `pipeline.glints.blob.search_radius` (**per eye**: *Glint search radius*) | 3 mm | 0.5–40 | How far from there a glint is looked for, in millimeters at the eye (the globe's scale: the head's pose, the calibration's and the slip's; the rig's pixel size where nothing places it). The Eyes tab draws it as a circle round the pupil. |

### oi.pupil.centroid

**For users:** finds the pupil: its center, its size, its ellipse and its outline, with gaps where
an eyelid or a reflection hides it. For every infrared tracker, those that track the fourth Purkinje image (P4) included:
reflections in the pupil or on its edge don't move it.

**For developers:** from the first pass, the centroid of the pixels darker than the threshold
within its size, a bit more; rays from there at N angles to where each leaves the pupil (crosses
the threshold and stays across it, not a speckle of noise), out to twice the iris's radius at most. The largest pupil is the iris: the subject's iris
width (the typical 11.7 mm, a constant) over the pixel size, the eye model's after a
calibration, else the rig's at a typical head's eye; the rays look twice as far, for a pixel size
that is off (a camera typed roughly, or the eye nearer or farther with no chinrest: 1.8 times on the
recording of D594). The smallest is the subject's
kind of eye's (`pupil_min` of its population, the real pupil, D266) as the cornea shows it (1.13 times
for the human), halved for the same, by the same pixel size: 0.57 mm in radius for the human. No
scale, or only a guess at one (the view's camera not known: the default camera a rig starts with,
which nobody typed in or measured), 1 px. A pupil smaller is none (D595). The first pass takes it too. A ray passes a glint (pixels brighter than
`glint_level`, or its halo) when the pupil comes back within 32 px after it; a glint on the edge
leaves that edge unseen.

**The edge is halfway, on each ray** (2026-11-21): where the ray's levels cross halfway between the
pupil's level and the iris's just past it (2.5 to 4.5 px), on that ray, from where it crossed the
threshold. The iris is often darker on one side than on another (its color, the lid's shade, the
lights): a single threshold crosses the edge late or never where it's darker, early where it's
brighter. Halfway, the edge is where it looks, wherever the threshold is between the pupil and the
iris: the threshold only says what's pupil.

A ray is unseen where it leaves the image, where it's far from the others, or where it stops more
than 1 px (3 % of the radius) inside the convex hull of the others' ends: the pupil is convex, so
something over it stopped that ray (P4, a faint reflection; the convex hull is Ryan Ressmeyer's
idea, from OpenIrisDPI). **An unseen ray gets a second look** where its neighbors put the edge
(within what "far from the others" allows): the steepest rise there that leaves the pupil (darker
than the threshold just inside it) for a level at least halfway from the pupil's to the threshold,
at its halfway level, unless a glint or its halo is there. That sees the edge of a ray stopped on a
spot inside the pupil too dim to be a glint, of one stopped by noise just short of the edge, and of
one into an iris darker than the threshold. Then the area inside that edge, every pixel well inside
counted fully (under a glint too), each pixel of a thin band at the edge weighted by its gray level
between the pupil's and the iris's on its ray: its centroid, area and second moments, which give
the ellipse. Once: a second area from the first's centroid, and the rays cast again from it, changed
nothing measurable, and took 55 % of the step's time (D596). The radial shape keeps its rays' origin,
the dark pixels' centroid, which the contour stores with its radii. With too little of the edge seen,
the dark pixels' centroid.

Against the truth (the tests' rendered eyes, ray traced through the cornea), the worst pupil center
went from 0.42 to 0.09 px off, and from 0.27 to 0.08 px through the cornea with P1 on the edge.
On the sample videos (`JorgeLeft.mp4`, `JorgeRight.mp4`) a threshold of 50, 60 or 75 moves the area
by 0.4 % and the center by 0.02 px in the median (3.5 % and 0.11 to 0.15 px before), and the unseen
rays went from 4.3 % to 3.0–3.2 % at the default threshold (7–12 % to under 4 % at 50); most of
those left are under a glint. It costs about 0.02 ms more per frame (M2 Pro).

On the rendered eyes (goggles, desk, headset and DPI setups, gaze over ±15° × ±10°, pupils 2.5 to
6.5 mm, 2026-11-17), the center is within 1 % of the pupil's radius in 95 % of the frames with the
lids open (0.3 % on the DPI setup), as before with a largest radius set a bit above each pupil;
the window no longer matters. Ryan's convex hull of the dark pixels in a search circle was 4 to 20
times farther off there (any dark pixel in its circle widens it). With a lid over the pupil, every
method finds what's seen of it: 0.1 to 0.35 radii off in the median.

**Grainy images** (`pipeline.pupil.blur`): the threshold can read the image smoothed by a binomial
kernel, the one `pipeline.p4.blob.blur` uses. Smoothing steadies the threshold's decisions: which
cells of the first pass are dark, where each ray crosses the edge, so that noise no longer stops
rays inside the pupil or speckles the iris; the rays' halfway levels read it smoothed too. The
second pass, a weighted sum of pixels that
averages the noise by itself, reads the image as it is, whose edge stays sharp inside its band;
glints are also found on the image as it is (smoothing dims them below `glint_level`). It widens
the thresholds that work: on synthetic eyes of 6-bit levels with a pupil 14 levels darker than
the iris, a threshold 2 levels above the pupil sees a third of the edge plain and all of it with a
radius of 4, and midway the centroid is as steady either way. On recordings from a Varjo headset
(640 × 480, 100 Hz, every 4th gray level), a radius of 4 cut the pupil center's frame-to-frame
noise by 20–55 %, and the frames where it jumps over 3 px from 1–4 % to at most 1 % (2.4 % for an
eye whose pupil an extra lens's reflection covers). It costs
about 0.05 ms in the first pass and 0.1 ms in the refined pupil for a 400 × 310 region (M2 Pro).

| | |
|---|---|
| **From** | the core |
| **Reads** | the eyelids' outline of the frame before (`oi/eyelids/outline`, only with `pipeline.pupil.centroid.use_lids`) · eye image · approximate pupil center and size (can use: `oi/pupil_approx/center`, `oi/pupil_approx/size`; without them, the stage makes its own first pass) · the eye model (its pixel size, for the iris's radius), the head and the slip (where the globe is: the pixel size at the eye, for the smallest pupil in mm) · the subject's kind of eye (`subject.population`: its smallest pupil) · the rig: the pixel size before a calibration |
| **Produces** | pupil center (`oi/pupil/center`), area (`oi/pupil/size`), ellipse (`oi/pupil/ellipse`), radial contour (`oi/pupil/contour`), fitted shape (`oi/pupil/shape`) |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `pipeline.pupil.threshold` (**per eye**) | 60 gray level | 0–255 | Pixels darker than this are pupil. |
| `pipeline.pupil.centroid.angles` | 32 | 4–max | Number of angles of the radial shape. |
| `pipeline.pupil.centroid.harmonics` | 3 | 1–7 | Harmonics of the pupil's fitted shape after the center's: orders 2 up to this +1 (2: the ellipse, 3: an egg shape, 4: squarer). More follow the edge closer and ask more of it. |
| `pipeline.pupil.centroid.harmonics_spread` | 0.05 mm | 0.005–5 | How far from round the fitted shape is expected to be: the spread of the ellipse's amplitude (order 2), in mm at the eye, as the globe in view scales it; an edge point is taken to be good to about 1 px. Less: pulled toward round harder. Higher orders are allowed less, by `harmonics_decay`. The center and the size are not pulled. Large: no pull. No scale at the eye: 1.1 px. |
| `pipeline.pupil.centroid.harmonics_decay` | 4 | 0–12 | How fast the spread each order is allowed falls with the order: the spread at order 2 times (2 / order) to the power of half this. 4: it falls as 1 / order², the most a convex curve allows; 0: every order the same. |
| `pipeline.pupil.centroid.use_lids` | off | on/off | Read the eyelids' outline (the eyelids step's, from the frame before) and take the rays that stop on a lid for hidden: unseen for the pupil's shape, which the lid does not decide. Off: they count as the pupil's edge. Needs the eyelids step. |
| `pipeline.pupil.centroid.lid_margin` | 0.1 mm | 0–2 | With the eyelids read: a ray whose end is this close to the lid's margin, in mm at the eye, or beyond it, is on the lid. |
| `pipeline.pupil.centroid.glint_level` | 230 gray level | 0–256 | Pixels this bright are glints: the pupil edge behind them is unseen. |
| `pipeline.pupil.blur` (**per eye**) | 0 px (profile *Varjo headset*: 4) | 0–10 | Smoothing before the pupil threshold, for grainy images: the radius of a binomial kernel (about a Gaussian of σ = √(radius / 2) px). 0: none. Glints are still found on the image as it is. A subject parameter: while it changes, the eye shows what the threshold selects on the image smoothed. |

> **Could use the glints:** it runs after `oi.glints.blob` but finds glint pixels with its own
> brightness level instead of reading `oi/glints`.

---

### webcam.iris.mediapipe

**For users:** finds the iris and the eyelids in each eye's region, and whether the eye is closed (a
blink). In visible light the pupil is rarely visible, so the iris can stand in for it. Needs eye
regions from [`webcam.eyes.mediapipe`](#webcameyesmediapipe); does nothing without them.

**For developers:** MediaPipe's iris landmark network, run with OpenCV DNN on the eye's region
resampled to 64 × 64 (mirrored for the right eye: the network was trained on left eyes). Iris
radius from its four edge points; eyelid outline from the first 16 contour points.

| | |
|---|---|
| **From** | the [webcam](../plugins/webcam/README.md) plugin |
| **Reads** | the eye's region as four corners (from a face stage) |
| **Produces** | iris center and radius (`oi/iris/center`, `oi/iris/ellipse`), eyelid outline and the lids at the iris's column (`oi/eyelids/outline`, `oi/eyelids/opening`); the iris's status says blink · **the pupil's center, the iris's** (`oi/pupil/center`: in visible light the pupil rarely shows) |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `pipeline.webcam.iris.mediapipe.blink_ratio` | 0.15 | 0–1 | Below this eye opening (fraction of the eye's width), the eye counts as closed. |
| `pipeline.webcam.iris.mediapipe.eye_image_size` | 128 px | 32–512 | Size of the eye images shown (display only; the network works on 64 × 64). |

> **The pupil from the iris:** the stage gives `oi/pupil/center` as its own output, the iris's
> center: how a step works out what it gives is its own (the PI, 2026-11-19), and in visible light
> the pupil rarely shows. A profile can also have a pupil step: each step that reads the pupil is
> connected to one of the two
> ([PLUGINS-SPEC 18.6](spec/PLUGINS-SPEC.md#186-several-steps-producing-the-same-output)).

### sam.iris.segment

**For users:** finds the iris in each eye's image with a large segmentation network (Meta's
Segment Anything 2.1), for videos of eyes in visible light: phones, clinical videos. It works at
the network's full 1024 × 1024 input, so a close-up of the eyes keeps its detail (MediaPipe's iris
network sees 64 × 64), and it needs no face: it works on the eye regions set for the camera
(`eyes.left.*`, `eyes.right.*`) or on those a face stage finds. **Slow**: about 0.2 s per
eye and frame with CoreML on an M2 Pro, about 1 s on the CPU; for processing files, not live.

**For developers:** SAM 2.1 small, image encoder and prompt-and-mask decoder exported to ONNX
(`plugins/sam/export_onnx.py`; the files aren't in the repository, [models/sam2](../models/sam2/README.md)),
run by ONNX Runtime. The view is resampled to 1024 × 1024 at one scale (a rectangle grows to a
square around its center), in color when the camera gives it (SPEC 8.1), otherwise gray in three
channels. Two masks a frame, prompted from the last frame
where the iris was found: the iris (a box 1.1 radii around its circle, negative clicks 1.3 radii
above and below it on the lids, and that frame's mask) and the sclera (clicks 1.45 radii either
side, negative ones on the iris and the lids, and its mask). The clicks on the lids matter on gray frames:
without color a dark iris's mask bleeds into the lash line. The iris is a
robust circle (RANSAC start, then Tukey's weights) through the iris mask's edge (its logits' zero
crossings, sub-pixel) where the sclera mask lies 0.06 and 0.14 radii outside it: lids and lashes
cut the iris without sclera beyond, so they don't pull it. Only the mask's outline counts, not the
edges of holes in it (a reflection on the cornea). The iris doesn't change size: its usual radius
(the median of the last 31 good frames, in the network's input pixels, so a face stage's region
keeps it when the face comes closer) sizes the next prompts, a circle more than 15% off it is
refused, and when the circle fails its checks the center alone is fitted at that radius (a lid's
edge that got through lies inside the circle and falls away; the frame's size is then not
measured). A circle must also be darker inside (half its radius) than beside it (1.35 radii, near
horizontal) by 12 gray levels: masks that slid onto the white of the eye after a fast movement
don't count. After a frame without the iris, the next one looks for it again (the darkest disc of
its usual size), with the last masks only if it's still there. The first frame, or 15 frames after
the iris was lost (a cut, a long blink), starts afresh from the darkest disc ringed by brighter
pixels, looked for within the region set for the eye only (not the pixels that grew it to a
square: a clip's black band with white captions is such a disc). With a face stage's regions the
iris's size is kept through the loss (they follow the eye, so it doesn't change there), and the
fresh start must match it: an occluder held over the eye is a dark disc too, much bigger. With a
rectangle set for the camera it's learned again (a cut can change the zoom). A face stage that
found no face gives no eye region: no face, as `webcam.iris.mediapipe` says. Too little iris:
blink. **Not yet reliable** in strong side gaze with a light iris: when
most of the iris hides in the eye's corner, its masks catch the pupil or part of the iris, and the
stage says so (failed) rather than measure.

| | |
|---|---|
| **From** | the [sam](../plugins/sam/README.md) plugin |
| **Reads** | the eye's image: its region, or the four corners a face stage gives |
| **Produces** | iris center (`oi/iris/center`), its circle (`oi/iris/ellipse`) and diameter (`oi/iris/size`) · **the pupil's center, the iris's** (`oi/pupil/center`: in visible light the pupil rarely shows) |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `pipeline.sam.iris.segment.runtime` | CPU | CPU, CoreML | What runs the image encoder: the CPU gives the same numbers everywhere (about 1 s per eye and frame); CoreML (macOS) about 5 times faster, in lower precision. |
| `pipeline.sam.iris.segment.threads` | 4 | 1–16 | Processor cores the networks may use. |
| `pipeline.sam.iris.segment.max_rms` | 0.05 radii | 0.005–0.2 | How far the iris's edge may stray from its circle for the circle to count. |
| `pipeline.sam.iris.segment.encoder_file`, `decoder_file` | (models/sam2) | | Other files for the two networks. |

### sam.head.skin

**For users:** how the head moved in the image (or the camera), from the skin around each eye: for
close-ups of the eyes, where there's no face to say where the head is. Each eye's region, without
its middle where the eye's opening is, is followed from the first frame on: the lids, the brow and
the cheek move with the head, the eye inside them on its own. `sam.gaze.iris` then takes the head's
movement out of the iris's, so a head that drifts or a phone held by hand doesn't move the angles.
Set each eye's region around the eye, the eye in its middle, with some skin around it. On a
clinical close-up (NOVEL's acquired pendular nystagmus, 5.9 s), the 22–41 px drift both eyes
shared came down to 2–6 px, the nystagmus left in.

**For developers:** per view, the reference is the first frame after tracking starts or a seek:
the view's region (a rectangle set for the camera, or a face stage's corners' bounding box)
without the ellipse centered in it, `opening_width` of its width across and `opening_height` of
its height. Each frame, the similarity (shift, roll, scale about the region's center) carrying
that skin onto the frame: Lucas-Kanade alignment, inverse compositional (Baker and Matthews 2004),
at four scales (OpenCV's `pyrDown`, each smoothed by a Gaussian of one pixel for its gradients),
the image's gain and offset fitted at each Gauss-Newton step and Tukey's weights at 4.685 robust
standard deviations (a lid or a lash that changed counts little). It starts from the last frame
where the skin was found; when that fails or matches below 0.8 (a jerk of the camera, the skin lost
for a while), also from the best of the shifts by up to 64 pixels at the coarsest scale, the better
match winning. Looking around at every frame would jump elsewhere whenever the lids change the
skin's look (looking down, a blink). The quality is the correlation of the aligned pixels with
the reference's; below `min_match`, or out of the image, the status is failed. A rectangle set for
the camera that changes takes a new reference. Its numbers are relative to the reference frame:
for a file, its first frame when processed from the start, as both passes of `openiris2-process
--reference` are; a calibration's straight ahead taken after a seek holds until the next one.

| | |
|---|---|
| **From** | the [sam](../plugins/sam/README.md) plugin |
| **Reads** | the eye's image: its region (or the four corners a face stage gives) and the frame around it |
| **Produces** | `sam/head/skin` per view: where the region's center went (point), the roll (deg, clockwise as shown) and the scale since the reference frame; quality = how alike the aligned skin is |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `pipeline.sam.head.skin.opening_width` | 0.8 | 0–1 | How wide the eye's opening is, left out: a fraction of the region's width. |
| `pipeline.sam.head.skin.opening_height` | 0.56 | 0–1 | How tall it is: a fraction of the region's height. |
| `pipeline.sam.head.skin.min_match` | 0.5 | 0–1 | How alike the skin must be to the first frame's, once aligned, to count as found. |

### oi.torsion.iris

**For users:** How much each eye rotates about its line of sight, from the pattern of the iris read through the [3D eye model](#oigazeeye_model): its procedures set the reference with the model, each from its own frame (by hand, the frame held; from eye movements, its reference moment; a grid, the center target's steadiest frame; 1 target when there's none, or with *Also set the torsion reference* checked); its run is saved, the iris's crop and pattern and all, and *Load a calibration…* puts it back. The *Demo video* profile loads its eye models and a 1 target that sets one. Without an eye model there's no torsion. The iris's distortion is undone (the eye model placed where the eye is now), and it's the eye's own torsion, its deviation from Listing's law, in the camera's frame (*Raw torsion*); the 3D eye model's calibration builds the eye's orientation from it, whose third angle (Fick) is the torsion in the head (*Torsion*), so a head rolling before the camera or goggles slipping isn't counted; both eyes' give the torsional vergence. The iris is read through the model's cornea, which bends the light from it away from the camera's axis. On the ray-traced eyes: a median error of 0.02° (eyes moving ±15°), 0.05° with the lids over the iris; on the OpenIris demo videos, through their eye models (fitted by the iris from the eyes' movements), the two eyes agree within 0.27° (robust SD), both measured on 95 % of the frames. Lids, lashes and reflections over part of the iris are tolerated: the iris is matched in wedges, and a wedge that disagrees counts less. On the eye it draws nothing: the eye model's grids turn with the torsion. In debug mode (Settings, System), the Debug tab shows the iris as it reads it, unwrapped: now in gray, now as compared, and the reference.

**For developers:** PLUGINS-SPEC 8.5.1; the method of Otero-Millan et al. (2015), written fresh. The iris sampled on rings (8) around the pupil every degree, on the iris's tissue, from 15 % to 70 % of the way from the pupil's edge (its ellipse's longest axis) to the iris's root (Daugman's sheet: the same tissue whatever the pupil's size): with `oi/eye/model` (fitted on the pupil), on the real iris's plane in the eye's own frame, the eye turned as Listing's law says for its pupil's axis (kappa a turn fixed in it), seen through the model's cornea (one refracting surface, index 1.3375: the pupil's axis and where each ring shows, `IrisPattern`), the iris as wide as the model was made with (its `iris_mm`, PLUGINS-SPEC 8.13); without the eye model, not measured. Each ring the mean of circles across its band. Glints (and their halos, from `oi/glints`), lashes and each ring's outliers (lids) masked; each ring minus its moving average over 30°, in units of its spread, clipped at 1.5. The shift within `max_torsion` that best matches the reference by normalized cross-correlation over the whole iris; then each of 12 wedges' own shift near it, and a robust fit (Huber, a ridge on the harmonics) of the torsion plus a distortion once and twice around the iris (what the eye model leaves; `IrisPattern::distortion()` reports it). Quality: the whole iris's peak correlation; `failed` below 0.3, with fewer than 30 % of the samples valid, or with the peak at the end of the range. Its reference (`oi/torsion/reference`, fitted by [`oi.gaze.eye_model`](#oigazeeye_model)) is one frame's iris: its raw crop, the pupil and the glints' masks, and the pattern read through the eye model fitted with it; while that eye model is in effect the step uses the stored pattern, otherwise it reads the crop again through the one in effect, once. Raw angle clockwise as the subject sees (SPEC 10.6).

| | |
|---|---|
| **From** | the core |
| **Reads** | `oi/image/eye`: the eye's image: the iris pattern · `oi/pupil/center`: the center the iris is unwrapped around · `oi/pupil/ellipse`: the pupil's edge, where the iris's tissue starts (its longest axis; without it, no torsion) · `oi/eye/model`, `oi/head/model` and the rig: the iris read on the eye, its distortion by the eye's rotation and the camera undone (without them, no torsion), placed where the globe is now (the head and the slip, if there: `oi/head/position`, `oi/head/orientation`, `oi/head/slip`) · `oi/torsion/reference`: the iris pattern at zero torsion |
| **Produces** | `oi/torsion/angle`: torsion relative to the reference, clockwise as the subject sees · `oi/torsion/rings`: the ring of iris it read and the wedges the torsion was fitted from, with their weights, on the frames where the torsion is measured · `oi/torsion/iris_pattern`: this frame's iris pattern, as compared (an image: what a reference is made of) |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `pipeline.torsion.iris.rings` | 8 | 2–32 | Rings of the iris sampled (a new reference after a change) |
| `pipeline.torsion.iris.step` | 1° | 0.25–5 | Angle between samples (a new reference after a change) |
| `pipeline.torsion.iris.max_torsion` | 25° | 1–45 | The largest torsion looked for, either way: the camera's, so the eye's plus how far the head has rolled before a camera on the world, or goggles have slipped |
| `pipeline.torsion.iris.min_quality` | 0.3 | 0–1 | The least correlation that counts as measured |

---

### oi.eyelids.edges

**For users:** Where the upper and lower lids are, how open the eye is, and the eye's corners, on infrared eye cameras, through lashes and blinks, fast enough for every frame at 1000 Hz (0.17 ms a frame and eye). The lids must be in the picture: a window cropped tight around the pupil leaves them out. Drawn on the eye as its outline, with the corners marked. On the old OpenIris's sample videos: the upper lid found in 98 to 100 % of frames, the lower in 97 %; on the ray-traced eyes, 1 to 4 px from the truth (an iris 256 px across), 5 to 6 px with mascara.

**On an eye model** (one a calibration fitted, or placed with *Calibrate by hand*): the lids lie on a sphere around the eye and go through the eye's corners, so their ends no longer wander; each lid's height also comes in degrees, as seen from the eye's center, the same kind of number as where the eye looks (for the lids' saccades, and how the upper lid follows the eye). The corners start where every eye typically has them; move them in *Calibrate by hand*: drag the two squares to where the lids meet, beyond the image's edge when they're out of it. Each lid's shape (how full its arch is, and how its peak follows the eye sideways) is found over the first seconds.

**For developers:** PLUGINS-SPEC 24. Bands of 16 columns across ±0.405 iris radii around the pupil's column (the last reliable pupil in a blink), from 0.45 iris radii on the far side of the pupil to 1.53 outward, only rows the camera sends. Lashes closed away along each row (a maximum then a minimum over about 9 px), then smoothed sideways. Per column the candidates: a rise toward the skin's level (a fall where the skin is darker than the iris), and thin dark valleys darker than the iris (in infrared the upper margin is a dark line along the top of the iris); not on the pupil's own circle. The arch most columns agree on (triplets of candidates from columns spread across the band, at most 6000), within a lid's curvature (no tighter than a circle of 1.26 iris radii), the innermost of those with three quarters of the best count; leaving last frame's lid needs as much support as staying; least squares on the agreeing columns. Sizes scale with the iris: its outline (`oi/iris/ellipse`), else its width (the subject's, or the eye model's) over the pixel size at the pupil. The first step on the window of the past (PLUGINS-SPEC 23.3): 2 s of the last reliable pupil, the pupil's usual size and last frame's lids. The eye's corners held as the median of where the lids met over 2 s (kept by the step), inner by the eye (the image is as a camera facing it sees it); each lid then the parabola through the corners and its extreme. On an eye model a calibration fitted or a person placed (PLUGINS-SPEC 24.10), seen through the camera's lens where the head and the slip have put the camera (`GlobeOf::eye_now`): each lid on a sphere around the center of rotation (13.5 mm, or as far out as the corners), through the corners, its azimuth even from corner to corner and its elevation rising toward its peak's as a quarter sine to a power (its fullness), the peak over where the eye points by a fraction and an offset (a lid drapes over the cornea); each lid's form found over the first seconds from 40 frames' free arches (0.7, half-following, until then); one number a frame, the peak's elevation, given by each candidate directly; the free arch's point at the pupil's column when too few columns agree. The corners from the model (`lids`: the typical ones, `typical_corners`, until moved by hand). 0.10 to 0.15 ms a frame and eye.

| | |
|---|---|
| **From** | the core |
| **Reads** | `oi/image/eye`: the eye's image: the lids' edges · `oi/pupil/center`: where the bands are placed · `oi/pupil/size`: the iris's size without an iris step; a pupil much smaller than usual isn't trusted · `oi/glints` (if there): masked in the bands · `oi/iris/ellipse` (if there): the iris's size · `oi/eye/model` and `oi/head/model` (if fitted or placed): the lids on the globe, through the corners · the rig (the globe) · 2 s of the past |
| **Produces** | `oi/eyelids/opening`: the lids at the pupil's column and the opening, in degrees too on an eye model · `oi/eyelids/landmarks`: the corners and the lids' highest and lowest points · `oi/eyelids/outline`: both lids between the corners |

No settings.

---

### P4, the fourth Purkinje image

**For users:** two stages for P4: `oi.p4.blob` finds P4 (the dim reflection from the back of the lens, seen through the pupil) and P4 − P1, which
follows the eye's rotation and ignores small shifts, and `oi.eye.center` gives the eye's center from P1 and P4, for the slip. P1 is the corneal reflection the core's `oi.glints.blob` finds (one detector
does both) and the pupil is `oi.pupil.centroid`'s. The gaze from P1 and P4 is the [3D eye model](#oigazeeye_model)'s, when both are in the pipeline.
They are used by the profiles *DPI binocular rig*, *Synthetic DPI rig (basic)* and *Synthetic DPI rig (realistic)* (the `dpi` plugin's, [its README](../plugins/dpi/README.md): the synthetic ones need no camera, the realistic one uses the rendered eyes, the binocular one needs the Spinnaker plugin). The method is **Ryan Ressmeyer's**
(OpenIrisDPI), re-implemented. Not yet checked on real images with P4.

**For developers:** see [P4-SPEC](spec/P4-SPEC.md): the method, how it becomes four steps, the
`oi/p4` outputs, and what differs from Ryan's plugin.

**From:** the core.

| Stage | Reads | Produces |
|---|---|---|
| `oi.p4.blob` | eye image · `oi/glints` (required: P1 is the center of the glints' pattern, `glints_center`: the mean of the glints found (the lights', with the model's arrangement; with `max_count` 1 the one glint), with one light its one reflection's center; from `oi.glints.blob`), `oi/pupil/center`, `oi/pupil/size` (required) · `oi/pupil/ellipse` (can use) · the eye model (the globe), the head and the slip (can use) · the rig's camera | `oi/p4` · `oi/p4/predicted` (where P1 and the pupil put P4) · `oi/p4/minus_p1` |
| `oi.eye.center` | `oi/glints` (the center of the pattern: P1), `oi/p4` (required) · the eye model (can use: the eye's shape, the cornea's center and P4 − P1's sphere in proportion to its size) · the earlier frames' centers (for the steady one) | `oi/eye/center`: the eye's center of rotation in the image, px, this frame's and steady (the slip estimator reads it when the profile has this step) |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `pipeline.pupil.threshold` (**per eye**) | 60 (DPI binocular rig: 30) | 0–255 | The pupil's threshold (`oi.pupil.centroid`): pixels darker than this are pupil. P4 doesn't use it. |
| `pipeline.glints.threshold` (**per eye**) | 230 (DPI binocular rig: 245) | 1–255 | P1's threshold. |
| `pipeline.p4.blob.threshold` (**per eye**: *P4 threshold*) | 10 gray level | 0–255 | P4's level, in gray levels above the average brightness of the pupil pixels P4 is searched in (the smoothed pupil shrunk by the edge margin, P1's disk left out), worked out every frame: it follows the pupil's brightness when the light, the exposure or the gain change, where a fixed level would not. The pixels above it joined to the brightest are P4, weighted by their brightness above it; nothing above it, no P4. While you adjust it, the Eyes tab magnifies the window around P4 (or where it should be, when it isn't found) in a corner of the image, the pixels above the level tinted and the pixels the search leaves out (outside the pupil shrunk by the edge margin, P1's disk) veiled blue, with the level printed; `oi/p4`'s `level` is the number it draws, and its `why` says why no P4 was found on the frame (*No pupil*, *No P1*, *No search area*, *Nothing above the level*, *Spot reaches the pupil's edge*, *Spot too wide (P3)*, *Spot too narrow*), printed above the level. **20 is for the rendered DPI eyes** (the realistic profile's pupil averages about 10 gray, so the level is about 30, what the pupil threshold was for P4 before); **real DPI images haven't been checked** (there are none yet), so the value for a real rig is still to be found. |
| `pipeline.p4.blob.blur` | 1 px | 0–10 | Smoothing before the thresholds (binomial kernel). |
| `pipeline.p4.blob.min_diameter` | 0.02235 mm | 0–2.5 | Narrower spots aren't P4. In mm at the eye, as the globe in view scales them (0.5 px at 0.0447 mm a pixel, the scale the defaults were made at). |
| `pipeline.p4.blob.max_diameter` | 0 mm (none) | 0–5 | A brighter spot wider than this isn't P4 (P3 is larger): the next brightest is tried. |
| `pipeline.p4.blob.edge_margin` | 0.1341 mm | 0–2.5 | P4 is searched this far inside the pupil's edge (3 px at 0.0447 mm a pixel). Its spot must lie inside the pupil: one that reaches outside it at all isn't P4, and the next brightest is tried. |
| `pipeline.p4.blob.p1_exclusion` | 1.788 mm | 0–10 | What is this close to P1 is left out of P4's search (40 px at 0.0447 mm a pixel). |
| `pipeline.p4.blob.search` (*P4 search*) | model | model, pupil, anywhere | Where P4 is looked for, the same options as P1's and the glint stage's: around where P1 and the pupil put it in the eye in 3D (`model`), around the pupil, or anywhere in the pupil (what a search radius of 0 was). |
| `pipeline.p4.blob.search_radius` (**per eye**: *P4 search radius*) | 1.5 mm | 0.5–40 | How far from where P1 and the pupil put it (a faint cross; the circle drawn around it, in the Eyes tab too) or from the pupil P4 is looked for, in millimeters at the eye: the same setting as P1's, so a brighter spot elsewhere in the pupil isn't taken for a dim P4. |

### Steps that read ahead

An eye step may read the samples after the one it works on, not only those before
([PLUGINS-SPEC 23.3](spec/PLUGINS-SPEC.md#233-the-direction)): it declares how far
(`Declarations::reads_ahead(ms)`, or `reads_ahead_setting(path)` for one of its own settings, in seconds, read
when tracking starts), and gets them while it processes a sample (`ViewContext::ahead`; the samples
before in `ViewContext::past`, as `reads_past` declares). A lookahead is a delay: such a step runs
that far behind the newest frame, on a thread of its own beside the live path, after the
calibrations (so it may read gaze), and its outputs join the sample that much later. It works on the
samples, not the images (a step that reads ahead and uses the image is refused), and a step of the
live path can't read its outputs (refused too); a step that reads ahead may read another's, and is
then behind by both. Whatever reads its outputs gets the sample when they're there (the recording,
the Monitor's plots, the analysis, a listener that names them); everything else as before. The
Data pipeline shows it in the band after each sample, with how far behind it is, and its outputs
marked +ms. It may also declare a longer lookahead used only when reprocessing a recording
(`reads_ahead_when_reprocessing`); the recording's sidecar says which window each output was made
with (`lookaheads`). Where the samples stop before its window does (a recording's start or end, a
seek), `ViewContext::past.cut()` or `ahead.cut()` says so, and its outputs should say `cut_short`.

### smoothing.gaze.smooth

**For users:** Each eye's angles in the head (horizontal and vertical) averaged over the samples just before and just after each one: less noise, and no lag, since it looks as far ahead as back. Its outputs come that much later than the others (0.02 s by default); nothing else waits for them. A moving average turns a saccade into a ramp as long as the window: for fixations and slow movements, not for saccades' speed. Needs a gaze calibration. From the `smoothing` plugin, off at first.

**For developers:** PLUGINS-SPEC 23.8, step 3: the first step that reads ahead. The mean of `oi/eye/angles` (h and v, the eye in the head; the torsion is not smoothed) over the samples with good angles within ±window of the sample's time (a zero-phase moving average). Where the samples stop before the window does (a recording's start or end, a seek), both sides are cut to the shorter one, so it stays zero phase, and the status is `cut_short`. Not measured when the sample's own angles aren't (its status then theirs).

| | |
|---|---|
| **From** | the `smoothing` plugin |
| **Reads** | `oi/eye/angles`: each eye's angles in the head · the window's samples, back and ahead |
| **Produces** | `smoothing/gaze`: each eye's angles averaged (`h`, `v`, deg), the half-window used (`window`, s) and how many samples it averaged (`samples`) |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `pipeline.smoothing.gaze.smooth.window` | 0.02 s | 0.001–0.5 | How far back and how far ahead it averages; its outputs come this much later. Changed only while not tracking. |

## Analysis

Run on samples (both eyes), live or offline, in the order the profile lists them. A profile that
names none runs the ones that say they run by default, of the plugins that are on: saccades and
blinks, from the [`events`](../plugins/events/README.md) plugin (on at first).

### events.saccades.velocity

**For users:** detects saccades from how fast the eyes move, live, so a stimulus program can react
to them. It reads the gaze of both eyes together, in degrees, so it finds saccades once a
calibration gives gaze (one target is enough); a profile without a gaze calibration can't run it.

**For developers:** causal velocity threshold on `oi/gaze/conjugate_angles` (deg/s from the Fick
angles h and v, in the head: the head's own turn is not a saccade); onset walked back to where speed rose above the recent baseline. Its events are for
both eyes (`"eye": "both"`), with `amplitude_deg`, `speed_deg_s` and `peak_speed_deg_s`
(PLUGINS-SPEC 7).

| | |
|---|---|
| **From** | the [events](../plugins/events/README.md) plugin |
| **Reads** | both eyes together in the head (`oi/gaze/conjugate_angles`), hardware timestamps |
| **Produces** | events: saccade start and end, with amplitude and peak speed |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `analysis.events.saccades.velocity.threshold` | 30 deg/s | 1–2000 | Speed above which the eyes are in a saccade. (The synthetic eyes' smooth movement reaches about 70°/s: raise it with them.) |
| `analysis.events.saccades.velocity.min_duration` | 0.006 s | 0–0.1 | Shorter movements above the threshold are discarded as noise. |
| `analysis.events.saccades.velocity.window` | 0.003 s | 0.0005–0.05 | Time over which speed is measured. |

### events.blinks.status

**For users:** detects blinks from the pupil disappearing for a short while.

**For developers:** causal; a blink is a run of samples whose pupil status isn't good, between a
minimum and a maximum duration.

| | |
|---|---|
| **From** | the [events](../plugins/events/README.md) plugin |
| **Reads** | pupil status per eye |
| **Produces** | events: blink start and end |

| Setting | Default | Range | What it does |
|---|---|---|---|
| `analysis.events.blinks.status.min_duration` | 0.02 s | 0–2 | The pupil must be lost this long to count as a blink. |
| `analysis.events.blinks.status.max_duration` | 1.0 s | 0.05–10 | Longer losses aren't reported as blinks. |

---

## Calibration

**Two kinds of gaze calibration.** The **3D eye model** (`oi.gaze.eye_model`) is a model of each
eye's shape: one look at a target already gives roughly right gaze, a grid of targets fits it to
the subject, it gives the eye's 3D orientation (which torsion needs), and it holds beyond the
targets. A **regression** learns a map from a measure to gaze from a grid of targets, with no
model of the eye; it works on any measure, and the app names it after its input: *Regression
(pupil)* (`oi.gaze.regression`), *Regression (webcam network)*
(`webcam.gaze.embedding`).

**By hand, with no targets:** the 3D eye model can also be placed by hand on a frame of each eye
(its *Calibrate by hand*, [`oi.gaze.eye_model`](#oigazeeye_model)), for videos with no calibration and
eyes that can't look at targets: an alternative to the grid.

**On a recording or video of a calibration** (a clinic's nine positions of gaze, a grid another
program showed): on a video or recording, *Start calibration* of a grid asks where the targets were.
If the file gives its own (`oi/target`) it asks nothing. *Load targets file…* takes a file the
stimulus wrote (tab-separated, `frame_number`, `h`, `v`: from each frame the target is at h, v
degrees, empty for none) and collects at each target from its appearance plus the settle time.
*I don't have it* runs a stretch of the file (a minute at most), finds where the subject held their
gaze, groups those fixations by target, and suggests each target from the grid; you check or type
in each one's angles and discard what isn't a target. Both fit as the grid does
([PLUGINS-SPEC 8.8.3](spec/PLUGINS-SPEC.md#883-n-targets-on-a-file)).

**Two buttons, the same in every gaze calibration on targets** (not `sam.gaze.iris`, which has its own; a regression a reference tracker can teach adds a third) ([PLUGINS-SPEC 8.8](spec/PLUGINS-SPEC.md#88-one-target-and-a-model-from-the-start)):

- *Calibrate, 1 target* (it is *Drift correction* once a model is in effect): one look at the center target. **Before a grid** it places an average
  eye: the 3D eye model's typical values, or a regression's linear map with an average eye's gain
  (the pupil: 10.4 mm from the eye's center; P4 − P1: from the subject's eye's cornea and lens, 6.4 mm in Le Grand's), at the pixel size
  and from the place the rig gives its camera ([*The rig*](#the-rig), below). **With a model in
  effect** (a grid's, a placement's, or an earlier one target's) it moves the model so that look is
  straight ahead and records how far off it was: the **drift**, which *Models in effect* shows, and
  for the 3D eye model says how far the head moved since the calibration (left, up, roll). The
  button's name follows: *Calibrate, 1 target* until a model is in effect, then *Drift correction*.
  The webcam network has no average eye: its one target waits for a grid (the button says so).
- *Start calibration* (or as many as the grid has): fits the model to the subject.

**The calibration record says how a gaze was made, once:** `basis` on each model: `fitted` (a grid's), `taught`
(fitted to another tracker's gaze), `average` (one target on an average eye, no grid yet), `by_hand` (an eye model
placed by hand) or `by_the_iris`; the last three no grid has checked. The samples don't repeat it. A gaze
more than 1° beyond the model's `range_deg` (its targets) is extrapolating: worked out from h and v. A reduced
model standing in for a lost glint (a fallback) shows in each eye's quality, below 1.

The 3D eye model's procedures also set torsion's reference ([`oi.gaze.eye_model`](#oigazeeye_model)); a gaze calibration's *Drift correction* also sets the head at rest when a tracker gives the head ([`oi.head.reference_fit`](#oiheadreference_fit)).

### The rig

What the calibrations know about each camera, apart from the subject ([PLUGINS-SPEC 8.9](spec/PLUGINS-SPEC.md#89-the-camera-calibration)):
its lens, whether it sees the eye through a mirror, where it is relative to where an eye usually
is, its lights, and what it's fixed to. In **Settings · Rig**, drawn in 3D. Kept for each camera on
this computer (`rigs.json` in the preferences folder: Teledyne cameras by serial number), so every
profile that uses the camera gets it; a camera starts from the declared defaults. Recordings and calibration records keep a
copy. Per camera, `rig.camera<N>.`:

| Setting | Default | Range | What it does |
|---|---|---|---|
| `fixed_to` | head | head, world | What the camera is fixed to: the head (goggles, a headset) or the world (a desk tracker, a webcam). |
| `mirror` | on |  | It sees the eye through a mirror (a hot mirror): its images arrive flipped left to right, and are flipped back with the rotation before anything sees them. |
| `x`, `y`, `z` | 50, 0, 0 mm | -3000–3000 | Where the camera is: forward of (x +), to the subject's right of (y +) and below (z +) the point between the eyes, the head at rest (the axes are x forward, y right, z down) (behind a mirror, as if it saw the eye directly). Without the source's geometry or a kept rig, 50 mm in front of the eye it sees. |
| `yaw`, `pitch` | 180, 0 deg | -180–180, -90–90 | Where the camera's axis points: positive to the subject's right, and up; 180 faces the subject. |
| `roll` | 0 deg | -180–180 | Turned about its axis: positive clockwise as the camera sees (its image turns the other way). |
| `focal_length` | 8 mm | 0.5–500 | The lens's focal length. |
| `pixel_size` | 3.45 µm | 0.5–50 | The sensor's pixel pitch (with binning, the binned pixel's). |
| `principal_x`, `principal_y` | 0 px |  | Where the lens's axis meets the sensor, from its center. |
| `k1`, `k2`, `k3`, `p1`, `p2` | 0 |  | The lens's distortion, as OpenCV's (the printed dot grid fits k1; nothing reads it yet). |

And what the cameras share: `rig.lights`, how many LEDs there are (0 to 32), and for each, numbered from 1, `rig.light<N>.x`, `.y`, `.z` (mm from the point between the eyes, forward, to the
subject's right and down), `.yaw` and `.pitch` (where it points, as a camera's: 180 and 0 face the subject) and `.beam`, the angle about its axis where its
intensity is half, 1 to 89 degrees (the Rig tab can fill in the angles for an eye or the point between them); `rig.lights_fixed_to` (head or world). The size
of a pixel at the eye is `pixel_size × (distance − pupil distance) / focal_length`: a pinhole's, at the
pupil, the eye's pupil distance in front of its center (the eye model's; 10.4 mm, the default eye's). `rig.reset {"camera": N}` forgets what's kept for a
camera, `rig.reset {}` for what they share; `rig.preview {"camera": N}` draws what a camera would
see, when a plugin that simulates eyes is on (the realistic synthetic eyes).

**With the printed dot grid** ([PLUGINS-SPEC 8.14](spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)
(d)), one of the Cameras card's ways in Calibrate: the old OpenIris's camera calibration, its page
([the printable PDF](https://omlab.berkeley.edu/OpenIris/downloads/OpenIris-calibration-targets.pdf))
and [its manual page](https://omlab.berkeley.edu/OpenIris/user-manual/camera-calibration/)
unchanged. The page of dot grids faces the cameras where the eyes go and moves in known steps along
the head's forward axis; each camera's focal length, k1 and pose are fitted from all its views at
once, with the fit's error and each number's standard error, and *Apply* sets them
(`calibration` = `board`), in the rig of the profile in use (a change to it: *Done* asks whether to save the profile, and the Profile tab says how many changes are not saved) and logged. A remote client does the same with
`cameras.target` (`{"frames": n}`: the frames averaged, each camera's image and the grid found on
it) and `cameras.by_target` (the views, the rulers as measured, the eye's center behind the page,
the distance assumed with one position, `k1`; `"apply": true` to set them).

Steps read the rig through the settings' snapshot
([PLUGINS-SPEC 8.14](spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)):
the rig decoded from these settings whenever one changes, a part per camera with the lights copied into
each. It isn't a model: nothing is fitted, so clearing the calibration leaves it, and calibration
records don't keep it (their runs keep the settings). A calibration that needs the cameras waits
until each one says how it is known. The source's card opens the rig.

**The iris** ([PLUGINS-SPEC 8.13](spec/PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)):
what counts is how wide the iris looks in the image, white to white (the limbus), in pixels: each
calibration of the [3D eye model](#oigazeeye_model) looks for it on its frames, and Calibrate by hand's
circle about the pupil sets it by eye. Each eye model keeps it (`iris_px`) and its true width
(`iris_mm`) is what shows it through the eye. A step that measures the iris (`oi/iris/size`, SAM's)
comes first.
The true width expected is the subject's population's (`subject.population`: 11.8 mm for the adult human), not a setting (nobody knows their
own): where the scale comes from when nothing else gives it, and its spread is how well it tells the eye's distance when a hand places it. A subject's true width is measured, the eye model's `iris_mm`, when the cameras' scale
comes from elsewhere. Other calibrations (`sam.gaze.iris`, an average eye's map) use the eye model's width
in effect, else the typical one; each records the width it used (`iris_mm`).

**Each eye, both together, and vergence** ([PLUGINS-SPEC 20](spec/PLUGINS-SPEC.md#20-gaze-each-eye-both-together-and-vergence)):
a calibration that gives each eye's angles also gives **both eyes together**
(`oi/gaze/conjugate_angles`, and `oi/gaze/conjugate_screen_point` when it gives each eye's point
on the screen): the exact half-way rotation of the eyes measured this frame (their orientations'
spherical mean, in the head's axes, as the Fick angles h, v and t and the Listing torsion), or the one eye's when only one is
calibrated, and none on a frame that lost one (a blink). It also gives the **vergence**
(`oi/gaze/vergence`): the relative rotation of the eyes, left against right, in the head's axes, as Fick angles, h > 0
converging, v > 0 the left eye higher, t > 0 incyclovergence (when torsion is measured in both
eyes), and the Listing torsion the left eye's minus the right's, only when both eyes are measured. Every angle output is in the head: no output is gaze in the world. A calibration on a picture of both
eyes (`webcam.gaze.embedding`) gives both together directly, and no vergence.

### oi.gaze.eye_model

**For users:** Where each eye looks, from a model of the eye in 3D: its center in the head, the pupil turning on a sphere around it, the cornea in front, and the angle between the pupil's axis and the line of sight, seen through the camera's lens where the rig puts the camera. Starts from a typical eye where the rig says eyes are: one look at a target places it, and a grid of targets fits it to the subject (its error there its own). Each procedure looks for the iris's edge (the limbus, white to white) on its frames and keeps how wide it looks when its frames agree; it says so when the edge didn't show clearly enough. Calibrate by hand shows it as a circle about the pupil to drag to the iris. Each of its numbers has a prior (its `prior.*` settings): the eye's depth follows the rig's typed distances unless the data clearly say otherwise. After a grid, one target places it again and says how far off it was (the drift). On the eye it draws the model where it has the eye on each frame, in blue fine lines, as its parts in 3D: the globe's sphere (faint: its outline, and a grid fixed in the eye on the white of the eye, every 15°, which bends as the eye turns and turns with its torsion), the cornea's cap in front of the iris (the same grid in dots, every 30°, each line going on from one of the globe's), and the iris's edge on its own plane behind the limbus as the cornea shows it (in faint dots where it's hidden). Where the drawn iris is off the iris, the model is off: its place, its size, or the subject's iris width.

![The eye model: its parts and their numbers from above, and drawn over a rendered eye through the camera](images/eye-model.svg)

*The eye model ([PLUGINS-SPEC 8.5.3](spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens)),
drawn from the code's own numbers (`openiris2-render --eye-model-figure docs/images/eye-model.svg`).
**A:** the right eye from above, looking straight ahead: the center of rotation it turns about; the
pupil's sphere, on which the entrance pupil (the pupil as the cornea shows it) turns, the eye's size
that a grid fits; the cornea, a sphere in front whose reflections are the glints, out to the limbus;
the iris's width (as it looks, found or set; its true width what shows it), which sets the limbus and the globe; kappa, the
line of sight nasal of the pupil's axis; the lids' sphere and the eye's typical corners. **B:** a
ray-traced rendered eye looking 20° right and 10° up, with the default eye model of the same eye
drawn over it through the same camera: the limbus on the iris, the pupil, the glint, the corners,
the pupil's axis and the line of sight, and how far apart they are. **Gaze doesn't refract yet:**
the model projects the pupil straight through the camera's pinhole, from the entrance pupil, so the
pupil seen through the cornea off its axis shows as the gap between its pupil (+) and the rendered
one (×). Torsion reads the iris through the model's cornea (one refracting surface, its index
1.3375), on the real iris's plane behind the entrance pupil. The corners differ because the
rendered lids lie on a sphere of 13.8 mm, the model's on the apex's.*

**The pupil's size:** a pupil's center shifts as it opens and closes, so a calibration at one luminance puts the eye's offset where the pupil
happened to be, and gaze drifts by 0.05° to 0.7° per millimeter of pupil when the light changes (the pupil-size artefact, Hooge et al. 2021: four participants).
A calibration whose background varies during each target (*calibration.background_variation*, a sweep or steps) moves the pupil's size at every
target, and the grid then fits a term of the eye model: per eye, how far the pupil's center shifts in the iris's plane per millimeter of diameter
(six numbers, linear in the size, the shift changing with how far the pupil's axis is off the camera's), zero at the median size of the calibration.
The pupil-based gaze, and the pupil of the pupil-to-glint vector, then take it off. A calibration at one size leaves it out of the model, and says
so (its record's `fitted` list has `pupil_size` when the data gave the term). P1 and P4 do not have it.


**Following the head:** when the head moves against the cameras after calibrating (drifting in a chin rest, goggles or a headset slipping), each eye's model moves with it, so gaze stays right: on the realistic synthetic eyes, a head moved 2 mm left, 1.5 mm down and rolled 2° was measured within 0.03 mm and 0.06°, and gaze stayed within about 0.25° of how good it was before the move (11° off without following, with the pupil). It needs the [Slip estimator](#oiheadslip) step in the profile (and glints), and the rig's sensor sizes. The status bar says how far (*Head moved N mm*, or *Cameras slipped N mm* when the rig says the cameras are fixed to the head), amber beyond the slip step's `range`: calibrate again. Which moved matters for gaze on the screen: a head that moved in front of a desk's cameras moved against the screen too; goggles that slipped didn't move the eyes against a screen in the world.

**Calibrate by hand** places the model with no targets to look at: for videos with no calibration,
and eyes that can't look at targets (infants, low vision, nystagmus, an eye that deviates,
animals). It holds the frame shown and draws the eye model on each eye as the live overlay draws it, placed
as Apply would place it, and the eye's corners, for the lids on the eye model. Drag the globe's
center and its outline until the drawn iris matches the iris: its size gives the eye's size in the
image (the drawn globe follows only partway: the eye's depth is also the rig's), its roundness and
tilt where the globe's center is (an eye turned away from the camera shows it best). With a glint and the rig's lights, placing
starts close (within about 0.4 mm of the globe's center looking straight ahead, on the realistic
synthetic eyes). The eye's shape and kappa aren't set by hand: they're the eye model in effect's, else the typical eye's (*Advanced* shows them, to type in when they're known from elsewhere). If the
subject looks at the zero position on that frame, say so: the zero is then right, and the frame's
images are kept with the calibration. Without a zero, gaze's zero is where the rig puts the camera,
and *Drift correction* afterwards moves the globe to where the target says and records how far
off the placement was. How careful to be: 1 px of the globe's center is about 0.25° at 0.045 mm per
pixel; on the realistic synthetic eyes, with the zero, a globe 5 px off gave gaze within 0.7°, its
size 10 % off within 1.7° over ±15°.

**From eye movements** fits the model from the eyes' own movements, for videos with no calibration in
them: no targets and nothing asked of the subject, the frames as they come, live or a file playing.
Each globe goes where its iris unwraps the same on every frame but for torsion (the iris read through
the model's cornea, as torsion reads it). It keeps the frames that add eye positions, picks one
moment as the reference (both pupils steady and round), and ends when the globes have settled (the eyes
having turned at least 10° across each way); then it fits again from two other moments and says how well
each globe is known. While it runs, Calibrate shows each eye with the model so far and its score
round by round; *Use it now* ends it sooner. Like a placement by hand, nothing has checked it against
a target: its gaze's basis in the calibration record is `by_the_iris`, its zero where the rig puts the camera, and the
reference moment moves each globe by a few pixels (PLUGINS-SPEC 8.8.4). It needs the pupil's ellipse
(`oi.pupil.centroid` gives it).

**For developers:** PLUGINS-SPEC 8.5.3. Per eye, in the head's frame as the calibration found it: the center of rotation, the shape (`EyeShape`: the pupil's distance, the cornea's center and radius; the model's own defaults Le Grand's 10.4, 5.7 and 7.8 mm, what isn't measured in proportion to the size), kappa (a turn fixed in the eye; the eye turned as Listing's law says, and by its measured torsion), and the camera as the model has it (`Camera`: the rig's pose and lens, a by-hand zero's turn, its own lens when the rig doesn't give the camera); the lights. The pupil through the camera's pinhole, exactly (`Eye3D`, `eye_project`); back, the camera's ray meets the pupil's sphere (`eye_pupil_axis`). With the glints in the pipeline, the pupil-to-glint vector: the first glint the nearest light's reflection on the cornea (`eye_glint`), gaze solved each frame by Newton's method; with P1 and P4 both, the pupil, P1 and P4 in one fit, and gaze from P1 and P4 (the three modes are the pipeline's: the pupil alone, the pupil and the glints, the pupil, the glints and P4). Each frame the camera where the head step and the slip put it (`GlobeOf`), the eye where it was. Fits: maximum a posteriori (`fit_with_priors`) on the pupil at each target, the first glint where it counts (on the vector; in a grid, for the cornea; with an offset fitted when the rig doesn't give its lights) and the iris's width against the subject's (PLUGINS-SPEC 8.13), each parameter with a prior, a normal near its mean with Student's t's tail (`prior.depth`, `.across`, `.size`, `.cornea`, `.kappa`; `.iris` the iris width's spread); `fitted` lists what the data gave more than half of, `priors` each parameter's value, prior, spread and the data's share. One target: the eye's center, the rest the model in effect's or the default's. A grid: the center, the size, kappa and, with glints, the cornea; its error at the targets is the model's own (`error_deg`, `max_error_deg`), beside the estimate of its error on frames it was not fitted on (`quality.estimate`, PLUGINS-SPEC 8.8.6: the whole calibration refitted without a target, or a pass of a repeated grid, `repeats`, and scored on it). By hand (PLUGINS-SPEC 8.8.1): `calibration.place` gives per eye the globe's center and the pixel size at its pupil (the globe's size), the shape and kappa, and the eye's corners (PLUGINS-SPEC 24.10): the eye on the camera's ray through the center where the size and the rig's distance agree; with the zero, the camera's direction as seen from the eye turned so the pupil shows straight ahead. It replaces a grid's model. Each procedure is a calibration run (PLUGINS-SPEC 8.1.1): by hand and From eye movements the eye model's own (`ByHandRun`, `MovementsRun`), the targets the library's. From eye movements (PLUGINS-SPEC 8.8.4) refines as the frames come (`ProcedureInfo::refines`): each globe's center and pixel size by the iris (`iris_fit.hpp`: the mean peak correlation of each frame's iris against one reference frame's, both read through the eye tried; the reference from the frames alone, one moment for both eyes; a coarse look, then rounds of Nelder–Mead), then fitted as a placement by hand (`placed_by` "iris", gaze's basis *by the iris*); `calibration.refining` says how it stands, `calibration.finish` ends it with what it has. How the iris looks (`iris_px`, white to white: the limbus's ellipse's width, the eye looking straight ahead, `iris_width_px`) is a step's measure (`oi/iris/size`) when one gives it, else found on the frames each procedure keeps with their images (`find_limbus`, `iris_limbus.hpp`: rays from the pupil about horizontal, the strongest steps from dark to light, the ellipse of the shape expected most rays agree on; a calibration's median only when at least half its frames found it and two thirds of those agree within 3 %), else the eye model in effect's, or set in Calibrate by hand (PLUGINS-SPEC 8.13); every fit keeps it, weighing the iris of the width expected (the typical 11.7 mm) through the eye against it (`prior.iris`), and the eye's `iris_mm` is what shows it (`iris_mm_showing`, `keep_iris`). Each fit also writes the head model (`oi/head/model`, PLUGINS-SPEC 8.14) and the torsion reference (`oi/torsion/reference`, PLUGINS-SPEC 8.5.1): by hand from the frame held, From eye movements from its reference moment, a grid from the frame at the center target where both pupils are steadiest and roundest (its cameras' images kept every 0.1 s there), 1 target the same when none is in effect or `torsion_with_one_target` is on; per eye a square crop 1.3 iris radii across, the pupil, the glints' masks and the pattern (`IrisPattern`, 8 × 360) read through the eye model just fitted, `by` and `fitted_at` the eye model's. Torsion, the eyelids and the predicted P1 take the eye in 3D where it is this frame (`GlobeOf::eye_now`); P4's model and rule see it orthographically about where it is (`orthographic_view`, `GlobeOf::geometry`). Its overlay is the model itself, an eye mark (PLUGINS-SPEC 10), nothing of it in the sample: the interface draws it where it draws the frame (`EyeModelOnImage`), from the eye model in effect placed as the head and the slip put it when following them, turned as `oi/eye/orientation` says, on the view its gaze is from (`eye_in_image`): the globe's outline (where the camera's rays graze it, `sphere_in_image`: a circle's exact ellipse through the pinhole, `circle_in_image`) and a grid fixed in it from the limbus back, the cornea's cap in dots (`sphere_grid`); the iris's edge as it shows, the limbus white to white (`limbus_in_image`, PLUGINS-SPEC 8.13), the arcs seen in a line, the rest dotted where the globe turns it away.

| | |
|---|---|
| **From** | the core |
| **Reads** | `oi/pupil/center`: per eye · `oi/glints` (if there): the pupil-to-glint vector, or P1 with P4; by hand, where the cornea starts · `oi/p4` (if there), with the glints: the fourth Purkinje image, in the same fit · `oi/torsion/angle` (if there): the third angle of the eye's orientation, when measured · `oi/iris/size` (if there): the iris's width in the image: the pixel size at the eye, for the eye's size · `oi/pupil/ellipse` (if there): from eye movements: the pupil's edge, where the iris starts, and how round it is (the reference moment) · the rig: each eye's camera and the lights · `oi/head/slip` (if there): following the head, how far it has moved against the cameras since calibration · `oi/head/position`, `oi/head/orientation` (if there): following the head, where it is this frame; the orientation also gives gaze in the world |
| **Produces** | `oi/eye/angles`: the Fick angles of the eye, per eye, deg, and its Listing torsion · `oi/eye/model_angles`: the model's own h and v, before the second stage · `oi/eye/orientation`: the eye's orientation in the head frame, a quaternion · `oi/gaze/screen_point`: per eye, where its line of sight meets the rig's screen, mm from its center · `oi/gaze/conjugate_angles`, `oi/gaze/conjugate_screen_point`, `oi/gaze/vergence` (torsional when torsion is measured) · `oi/eye/model`: the eye's geometry, as the camera sees it · `oi/head/model`: where each eye is in the head, and where the head was · `oi/torsion/reference`: each eye's iris at zero torsion, from the procedure's frame |
| **Procedures** | Calibrate, 1 target, then Drift correction (`one_point`): one look at the center target; with a model in effect (a grid's, a placement's or an earlier one target's), it records the drift and how far the head moved since the calibration; it sets the torsion reference when there's none, or with *Also set the torsion reference* checked · Start calibration (`grid`): 3 targets in a row, 5 in a cross, 9 in a 3 × 3 grid (the default) or 13 (the 9 and one in the middle of each quadrant); the subject looks at each until it moves · Calibrate by hand (`by_hand`): the eye model placed by hand on the frame shown, no targets · From eye movements (`movements`): the eye model fitted from the eyes' own movements as the frames come, by the iris, no targets |

**The point on the screen:** the eye model knows each eye's line of sight and the rig says where the screen is, so every frame it also gives where
the line meets the screen, in mm from the screen's center (x right, y up): each eye's (`oi/gaze/screen_point`) and both eyes', the mean of the two
(`oi/gaze/conjugate_screen_point`). The line is the eye's gaze as given (`oi/eye/angles`, a second stage that is kept in it), from where the calibration
found the eye, turned by the head: a head step's when the profile has one, else the head as the calibration found it (its roll). The screen is flat,
square to straight ahead, at `rig.screen.distance` (600 mm from the cornea's tip until one is typed); its width is not read, so a gaze beyond the
monitor's edge is still a point, beyond it. No point where the eye has no gaze, where a head step doesn't measure the head on that frame, or where
the line points away from the screen. On a subject drawn by the model's own geometry the point is the place looked at (within 0.3 mm with eyes that
are not typical); on the realistic synthetic eyes with the head off and rolled 3°, within 2.0 mm at 600 mm (the gaze's own 0.19°), both eyes'
within 0.25 mm. PLUGINS-SPEC 8.5.

**A second stage, if you want one** (`second_stage`, off by default): after a grid, a ridge regression on what the model leaves at the targets, linear or
quadratic (with the crossed term), which moves the model's gaze toward them. It is visible, not a patch: the eye's gaze (`oi/eye/angles`) is the model's with the
stage, the model's own is beside it (`oi/eye/model_angles`), and the calibration says how well the stage did on targets it was not fitted on, the largest it adds
anywhere in the range (*the model is wrong here* above 1°), and why it was not applied (too few targets, or it did not beat the model on targets left out by a tenth: then that eye's gaze is the model's). It never goes beyond what the targets covered: out there it holds
its edge value, so gaze never jumps. It cannot find what the model is missing, only smooth over it within the grid. It is a map of that eye's own gaze (h and v) alone: not the pupil's size, which the eye model has its own
term for, not the head, not the other eye.
PLUGINS-SPEC 8.5.3.

Its camera's place and the pixel size at the eye start from the rig ([*The rig*](#the-rig)); the typical iris width (11.7 mm, a constant) sets the drawn globe's and iris's size when placing by hand, typed in under each eye's numbers; on the realistic synthetic eyes a grid with the true width (11.7 mm) gives the true pupil distance (10.44 and 10.50 mm for 10.4), and one 10 % wider a pupil distance 10 % larger with the same gaze (within 0.22° and 0.11° of the truth).

| Setting | Default | Range | What it does |
|---|---|---|---|
| `calibration.gaze.eye_model.targets` | 9 | 3, 5, 9, 13 | How many targets: 3 in a row, 5 in a cross, 9 in a 3 × 3 grid, or 13, the 9 and one in the middle of each quadrant. |
| `calibration.gaze.eye_model.amplitude` | 10 deg | 1–40 | How far the outer targets are from the center, horizontally (vertically, that over the aspect ratio). |
| `calibration.gaze.eye_model.aspect` | 4:3 | 1:1, 5:4, 4:3, 16:10, 16:9 | The targets' width to their height: 4:3 puts the top and bottom ones at three quarters of the sides' distance, as most screens are wider than tall. |
| `calibration.gaze.eye_model.settle` | 0.6 s | 0.05–5 | After a target appears, time for the eye to get there before collecting. |
| `calibration.gaze.eye_model.collect` | 0.8 s | 0.05–10 | Collected per target. |
| `calibration.gaze.eye_model.repeats` | 1 | 1–10 | How many times the whole grid is shown, in the same order. 1: one pass, and the calibration's error is estimated by leaving each target out in turn. 2 or more: estimated by leaving each pass out in turn (fitted on the others, scored on it), which also shows what moved between passes. Changing (not part of the grid's promise). |
| `calibration.gaze.eye_model.torsion_with_one_target` | off |  | Drift correction also sets the torsion reference, from its best frame at the target; it always does when there's none. Off, a drift check keeps torsion's zero. In Calibrate: *Also set the torsion reference*, under 1 target, checked and locked while none is in effect. |
| `calibration.gaze.eye_model.second_stage` | off | off, linear, quadratic | After a grid: off, and gaze is the model's own, its error at the targets with it. Linear or quadratic (quadratic has the crossed term h·v too): a ridge regression fitted on what the model leaves at the targets, which moves the model's gaze toward them; that is then the eye's gaze, and the model's own stays in `oi/eye/model_angles`. It removes a smooth, systematic error of the model across the range the targets covered, shrunk toward no correction, its penalty chosen by leaving each target out. It is kept for an eye only if its error on the targets left out is at least a tenth better than the model's; otherwise that eye's gaze is the model's, and the calibration says why. It holds its edge value beyond the range, and does not find what the model is missing. |
| `calibration.gaze.eye_model.second_stage_lambda` | 0 | 0–1000000 | The second stage's ridge penalty, on terms over 20°: 0 chosen by leaving each target out, else this one. A large one shrinks the correction toward none. |
| `calibration.gaze.eye_model.second_stage_large` | 1 deg | 0.05–20 | A second stage that adds more than this anywhere in the range the targets covered is said to be large: the model is wrong there. |
| `calibration.gaze.eye_model.follow_head` | on |  | Follow the head: when it moves against the cameras (in a chin rest, or goggles or a headset slipping), each eye's model moves with its globe, so gaze stays right: where the head step puts the head and the slip predicted for the frame (the [Slip estimator](#oiheadslip) step, which needs glints and the rig's sensor sizes) move the globe, and the model's center and its camera, as seen from the globe, with it. Off: the model as calibrated; the slip is still measured and warned about. |

### oi.gaze.regression

**For users:** Where the subject looks, from the pupil, after they look at targets. When the profile
finds glints it uses the first one too, so that a slip of the camera (or goggles, or a head
drifting in a chin rest) isn't taken for gaze; on a frame that loses the glint, a fit without it
takes over and the sample's quality says so. Linear unless you turn on more terms (quadratic,
cubic, interactions); it reports its error on **targets left out of the fit**, which is how it chooses its penalty; the number to report is the estimate (`quality.estimate`, PLUGINS-SPEC 8.8.6), which chooses the penalty again inside each fit that leaves a target or a pass out. Before a grid, *Drift correction* gives
an average eye's map; after one, it re-zeroes the map and records how far off it was (the drift),
between blocks for example.

**For developers:** PLUGINS-SPEC 8.6. One of two thin components (with
[`webcam.gaze.embedding`](#webcamgazeembedding)) over a shared base, `GazeRegression` (`gaze_regression.hpp`):
each declares fixed, typed inputs and reads them; the base fits a ridge regression per eye
(unpenalized intercept, standardized inputs), linear by default with quadratic, cubic and
interaction terms as options (PLUGINS-SPEC 8.10), and keeps the λ that best predicts left-out
targets. With a glint, a rule in the fit: the pupil and the glint moving together (±`invariance`
mm) isn't gaze, a penalty on how much the fitted gaze changes under such shifts (no made-up
frames). The model (`oi/gaze/regression_model`) records its inputs' definition hashes and isn't applied
when they change.

| | |
|---|---|
| **From** | the core |
| **Reads** | `oi/pupil/center` (per eye) · `oi/glints` (can use: the first glint) · `oi/iris/size` (can use: the pixel size at the eye, for an average eye's map) · the rig: what each eye's camera is fixed to, and the pixel size at the eye · `oi/gaze/regression_model` |
| **Produces** | `oi/eye/angles` · `oi/gaze/screen_point` (mm from the screen's center, at `rig.screen.distance`) · `oi/gaze/conjugate_angles`, `oi/gaze/conjugate_screen_point`, `oi/gaze/vergence` |
| **Procedures** | Calibrate, 1 target, then Drift correction (`one_point`): an average eye's map before a grid, the drift after one · Start calibration (`grid`): 9 or 13 targets |

The settings of the two, each under its own name (`calibration.gaze.regression.*`,
`calibration.webcam.gaze.embedding.*`), with the defaults of each:

| Setting | Default | Range | What it does |
|---|---|---|---|
| `calibration.gaze.regression.quadratic` | off | on, off | Also each input squared. Not in `webcam.gaze.embedding` (linear). |
| `calibration.gaze.regression.cubic` | off | on, off | Also each input cubed (needs more than 9 targets). Not in `webcam.gaze.embedding`. |
| `calibration.gaze.regression.interactions` | off | on, off | Also each pair of inputs multiplied. Not in `webcam.gaze.embedding`. |
| `calibration.gaze.regression.lambda` | 0 (embedding: 3) | 0–10⁶ | Ridge penalty (0: chosen by left-out targets). |
| `calibration.gaze.regression.targets` | 9 (embedding: 13) | 9, 13 | 9 in a 3 × 3 grid, or 13, the 9 and one in the middle of each quadrant (SaccadeJS's). Fewer can't fit the map. |
| `calibration.gaze.regression.amplitude` | 10 deg | 1–40 | How far the outer targets are from the center, horizontally (vertically, that over the aspect ratio). |
| `calibration.gaze.regression.aspect` | 4:3 | 1:1, 5:4, 4:3, 16:10, 16:9 | The targets' width to their height: 4:3 puts the top and bottom ones at three quarters of the sides' distance. |
| `calibration.gaze.regression.settle` | 0.6 s (embedding: 1.0) | 0.05–5 | After a target appears, before collecting. |
| `calibration.gaze.regression.collect` | 0.8 s (embedding: 0.5) | 0.05–10 | Collected per target. |
| `calibration.gaze.regression.repeats` | 1 | 1–10 | How many times the whole grid is shown, in the same order (see the eye model's). Changing. |
| `calibration.gaze.regression.invariance` | 3 mm | 0–20 | A rule in the fit: all the eye image's points moving together by up to this isn't gaze (0: off). Needs two points: the pupil with a glint, or P1 and P4; at the pixel size at the eye, from the rig ([The rig](#the-rig)) or the iris's width. Not in `webcam.gaze.embedding`. |
| `calibration.gaze.regression.weighting` | quality | quality, uniform | Weight frames by their inputs' quality, or equally. |

### webcam.gaze.embedding

**For users:** Where the subject looks on the screen, from a webcam network's numbers for both
eyes ([`webcam.eyes.saccadejs`](#webcameyessaccadejs)), after they look at targets: SaccadeJS's method. No model
of the eye: valid for the screen and the head position of the calibration. The same procedures and
settings as [`oi.gaze.regression`](#oigazeregression) (`calibration.webcam.gaze.embedding.*`), without the extra terms
(always linear) and the shift rule (its numbers aren't points in an image). On a recording that
gives another tracker's gaze with each frame (an OMLab Mobile recording: ARKit's), **Calibrate on
the reference tracker** fits it with no targets: that gaze is every frame's target. Its gaze is then
as right as that tracker on average, its basis in the calibration record `taught` ([OMLAB-SPEC 5.1](spec/OMLAB-SPEC.md#51-arkit-as-the-teacher)).

**For developers:** PLUGINS-SPEC 8.6, 16.4. SaccadeJS's ridge regression: no intercept, the
network's raw numbers, every frame weighted by the network's rating (+ 10⁻⁷), λ 3. Fitted in
degrees; the screen point is their projection at the display's distance. Not applied when the
network's model file changed.

| | |
|---|---|
| **From** | the [webcam](../plugins/webcam/README.md) plugin |
| **Reads** | `oi/eyes/embedding` (both eyes) · `oi/gaze/embedding_model` · for the reference tracker: `oi/eye/reference`, `oi/head/camera_pose` (optional: frames with the head turned away from the camera left out) |
| **Produces** | `oi/gaze/conjugate_angles` · `oi/gaze/conjugate_screen_point` |
| **Procedures** | Drift correction (`one_point`): after a grid only (no average eye for a network's numbers), re-zeroes it and records the drift · Start calibration (`grid`): 13 targets by default · Calibrate on the reference tracker (`reference`): on a file that gives `oi/eye/reference`, the whole file once as fast as possible, nothing recorded, then Reprocess uses it; tracking or not; the left-out error is each fifth of the file in turn, frame by frame (agreement with the reference, not accuracy); up to 12,000 frames, every n-th of a longer file |
| **Settings, for the reference tracker** | `calibration.webcam.gaze.embedding.reference_head`: frames with the head turned more than this from facing the camera are left out (20°; 0: none) · `calibration.webcam.gaze.embedding.reference_speed`: frames where the reference's gaze moves faster than this are left out (30°/s; 0: none) |

### sam.gaze.iris

**For users:** rough angles for each eye from where its iris is, for videos with no targets (phones,
clinical videos). The iris's width in the image gives the scale (the subject's iris width,
set in Calibrate, 11.7 mm unless measured), and a reference gives straight ahead: a moment of looking at
the center (**Straight ahead, now**: on a video, the next frame), or the middle of where the eye
was over the whole file (**Straight ahead, the middle of the file**; `openiris2-process
--reference`). **The eye in the head** when a step says where the head is: the skin around the eye
(`sam.head.skin`, for close-ups of the eyes) or the eye's corners on the face (a face stage), so the
head shifting, tilting or coming closer doesn't move the angles. With neither, they're relative to
the camera: a head or a phone that moves moves them too. Set the rig for the camera that filmed: a phone sees the eyes directly
(`rig.camera0.mirror` off) from about 30–40 cm (`rig.camera0.distance`); otherwise the horizontal
angle has the wrong sign or each eye a wrong direction.

**For developers:** per eye, mm per pixel = the iris's width (the typical width, or the
width the models in effect were made with; recorded in the model as `iris_mm`, PLUGINS-SPEC 8.13)
over the median iris diameter of the samples (`oi/iris/size`, else `oi/iris/ellipse`'s major axis); straight ahead = their median iris
center. With `head` = head, the head's place in the image: the skin around the eye (`sam/head/skin`:
where it moved, its roll and scale) if at least half the samples with the iris have it, else the
eye's corners on the face mesh (`mediapipe/face/landmarks`: the left eye's 362 and 263, the right eye's 33
and 133, MediaPipe's numbering, as `webcam.eyes.mediapipe` cuts the eyes, their midpoint, angle and
spacing) if as many do. Each iris position (and diameter) is first carried into the head's median
place, roll and size over the samples: the head's shift, roll and distance taken out (not its yaw
or pitch, which move the iris and the head's place differently). Frame by frame the corners are
smoothed first (an exponential average, a quarter new each frame, restarted after a gap or a jump):
the face mesh's points jitter by a few pixels, about a degree each at a phone's distance. The skin
isn't: it's found to a fraction of a pixel, and a hand-held camera shakes faster than the
smoothing would follow. Then the core's eye model (PLUGINS-SPEC
8.5): the center turns on a sphere of 10.4 mm (the entrance pupil's distance from the center of
rotation; the iris plane is about as far), seen orthographically from the rig's camera direction,
kappa zero, placed so that the reference is (0, 0). Gaze basis `average`. The whole-file procedure
is one that learns from every frame of a file (`ProcedureInfo::reference`, as `webcam.gaze.embedding`'s
reference tracker), on `oi/iris/center`.

| | |
|---|---|
| **From** | the [sam](../plugins/sam/README.md) plugin |
| **Reads** | `oi/iris/center` · `oi/iris/size` or `oi/iris/ellipse` · `sam/head/skin` or `mediapipe/face/landmarks` (if there) · the rig: each eye's camera's direction and mirror · `sam/gaze/iris_model` |
| **Produces** | `oi/eye/angles` per eye · `oi/gaze/conjugate_angles`, `oi/gaze/vergence` |
| **Procedures** | Straight ahead, now (`straight_ahead`): one target at the center · Straight ahead, the middle of the file (`whole_file`): every frame of a file, as fast as possible, nothing recorded |
| **Settings** | `calibration.sam.gaze.iris.head`: head (default: the eye in the head when a step gives the skin or the eye's corners) or camera |

### oi.head.fixed

**For users:** The head of a head-fixed setup (a chin rest, a bite bar): where the rig puts it, as the 3D eye model's calibration found it (sideways, up, and the roll of the line between the eyes), the same every frame until a calibration changes it. Its turn, tilt up and distance are the rig's. What the eyes see moving (the head shifting in the chin rest) is the slip, added to it. The head is never fitted.

**For developers:** PLUGINS-SPEC 8.12 part 4, decisions 12, 16 and 17. `oi/head/model`'s `head` (`left_mm`, `up_mm`, `roll_deg`); without it, where the rig expects the head (the origin, level). One head step per setup: a head-fixed profile has this one.

| | |
|---|---|
| **From** | the core |
| **Reads** | `oi/head/model` (if there): where the calibration found the head |
| **Produces** | `oi/head/orientation`: the head's orientation in the world (a quaternion) · `oi/head/angles`: its yaw, pitch and roll, deg · `oi/head/position`: the point between the eyes in the world, mm |

### oi.head.sensor

**For users:** The head of a head-free setup, this frame, in the world: facing straight ahead (the screen, squarely) is zero. From a headset's own tracking (Varjo; later an IMU), its heading zeroed with [Head reference](#oiheadreference_fit) (a gaze calibration's *Drift correction* sets it). From a camera that sees the face (a webcam), through where the rig says the camera is. On the simulated headset, the head in the world is exact (within 10⁻⁶°).

**For developers:** PLUGINS-SPEC 8.11, 8.12 parts 3 and 4, decisions 16 and 17. A tracker: Rz(-heading at rest) times its pose (`oi/head/tracker_pose`), its position less the one at rest turned the same way; pitch and roll stay relative to gravity (8.11, decision 2). A camera: the face's pose (`oi/head/camera_pose`, yaw 0 facing the camera) turned and moved by the camera's place in the rig (`rig_camera_pose`). Not measured without either.

| | |
|---|---|
| **From** | the core |
| **Reads** | `oi/head/tracker_pose` (if there): a head tracker's pose · `oi/head/camera_pose` (if there): the face's pose from a camera · `oi/head/reference` (if there): a tracker's heading and position at rest · the rig: where the camera that sees the face is |
| **Produces** | `oi/head/orientation`: the head's orientation in the world (a quaternion) · `oi/head/angles`: its yaw, pitch and roll, deg · `oi/head/position`: the point between the eyes in the world, mm |

### oi.head.slip

**For users:** The slip estimator. How far the head has moved against its cameras since the 3D eye model was calibrated: a head drifting in a chin rest, goggles or a headset slipping on the head. From where each eye's center is in its image (worked out from the pupil and the first glint) against where it was while the calibration collected. It is slow by design: the median over the last couple of seconds (`window`), worked out from the frames before and given for this one, before the eyes, so the eye model's gaze follows a drift or a slip, not a fast head movement (a head sensor gives that). On the realistic synthetic eyes, a head moved 2 mm left, 1.5 mm down and rolled 2° was measured within 0.03 mm and 0.05°. Needs an eye model calibrated with the rig's camera poses (the rig's sensor sizes), and glints; with a DPI rig, the DPI plugin's `dpi.eye.center` gives each eye's center in its place.

**For developers:** PLUGINS-SPEC 8.12 parts 2b and 4, decisions 14 and 15. A frame-set step that reads the past (`reads_from_past`, so it needs no output of a step after it): each eye's center in its image from the earlier frames' pupil and first glint, q = (1 + k) glint - k pupil mapped about the lens's center so it moves as the center's image does when the eye moves against the camera (`slip_geometry`, `eye_center_in_image`; k from the eye's shape, the 3D eye model's, whose grid measures the cornea with this very k, else the default eye's), its steady value the median over `window` of at most 200 of them; each eye's place moved along its camera's line of sight at the head's distance, against where the model's `center_seen_px` puts it; the two eyes' moves as one (left, up, roll), one eye's alone with the roll held; none in its window, the last slip held. A step that gives `oi/eye/center` (`oi.eye.center`, from P1 and P4) is read in place of q. What moved, from the rig: the head (cameras on the world) or the cameras (on the head).

| | |
|---|---|
| **From** | the core |
| **Reads** | `oi/pupil/center` of the frames before: each eye's pupil · `oi/glints` of the frames before: each eye's first glint · `oi/eye/center` of the frames before (if a step gives it): each eye's center · `oi/head/model`: where the calibration found each eye · `oi/eye/model`: each eye's center then · the rig: each eye's camera's pose and the lights |
| **Produces** | `oi/head/slip`: how far the head has moved against its cameras since calibration (left, up, roll; the farthest eye) |
| **Settings** | `pipeline.head.slip.range` (3 mm, 0.1–20): how far an eye may move before the status bar says to calibrate again (the step doesn't read it): gaze still follows · `pipeline.head.slip.window` (2 s, 0.1–30): how slow the slip is, the median of each eye's center over this long; longer is steadier while the eyes look around, and follows a slip later; read when tracking starts |

### oi.head.reference_fit

**For users:** Sets where a head tracker's head is at rest (its heading and position), so the head in the world is zero facing straight ahead: when the subject looks at the center target with the head at rest, a gaze calibration's *Drift correction* sets it too, nothing else to run. Nothing about the head is fitted.

**For developers:** PLUGINS-SPEC 8.11, 8.12 part 4, decision 16. The median heading and position of the tracker's pose over the run, `oi/head/reference`: it joins any `one_point` procedure (`Calibration::joins`), so one collection gives both models (8.11, decision 4). [`oi.head.sensor`](#oiheadsensor) reads it.

| | |
|---|---|
| **From** | the core |
| **Reads** | `oi/head/tracker_pose`: a head tracker's pose, at rest |
| **Produces** | `oi/head/reference`: the heading and position at rest |
| **Procedures** | none of its own: it joins a gaze calibration's *Drift correction* |

## Sources

Frame sources produce the frames, which camera shows each eye, and their capabilities. Chosen in
Setup or with a remote command. Every source's cameras have a place in [the rig](#the-rig), which
the steps read from the settings. A source can also give outputs
of its own, what its hardware measures with each frame (a headset's head pose): they come first,
from the step **Source**, and steps connect to them as to any step's
([PLUGINS-SPEC 9.1](spec/PLUGINS-SPEC.md#91-a-sources-own-outputs)). A recording gives back
what its source gave, from its samples file.

A source is a component of the kind `source` ([PLUGINS-SPEC 25.6](spec/PLUGINS-SPEC.md#256-sources)): its ID is what a
profile's `source.type` names and what `source.set {"type": …}` chooses, and its settings are under
`source.<its ID without oi>.` (`source.cameras.webcam.camera0.device`, `source.spinnaker.cameras.camera0.serial`). One that
plays a person's files is opened with a `playback.` command instead.

| Source | ID | Produces | Capabilities |
|---|---|---|---|
| Basic synthetic eyes | `oi.cameras.synthetic` | two cameras with exact ground truth (pupil, glint, and P4 with `source.cameras.synthetic.p4`, for P4) | movable ROI, exposure control, hardware timestamps |
| Realistic synthetic eyes, the core's ([profiles](../src/core/profiles/README.md)) and the experimental plugin's | `oi.cameras.rendered` | the rig's cameras and lights, handed to it at Start (the profiles carry rigs of one per eye, one eye, one camera for both eyes, three per eye, five cameras): a physical eye model ray traced, or with `source.cameras.rendered.model` = simple drawn as flat shapes fast enough for several cameras at 500 Hz, with exact ground truth ([RENDERED-EYE-SPEC](spec/RENDERED-EYE-SPEC.md)); settings `source.cameras.rendered.*` | movable ROI, exposure control, hardware timestamps |
| Demo video | `oi.cameras.samples` | the OpenIris sample videos as two live cameras, looping | — |
| Video files | `oi.cameras.video`, opened with `playback.videos` (local only) | one video per camera of the setup, in its place (SPEC 16.1) | seekable |
| Recorded session | `oi.cameras.recording`, opened with `playback.open` (local only) | the recording's cameras (SPEC 16.2), and, as its own outputs, what the recorded source gave besides its images, read from the samples file by frame number (a frame skipped live: not measured) | seekable, hardware timestamps |
| Standard cameras | `oi.cameras.standard` | the cameras the system reaches without a driver (UVC), one per rig camera, through its own camera API (AVFoundation on macOS, Media Foundation on Windows), on the `capture` clock; `infrared` says eyes or a face | — |
| OMLab Mobile recording, from the [omlab](../plugins/omlab/README.md) plugin | `omlab.cameras`, a file reader and the source it opens: `playback.open` (local only) with the recording's folder | the phone's front camera, upright, each frame on ARKit's clock and numbered by its data row; as its own outputs, what the app measured with that frame: ARKit's gaze for each eye and both (`oi/eye/reference`), the target its demos showed (`oi/target`), ARKit's eye blend shapes (`omlab/face/blend_shapes`) and look-at point (`omlab/gaze/look_at`); its messages as events ([OMLAB-SPEC](spec/OMLAB-SPEC.md)) | seekable, hardware timestamps |
| EyeLink 3 or EyeLink Glasses eye images, from the [eyelink](../plugins/eyelink/README.md) plugin | `eyelink.cameras.eyelink3` and `eyelink.cameras.glasses`, file readers and the sources they open: `playback.open` (local only) with the image folder (JPEGs; the EyeLink 3's with its `index.csv`) | one camera with the whole picture in gray, the EyeLink 3's mirrored back by the rig the file sets, each frame on the device's clock (the times of `index.csv`, or of the Glasses' file names) and numbered by the device's own number; a folder with no times plays at the frame rate stated in the source's settings | seekable, hardware timestamps (not for a folder with no times) |
| Webcam | `oi.cameras.webcam` | one camera (both eyes, or a face with `webcam.face.mediapipe`) | — |
| Teledyne cameras, from the [spinnaker](../plugins/spinnaker/README.md) plugin | `spinnaker.cameras` (`source.devices` lists them) | one camera, or up to eight, one triggering the others; settings `source.spinnaker.cameras.*` | movable ROI, exposure control, hardware timestamps |
| Varjo headset, from the [varjo](../plugins/varjo/README.md) plugin | `varjo.cameras` | the headset's two eye cameras (Windows, with Varjo's SDK), and as its own outputs the headset's pose with each frame in its tracking space (`oi/head/tracker_pose`, which [`oi.head.sensor`](#oiheadsensor) puts in the world from its rest, [`oi.head.reference_fit`](#oiheadreference_fit)) and Varjo's own gaze and pupil per eye (`varjo/eye`, `varjo/pupil`; off with `source.varjo.cameras.gaze`); or a simulated headset anywhere (`source.varjo.cameras.input`), with known truth ([VARJO-SPEC](spec/VARJO-SPEC.md)); settings `source.varjo.cameras.*` | hardware timestamps |

## Plugins built outside OpenIris 2

A plugin can also live in a repository of its own and be built against the **plugin SDK** of an OpenIris 2
(`find_package(OpenIris2)`, [PLUGINS-SPEC 22](spec/PLUGINS-SPEC.md#22-plugins-built-outside-openiris-2); the author's guide is the [SDK manual](manual/sdk/README.md)).
`cmake --install` puts its module in the user's plugins folder, where every program finds it; the
Plugins tab lists it under *Added on this computer*, and it brings its own outputs and profiles. A
small example, built against an installed SDK and loaded by OpenIris 2's own tests: [`tests/kit`](../tests/kit/CMakeLists.txt).
