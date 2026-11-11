# OpenIris 2: Varjo headsets

**Status:** draft, 2026-11-10. Built (the `varjo` plugin) and tested on a **simulated headset**
only: no headset, and no Windows computer, were at hand. Section 8 lists what that leaves
untested; section 9 the open questions.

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

## 3. In OpenIris 2: one source, two whole-frame steps

The plugin `varjo` (in `plugins/varjo/`) registers:

- **The source `varjo`:** two cameras, camera 0 the left eye and camera 1 the right (setting
  `source.varjo.swap_eyes` for question 1), 8-bit images at the stream's size and rate, read when
  tracking starts. Both images of one Varjo frame carry Varjo's frame number, so the engine pairs
  them exactly, as cameras on a hardware trigger ([SPEC 7.3](SPEC.md#73-paths-and-threads)); their
  timestamp is the stream's (seconds on Varjo's clock). Each image is copied from Varjo's buffer
  into a ring allocated when the headset opens (16 frames per eye), then into the engine's frame:
  nothing is allocated per frame, and Varjo's callback returns at once.
- **`head.varjo`, a whole-frame step:** `oi/head/orientation` and `oi/head/position` for every
  frame, from the pose that came **with that frame**. The step finds it by the frame's number (and
  checks its timestamp), so the head and the eyes are always the same moment, with no
  interpolation. The pose is turned into OpenIris's axes ([SPEC 9.2](SPEC.md#92-3d-frames-calibrated-data):
  x forward, y left, z up, mm): forward = −z, left = −x, up = y. The world is Varjo's tracking space:
  where yaw 0 points is wherever Varjo's origin faces; the **head reference** sets the zero
  (section 5).
- **`eyes.varjo`, a whole-frame step:** Varjo's own eye tracking, beside OpenIris's, to compare:
  `varjo/gaze` (each eye's line of sight in the head frame, as a unit vector and as Fick angles)
  and `varjo/pupil` (each eye's pupil diameter in mm and openness, 0 to 1). Matched to each frame by
  time: the gaze sample nearest the frame's timestamp, within half a frame period; none, and the
  status is *not measured*. They're the plugin's own outputs, not `oi/gaze/…`: OpenIris's gaze is
  measured from the images by the steps that follow; Varjo's is a second opinion, recorded beside it.

The head's pose reaches the step through the plugin itself: the source keeps the pose of each
frame it delivered (the last 1024), and the step reads it. Neither the frames nor the core carry
it. When sources can give measures directly ([SPEC 22.1](SPEC.md#221-fpgas-and-smart-cameras),
[PLUGINS-SPEC 9](PLUGINS-SPEC.md#9-frame-sources)), the two steps can become the source's own
outputs. Until then:

- A profile lists the source and the steps.
- One Varjo source runs at a time in a program; there's one headset per computer anyway.
- Without the Varjo source running (another source, a recording playing), the steps give *not
  measured*.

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
- **Varjo's own gaze:** the true eye angles, with each frame, so `eyes.varjo` has something to
  give.

The truth for each frame is available to the tests (the head's pose, each eye's angles).

## 5. Head calibration: the head reference

The PI asked (2026-11-10) that head calibration work with the headset: "mostly setting a
reference". It's the core's `head.reference` calibration, in both Varjo profiles:

- **Reset head reference** (the Calibrate tab): look straight ahead, head at rest; the median yaw,
  pitch and roll over half a second become the reference (`oi/model/head_reference`).
- Then every frame, `oi/head/relative`: the head's yaw, pitch and roll relative to that rest
  posture. Varjo's yaw 0 is arbitrary, so this is the head angle people want to read.
- **Exact for a rest posture that's only turned** (yaw). It subtracts the angles, which is
  approximate when the rest posture is also pitched or rolled: off by a fraction of a degree for
  rest postures within 10° of level, more beyond (question 9).
- **Gaze in the world** (where the eyes point in the room: the head's orientation combined with
  each eye's in the head) isn't given yet. OpenIris's gaze stays relative to the head, which is what
  the headset's cameras measure (question 10).

## 6. The built-in profiles

- **Varjo headset:** the source `varjo` (headset); whole-frame steps `head.varjo` and `eyes.varjo`;
  eye steps `pupil.centroid.approx`, `glints.blob`, `pupil.centroid`; calibration `gaze.eye_model`
  and `head.reference`. Monitor: horizontal, vertical, the head.
- **Varjo headset (simulated):** the same, with `source.varjo.input` set to simulated: try the
  whole thing on any computer, calibrate, set the head reference.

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

## 8. What's tested, and what isn't

**Tested (on the simulated headset, `plugins/varjo/tests`):**

- the conversion of Varjo's pose and gaze into OpenIris's axes (known matrices and vectors);
- each frame's head pose is that frame's own: the head turns fast enough (up to 58°/s) that a
  pose a frame late would be off by up to 0.3° (checked: a source made to do that fails the test),
  and the samples match the truth to 10⁻⁹°;
- the head's position, in mm;
- the gaze relative to the head after a calibration (the eye model, 9 targets that move with the
  head), while the head turns 60°: within 0.1° of the eyes' angles in the head;
- the head reference: the head held at rest turned 40°, the reference is 40°; then, as the head
  moves around it, the relative pose is the movement, to 10⁻⁶°;
- Varjo's own gaze, through `eyes.varjo`;
- without the source running, the steps give *not measured*;
- the profiles load.

**Not tested (needs a headset, Windows and Varjo Base):** everything in `varjo_headset.cpp`:
opening the session and the stream; the image's size, rate, row stride and orientation; which
channel is which eye; whether the pose comes with the eye camera's frames and is that moment's;
Varjo's gaze, its axes and its timing; dropped frames under load; the Windows build of OpenIris 2
itself (designed, never built: [PLUGINS-SPEC 17.9](PLUGINS-SPEC.md#179-untested)).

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
   in the profile, and the 1-point calibration's starting point.
7. **Glint LEDs:** each frame says which LEDs were on. Do they change from frame to frame? If so,
   the glints stage needs it, and it should be recorded.
8. **Access to the eye cameras:** Varjo may require a setting in Varjo Base, or a license, for the
   eye camera stream. To check on the lab's headset.
9. **The head reference with a tilted rest posture:** `head.reference` subtracts Euler angles. A
   quaternion form (the head pose box's, [PLUGINS-SPEC 8.5](PLUGINS-SPEC.md#85-the-basic-sets))
   would be exact for any rest posture.
10. **Gaze in the world:** an output combining the head's orientation and each eye's (a core output,
    since a webcam's head pose would use it too).
11. **Targets in the headset.** OpenIris doesn't draw into the headset. A calibration's targets have
    to be shown by the VR application, following OpenIris's procedure over the remote API, or leading
    it ([ENGINE-SPEC 13, question 3](ENGINE-SPEC.md#13-open-questions); the roadmap's
    *Presenters*). Until then, calibration in the headset needs that application.
12. **Reprocessing a recording.** The head's pose and Varjo's gaze aren't in the frames: a recording
    keeps them in its samples, but reprocessing it gives *not measured* until the recording source
    gives recorded measures back (SPEC 22.1).
