# OpenIris 2: Varjo headsets

**Status:** draft. The `varjo` plugin is tested on a **simulated headset** and has run on an
**XR-4** (8.1). Section 8 lists what is tested and what isn't; section 9 the open questions.
**Section 10:** the head's pose and Varjo's gaze given by the source itself; sections 3, 4, 6 and 8
describe it. **Section 11:** calibration targets in the headset, drawn by OpenIris's plugin itself
(11.1).

**Where it comes from.** The lab's plugin for the old OpenIris, `ocular-motor-lab/VarjoOpenIris`
on GitHub (commit `abef3e2`, August 2025). It's a re-implementation in OpenIris 2's style, from a
reading of that code; Varjo's SDK headers, which that repository carries, are Varjo's
("All rights reserved") and aren't copied here.

## 1. What the old plugin did

- **Varjo's Native SDK** (version 4.5 in that repository: `VarjoLib.dll`), which runs only on
  **Windows**, with Varjo Base running and the headset connected.
- **The eye cameras' images:** Varjo's *data stream* of type `EyeCamera` (`varjo_StreamType_EyeCamera`),
  8-bit gray (`Y8`), both channels, in memory (CPU buffers). Each frame of the stream holds both
  eyes' images, 640 × 480 each, with one frame number, one timestamp (Varjo's clock, ns, the start of
  exposure), and which glint LEDs were on.
- **How it plugged in:** a C++ library (`VarjoOpenIrisLib`, built from Varjo's streaming example)
  started the stream and called a C# function for each eye's image; the C# plugin
  (`EyeTrackingSystemVarjo`) put each image in a queue for one of two "cameras", at a nominal 100 Hz.
- **Not used:** the **head's pose** (its head data source returned nothing) and **Varjo's own gaze**.
- **What it taught:** every image was copied twice and freed by the C# side when the image was
  disposed (the "memory issue" commits); the size was fixed at 640 × 480 in the code; frames older
  than 250 ms were dropped; and the two halves disagree on which channel is which eye: the C++
  comment and the SDK say channel 0 is the left eye, the C# code took channel 1 as the left
  (question 1).

## 2. What the SDK offers

Read from the SDK's headers (version 4.5):

| What | How | Rate | Lined up with the eye images by |
|---|---|---|---|
| Eye camera images, both eyes | data stream `EyeCamera`, `Y8`, CPU buffer per channel (`varjo_GetBufferCPUData`, with its row stride) | the stream's `frameRate` (100 or 200 Hz: question 3) | they *are* the frames |
| **The head's pose** | `hmdPose` in every stream frame (`varjo_StreamFrame`): "HMD world pose", a 4 × 4 matrix, column-major, meters | with each frame | **the same frame**: no matching needed (question 2) |
| Varjo's own gaze | `varjo_GazeInit`, then `varjo_GetGazeDataArray` (a queue of every gaze sample since the last call): each eye's ray and status, a combined ray, the focus distance; the pupil's and iris's diameters (mm) and each eye's openness | 100 or 200 Hz (`OutputFrequency`) | its own frame number and capture time, on the same clock as the images (question 4) |

Varjo's axes (SDK, "unless otherwise specified"): right-handed, **x right, y up, −z forward**, meters.

## 3. In OpenIris 2: one source, which also gives the head and Varjo's gaze

The plugin `varjo` (in `plugins/varjo/`) registers one source (section 10):

- **The source `varjo.cameras`:** two cameras, camera 0 the left eye and camera 1 the right (setting
  `source.varjo.cameras.swap_eyes` for question 1), 8-bit images at the stream's size and rate, read when
  tracking starts. Both images of one Varjo frame carry Varjo's frame number, so the engine pairs
  them exactly, as cameras on a hardware trigger ([SPEC 7.3](SPEC.md#73-paths-and-threads)); their
  timestamp is the stream's (seconds on Varjo's clock). Each image is copied from Varjo's buffer
  into a ring allocated when the headset opens (16 frames per eye), then into the engine's frame:
  nothing is allocated per frame, and Varjo's callback returns at once.
- **The head, given by the source:** `oi/head/tracker_pose` (orientation and position) for every
  frame, from the pose that came **with that frame**. The source finds it by the frame's number (and
  checks its timestamp), so the head and the eyes are always the same moment, with no
  interpolation. The pose is turned into OpenIris's axes ([SPEC 9.2](SPEC.md#92-3d-frames-calibrated-data):
  x forward, y right, z down, mm): forward = −z, right = x, down = −y. The world is Varjo's tracking space:
  where yaw 0 points is wherever Varjo's origin faces; the **head step** (`oi.head.sensor`) gives the
  head in the world from it, its heading at rest set by `oi.head.reference_fit` with the calibration's one
  target (section 5).
- **Varjo's gaze, given by the source** (unless `source.varjo.cameras.gaze` is off): Varjo's own eye
  tracking, beside OpenIris's, to compare:
  `varjo/eye` (each eye's line of sight in the head frame, as a unit vector and as Fick angles)
  and `varjo/pupil` (each eye's pupil diameter in mm and openness, 0 to 1). Matched to each frame by
  time: the gaze sample nearest the frame's timestamp, within half a frame period; none, and the
  status is *not measured*. They're the plugin's own outputs, not `oi/eye/…`: OpenIris's eye angles are
  measured from the images by the steps that follow; Varjo's is a second opinion, recorded beside it.
  It is one value per camera frame: the samples between frames aren't kept, and Varjo's gaze at its
  own rate waits for streams at their own rate beside the samples (the auxiliary sensors of
  [SPEC 12.1](SPEC.md#121-types)). [D465](../decisions/465-varjos-gaze-stays-one-value-per-frame.md)

These are the source's own outputs ([PLUGINS-SPEC 9.1](PLUGINS-SPEC.md#91-a-sources-own-outputs)):
the source keeps the pose of each frame it delivered (the last 1024) and Varjo's gaze samples (the
last 256) in a record of its own, and writes them into each frame's sample before the whole-frame
steps run. In the Data pipeline they come from the step **Source**, which the head pose reads.
They're recorded in the samples file, and a recording gives them back when it plays (10.3). With
another source, nothing gives them, and what needs the head says so. [D463](../decisions/463-source-gives-the-head-and-varjos-gaze.md), [D464](../decisions/464-source-outputs-recorded-in-the-samples-only.md)

The eye steps are the infrared set's ([PLUGINS-SPEC 8.5](PLUGINS-SPEC.md#85-the-basic-sets),
"head-mounted and VR"): the pupil's first pass, the glints (the headset's ring of LEDs), the pupil.
The cameras move with the head, so the gaze they give is **relative to the head**, whatever the
head does.

## 4. The simulated headset

`source.varjo.cameras.input` chooses **headset** (the default) or **simulated**. The simulated headset
needs no SDK and runs anywhere. It gives what the headset would, with known truth:

- **Eye images:** the core's synthetic eyes, 640 × 480, 200 Hz, both eyes.
- **A head that moves:** yaw, pitch and roll, and position, as slow sines around a rest posture
  (settings `source.varjo.cameras.simulated.head`, how far, and `source.varjo.cameras.simulated.rest_yaw`,
  `rest_pitch`, `rest_roll`). The pose goes through Varjo's matrix and axes, as the headset's does,
  and comes with each frame.
- **Eyes that move in the head**, on their own schedule (sines at other frequencies), so the gaze
  relative to the head doesn't follow the head. Or, during a calibration, **looking at the
  target**: in a headset the display moves with the head, so a target's angles are relative to
  the head, and the simulated eyes take them, whatever the head is doing.
- **Varjo's own gaze:** the true eye angles, with each frame, so the source has Varjo's gaze to
  give.

The truth for each frame is available to the tests (the head's pose, each eye's angles).

## 5. Head calibration: the head's zero

Head calibration with the headset is mostly setting a reference. It's the core's head step,
`oi.head.sensor`, with the head at rest set by `oi.head.reference_fit`, in both Varjo profiles
([PLUGINS-SPEC 8.12](PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head), parts 3 and 4).
[D455](../decisions/455-headset-head-calibration-is-setting-a-reference.md)

- **The gaze calibration's one target takes the head's zero too** (Calibrate, *Calibrate, 1
  target*): looking at the center target with the head at rest, the median heading and position
  over that run become the zero (`oi/head/reference`), beside the eye model. No separate step.
  [D95](../decisions/095-the-one-target-also-zeroes-the-head.md)
- Then every frame, `oi/head/orientation` (with its angles, `oi/head/angles`) and `oi/head/position`: the head in the world, its turn
  from the heading at rest; its pitch and roll stay relative to gravity, as the headset's tracking
  gives them (Varjo's tracking space is taken to have gravity's up: to check on the headset).
  Exact for any rest posture (applied by quaternions). [D93](../decisions/093-headset-world-keeps-gravity-up.md)
- **No gaze in the world** is an output: OpenIris's angles, `oi/eye/angles`, are the eye in the
  head, which is what the headset's cameras measure; the head's orientation times them is the head's turn
  and the eye's in it, for whoever needs it. [D529](../decisions/529-the-eye-position-outputs-simplified-before-the-first-batch-is-promoted.md)

## 6. The built-in profiles

- **Varjo headset:** the source `varjo.cameras` (headset), which gives the head and Varjo's gaze; no
  frame-set step `oi.head.sensor` (reading the head from the source); eye steps `oi.pupil_approx.blob`,
  `oi.glints.blob`, `oi.pupil.centroid`; calibrations `oi.gaze.eye_model` and `oi.head.reference_fit`. The glints are
  tracked but not calibrated on: `oi.gaze.eye_model`'s `oi/glints` is left
  unconnected (`"inputs": {"oi/glints": null}`, [PLUGINS-SPEC 18.3](PLUGINS-SPEC.md#183-connections)),
  as the headset's ring of LEDs isn't in the rig yet; with it connected, a grid fits the cornea from
  them, and gaze is the pupil-to-glint vector (PLUGINS-SPEC 8.10), as if from one light at the camera.
  [D490](../decisions/490-varjo-glints-tracked-but-not-calibrated.md) Monitor: horizontal,
  vertical, the head. The pupil's threshold reads the image smoothed (`pipeline.pupil.blur` 4):
  recordings of the lab's headset (2026-11-09, 640 × 480 at 100 Hz) use only every 4th gray level
  (6-bit data, levels 4k + 2), with shot noise of about 0.42 √level gray levels, while the pupil is
  only 12–16 levels darker than the iris beside it; with an extra lens between the headset and the
  eyes, 12–20 levels, and the lens's reflections can lie over the pupil.
- **Varjo headset (simulated):** the same (the smoothing too), with `source.varjo.cameras.input` set to
  simulated: try the whole thing on any computer, calibrate (one target also zeroes the head).

The eye model starts from its own defaults; the headset's camera geometry (where the cameras sit
relative to the eyes, which sets the 1-point calibration's starting point) isn't known yet
(question 6).

## 7. Building

- The plugin is **always built**. With Varjo's SDK found (`OPENIRIS_VARJO_SDK_DIR`, the folder with
  `include/Varjo.h` and `lib/VarjoLib.lib`; Windows only), it also drives a real headset. Without
  it, choosing the headset says so when tracking starts: *"this OpenIris 2 was built without
  Varjo's SDK…"*, and the simulated headset still works.
- The headset's code (`varjo_headset.cpp`) is compiled only with the SDK. It was written against
  the SDK 4.5 headers, and checked for compile errors against them on macOS; it has never run.
- **A package for a Windows computer with the headset:** GitHub's *Windows package* workflow, run
  by hand, builds one with the SDK (taken from a release of the repository) and runs the tests
  ([building.md](../building.md#packages-running-on-another-computer)). It leaves Varjo's
  `VarjoLib.dll` out unless asked to bundle it (`OPENIRIS_BUNDLE_VARJO`, only if Varjo's terms
  allow it); without it, the DLL from the SDK goes next to `openiris2.exe`.

## 8. What's tested, and what isn't

**Tested (on the simulated headset, `plugins/varjo/tests`):**

- the conversion of Varjo's pose and gaze into OpenIris's axes (known matrices and vectors);
- each frame's head pose is that frame's own: the head turns fast enough (up to 58°/s) that a
  pose a frame late would be off by up to 0.3° (checked: a source made to do that fails the test),
  and the samples match the truth to 10⁻⁹°;
- the head's position, in mm;
- the gaze relative to the head after a calibration (the eye model, 9 targets that move with the
  head), while the head turns 60°: within 0.1° of the eyes' angles in the head;
- the head's zero: the head held at rest turned 40°, 10° up and rolled 5°, the eye model's one
  target zeroes the heading (40°); then, as the head moves around it, the head in the world is its
  turn from there with gravity's pitch and roll, to 10⁻⁶°; gaze in the world within 0.2°;
- Varjo's own gaze, given by the source; with `source.varjo.cameras.gaze` off, the source doesn't give it;
- the source is the step *Source* in `pipeline.list`, and the head pose reads the head from it;
  with synthetic eyes instead, the head pose gives no head (the cameras on the head, no tracker);
- a recording of the simulated headset, reprocessed: the head and Varjo's gaze come back frame by
  frame, every column the source gave equal to the recorded one;
- the profiles load.

**Not tested (needs a headset, Windows and Varjo Base):** everything in `varjo_headset.cpp`:
opening the session and the stream; the image's size, rate, row stride and orientation; which
channel is which eye; whether the pose comes with the eye camera's frames and is that moment's;
Varjo's gaze, its axes and its timing; dropped frames under load; the Windows build of OpenIris 2
itself (designed, never built: [PLUGINS-SPEC 17.9](PLUGINS-SPEC.md#179-untested)).

### 8.1 Run on a headset

An XR-4, Varjo Base 4.16, Varjo's SDK 4.14, Windows 11, Visual Studio 2022:

- **The stream:** both eye cameras, 640 × 480, 8-bit, 200 Hz, both eyes in each frame. Upright (the
  brow at the top). **Only while the headset is worn:** without anyone in it the stream starts and
  no frame comes.
- **The pose with the frames (question 2):** none; every frame's `hmdPose` is the identity, with or
  without Varjo's frame loop running. The head's pose is Varjo's from its frame loop
  (`varjo_WaitSync`, `varjo_FrameGetPose`, 75 Hz, worn or not), on a session of its own,
  interpolated to each frame's time (`varjo_headset.cpp`). [D485](../decisions/485-varjos-head-from-its-frame-loop.md)
- **Varjo's gaze and the frames (question 4):** a gaze sample has its frame's exact time, and comes
  2.6 ms (median; at most 4) after the frame, so a lookup when the frame arrives finds none: each
  frame waits for its sample (at most 10 ms; not with `source.varjo.cameras.gaze` off). The latency from a
  frame's arrival is 3.1 ms median (4.4 at p99.9). [D489](../decisions/489-each-frame-waits-for-varjos-gaze-sample.md)
- **The profile:** the headset's lens housing is black in both lower corners of each image, the
  widest dark blob (D603: a blob the region's edge cuts off is no longer taken), so each eye's region leaves it out;
  a dark iris is under the default pupil threshold, so 30 (`plugins/varjo/profiles/README.md`; open
  question 13). Pipeline 0.7 ms per frame set.
  [D486](../decisions/486-first-xr4-run-of-the-varjo-plugin.md)

## 9. Open questions

1. **Which channel is which eye.** The SDK names channel 0 "left"; the old C# plugin took channel 1
   as the left eye. Default: the SDK's; `source.varjo.cameras.swap_eyes` swaps them. Check by closing one
   eye.
2. **The pose with each eye camera frame.** Is `hmdPose` filled in for the eye camera stream, and
   is it the head at that frame's exposure? (Check: shake the head; the pose should lead or lag
   nothing.) If not, the fallback is OpenVR's pose at a given time.
3. **The stream's rate:** 100 Hz (the old plugin) or 200 Hz; and Varjo drops frames when the
   previous callback hasn't finished. The source copies and returns at once, so it shouldn't, but
   gaps in the frame numbers will say.
4. **Varjo's gaze and the frames.** Does a gaze sample's frame number equal the eye camera frame's?
   Then matching by number would be exact. And its latency: a gaze sample that arrives after its
   frame was processed is missing from that sample (live and recorded).
5. **Varjo's gaze axes.** The SDK doesn't say for gaze rays; the plugin assumes Varjo's documented
   gaze convention, **+z forward** (looking straight ahead gives (0, 0, 1)). Check by looking at a
   target on the right: `varjo/eye` h should be positive.
6. **The images and the eye model:** are they upside down or mirrored; where are the cameras
   relative to the eyes (from below, at what angle)? This sets the eye model's camera direction
   in the profile, and the 1-point calibration's starting point. It goes in the headset's rig,
   given by the source, its cameras fixed to the head
   ([PLUGINS-SPEC 8.9](PLUGINS-SPEC.md#89-the-camera-calibration);
   [D79](../decisions/079-the-rig-and-the-subject.md), [D82](../decisions/082-rig-saved-with-the-cameras.md),
   [D87](../decisions/087-rig-parts-fixed-to-world-or-head.md)); the numbers are still to measure.
7. **Glint LEDs:** each frame says which LEDs were on. Do they change from frame to frame? If so,
   the glints stage needs it, and it should be recorded.
8. **Access to the eye cameras:** Varjo may require a setting in Varjo Base, or a license, for the
   eye camera stream. To check on the lab's headset.
12. **Reprocessing a recording.** The head's pose and Varjo's gaze aren't in the frames: a recording
    keeps them in its samples, but reprocessing it gives *not measured* until the recording source
    gives recorded measures back (SPEC 22.1). Section 10 proposes how (10.3).
13. **The profile's pupil threshold, 30, and the first pass (D603).** On the recording the profile was set
    on (2026-11-20, 2,749 frames an eye), with the profile's regions and smoothing, the first pass at 30
    finds no pupil in 233 of the 2,492 left frames and 520 of the 2,513 right frames that have one
    (before D603: 30 and 74), for only a piece of the pupil is under 30. At 34 it finds it in all of the
    left and all but 10 of the right, at 42 and up in all. The profile keeps 30 until the PI chooses
    ([D603](../decisions/603-the-quick-first-pass-says-no-pupil-where-nothing-is-darker-than-its-ring-or-the-edge-cuts-it.md)).
    The profile gives no camera numbers yet (Q6), so the first pass runs on the picture's shares alone:
    the pupil's sizes in mm and the globe's reach apply once the cameras are typed in, fitted to a
    board or by the iris, and an eye model is calibrated
    ([D604](../decisions/604-the-quick-first-pass-uses-the-pupils-sizes-in-mm-where-the-scale-is-known-and-the-globe-where-it-is-calibrated.md)).

## 10. The head and Varjo's gaze from the source

*The source's head is `oi/head/tracker_pose`, and the head step (`oi.head.sensor`, section 5) reads
it, its heading at rest from `oi.head.reference_fit`.*

The source contract is in [PLUGINS-SPEC 9.1](PLUGINS-SPEC.md#91-a-sources-own-outputs).

### 10.1 Why

OpenIris doesn't measure the head's pose or Varjo's gaze: the headset sends them along with its
frames. They are the source's outputs, not a step's: no profile can leave them out and lose the
head, or keep them with another source where they would give *not measured* on every frame; and a
recording gives them back, because they're read from its samples file: no step can make them again
from the video. [D463](../decisions/463-source-gives-the-head-and-varjos-gaze.md)

### 10.2 Does it fit the scheme? Yes

The plugin contracts expect this: *"A source may also output measures directly (a smart camera, an
FPGA): it declares them like a stage"* ([PLUGINS-SPEC 9](PLUGINS-SPEC.md#9-frame-sources),
[SPEC 22.1](SPEC.md#221-fpgas-and-smart-cameras)). The order of work in each frame starts with the
source ([PLUGINS-SPEC 18.4](PLUGINS-SPEC.md#184-the-order-steps-run-in)). The head
(`oi/head/orientation`, `oi/head/angles`, `oi/head/position`) is one per frame, and Varjo's gaze and pupil
(`varjo/eye`, `varjo/pupil`) are one per eye.

### 10.3 The design

**A source can give outputs, beside its images** (PLUGINS-SPEC 9.1):

- It declares them as a step does: which outputs, with their descriptions. Its settings are
  under its address, `source.<its ID without oi>.` (`source.varjo.cameras.*`). [D463](../decisions/463-source-gives-the-head-and-varjos-gaze.md)
- **It writes them into each frame's sample.** For every frame, before the whole-frame steps run,
  the source writes what came with that frame: the head's pose, and Varjo's gaze sample nearest it.
- **In the Data pipeline the source comes first, under the name *Source*.** A step that reads the
  head's orientation (`oi.head.reference_fit`) is connected to it, as it would be to a step. The name
  is the same whatever the source is, so the connection holds when a recording takes the
  headset's place.
- **They're recorded in the samples file,** in their usual columns, like any output. When the
  computer falls behind, the live path skips a frame now and then; its images are recorded
  ([SPEC 7.1](SPEC.md#71-overview)), but it has no sample, so its head pose and Varjo's gaze aren't
  kept. That's rare, and each skip is reported. [D464](../decisions/464-source-outputs-recorded-in-the-samples-only.md)
- **A recording gives them back.** When a recording plays or is reprocessed, it reads them from its
  samples file and gives them back frame by frame, under the same name *Source*. What reads them
  works as it did while recording: the head reference, Varjo's gaze in the Monitor. A frame that
  has no row gives *not measured*.
- **What it costs:** for the Varjo source, one lookup per frame. Nothing for any other source.
- There is no *provides measures* capability: what the source declares says what it gives.

**The varjo plugin:**

- The source `varjo.cameras` gives the head's orientation and position, from the pose that came with each
  frame, found by the frame's number. It gives Varjo's gaze and pupil from the gaze sample
  nearest each frame, within half a frame.
- The plugin registers only its source.
- `source.varjo.cameras.gaze` (on by default) decides whether the source gives Varjo's gaze and pupil at
  all. Off, they're not in the samples.
- The pose and gaze record is the source's own, not one shared by the whole program.
- The simulated headset gives the same, with its known truth.
- **Profiles:** no whole-frame steps. `oi.head.reference_fit` reads the head from the source.

**What people see:** in the Data pipeline, the source's card lists what it gives (the head,
Varjo's gaze and pupil) and the steps that read them. If the source is changed to one that gives no
head, `oi.head.reference_fit` says it needs the head's orientation.

### 10.4 Other ways considered

The decisions of this section are in the log: [D463](../decisions/463-source-gives-the-head-and-varjos-gaze.md), [D464](../decisions/464-source-outputs-recorded-in-the-samples-only.md).

### 10.5 What doesn't change

- The values, their timing and how they're matched to frames.
- The outputs' names (IDs) and the samples file's columns.
- Calibration: the eye model on OpenIris's measures, the head reference on the head.

### 10.6 Tested

- The varjo tests: each frame's head pose is its own, Varjo's gaze, the head reference, gaze
  relative to the head while the head moves.
- `oi.head.reference_fit` connected to the source. With another source, it says it needs the head.
- A simulated headset recorded, then played: the head pose and Varjo's gaze come back frame by
  frame, equal to the recorded values, after a seek too. The head reference set on the recording
  gives what it gave live.
- In the core: a test source that gives one output, connected to a step, recorded, reprocessed,
  and played paused and moved (each position gives its frame's value).
- In the app: the source card and its outputs, in the profile "Varjo headset (simulated)".

### 10.7 Open questions

None open; the answers are in the log: [D463](../decisions/463-source-gives-the-head-and-varjos-gaze.md), [D464](../decisions/464-source-outputs-recorded-in-the-samples-only.md), [D465](../decisions/465-varjos-gaze-stays-one-value-per-frame.md).

### 10.8 Decisions

The decisions of this section are in the log: [D463](../decisions/463-source-gives-the-head-and-varjos-gaze.md), [D464](../decisions/464-source-outputs-recorded-in-the-samples-only.md), [D465](../decisions/465-varjos-gaze-stays-one-value-per-frame.md).

## 11. Targets in the headset (draft)

**Status:** the display of 11.1 is built, and so is the path of a VR application that draws the targets itself, (a) below, as a
program that follows the run ([PLUGINS-SPEC 8.3](PLUGINS-SPEC.md#83-targets-and-who-shows-them)); the package, (c), is not.
Neither was tried on a headset.

**What's there now.** A procedure is led by the engine: it picks the targets (angles from straight
ahead), shows each for a settling time and then collects for a while, and at each target emits an
event and shows it to the source's simulated subject (`subject()`: the simulated headset's eyes look at it). The interface's target
window draws them on a screen. The subject in a headset sees the VR
application, not OpenIris's window, so who draws them there is a choice: OpenIris's own display
(b, built), or the VR application, which starts the run and draws each target the events say
([PLUGINS-SPEC 8.3](PLUGINS-SPEC.md#83-targets-and-who-shows-them),
[ENGINE-SPEC 5.11](ENGINE-SPEC.md#511-calibration-targets-three-places)): OpenIris leads, the application
only draws and learns when the run ended.

**What a headset changes:**

- **The display is fixed to the head** ([PLUGINS-SPEC 8.11](PLUGINS-SPEC.md#811-frames-and-references)):
  a target's direction from each eye comes from where it's drawn, in the head's frame, with no
  head pose needed. Targets are given as directions in the head's frame.
- **Depth is free.** On a screen every target is at the screen's distance; in a headset a target
  can be drawn at any distance, and each eye's direction to it differs by the eyes' separation
  (Varjo gives the IPD it's set to). So a headset's target is a direction from between the eyes
  plus a distance: one distance for every target (`rig.screen.distance`, 11.1); targets at several
  depths aren't offered. [D467](../decisions/467-one-distance-for-every-headset-target.md)
- **A target can be shown to one eye** ([PLUGINS-SPEC 20.4](PLUGINS-SPEC.md#204-which-eye-saw-the-target)):
  a headset draws each eye's image apart. [D468](../decisions/468-one-eye-at-a-time-in-a-headset.md)
- **The display's field of view** (per eye, from the headset) bounds the targets, as a screen's
  size does (Calibrate's *Targets that don't fit*). Part of the rig: a head-fixed display
  ([PLUGINS-SPEC 8.10](PLUGINS-SPEC.md#810-what-a-calibration-reads)).
  [D87](../decisions/087-rig-parts-fixed-to-world-or-head.md)

**Who draws the targets:**

- **(a) The VR application,** following OpenIris's run over the remote API (a program: it starts the
  run with `shown_by` `program`, draws each target the events say for the eyes `seen_by` names, and
  learns when the run ended; the Varjo display then draws none). Works with any headset and any engine
  (Unity, Unreal, a custom one); each experiment adds it. [D466](../decisions/466-vr-application-draws-the-headset-targets.md), [D563](../decisions/563-a-program-that-shows-the-targets-follows-the-run-openiris-leads.md)
- **(b) OpenIris itself,** drawing the targets as its own layer in the headset through Varjo's SDK,
  over whatever application is running: nothing to add to the experiment, and *Run* in Calibrate
  works as on a desktop. Varjo's compositor combines several applications' layers by priority, so
  this may be possible: to check in the SDK and on the headset (that a second application can draw
  over the first, and its timing). Varjo only. [D487](../decisions/487-openiris-draws-the-headset-targets-itself.md)
- **(c) A ready-made package for Unity** (later Unreal) that an experiment adds: it is (a) written
  once, registering as the presenter and drawing OpenIris's targets itself.

**Open questions**

None open; the answers are in the log: [D466](../decisions/466-vr-application-draws-the-headset-targets.md), [D467](../decisions/467-one-distance-for-every-headset-target.md), [D468](../decisions/468-one-eye-at-a-time-in-a-headset.md).

**The field behind the target.** The display's field takes the calibration's `calibration.background` (a fraction of the range, 0 black), and a calibration that varies it
(`calibration.background_variation`, PLUGINS-SPEC 8.4) changes it as the run asks (`FrameSource::show_background`). The Varjo profiles set it to 0 (black);
the target is a white disc, so over about 0.8 it is hard to see. Written without a Windows build: **not compiled or tried on a headset**.
[D283](../decisions/283-the-luminance-behind-the-calibrations-targets.md)

### 11.1 Decisions

The decisions of this section are in the log: [D487](../decisions/487-openiris-draws-the-headset-targets-itself.md), [D209](../decisions/209-which-eye-sees-each-target.md).

OpenIris draws the targets itself, in the `varjo` plugin: nothing is added to the experiment, and
the calibration runs in Calibrate as on a desktop. While a procedure runs, the headset shows a black
field with the target, over whatever application is running; when it ends or stops, the application
is back. Which eyes see each target is `calibration.target_eyes` (PLUGINS-SPEC 20.4): *Binocular*;
*Monocular, both eyes*, each target to the left eye and then to the right; *Monocular, left eye
only*; *Monocular, right eye only*. The eye not shown a target sees the same black field without it.
The program path, (a) above, is built too.

**How** (`varjo_display.cpp`): while targets are up, a Varjo session and thread of their own,
which Varjo's compositor puts above the applications (`varjo_SessionSetPriority`, 100), running
Varjo's frame loop; closed when the procedure ends or stops (a session that stays, even submitting
nothing, leaves the headset black). Direct3D 11 on the compositor's graphics card;
one swap chain with every view side by side at half the headset's resolution; a layer fixed to the
head (`varjo_SpaceView`), each view's matrix that eye from the head, so a target at its distance
(`rig.screen.distance`: a flat plane straight ahead that far, the only one of the screen's settings
the headset uses; Settings · Rig and Calibrate show only it for a source that draws its targets,
`FrameSource::draws_targets`, and the app shows no target window) is where each eye sees it. The
target: a white disc 0.4° in radius, a black dot 0.1°, copied into each view whose eye sees it.
Opening the display takes a moment: each target counts as shown once a frame with it is submitted
(`TargetDisplay::shown`, `FrameSource::target_shown`), and a run's settle starts then.
[D491](../decisions/491-settle-starts-when-headset-shows-target.md)

**Not yet checked:** over another running application, and the target's place against Varjo's own
gaze.
