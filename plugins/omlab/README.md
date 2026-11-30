# omlab: OMLab Mobile's recordings

Plays a recording made by [OMLab Mobile](https://github.com/ocular-motor-lab/OcularMotorLabMobile)
(the lab's iPhone and iPad app: ARKit face tracking at 60 Hz) in place of the cameras, to process
it again with any profile with one camera, such as *Webcam (SaccadeJS)*
([OMLAB-SPEC](../../docs/spec/OMLAB-SPEC.md), [SPEC 16.8](../../docs/spec/SPEC.md#168-files-a-plugin-reads)).

Open the recording's folder (as the app makes it, or unzipped from its export) in the source's
card, *A recording*, or drop it on the window; play, pause and scroll it, or **Reprocess** it into
a new session. From a terminal: `openiris2-process FOLDER --profile "Webcam (SaccadeJS)"`.

**No targets? ARKit teaches the calibration** ([OMLAB-SPEC 5.1](../../docs/spec/OMLAB-SPEC.md#51-arkit-as-the-teacher)):
with the recording open, Calibrate, *Calibrate on the reference tracker* plays the whole file once,
as fast as possible, and fits SaccadeJS's numbers to ARKit's gaze frame by frame (leaving out frames
with the head turned away and fast eye movements); then **Reprocess**. Gaze is labelled `taught`:
as right as ARKit on average. From a terminal, both at once:
`openiris2-process FOLDER --profile "Webcam (SaccadeJS)" --reference`.

- **The frames:** the front camera's video (`camera_<UUID>.mp4`, OMLab Mobile 1.1 or later, Video:
  Camera), upright as the phone was held, in gray as every video. Each frame is on ARKit's clock
  (its presentation time plus the first frame's ARKit time, read from the file's own table of
  times) and takes the number of its data row: reprocessed samples line up with the app's rows and
  messages. A row whose picture the phone dropped has no sample; the app's file keeps it.
- **What the app measured, with each frame** (the source's own outputs, PLUGINS-SPEC 9.1):
  ARKit's gaze for each eye and both together, eye in head, right and up positive
  (`oi/eye/reference`); the target the phone's demos showed (`oi/target`: Saccades' still targets,
  Pursuit's motion, OKN's fixation; degrees from the screen's center, up positive); ARKit's 14 eye
  blend shapes (`omlab/face/blend_shapes`) and look-at point in the head (`omlab/gaze/look_at`, mm).
- **The messages** (the events file: a computer's UDP messages, the demos' trial messages) are
  replayed at their frames and written to a reprocessed session with their times.
- **Not given:** the head's pose (ARKit's camera frame turns with the phone's orientation; to come).
  The profile's calibration is used: OMLab Mobile records none.
- On at first. Needs OpenCV's `videoio` module.

| File | |
|---|---|
| `plugin.cpp` | the registration: the file reader `omlab.cameras`, which is also the ID of the source it opens |
| `omlab.hpp`, `omlab_files.cpp` | reading the folder: the data file, messages and the demos' targets, metadata, and the video's frame times and rotation from its MP4 boxes; matching frames to rows by time |
| `omlab_source.cpp` | the seekable source, and its outputs |
| `outputs/omlab/` | the plugin's own outputs |
| `tests/test_omlab.cpp`, `tests/data` | a recording made for the tests in the app's format ([tests/data/README.md](tests/data/README.md)) |

Checked on two recordings of an iPhone 14 Pro Max (2026-11-11): OpenCV on macOS turns the frames
upright itself (the plugin turns them where a reader doesn't); seeking by frame number lands up to
six frames off in these variable-rate videos, so the plugin seeks by time. Untested with OpenCV's
FFmpeg reader (Windows, Linux).
