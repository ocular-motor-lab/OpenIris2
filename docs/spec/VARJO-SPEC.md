# OpenIris 2: Varjo headsets

**Status:** draft, 2026-11-10. Built (the `varjo` plugin) and tested on a **simulated headset**
only: no headset, and no Windows computer, were at hand. Section 8 lists what that leaves
untested; section 9 the open questions. **Section 10 (2026-11-11, built):** the head's pose and
Varjo's gaze given by the source itself, instead of by two steps; sections 3, 4, 6 and 8 describe
it as built. **Section 11:** calibration targets in the headset; decided 2026-11-11 (drawn by the
VR application), changed 2026-11-20 (drawn by OpenIris's plugin itself, built: 11.1). **Run on an
XR-4 (2026-11-20):** section 8.1.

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

- **The source `varjo`:** two cameras, camera 0 the left eye and camera 1 the right (setting
  `source.varjo.swap_eyes` for question 1), 8-bit images at the stream's size and rate, read when
  tracking starts. Both images of one Varjo frame carry Varjo's frame number, so the engine pairs
  them exactly, as cameras on a hardware trigger ([SPEC 7.3](SPEC.md#73-paths-and-threads)); their
  timestamp is the stream's (seconds on Varjo's clock). Each image is copied from Varjo's buffer
  into a ring allocated when the headset opens (16 frames per eye), then into the engine's frame:
  nothing is allocated per frame, and Varjo's callback returns at once.
- **The head, given by the source:** `oi/head/tracker_pose` (orientation and position) for every
  frame, from the pose that came **with that frame**. The source finds it by the frame's number (and
  checks its timestamp), so the head and the eyes are always the same moment, with no
  interpolation. The pose is turned into OpenIris's axes ([SPEC 9.2](SPEC.md#92-3d-frames-calibrated-data):
  x forward, y left, z up, mm): forward = −z, left = −x, up = y. The world is Varjo's tracking space:
  where yaw 0 points is wherever Varjo's origin faces; the **head step** (`head.sensor`) gives the
  head in the world from it, its heading at rest set by `head.reference` with the calibration's one
  target (section 5).
- **Varjo's gaze, given by the source** (unless `source.varjo.gaze` is off): Varjo's own eye
  tracking, beside OpenIris's, to compare:
  `varjo/gaze` (each eye's line of sight in the head frame, as a unit vector and as Fick angles)
  and `varjo/pupil` (each eye's pupil diameter in mm and openness, 0 to 1). Matched to each frame by
  time: the gaze sample nearest the frame's timestamp, within half a frame period; none, and the
  status is *not measured*. They're the plugin's own outputs, not `oi/gaze/…`: OpenIris's gaze is
  measured from the images by the steps that follow; Varjo's is a second opinion, recorded beside it.

These are the source's own outputs ([PLUGINS-SPEC 9.1](PLUGINS-SPEC.md#91-a-sources-own-outputs)):
the source keeps the pose of each frame it delivered (the last 1024) and Varjo's gaze samples (the
last 256) in a record of its own, and writes them into each frame's sample before the whole-frame
steps run. In the Data pipeline they come from the step **Source**, which the head pose reads.
They're recorded in the samples file, and a recording gives them back when it plays (10.3). With
another source, nothing gives them, and what needs the head says so.

The eye steps are the infrared set's ([PLUGINS-SPEC 8.5](PLUGINS-SPEC.md#85-the-basic-sets),
"head-mounted and VR"): the pupil's first pass, the glints (the headset's ring of LEDs), the pupil.
The cameras move with the head, so the gaze they give is **relative to the head**, whatever the
head does.

## 4. The simulated headset

`source.varjo.input` chooses **headset** (the default) or **simulated**. The simulated headset
needs no SDK and runs anywhere. It gives what the headset would, with known truth:

- **Eye images:** the core's synthetic eyes, 640 × 480, 200 Hz, both eyes.
- **A head that moves:** yaw, pitch and roll, and position, as slow sines around a rest posture
  (settings `source.varjo.simulated.head`, how far, and `source.varjo.simulated.rest_yaw`,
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

The PI asked (2026-11-10) that head calibration work with the headset: "mostly setting a
reference". Since 2026-11-17 it's the core's head step, `head.sensor`, with the head at rest set by
`head.reference`, in both Varjo profiles
([PLUGINS-SPEC 8.12](PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head), parts 3 and
4):

- **The gaze calibration's one target takes the head's zero too** (Calibrate, *Calibrate, 1
  target*): looking at the center target with the head at rest, the median heading and position
  over that run become the zero (`oi/model/head_reference`), beside the eye model. No separate step.
- Then every frame, `oi/head/orientation` and `oi/head/position`: the head in the world, its turn
  from the heading at rest; its pitch and roll stay relative to gravity, as the headset's tracking
  gives them (question 9). Exact for any rest posture (applied by quaternions).
- **Gaze in the world,** `oi/gaze/world`: the head's orientation times each eye's line of sight in
  the head (question 10). OpenIris's gaze, `oi/gaze/angles`, stays relative to the head, which is
  what the headset's cameras measure.

## 6. The built-in profiles

- **Varjo headset:** the source `varjo` (headset), which gives the head and Varjo's gaze; no
  frame-set step `head.sensor` (reading the head from the source); eye steps `pupil.centroid.approx`,
  `glints.blob`, `pupil.centroid`; calibrations `gaze.eye_model` and `head.reference`. The glints are
  tracked but not calibrated on (the PI, 2026-11-23): `gaze.eye_model`'s `oi/glints` is left
  unconnected (`"inputs": {"oi/glints": null}`, [PLUGINS-SPEC 18.3](PLUGINS-SPEC.md#183-connections)),
  as the headset's ring of LEDs isn't in the rig yet; with it connected, a grid fits the cornea from
  them (even with `use_glints` off) as if from one light at the camera. Monitor: horizontal,
  vertical, the head. The pupil's threshold reads the image smoothed (`pipeline.pupil.blur` 4):
  recordings of the lab's headset (2026-11-09, 640 × 480 at 100 Hz) use only every 4th gray level
  (6-bit data, levels 4k + 2), with shot noise of about 0.42 √level gray levels, while the pupil is
  only 12–16 levels darker than the iris beside it; with an extra lens between the headset and the
  eyes, 12–20 levels, and the lens's reflections can lie over the pupil.
- **Varjo headset (simulated):** the same (the smoothing too), with `source.varjo.input` set to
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
- Varjo's own gaze, given by the source; with `source.varjo.gaze` off, the source doesn't give it;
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

### 8.1 Run on a headset (2026-11-20)

An XR-4, Varjo Base 4.16, Varjo's SDK 4.14, Windows 11, Visual Studio 2022:

- **The stream:** both eye cameras, 640 × 480, 8-bit, 200 Hz, both eyes in each frame; no frame
  lost in 15 s, live or recorded. Upright (the brow at the top). **Only while the headset is
  worn:** without anyone in it the stream starts and no frame comes.
- **The pose with the frames (question 2):** none; every frame's `hmdPose` is the identity, with or
  without Varjo's frame loop running. The head's pose is now Varjo's from its frame loop
  (`varjo_WaitSync`, `varjo_FrameGetPose`, 75 Hz, worn or not), on a session of its own,
  interpolated to each frame's time (`varjo_headset.cpp`). Head turns of ±60° follow.
- **Varjo's gaze and the frames (question 4):** a gaze sample has its frame's exact time, and comes
  2.6 ms (median; at most 4) after the frame: looked up when the frame arrives, it was missing. So
  each frame now waits for its sample (at most 10 ms; not with `source.varjo.gaze` off), which the
  PI accepted (2026-11-22): in 10 s, Varjo's gaze on every frame but three blinks (49 of 1995), no
  frame lost; latency from a frame's arrival 3.1 ms median instead of 0.8 (4.4 at p99.9).
- **The profile:** the headset's lens housing is black in both lower corners of each image, the
  widest dark blob, so each eye's region leaves it out; a dark iris is under the default pupil
  threshold, so 30 (`plugins/varjo/profiles/README.md`). Pipeline 0.7 ms per frame set.

## 9. Open questions

1. **Which channel is which eye.** The SDK names channel 0 "left"; the old C# plugin took channel 1
   as the left eye. Default: the SDK's; `source.varjo.swap_eyes` swaps them. Check by closing one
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
   target on the right: `varjo/gaze` h should be positive.
6. **The images and the eye model:** are they upside down or mirrored; where are the cameras
   relative to the eyes (from below, at what angle)? This sets the eye model's camera direction
   in the profile, and the 1-point calibration's starting point. Where it goes is decided: the
   headset's rig, given by the source, its cameras fixed to the head
   ([PLUGINS-SPEC 8.9](PLUGINS-SPEC.md#89-the-camera-calibration), 8.10 decisions 1, 4 and 9);
   the numbers are still to measure.
7. **Glint LEDs:** each frame says which LEDs were on. Do they change from frame to frame? If so,
   the glints stage needs it, and it should be recorded.
8. **Access to the eye cameras:** Varjo may require a setting in Varjo Base, or a license, for the
   eye camera stream. To check on the lab's headset.
9. *Answered (2026-11-11, [PLUGINS-SPEC 8.11](PLUGINS-SPEC.md#811-frames-and-references),
   decisions 2 and 4):* the headset's world keeps gravity's up and zeroes only the heading at rest,
   taken by the eye's one target (`head.reference`), applied by quaternions (exact for any rest
   posture). Built 2026-11-17 (`head.sensor`, section 5). To check on the headset: that
   Varjo's tracking space has gravity's up.
10. *Answered (2026-11-11, PLUGINS-SPEC 8.11, decision 3):* gaze in the world is a core output,
    per eye and both together, whenever the head's pose is known. Built per eye 2026-11-17
    (`oi/gaze/world`); both together not yet.
11. *Answered (2026-11-11, section 11):* the VR application draws them, as a presenter over the
    remote API; one distance; one eye at a time offered. Waits for the presenters' messages
    ([ENGINE-SPEC 13, question 3](ENGINE-SPEC.md#13-open-questions)).
12. **Reprocessing a recording.** The head's pose and Varjo's gaze aren't in the frames: a recording
    keeps them in its samples, but reprocessing it gives *not measured* until the recording source
    gives recorded measures back (SPEC 22.1). Section 10 proposes how (10.3).

## 10. The head and Varjo's gaze from the source

*Since 2026-11-17 the source's head is `oi/head/tracker_pose`, and the head step (`head.sensor`,
section 5) reads it, its heading at rest from `head.reference`; the rest stands.*

**Status:** 2026-11-11, agreed (10.8) and built: the core (PLUGINS-SPEC 9.1), the varjo plugin, its
profiles and tests, the app's Data pipeline (the source's outputs, an input from *Source*). Asked by
the PI: *"the head from varjo should be a
source, not a step, varjo eye tracking should be a source too, if it fits the scheme"*. The
questions are in 10.7. It changes the source contract
([PLUGINS-SPEC 9.1](PLUGINS-SPEC.md#91-a-sources-own-outputs)).

### 10.1 Why

OpenIris doesn't measure the head's pose or Varjo's gaze: the headset sends them along with its
frames. Today two whole-frame steps, `head.varjo` and `eyes.varjo`, hand them on (section 3).
They measure nothing themselves, and that causes problems:

- **They can be separated from the source.** A profile can leave them out, and the head is lost.
  Or it can keep them with another source, and they quietly give *not measured* on every frame.
- **They get the headset's data through a side door:** a record shared by the whole program, which
  is why only one Varjo source can run at a time.
- **A recording can't give them back** (question 12). When a Varjo recording plays, the steps
  find no headset, so the head and Varjo's gaze are *not measured*, though the samples file has
  every value. To the core they're steps like any other, to be run again on the images. It can't
  tell that they came from the hardware and can't be made again from the video.

### 10.2 Does it fit the scheme? Yes

The plugin contracts expected this: *"A source may also output measures directly (a smart camera,
an FPGA): it declares them like a stage"* ([PLUGINS-SPEC 9](PLUGINS-SPEC.md#9-frame-sources),
[SPEC 22.1](SPEC.md#221-fpgas-and-smart-cameras)). The order of work in each frame already
starts with the source ([PLUGINS-SPEC 18.4](PLUGINS-SPEC.md#184-the-order-steps-run-in)). And
the sources' list of capabilities already has *provides measures*, which nothing uses yet.

What's missing is how it's done. Today a source:

- can't say what it gives besides images (it declares only its settings);
- hands over images, each with its number, times and region, and nothing else;
- isn't in the step plan: a step's input can only be connected to another step;
- when it's a recording, gives back the images and replays the calibrations and events, but not
  the measures.

None of this goes against the scheme. These are just places where it stopped short. The head
and Varjo's gaze become source outputs exactly as they are now: the same outputs, the same
names, the same values. The head (`oi/head/orientation`, `oi/head/position`) is one per frame,
and Varjo's gaze and pupil (`varjo/gaze`, `varjo/pupil`) are one per eye.

### 10.3 The design

**A source can give outputs, beside its images** (PLUGINS-SPEC 9.1):

- It declares them as a step does: which outputs, with their descriptions. Its settings stay
  `source.<name>.*`.
- **It writes them into each frame's sample.** For every frame, before the whole-frame steps run,
  the source writes what came with that frame: the head's pose, and Varjo's gaze sample nearest it.
- **In the Data pipeline the source comes first, under the name *Source*.** A step that reads the
  head's orientation (`head.reference`) is connected to it, as it would be to a step. The name
  is the same whatever the source is, so the connection holds when a recording takes the
  headset's place.
- **They're recorded in the samples file,** in their usual columns, like any output (decision 2).
  When the computer falls behind, the live path skips a frame now and then; its images are
  recorded ([SPEC 7.1](SPEC.md#71-overview)), but it has no sample, so its head pose and Varjo's
  gaze aren't kept. That's rare, and each skip is reported.
- **A recording gives them back.** When a recording plays or is reprocessed, it reads them from its
  samples file and gives them back frame by frame, under the same name *Source*. What reads them
  works as it did while recording: the head reference, Varjo's gaze in the Monitor. A frame that
  has no row gives *not measured*. This also settles an open point of
  [SPEC 16.2](SPEC.md#162-replaying-a-recording): *"measures that came from the source itself
  can't be made again from video"*.
- **What it costs:** for the Varjo source, one lookup per frame, where today two steps each do
  one. Nothing for any other source.
- The *provides measures* capability goes: what the source declares says what it gives.

**The varjo plugin:**

- The source `varjo` gives the head's orientation and position, from the pose that came with each
  frame, found by the frame's number. It gives Varjo's gaze and pupil from the gaze sample
  nearest each frame, within half a frame. All as today: the same code, moved.
- **`head.varjo` and `eyes.varjo` are removed.** The plugin registers only its source.
- `source.varjo.gaze` (on by default) decides whether the source gives Varjo's gaze and pupil at
  all. Off, they're not in the samples. (Today: leave out the step `eyes.varjo`.)
- The pose and gaze record becomes the source's own, so there's no "one Varjo source at a time".
- The simulated headset gives the same, with its known truth.
- **Profiles:** no whole-frame steps. `head.reference` reads the head from the source. The rest is
  unchanged.

**What people see:** in the Data pipeline, the source's card lists what it gives (the head,
Varjo's gaze and pupil) and the steps that read them. The *Head (Varjo headset)* and *Varjo's eye
tracking* cards are gone. If the source is changed to one that gives no head, `head.reference`
says it needs the head's orientation, instead of quietly giving *not measured*.

### 10.4 Other ways considered

- **Keep the steps, tied to their source.** That fixes nothing about recordings, which can't give
  back what a step made. And the steps would still measure nothing.
- **Recorded with the frames as well,** in a small file beside the videos, so a frame the live path
  skipped keeps its head pose and Varjo's gaze like its images. Not chosen (decision 2): skips are
  rare, and the samples file is simpler.

### 10.5 What doesn't change

- The values, their timing and how they're matched to frames.
- The outputs' names (IDs) and the samples file's columns.
- Calibration: the eye model on OpenIris's measures, the head reference on the head.

### 10.6 Tested (2026-11-11)

- The varjo tests as now, without the steps: each frame's head pose is its own, Varjo's gaze, the
  head reference, gaze relative to the head while the head moves.
- `head.reference` connected to the source. With another source, it says it needs the head.
- A simulated headset recorded, then played: the head pose and Varjo's gaze come back frame by
  frame, equal to the recorded values, after a seek too. The head reference set on the recording
  gives what it gave live.
- In the core: a test source that gives one output, connected to a step, recorded, reprocessed,
  and played paused and moved (each position gives its frame's value).
- In the app: the source card and its outputs, in the profile "Varjo headset (simulated)".

### 10.7 Open questions

1. *Answered (10.8, 1):* yes, this design.
2. *Answered (10.8, 2):* in the samples file only.
3. *Answered (10.8, 3):* one per frame.

### 10.8 Decisions (2026-11-11)

1. **The source gives the head's pose and Varjo's gaze and pupil** (10.3), and `head.varjo` and
   `eyes.varjo` are removed. A source can give outputs of its own, under the name *Source* in the
   step plan (PLUGINS-SPEC 9.1).
2. **Recorded in the samples file only** (10.3), as any output, and read back from it when a
   recording plays. A frame the live path skipped keeps its images but not its head pose or
   Varjo's gaze: rare, and simpler than a file of their own beside the videos.
3. **Varjo's gaze stays one value per camera frame:** the sample nearest each frame, within half a
   frame, as now. If Varjo's gaze turns out faster than the cameras, or out of step (question 4),
   the samples between frames aren't kept. Its own rate waits for streams at their own rate beside
   the samples (the auxiliary sensors of [SPEC 12.1](SPEC.md#121-types)).

## 11. Targets in the headset (draft)

**Status:** reviewed 2026-11-11, from the PI (question 11 of section 9); decisions at the end. Not
built.

**What's there now.** A procedure is led by the engine: it picks the targets (angles from straight
ahead), shows each for a settling time and then collects for a while, and at each target emits an
event and shows it to the source's simulated subject (`subject()`: the simulated headset's eyes look at it). The interface's target
window draws them on a screen. Nothing draws them in a headset: the subject sees the VR
application, not OpenIris's window. Presenters, who shows the targets wherever they are, are
designed ([PLUGINS-SPEC 8.3](PLUGINS-SPEC.md#83-targets-and-presenters),
[ENGINE-SPEC 5.11](ENGINE-SPEC.md#511-calibration-targets-three-places)): either side may lead,
and a presenter on another computer says when each target appeared, in the engine's time; their
messages aren't (ENGINE-SPEC 13, question 3).

**What a headset changes:**

- **The display is fixed to the head** ([PLUGINS-SPEC 8.11](PLUGINS-SPEC.md#811-frames-and-references)):
  a target's direction from each eye comes from where it's drawn, in the head's frame, with no
  head pose needed. Targets are given as directions in the head's frame, as now.
- **Depth is free.** On a screen every target is at the screen's distance; in a headset a target
  can be drawn at any distance, and each eye's direction to it differs by the eyes' separation
  (Varjo gives the IPD it's set to). So a headset's target is a direction from between the eyes
  plus a distance.
- **A target can be shown to one eye** ([PLUGINS-SPEC 20.4](PLUGINS-SPEC.md#204-which-eye-saw-the-target)):
  a headset draws each eye's image apart.
- **The display's field of view** (per eye, from the headset) bounds the targets, as a screen's
  size does (Calibrate's *Targets that don't fit*). Part of the rig: a head-fixed display
  (PLUGINS-SPEC 8.10, decision 9).

**Who draws the targets** (question 1):

- **(a) The VR application,** told by OpenIris over the remote API (a presenter: it registers,
  draws each target OpenIris asks for and says when it appeared, or leads with its own). Works with
  any headset and any engine (Unity, Unreal, a custom one); each experiment adds it.
- **(b) OpenIris itself,** drawing the targets as its own layer in the headset through Varjo's SDK,
  over whatever application is running: nothing to add to the experiment, and *Run* in Calibrate
  works as on a desktop. Varjo's compositor combines several applications' layers by priority, so
  this may be possible: to check in the SDK and on the headset (that a second application can draw
  over the first, and its timing). Varjo only.
- **(c) A ready-made package for Unity** (later Unreal) that an experiment adds: it is (a) written
  once, registering as the presenter and drawing OpenIris's targets itself.

**Open questions**

1. *Answered (decision 1, below):* the VR application.
2. *Answered (decision 2, below):* one distance.
3. *Answered (decision 3, below):* from the start.

**Decisions (2026-11-11)**

1. **The VR application draws the targets,** over the remote API, as a presenter (option (a)):
   it registers with its display (head-fixed, each eye's field of view), draws each target OpenIris
   asks for and says when it appeared in the engine's time, or leads with its own targets ("target
   at … now"), as presenters do (PLUGINS-SPEC 8.3). OpenIris doesn't draw into the headset itself,
   and ships no Unity package for now. So the presenters' messages (ENGINE-SPEC 13, question 3)
   are what a headset's calibration waits for.
2. **One distance for every target:** a setting, 1 m by default, the headset's counterpart of a
   screen's viewing distance, sent with each target; each eye's direction to it follows from the
   eyes' separation (the IPD Varjo reports). Targets at several depths aren't offered.
3. **One eye at a time, from the start:** a headset's procedures offer both eyes (the default), left
   eye only, or right eye only; the application is told which eye sees each target and draws it for
   that eye alone; each eye's fit uses only the targets it saw, and the covered eye is still
   recorded (PLUGINS-SPEC 20.4).

**The field behind the target (2026-11-25).** The display's field takes the calibration's `calibration.background` (a fraction of the range, 0 black), and a calibration that varies it
(`calibration.background_variation`, PLUGINS-SPEC 8.4) changes it as the run asks (`FrameSource::show_background`). The Varjo profiles set it to 0, as the field has been (black);
the target is a white disc, so over about 0.8 it is hard to see. Written without a Windows build: **not compiled or tried on a headset**.

### 11.1 Decisions (2026-11-20, the PI), built

1. **OpenIris draws the targets itself** (option (b)), replacing decision 1: the `varjo` plugin,
   with nothing added to the experiment. *Run* in Calibrate works as on a desktop. The presenter
   path (a) stays possible later.
2. **On black:** while a procedure runs, the headset shows a black field with the target, over
   whatever application is running; when it ends or stops, the application again.
3. **Binocular or monocular** (`calibration.eyes`, PLUGINS-SPEC 20.4): *Binocular*; *Monocular,
   both eyes*, each target to the left eye and then to the right; *Monocular, left eye only*;
   *Monocular, right eye only*. The eye not shown a target sees the same black field without it.

**How** (`varjo_display.cpp`): while targets are up, a Varjo session and thread of their own,
which Varjo's compositor puts above the applications (`varjo_SessionSetPriority`, 100), running
Varjo's frame loop; closed when the procedure ends or stops. (A session that stays, even submitting
nothing, leaves the headset black: seen 2026-11-22.) Direct3D 11 on the compositor's graphics card;
one swap chain with every view side by side at half the headset's resolution; a layer fixed to the
head (`varjo_SpaceView`), each view's matrix that eye from the head, so a target at its distance
(`rig.screen.distance`: a flat plane straight ahead that far, the only one of the screen's settings
the headset uses; Settings · Rig and Calibrate show only it for a source that draws its targets,
`FrameSource::draws_targets`, and the app shows no target window) is where each eye sees it. The
target: a white disc 0.4° in radius, a black dot 0.1°, copied into each view whose eye sees it.
Opening the display takes a moment, so the first target showed late (seen 2026-11-23, its first
look at the center collected before the subject saw it): each target counts as shown once a frame
with it is submitted (`TargetDisplay::shown`, `FrameSource::target_shown`), and a run's settle
starts then.

**Checked on the XR-4 (2026-11-20),** the drawing on its own (a test program around
`varjo_display.cpp`): four views (two per eye), the black field over the headset's own view, the target
center and 10° each way at 1 m for both eyes, then the left eye only, then the right only, as
meant; the headset's own view back after. **Not yet checked:** over another running application,
and the target's place against Varjo's own gaze.
