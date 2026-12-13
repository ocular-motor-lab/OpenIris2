# D607: the Play dialog says what a file holds before it plays

- **Date:** 2026-12-04
- **Who:** the PI (the dialog was "bare: two radio buttons, a path field, one checkbox"; wanted thumbnails of the videos and what the selection contains: data or only videos, calibrated, which profile, and the rest)
- **Spec:** [UI-SPEC 4](../spec/UI-SPEC.md#4-setup), [SPEC 16](../spec/SPEC.md#16-offline-processing)

**What happened.** The PI plays a file to adjust settings and then reprocesses it. Choosing one meant typing or browsing a path and finding out by playing whether it was the right file, whether it had data or was videos only, and whether *With its own steps and settings* would do anything.

**Decided.**
- **One engine command, `playback.inspect`, says what a file holds, and the window reads nothing itself.** `{path}` or `{files}`, as `playback.open` and `playback.videos` take them; it opens nothing and changes nothing, any state, local only. For a recording: its kind and title, its name, profile, start and end, the software that wrote it, its cameras (name, what each sees, size, rate), its frames, whether it was calibrated and the models, how many steps it recorded, what files it has (samples, events, frames, log, calibration record), its marks, and a thumbnail per camera (the middle frame, at most 192 px across, 8-bit gray). For videos: each one's camera, frames, duration, size on disk and thumbnail. It reads the recording with `read_recorded_session` and the cameras with the same sources that play it (`make_recording_source`, a file reader's `open`, `make_video_source`), so a file that can't be read says the same words as when it is opened.
- **A file that can't play says why, in the answer (`problem`), and Play is off.** The reasons are the ones `playback.open` throws (a version this build doesn't know, no video, a calibration record that doesn't match its hash, not a recording OpenIris can play).
- **The checkbox follows the file:** a recording with no steps of its own (another program's, read by a plugin) turns *With its own steps and settings* off and unavailable, instead of the engine refusing after Play.
- **It is a dialog with a title bar ("Play a file" / "Process a file") and a close button, centered across the window, not a popup under the buttons** (the PI: it opened in a odd place and had to be scrolled, and a modal without a top bar is confusing). Esc closes it; Enter and Space do nothing behind it.
- **The window asks in the background when the path has stopped changing for 0.3 s**, one request at a time, and shows "Reading…" until it is back; the answer is the one for the path shown.

**Not decided here.** Thumbnails of a plugin's file come from its source's first read; a source that is slow to seek makes the answer slow. A recording's duration is its frames over camera 0's rate (a gapped recording is longer on the clock).
