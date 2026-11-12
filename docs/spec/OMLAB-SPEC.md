# OpenIris 2: OMLab Mobile recordings

**Status:** draft, 2026-11-11; the PI agreed to the design the same day ("The rest is good").
Nothing built. The questions left are in [section 6](#6-questions), to be asked one at a time.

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
  the targets end (or when stopped). The error on left-out targets as now.
- Then **Reprocess** with that calibration, from the playback bar (SPEC 16.9).

## 6. Questions

1. **The recordings to work with:** on-device Saccades demo, with camera video (build 1.1 or later)?
   Where are some? Nothing can be tested without one, and SaccadeJS's calibration needs the demo's
   targets (section 5).
2. **Folder, or the app's export zip too** (opened without unpacking it first)?
3. **The app's data with each frame:** all of section 4, or only the eye angles and the target?
4. **Rows whose picture the phone dropped:** no sample in OpenIris (draft: the app's file keeps
   them), or a sample with the app's data and no picture?
5. **Targets from a computer's messages** (the lab's MATLAB `IPAD` experiments): read their format
   too, now or later? Which program writes them?
