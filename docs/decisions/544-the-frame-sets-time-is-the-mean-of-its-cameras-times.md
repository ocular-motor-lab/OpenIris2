# D544. The frame set's time is the mean of its cameras' times

- **Date:** 2026-11-29
- **Who:** the PI ("neither clock is more right than any other"; the Monitor must plot on the frame set's time, and the engine must define one)
- **Revised by:** [D556](556-the-set-time-is-on-the-computers-clock.md) (the set time on the computer's clock; how a set is made when the cameras aren't triggered together), not built
- **Spec:** [SPEC 9.5](../spec/SPEC.md#95-clocks), [file-formats.md](../file-formats.md), [ENGINE-SPEC 5.10](../spec/ENGINE-SPEC.md#510-history-and-the-rest), [UI-SPEC 6.1](../spec/UI-SPEC.md#61-trace-panels)

**Why.** [D543](543-the-monitor-draws-in-the-cameras-time-never-the-arrivals.md) put the Monitor on the camera's time, but a sample's
`hw_timestamp` was only the *first* camera's frame time (`set->frames[0]`), so with two cameras the other eye was stamped with the wrong time, and
the cameras' clocks have epochs of their own.

**The decision.**

1. **The set time (`time`)** is defined by the engine, where it pairs the cameras' frames by `frame_number` (a source gets no new
   hook): the mean over the set's cameras of each camera's own `hw_timestamp` less its value at the source's first set, in seconds. The
   epochs cancel, so there are no offsets between cameras to know; one camera's set time is its own zeroed time. A mean, not the first
   camera's: no clock is more right than another. `SampleInfo::hw_timestamp` is gone (it is `SampleInfo::time`); a view's
   `hw_timestamp` stays the camera's.
2. **Zero is the source's first set,** never the first set processed after a seek: `file` and `simulated` clocks start at 0 and are used as given
   (`camera_time_zero`), `hardware`, `varjo` and `arkit` clocks at their camera's first frame of the run, and an `arrival` clock (a webcam: no
   physical time) is not zeroed. The sidecar keeps each camera's raw time at zero (`source.cameras[].hw_timestamp_zero`), a replay reads it
   (`CameraInfo::clock_zero`), so a replay and a seek give the recording's set times.
3. **Each camera keeps its raw times** (`hw_timestamp`, `host_time`), per frame in `_frames.tsv` and the frame headers, as before.
4. **A requirement on sources, checked by the engine:** the frames of a set taken within one frame interval of each other. When the spread passes
   the longest camera period the engine says so (a `cameras` entry in the log, at most once a second, with the count and the worst spread) and
   corrects nothing. There is no `time_spread` column. *2026-11-30, the PI:* the cameras' clocks run at rates of their own, so frames taken
   together drift apart on them (7 ppm on two Blackfly S: past a 2 ms period after five minutes, 9 ms after twenty, warned every second). The
   spread is now each camera's lag behind the first camera's clock less where that lag has drifted to (followed over about a second, and not
   by frames out of step; drift up to a period per second is allowed, 1000 ppm at 1 kHz): slow drift is not out of step, a frame a period
   off its partners is.
5. **`_samples.tsv`'s timing columns** are `frame_number` (the frame set's number from the recording's first set: row *k* of each camera's `_frames.tsv`; a
   set the live path skipped leaves a gap), `time` and `latency`. Gone: `hw_timestamp` (it is `time`), `host_time` (arrival: debugging, in
   `_frames.tsv` and the log), `source_position` (in `_frames.tsv`) and `settings_version` (the PI: "why would we need it in every row?"; a settings change
   is an event in the log). The freeze of the 0.2 files has not happened, so this is the time to change them;
   nothing reads the old forms.
6. **Everything on the data's timeline uses the set time:** the Monitor's axis for both eyes (the app's and the web client's), the saccade and blink
   bands (`data.onset_t`, now in the set time, and `duration_s`), the analyses' times, a calibration's. The sidecar's `time_zero` is the time of day at set time 0, so a sample's time of day is
   `time_zero` plus its `time`; `host_time_zero` stays for `host_time`.

**Then the events and the log (the PI, 2026-11-29: "events and the log carry the set number and the set time"; "time should be the only time used to sync up things after a frameset arrives", "hw times are just saved for debugging").**

- **An event's `time` is its moment in the set time** (`Event::time`; `_events.tsv`'s `time`, replacing `happened_time`; the notification's `time`, replacing `happened`):
  a saccade's onset, dated back on the set time; `data.onset_t` is gone (it was the same number). `host_time` (`Event::host_time`, the old `time`) is when the engine
  logged or decided it, on its own clock, for debugging and as the link to the log and to other programs. An event with no moment of its own (a command, the engine's own,
  a mark from another program: `event.add`) takes the newest sample's time when it is made: **one rule, no search** (the Monitor's nearest-arrival link is gone).
- **`frame_number` of an event and `frame` of a log line are the frame set's number**, as the samples' `frame_number` is: the set's sequence less the recording's first set
  (the recorder and the session's log copy subtract it, and write 0 before the first set), so an event finds its sample's row by it; a replay places a recorded event at that
  position.
- **The one conversion to other programs' clocks is a fit, kept in one place** (`ClockFit`, `clock.hpp`; the engine feeds it at each set; the PI, 2026-11-29: "by a fit"): a
  line through the least delayed of the recent sets' arrival against their set time. Arrival only ever lags, so it takes the smallest `arrival - time` in each second of the
  last half minute and fits a line through those by the median of the slopes and the median offset about it (Theil-Sen): the bursts, which only add delay, leave it alone, and a
  few seconds that were all delayed do not move it. It follows a camera clock that drifts against the engine's, where the single number it replaces (the first set's arrival,
  `time_zero_host`) was 180 ms out after an hour at 50 ppm; a test feeds an hour of sets at 100 Hz from a camera clock 50 ppm fast, in bursts, and the fit stays within 2 ms
  (a frame is 10 ms). `status` and each event notification carry it as `clock` = `{"offset", "rate"}`, with `host = time + offset + rate * time` (**the parameters, not the
  conversion done in the engine: the bridge converts samples it reads from shared memory as well as events, so it needs the line, once a second, and a sample has no room for a
  converted time**). The LSL bridge converts events' and samples' `time` by it. The sidecar's `time_zero` (the time of day at set time 0) is the fit's, written once, at the first
  set. Arrival stays a debug time everywhere else.
- **Places that lined things up by arrival or a camera's raw time, and changed:** the events plugin (events were dated `arrival − …`); `sample_time` and its fall back to the
  arrival (gone: `SampleInfo::time` is read, and a set with no time has none: the windows count samples by the nominal period, as they did); the analysis loop's closing of spans;
  the traces' key and trimming (the row's frame set number and set time; the arrival is not kept in the traces) and `traces.recent`'s `since` (a set number; one beyond the newest
  is a run that started again); the remote client's mirror; the calibration record (it stored each sample's arrival: now its time); `calibration.signal`'s time (it was `now()`);
  the Monitor (the app's and the web client's) and the gaze trail; the webcam's face stages (they used the camera's raw time for MediaPipe's video timestamps and the eye squares'
  smoothing: the set's); the BlinkDetector (the view's camera time: the set's).
- **Kept, on purpose:** `latency` (a duration); the sources, which pace and stamp their frames with their own clocks before a set exists; the pairing and the zero in `sync_loop`
  (which make the set's time from the raw ones); `host_time` and the raw `hw_timestamp` in `_frames.tsv`, the frame headers and the image messages; `times.arrival` in the sample
  (debugging); stalls and drops, which are durations on the engine's clock; a recording's `started` and `finished`.
- **The set number is the key of the traces, not the set time:** a time is not monotone across a file's seeks or a run that starts again; the number is.

**`_frames.tsv` has a `set` column** (the PI, 2026-11-29): each camera's row says the frame set it belongs to, the same number as the samples' and events' `frame_number` (and the
log's `frame`), counted from the recording's first set. A set's frames are the rows whose `set` is its number, from every camera: exact even when the recorder drops a set (a gap in
`set`, counted in `summary.frames_lost.not_recorded`). The "row *k* of each camera is set *k*" assumption is gone from the docs, the samples' column text and the code: a replay
(`RecordingSource`) finds a position's set, the other cameras' frames of it, a recorded event's position and a source's own recorded outputs through `set`. Row *i* of a camera is still
frame *i* of its video. The column is the thirteenth of `_frames.tsv` (the text files only grow: it is in `promised.txt`); a recording without it does not open. A test renumbers a
recorded session as a dropped set leaves it and checks the joins and a replay past the gap.

**Not taken.** A single number for the clock against the set time (it drifts); the conversion done in the engine for each event (a sample has none); the first camera's time as the set's; offsets between the cameras' clocks; a `time_spread` column (the PI: not needed); zero at the first set
*processed* (a seek would move it); smoothing a webcam's arrival times (it has no physical time: it is left as it is).
