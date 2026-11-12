# OpenIris 2: OMLab Mobile recordings

**Status:** draft, 2026-11-11. Nothing built. The questions are in [section 7](#7-questions), to be
asked one at a time.

**What for (the PI, 2026-11-11):** "import omlabmobile videos and data for postprocessing with
webcam saccadejs", and try monocular tracking by processing each recording three times: with the
original strip of both eyes, with the left eye mirrored into the right eye's place, and with the
right eye mirrored into the left eye's place. The monocular tracking is meant for the **cover
test**.

**Related:** files in place of the cameras and reprocessing ([SPEC 16](SPEC.md#16-offline-processing));
files a plugin reads and reprocessing from the playback bar are drafted there in
[16.8](SPEC.md#168-files-a-plugin-reads-draft) and [16.9](SPEC.md#169-reprocessing-what-plays-from-the-playback-bar-draft).
A source's own outputs: [PLUGINS-SPEC 9.1](PLUGINS-SPEC.md#91-a-sources-own-outputs).
SaccadeJS: [the plugin](../../plugins/saccadejs/README.md), [PLUGINS-SPEC 16](PLUGINS-SPEC.md#16-learned-models).

## 1. What OMLab Mobile records

Read from the app's code (`~/Developer/OcularMotorLabMobile`, commit `3feef53`, version 1.1
build 4) and its `docs/DATA_FORMAT.md`. No recording was at hand to check against.

- **The app:** ARKit face tracking on an iPhone's or iPad's front (TrueDepth) camera, about 60 Hz.
  Usually a computer drives it over UDP (start, stop, free-text messages) and shows the stimuli
  itself; with *Local Demos* on, the phone shows its own Saccades, Pursuit and OKN tasks.
- **One recording is a folder** `<participant>_<session>[_<task>]_<yyyy-MM-dd_HHmmss>` with:
  - `<folder>.txt`: one row per ARKit frame, 91 columns, comma and space separated (below);
  - `<folder>_events.txt`: `Time, Message`, the messages as they arrived (split at the first comma
    only: messages contain commas);
  - `<folder>_info.json`: device, app version, `cameraResolution`, `cameraFramesPerSecond`,
    `videoMode` (`camera`, `screen` or `none`), `firstFrameTimestamp`, `dataRowCount`, `complete`
    and the file names (which can be stale after a rename in the app: find the files by their
    endings, as the app does);
  - `camera_<UUID>.mp4` in camera mode (the default since 1.1): the video.
  - The app exports recordings as a zip (folders inside), or serves them over HTTP (port 8080).
- **The video:** H.264, the **whole front-camera image** (no crop), as ARKit delivers it (about
  1440 × 1080). The pixels stay in the sensor's landscape orientation; the track carries a
  rotation (portrait: 90°), which OpenCV ignores. Not mirrored (only the phone's preview is). No
  depth. **Variable frame rate:** each frame's presentation time is its ARKit time minus the first
  frame's, in nanoseconds; the phone drops a video frame when the encoder falls behind but still
  writes its data row, so there are as many frames as rows or fewer. Screen mode (a screen recording
  with overlays, not on the data's clock) and builds before 1.1 have no usable camera video.
- **Each data row** (one ARKit frame, `Time` in seconds of ARKit's clock, the phone's uptime):
  - each eye's angles **in the head**, in degrees (`LeftEyeX/Y/Z`, `RightEyeX/Y/Z`, from ARKit's eye
    transforms relative to the face), so ARKit's own estimate of each eye, every frame;
  - the head's pose in a gravity-aligned world (`HeadX/Y/Z` and the 4 × 4 `Head00…33`), and the
    camera's (`Camera00…33`);
  - 14 of ARKit's eye blend shapes (`eyeBlinkLeft`, `eyeLookInLeft`…, 0 to 1);
  - `lookAtPoint0/1/2`, in the face's frame, meters.
- **Targets:** only the phone's own demos record them, as messages stamped on the same clock:
  `screen,…,distancecm,<d>,…,pxperdeg,<v>` once (the viewing distance measured by ARKit, or
  40 cm), then one `trial,<n>,duration,<s>,xdeg,<x>,ydeg,<y>,…` per target (degrees from the
  screen's center, y down) and `trial end`. Pursuit's messages give its motion's formula. The
  Saccades table is a **cross: the center, ±5° and ±10° horizontally and vertically, 3 s each,
  back to the center between them, 57 trials**: both eyes looking at known targets, a grid in all
  but name. Recordings driven from a computer have its messages, in whatever form its program
  wrote them.
- **Not recorded:** a calibration, the camera's intrinsics, depth, the screen outside the demos,
  ARKit's face mesh, any gaze on the screen.

## 2. Opening one

- **An OMLab Mobile folder plays in place of the cameras**, like an OpenIris recording: play,
  pause, scroll, step, and **Reprocess** into a new session ([SPEC 16](SPEC.md#16-offline-processing)).
  Opened from the source's card or dropped on the window.
- **The recording describes the source, a profile the processing** (as SPEC 16.2): one camera, which
  sees the face; the profile in use processes it: *Webcam (SaccadeJS)* or *Webcam (MediaPipe)*, or
  any profile with one camera.
- **Made by a plugin, `omlab`**, through the engine's new door for files a plugin reads
  ([SPEC 16.8](SPEC.md#168-files-a-plugin-reads-draft)). It recognizes the folder by its files.
- **Without a camera video** (`videoMode` `screen` or `none`, or a build before 1.1) it's refused,
  saying why: "this recording has no camera video (OMLab Mobile's Settings, Video: Camera)".

## 3. Frames and their times

- **The frames:** the video's, turned upright as its track says (OpenCV ignores the rotation), in
  gray as every other video (OpenCV's x86 BT.601 arithmetic, [PLUGINS-SPEC 16.5](PLUGINS-SPEC.md#165-preparing-the-input-exactly)).
- **Times on ARKit's clock:** each frame's time is its presentation time plus the first frame's
  ARKit time, read exactly from the file's own table of frame times (nanoseconds), not from
  OpenCV's estimate. The camera timestamp of each sample is that time, so OpenIris's samples line up
  with the app's rows and messages.
- **Frame numbers are the data file's rows:** each frame takes the number of the row with its time.
  A row whose picture the phone dropped has no frame, so no sample in OpenIris (question 4); the
  app's own file keeps it.
- **Pausing and scrolling:** H.264 is slow to seek (back to a key frame, then decode forward), so
  the paused frame is decoded once and kept, and a jump costs up to a second at worst.

## 4. The app's data with each frame

Given by the source, with the frame ([PLUGINS-SPEC 9.1](PLUGINS-SPEC.md#91-a-sources-own-outputs)),
from the frame's row, so they're in the reprocessed session's samples next to OpenIris's own:

| Output | Fields | From |
|---|---|---|
| `omlab/eyes` | left h, v; right h, v (degrees, eye in head; h right, v up) | `LeftEyeX/Y`, `RightEyeX/Y` |
| `oi/head/orientation`, `oi/head/position` | the head's pose | `Head00…33` (ARKit's gravity-aligned world) |
| `omlab/blend_shapes` | the 14 eye blend shapes (0 to 1) | `eyeBlinkLeft`… |
| `omlab/look_at` | ARKit's look-at point (meters, face frame) | `lookAtPoint0/1/2` |
| `oi/target` (new, the core's) | where the target the subject should look at is: h, v (degrees from straight ahead, h right, v up), or none | the demos' `trial` messages (the position, or Pursuit's formula at that time); none between trials |

- **The messages** are replayed at their frames as a recording's are (SPEC 16.2): shown as it plays,
  and written to a new session with their times. So a computer's messages come through even where
  OpenIris can't read targets out of them (question 5).
- **The screen:** the demos' `screen` message gives the viewing distance; it's this file's, for the
  calibration's targets in degrees.
- `oi/target` is new and the core's, since a calibration reads it (section 5) and plugin libraries
  can't define `oi/` outputs: the target a subject is asked to look at, written by whatever knows
  it (this source; later the core's own procedures and the presenters).

## 5. Calibrating on the recording's targets

- **SaccadeJS needs a grid:** its regression has no default, so *Calibrate, 1 target* is greyed for
  it ([PLUGINS-SPEC 8.8](PLUGINS-SPEC.md#88-one-target-and-a-model-from-the-start), decision 3), and
  OMLab Mobile has no calibration. But the **Saccades demo is one**: both eyes on a cross of known
  targets, 3 s each, each one twice.
- **Draft:** on a file that gives `oi/target`, *Calibrate, N targets* runs while the file plays
  ([SPEC 16.9](SPEC.md#169-reprocessing-what-plays-from-the-playback-bar-draft)): no target is shown;
  it collects at each target the file had, from when it appeared plus the settle time, and fits when
  the targets end (or when stopped). The error on left-out targets as now (it's the number the
  experiment needs, section 6).
- Then **Reprocess** with that calibration, from the playback bar (SPEC 16.9).

## 6. One eye at a time, for the cover test: an experiment

### 6.1 Would it work?

**Maybe, and the cover test is a better case for it than monocular tracking in general.** It's
cheap to try, and it should be tried as an experiment, not promised.

- **What SaccadeJS does:** one picture, a 144 × 36 strip spanning both eyes, cut where the face
  mesh says the eyes are; the network turns it into 128 numbers; a ridge regression, fitted on this
  subject while they look at targets, maps the numbers to the screen. The network was almost
  certainly trained only on both eyes looking at the same point.
- **The left eye mirrored into the right eye's place** gives a symmetric face that looks normal. Up
  and down, the copy moves with the eye: as in training. **Left and right, the copy turns the
  opposite way:** the strip shows the eyes converging and diverging by as much as the gaze moves,
  something the network never saw. Two outcomes are possible:
  - some of its 128 numbers still follow each half of the strip, and the regression finds them:
    horizontal works too;
  - or what it learned adds the two eyes up, and opposite movements cancel: horizontal is weak or
    lost, vertical still works.
- **A copy without mirroring** keeps both eyes turning the same way, but the eye is the wrong shape
  for its side (its nasal corner on the temple's side, the nose bridge at the edge): out of
  training in another way. Free to run alongside (question 6).
- **What's in its favour:** whatever a mirrored strip's regression learns can only come from that
  eye: the other eye isn't in the picture. Fitted on targets both eyes looked at, it's monocular by
  construction, if it fits at all.
- **Why the cover test suits it:** while one eye is covered, the normal strip shows an occluder or
  a hand over one eye, which the network never saw, so the both-eyes strip likely fails then. The
  visible eye mirrored puts two eyes back in the picture. So during a cover, the visible eye's
  mirrored strip may be the only one of the three that gives sensible numbers.
- **What a camera can't do:** a visible-light camera can't see the eye behind the cover. What can
  be measured is what the clinical test reads: **each eye's refixation when it's uncovered** (the
  alternate cover test), and whether the uncovered eye moves when the other is covered (a tropia).
  Those movements are mostly horizontal (eso, exo), the direction the mirror puts at risk: the
  experiment must look at horizontal on its own.
- **Which eye is covered:** possibly from each strip's own rating (the network's usability, low in a
  blink), which may drop when its eye is covered; otherwise from the messages. To check.

### 6.2 The strips

A setting of `eyes.saccadejs`, `pipeline.eyes.saccadejs.strip`, applied before the strip is resized
and equalized as trained:

| Value | The strip |
|---|---|
| Both eyes (default) | as trained: unchanged |
| Left eye, mirrored | the subject's left eye, and its mirror image in the right eye's place |
| Right eye, mirrored | the subject's right eye, and its mirror image in the left eye's place |
| Left eye, copied | the left eye, and the same picture, not mirrored, in the right eye's place (question 6) |
| Right eye, copied | the same for the right eye (question 6) |

- **Split at the middle of the face,** halfway between the inner eye corners (mesh points 133 and
  362), not at the box's middle: with the head turned, the nearer eye is wider (question 7).
- **The kept half** runs from its padded outer edge to the split; the strip becomes that half and
  its mirror image (twice its width), so both "eyes" are the same size.
- **Which eye is which:** the subject's, as the face mesh numbers them; in OMLab Mobile's video,
  which isn't mirrored, the subject's left eye is on the image's right.
- The views and the strip shown in Adjust are the strip as the network saw it.

### 6.3 Running it

**Three reprocessings** (or five, with the copies), each with its strip and its own calibration
on the Saccades demo (section 5): each new session has its gaze on the screen, its error on
left-out targets, and ARKit's own eye angles beside it (section 4). The MediaPipe face mesh runs
each time: slower, but offline. **Later, if it works:** one pass giving each eye's gaze in the
standard per-eye columns (question 8).

### 6.4 Testing it

1. **Each strip on left-out targets** of the Saccades demo, against both eyes', horizontal and
   vertical apart: does each strip follow its eye at all?
2. **A known movement of one eye:** a base-out prism (10Δ, about 5.7°) put before one eye while the
   subject fixates the center: the eye behind it turns in by about that much and the other stays.
   Each eye's strip should show it, and only its own.
3. **The cover test on a subject with a measured phoria** (a prism cover test): the refixation each
   eye's strip finds on uncovering, against the prisms.
4. **ARKit's own eye angles** (`omlab/eyes`), every frame: how they compare, and whether ARKit's two
   eyes really move independently.
5. **Each strip's rating while its eye is covered:** whether it tells which eye is covered.

## 7. Questions

1. **The recordings to work with:** on-device Saccades demo, with camera video (build 1.1 or later)?
   Where are some? Nothing can be tested without one, and the experiment needs the demo's targets.
2. **Folder, or the app's export zip too** (opened without unpacking it first)?
3. **The app's data with each frame:** all of section 4, or only the eye angles and the target?
4. **Rows whose picture the phone dropped:** no sample in OpenIris (draft: the app's file keeps
   them), or a sample with the app's data and no picture?
5. **Targets from a computer's messages** (the lab's MATLAB `IPAD` experiments): read their format
   too, now or later? Which program writes them?
6. **The copies without mirroring:** run them as two more strips, or only the mirrored ones?
7. **Where to split:** halfway between the inner corners (draft), or the strip's middle?
8. **If it works:** one pass giving each eye's gaze (left and right columns, conjugate, vergence),
   instead of three sessions?
