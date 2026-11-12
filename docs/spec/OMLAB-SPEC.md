# OpenIris 2: OMLab Mobile recordings

**Status:** draft, 2026-11-11; the PI agreed to the design the same day ("The rest is good"), and
to calibrating with ARKit as the teacher ([5.1](#51-arkit-as-the-teacher)).
**The import (sections 2 to 4) built the same day,** with the drafts' answers to questions 2 to 4
for now (the PI: "Use the more recent one", taken as the go-ahead); **ARKit as the teacher (5.1)
built the same evening** ("Yes, build the teacher"), with the drafts' answers to questions 6 to 8:
"As built" at the end of section 5. Not built: calibrating on the demos' targets (5.2). The questions left are in [section 6](#6-questions), to
be asked one at a time.

**What for (the PI, 2026-11-11):** "import omlabmobile videos and data for postprocessing with
webcam saccadejs".

**Dropped the same day:** tracking one eye at a time, for the cover test, by mirroring one eye into
the other's place in SaccadeJS's strip. The mirror image turns the opposite way, so the eye moving
left or right looks like the eyes converging and diverging, which the network never saw (the PI:
"Left and right is a problem. Forget about it!"). ARKit's own angles for each eye come with every
frame ([section 4](#4-the-apps-data-with-each-frame)).

**Related:** files in place of the cameras and reprocessing ([SPEC 16](SPEC.md#16-offline-processing));
files a plugin reads and reprocessing from the playback bar are drafted there in
[16.8](SPEC.md#168-files-a-plugin-reads-draft) and [16.9](SPEC.md#169-reprocessing-what-plays-from-the-playback-bar-draft).
A source's own outputs: [PLUGINS-SPEC 9.1](PLUGINS-SPEC.md#91-a-sources-own-outputs).
SaccadeJS: [the plugin](../../plugins/saccadejs/README.md), [PLUGINS-SPEC 16](PLUGINS-SPEC.md#16-learned-models).

## 1. What OMLab Mobile records

Read from the app's code (`~/Developer/OcularMotorLabMobile`, commit `3feef53`, version 1.1
build 4) and its `docs/DATA_FORMAT.md`; checked on one recording of 2026-11-11 (iPhone 14 Pro Max,
`iPhone15,3`, iOS 27.0.1, app 1.1 build 3, 10 s): 1440 × 1080 turned 90° by its track, 613 frames
for 613 rows, frames 16.7 ms apart (18.3 at most). A second, made with the Saccades demo (12 s, stopped after
four targets): the video stops 2.8 s before the data, as the fourth target appears (110 rows
without a picture, after a 0.74 s pause in ARKit's rows); matched by time, each of the 538 frames
falls on its row to within 0.83 ms, no row twice.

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
  frame's (the app gives nanoseconds; the file keeps 1/600 s, its time scale); the phone drops a video frame when the encoder falls behind but still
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
  ARKit time, read from the file's own table of frame times (to 1/600 s: enough to find each
  frame's row, the rows being 16.7 ms apart), not from OpenCV's estimate. The frames are stored
  out of order (B-frames): the times are sorted, as the decoder delivers them. The camera timestamp of each sample is that time, so OpenIris's samples line up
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
| `oi/gaze/reference` (new, the core's) | ARKit's gaze: left h, v; right h, v; both together h, v (their mean) (degrees, eye in head; h right, v up) | `LeftEyeX/Y`, `RightEyeX/Y` |
| `oi/head/orientation`, `oi/head/position` | the head's pose | `Head00…33` (ARKit's gravity-aligned world); **not built yet** (as built, below) |
| `omlab/blend_shapes` | the 14 eye blend shapes (0 to 1) | `eyeBlinkLeft`… |
| `omlab/look_at` | ARKit's look-at point (meters, face frame) | `lookAtPoint0/1/2` |
| `oi/target` (new, the core's) | where the target the subject should look at is: h, v (degrees from straight ahead, h right, v up), or none | the demos' `trial` messages (the position, or Pursuit's formula at that time); none between trials |

- **The messages** are replayed at their frames as a recording's are (SPEC 16.2): shown as it plays,
  and written to a new session with their times. So a computer's messages come through even where
  OpenIris can't read targets out of them (question 5).
- **The screen:** the demos' `screen` message gives the viewing distance; it's this file's, for the
  calibration's targets in degrees.
- `oi/target` and `oi/gaze/reference` are new and the core's, since a calibration reads them
  (section 5) and plugin libraries can't define `oi/` outputs. `oi/target`: the target a subject is
  asked to look at, written by whatever knows it (this source; later the core's own procedures and
  the presenters). `oi/gaze/reference`: another tracker's gaze, for comparison and to teach a
  calibration (5.1).

## 5. Calibrating

SaccadeJS's numbers become gaze only once they're fitted for each person, and OMLab Mobile records
no calibration: its regression has no default, so *Calibrate, 1 target* is greyed for it
([PLUGINS-SPEC 8.8](PLUGINS-SPEC.md#88-one-target-and-a-model-from-the-start), decision 3). The PI
wants it for recordings without one, so ARKit teaches it (5.1); the demo's targets serve where there
are some (5.2).

### 5.1 ARKit as the teacher

**Agreed with the PI, 2026-11-11** ("now you are talking!!!", "I think that should work").

- **SaccadeJS's numbers are fitted to ARKit's own eye angles,** frame by frame, over the recording:
  no targets. The same ridge regression as `gaze.embedding`'s (SaccadeJS's), with ARKit's angles of
  both eyes together (the mean of the two eyes, eye in head) in place of the targets' positions:
  every frame one example, weighted by the network's rating.
- **What it gives:** gaze in degrees, eye in head
  ([PLUGINS-SPEC 8.11](PLUGINS-SPEC.md#811-frames-and-references)).
  - **The scale comes from ARKit:** it's as right as ARKit is on average. ARKit's gain errors carry
    over; one target on a paused frame fixes the offset
    ([SPEC 16.9](SPEC.md#169-reprocessing-what-plays-from-the-playback-bar-draft)), not the gain.
  - **The timing comes from SaccadeJS:** it reads each frame on its own, where ARKit seems to smooth
    its eye angles. So its saccades may be sharper than ARKit's (onsets, peak speeds), on ARKit's
    scale. To be checked (5.3).
- **Frames left out of the fit:** ARKit not tracking (its angles missing), blinks (the network's
  low rating weighs them down), and, in the draft, the eyes moving: only frames where ARKit's angles
  are still (fixations), so ARKit's smoothing during saccades doesn't blur the fit (question 6).
  **And the head turned away** (the PI, the same evening: "exclude portions where the head is
  looking away from the screen"): frames with the head turned more than 20° from facing the camera,
  from the face stage's head pose.
- **The teacher is an output:** `oi/gaze/reference` (new, the core's), another tracker's gaze given
  with the frames: here ARKit's, from the OMLab source (section 4). Later, Varjo's own gaze or a
  reference tracker could teach the same way.
- **The procedure:** *Calibrate on the reference tracker*, a third procedure of `gaze.embedding`,
  offered when something gives `oi/gaze/reference`. It runs through the whole file (question 7)
  from start to end as fast as possible, writing nothing, fits, and leaves the file where it was,
  with the model in effect. Then **Reprocess** (SPEC 16.9).
- **Its check:** how well it agrees with ARKit on stretches it wasn't fitted on (each fifth of the
  recording left out in turn). An agreement, not an accuracy: the model and the Calibrate tab say
  so.
- **The label:** the gaze's `basis` ([PLUGINS-SPEC 8.8](PLUGINS-SPEC.md#88-one-target-and-a-model-from-the-start))
  says `taught` (fitted to another tracker, not to targets), and `taught, outside` beyond the range
  ARKit's angles covered (question 8).

### 5.2 The demo's targets, where there are some

- The **Saccades demo is a grid** in all but name: both eyes on a cross of known targets, 3 s each,
  each one twice.
- On a file that gives `oi/target`, *Calibrate, N targets* runs while the file plays
  ([SPEC 16.9](SPEC.md#169-reprocessing-what-plays-from-the-playback-bar-draft)): no target is shown;
  it collects at each target the file had, from when it appeared plus the settle time, and fits when
  the targets end (or when stopped). The error on left-out targets as now.
- Then **Reprocess** with that calibration, from the playback bar (SPEC 16.9).

### 5.3 Checking the teacher

On a recording with the Saccades demo, three gazes against the demo's targets:

1. ARKit's own angles;
2. SaccadeJS fitted on the targets (5.2);
3. SaccadeJS taught by ARKit (5.1).

Measured: the error at the targets (offset and gain), horizontal and vertical apart; and the
saccades: their onsets after the target moves, and their peak speeds against their amplitudes. It
tells how much the teacher loses against real targets, whether its saccades are sharper than
ARKit's, and how accurate ARKit is on a phone.

**Targets that fit the screen.** The demo places its targets in degrees at the measured distance and
draws them even when they fall off the screen. At 43 cm, an iPhone 14 Pro Max's screen (7.1 ×
15.4 cm) spans ±4.7° across and ±10.3° along: held upright, the demo's ±5° and ±10° targets to the
sides are off the screen (the second recording above: ARKit's eyes didn't move for them). The
check needs targets the subject can see: the phone on a stand, the targets within the screen (or an
iPad).

### As built (2026-11-11): the import

- **The `omlab` plugin** (`plugins/omlab`, on at first, needs OpenCV's videoio): the file reader
  `omlab` ([SPEC 16.8](SPEC.md#168-files-a-plugin-reads-draft)). It recognizes a folder by its data
  file's header (`Time, RightEyeX…`); `playback.open {path}` and `processing.run {path}` open it;
  the app's *A recording* field and a dropped folder take it.
- **Frames:** OpenCV reads the video; the frame times and the rotation come from the MP4's own
  boxes (stts, ctts, tkhd), each frame's row by time within 2 ms, the first frame's ARKit time from
  `firstFrameTimestamp` unless another early row fits the frames better (the phone dropped the
  first picture: ARKit's own gaps tell). OpenCV on macOS turns the frames upright itself and is
  left to; a reader that doesn't is turned by the plugin. Seeking is by the frame's time, just past
  it (OpenCV on macOS takes whole milliseconds, rounded down); reading on checks each frame's time.
- **Outputs:** `oi/gaze/reference` (ARKit's gaze; checked on a real recording: ARKit's left-eye
  angle follows its look-out minus look-in blend shapes with r = -1.00, and up minus down with
  r = +1.00, so the signs are right, and ARKit's angles are computed from its blend shapes),
  `oi/target`, `omlab/blend_shapes`, `omlab/look_at`. **Not the head's pose yet:** ARKit's camera
  frame turns with the phone's orientation, which the recording doesn't say (the video's rotation
  does); to come.
- **Checked** on the PI's recording `file_2026-11-11_192709` (10 s, iPhone 14 Pro Max) with *Webcam
  (SaccadeJS)*: all 613 frames reprocessed in 17 s, the face mesh and SaccadeJS's numbers good on
  every frame, ARKit's gaze on every frame (−25° to +29° across, −13° to +14° up and down), gaze
  not measured (no calibration yet, as expected); and in the app, played in place of the cameras.

### As built (2026-11-11): the teacher

- **The procedure** `reference`, *Calibrate on the reference tracker*, of the regressions whose
  setup says `teachable` (`gaze.embedding` only, for now). `calibration.list` gives it `reference`
  (`oi/gaze/reference`), no targets, and `ready` only on a file that gives that output.
  `calibration.start` runs it **tracking or not**: the tracker stops, plays the file open from its
  first frame to its last as fast as possible (as reprocessing, `recorded_timing`), records
  nothing, collects every frame (every n-th past 12,000), fits on the last frame (or when the file
  ends), saves the calibration's file and keeps the model; then the file plays again, idle. The
  status says `teaching` (the app's playback bar: "Calibrating on the reference tracker: 208 of 613
  frames"; at the end a notice with the result and "Reprocess to apply it to every frame").
- **The fit:** SaccadeJS's (no intercept, λ 3, weighted by the network's rating), every kept frame a
  row whose target is the reference's gaze (both eyes; each eye's for a per-eye regression). Left
  out: no reference; the head turned more than `calibration.gaze.embedding.reference_head` (20°)
  from facing the camera, from `oi/head/orientation` (the angle its forward axis is turned); the
  reference's gaze faster than `reference_speed` (30°/s) to either neighbouring frame. **The
  left-out error is frame by frame** (a new option of the regression, `loo_by_row`: the RMS over
  every left-out frame of |prediction − its own target|), each fifth of the file left out in turn.
- **The model** has `taught` (by, what was left out and how many frames, the settings, "agreement
  with the reference tracker, not accuracy") and `range_deg` (the reference's own range); the gaze's
  `basis` is `taught`, or `taught, outside` beyond that range (two new values of the label, before
  `average`).
- **From a terminal:** `openiris2-process FOLDER --profile "Webcam (SaccadeJS)" --reference` teaches,
  then reprocesses with it.
- **Checked on the PI's recording** `file_2026-11-11_192709`: 2.64° from ARKit on left-out
  stretches; 325 of 613 frames used (42 with the head turned more than 20°, 246 with ARKit's gaze
  faster than 30°/s: the PI moved the eyes a lot); 35 s for the teaching and the reprocessing
  together. Reprocessed, every frame has gaze, `taught`; against ARKit (mostly frames it was fitted
  on) r = 0.98 horizontally (RMS 3.3°) and 0.99 vertically (1.1°). **SaccadeJS isn't sharper here:**
  frame to frame it moves 32°/s at the median (noise) against ARKit's 13°/s, and its fastest
  movements are no faster than ARKit's. A recording with the Saccades demo's targets (5.3) would say
  which is closer to the truth. And in the app: the run's progress on the playback bar.
- **A second recording,** `file_2026-11-11_213409` (12.5 s, the same evening): 2.44° from ARKit on
  left-out stretches, 460 of 747 frames (9 with the head turned, 278 moving); r = 0.98 both ways;
  jitter while still 0.25° (SaccadeJS) against 0.06° (ARKit); **no lag** between them (their speeds
  match best unshifted, in both recordings). The PI: "not much improvement ... if any", and
  vertically prefers SaccadeJS. At blinks ARKit's vertical angle is dragged down by the lids (−10°
  to −17° at 5.9 s; SaccadeJS less), and SaccadeJS's own rating falls to 0.1.
- **Open (the PI: "not now"):** the network's rating doesn't reach the gaze's quality
  (`GazeRegression::apply` writes the fallback ratio only), so frames in a blink are good gaze;
  carrying it through would flag them.

## 6. Questions

1. *Answered (2026-11-11):* the PI's recording `file_2026-11-11_192709` (10 s, no targets), fetched
   from the phone over its own HTTP server into `~/Downloads/OMLabMobile` (not in the repository).
   The Saccades recording made with it isn't to be used ("don't use that one").
2. **Folder, or the app's export zip too** (opened without unpacking it first)?
3. **The app's data with each frame:** all of section 4, or only ARKit's gaze and the target?
4. **Rows whose picture the phone dropped:** no sample in OpenIris (draft: the app's file keeps
   them), or a sample with the app's data and no picture?
5. **Targets from a computer's messages** (the lab's MATLAB `IPAD` experiments): read their format
   too, now or later? Which program writes them?
6. **The teacher's frames:** only those where ARKit's angles are still (fixations, draft), or every
   frame ARKit tracks? *Built with the draft's answer* (30°/s, a setting; 0: every frame).
7. **The teacher's stretch:** the whole file (draft), or a stretch chosen on the playback bar? *Built
   with the draft's answer.*
8. **The label:** `taught` for gaze fitted to another tracker (draft), or another word? *Built with
   the draft's answer.*
