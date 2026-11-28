# D522. Clocks: the engine's and the camera's, a wall-clock anchor, and each camera's clock kind

- **Date:** 2026-11-27
- **Who:** the PI
- **Spec:** [SPEC 9.5](../spec/SPEC.md#95-clocks), [file formats](../file-formats.md), [PLUGINS-SPEC 3.9](../spec/PLUGINS-SPEC.md#39-events)

**The decision** (the PI, 2026-11-27, issue #85: "yes, two clocks one from cameras one from host also keep hardware frame numbers… Wall clock to the sidecar, of course!"):

- **`host_time`** is the engine's own clock, in seconds since the program started: not since the recording began, not the time of day. **`hw_timestamp`** is the camera's own clock, in seconds, and what it measures differs by source. Two clocks stay.
- **The sidecar has `host_time_zero`**: the time of day with its UTC offset at `host_time` = 0 (`2026-11-27T14:32:07.250-08:00`), so any sample is placed in time of day. `started` and `finished` are written the same way (they were local time with no zone).
- **Each camera's clock kind is in `source.cameras[].clock`**: `hardware` (a Teledyne camera's counter), `simulated` (the rendered and synthetic eyes, the latency test, a simulated Varjo), `file` (a video file's frame position over its rate), `arrival` (a webcam: no clock of its own), `arkit` (OMLab Mobile), `varjo` (a headset's). A played recording has the recorded camera's, read from its sidecar; a recording without one does not open (no conversion of old files). `source.describe` says it too.
- **The hardware frame numbers stay recorded:** `frame_number` (the camera's own count) and `source_position` (the place in the file that plays), in `_samples.tsv` and per camera in `_frames.tsv`, each described once.
- **An event's moment is on both clocks:** `host_time` and `happened_time` on the engine's, `data.onset_t` on the camera's. The events' definitions (the notes of `emits`) say so.

**Not taken.** `host_time` starting at the recording (it would differ from the log, from `remote.hello.now` and from the LSL mapping). One clock only.
