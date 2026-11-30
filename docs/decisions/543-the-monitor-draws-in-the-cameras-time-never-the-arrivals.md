# D543. The Monitor draws in the camera's time, never the arrival's

- **Date:** 2026-11-29
- **Who:** the PI ("the monitor should not use that time!!!"; "that time is really only for debug purposes, the camera time is the real physical time")
- **Spec:** [ENGINE-SPEC 5.10](../spec/ENGINE-SPEC.md#510-history-and-the-rest), [UI-SPEC 6.1](../spec/UI-SPEC.md#61-trace-panels), [SPEC 9.5](../spec/SPEC.md#95-clocks)

**What was seen.** With "Basic synthetic eyes, 1000 Hz" the Monitor's line for a smooth movement is a staircase, a step every few
milliseconds, most of all with the computer busy (seen in the app, 2 s window, ten busy processes). It was neither the generator nor the
fit: the engine's samples follow the generator's truth to 0.02 px. The Monitor drew each live row at the time the row *arrived* at the
engine (`Traces::t`), and with the computer busy the frames arrive in bursts (measured headless: gaps between arrivals median 0.7 ms,
90th percentile 4.5 ms, longest 17 ms, with frames dropped), so a burst is drawn as a near-vertical rise and the wait after it as a
shallow stretch. The ratio of the 90th to the 10th percentile of the slopes between neighbours was 21 by arrival time and 5 by frame time.

**Extended by [D544](544-the-frame-sets-time-is-the-mean-of-its-cameras-times.md):** the time is the frame set's (the mean of its cameras' own times), not the first camera's; where this says the camera's time for the one stamped on a sample, read the set's.

**The decision.** The camera's time (`hw_timestamp`, [D522](522-clocks-two-a-wall-clock-anchor-and-each-cameras-kind.md)) is the real time of a
measurement; the arrival is for debugging (latency, drops). So the Monitor's axis is the camera's time, and only it:

- **The plot is in camera time, with no offset to the engine's clock.** Each trace row keeps its frame's time (`Traces::frame_t`, the sample's
  `hw_timestamp`, the first camera's); 0 on the axis is the newest row's, and the window the seconds of camera time before it
  (`trace_last(seconds)`, `traces.recent {seconds}`). A camera that stops freezes the plot, as a pause does a file's.
- **The arrival never stands in for a camera time.** A row whose camera gave no time (NaN) is not drawn; a clock that doesn't advance puts
  every row at one time, which shows that the source is wrong. A webcam's camera time is its arrival
  ([SPEC 9.5](../spec/SPEC.md#95-clocks)), so it is drawn at it.
- **Events go on the same axis, by their frame time where they have one:** a saccade or blink from its start's `data.onset_t` (the camera's clock) for
  the `data.duration_s` its end gives, one still going to the newest row. An event dated only on the engine's clock (a stimulus program's mark)
  has no frame time: it goes at the row that arrived nearest to it (within 0.25 s), which takes that row's frame time. This is the one use of
  arrival left in the Monitor: a link between a record on the engine's clock and the rows, not an axis. The files' Monitor already did it.
- **The arrival stays in the traces** (`Traces::t`, `t` in `traces.recent`) as debug information, as the key of a client that mirrors them
  (`traces.recent {since}`: the rows after the last it has; the remote client polls so), and as that link; the history is still trimmed by it.
- **The web client's Monitor and the Calibrate tab's gaze trail** ask `traces.recent {seconds}` and draw by `frame_t` the same way.
- **A file playing is as it was in the app** (it draws by `file_t`, [D397](397-the-monitor-follows-a-file-playing.md)): a file's time is
  its camera's, so `frame_t` and `file_t` are the same number there.

**Not taken.** Mapping the camera's time onto the engine's clock with an offset estimated from the arrivals (the smallest `arrival − camera
time` of the last seconds: built first, and tested, and dropped): it works, but it still plots a clock the arrivals decide, needs state that
starts over with every source, and says that the engine's clock is the one to draw in; the PI's rule is that the camera's is. Placing by
arrival and smoothing (it blurs, and cannot tell a burst from a pause).

**Left as it is.** The events' engine-clock times (`happened`, `host_time`) are dated from the arrival of the sample that decided them
([PLUGINS-SPEC 3.9](../spec/PLUGINS-SPEC.md#39-events)), so a mark from another program placed by the link can sit by up to the delay of that
frame (a few milliseconds, 17 at worst here) from where it was. `file_t` is now the same as `frame_t` for a file's rows; it can go the day the
file path is rebuilt on `frame_t` alone.
