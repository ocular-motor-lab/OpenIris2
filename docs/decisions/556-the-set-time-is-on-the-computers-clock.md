# D556. The set time is on the computer's clock, with the cameras' precision

- **Date:** 2026-11-30
- **Who:** the PI ("can we get the precision of the hardware time but the accuracy of the computer time?"; "I do not like the idea of having different number of frames for different cameras"; "in the video, record everything")
- **Spec:** [SPEC 9.5](../spec/SPEC.md#95-clocks), [file-formats.md](../file-formats.md)
- **Revises:** [D544](544-the-frame-sets-time-is-the-mean-of-its-cameras-times.md) (point 1, what the set time counts in; point 4, how a set is checked)
- **Build:** built. The engine maps live cameras whose clocks are `hardware` or `varjo` (`CameraClockMap`, in `clock.hpp`); a simulation, a file, a webcam (`arrival`) and a recording played again keep their own times as D544 said, a replay by the recorded `time`. Sources say two things, both optional: whether their cameras are triggered together (`FrameSource::cameras_triggered_together`, default yes) and their newest clock latch (`FrameSource::clock_latch`). The Spinnaker plugin gives both: it latches each camera's clock once a second, and a setting (`trigger`, on by default) lets its cameras run on their own clocks. No source gives its frames' transfer time yet, so without latches the times are late by it (point 1).

## Why

D544 made the set time the mean of the cameras' own clocks, each from the source's first set. Those clocks run at rates of their own. Two Blackfly S triggered together, taking every frame at the same moment, drift 7 ppm apart, about 9 ms in twenty minutes, so the set time follows neither camera exactly and neither the computer. Every other program on the computer counts in the computer's clock: the stimulus, marks, other devices, LSL. The engine already fits its own clock against the set time (`clock` in `status`) so that they can convert.

A camera's clock is precise: its timestamps jitter by microseconds. When a frame arrives at the computer jitters by up to milliseconds. So the computer's clock is the right pace, but not frame by frame.

Cameras that aren't triggered together raise the same question more sharply. Their frames are taken at different moments, their frame numbers don't correspond, and at a few ppm apart one camera takes an extra frame every few minutes (at 500 Hz and 7 ppm, every 2 ms / 7 ppm ≈ 5 minutes). Locking the rates in software (a phase-locked loop adjusting a camera's frame rate) was considered: it has worked before, but writing to cameras while they stream is risky, so it is not taken.

## The decision

1. **Each camera's clock is mapped onto the computer's.** The engine fits, for each camera, a line from the camera's `hw_timestamp` to the engine's clock: an offset and a rate.
   - **The fit is on the earliest arrivals.** A frame arrives after it is taken, by its readout and transfer plus a delay that varies and is never negative. So the line follows the lower envelope of arrivals over a window of tens of seconds, not their mean (the engine's `ClockFit`: the least delayed frame of each second over the last 30, Theil-Sen). The shortest delay (about 2 ms for 324 KB over USB 3) is a fixed bias on the offset; a source that knows its frames' transfer time could give it to be subtracted, and none does yet.
   - **A camera that can latch its clock** (Teledyne's `TimestampLatch`) gives the offset directly: the source reads the computer's clock just before and after latching, once a second, and the engine fits through those points (their midpoints; a latch that took over 2 ms to ask is left out), with no transfer delay. The source says whether its cameras can; the arrivals are the fallback.
   - **The mapped time keeps the camera's precision:** each frame's time is its own `hw_timestamp` through the line, never its arrival.
2. **The set time is the mean of its cameras' mapped times,** in seconds on the engine's clock, from 0 at the source's first set as before: set time 0 is the first set's moment on the engine's clock (the sidecar's `source.set_time_zero_host`). It runs at the computer's pace and is lined up with everything else on the computer by that one constant; `clock` in `status` is that offset at rate 0, exactly (no longer fitted on arrivals), kept for clients that read it.
3. **The time never jumps.** Once a second the mapping turns toward the newest fit, closing the gap over about 10 s and never by more than 1000 ppm: it is continuous and increasing, a line made of pieces that meet (a gap over 0.25 s is not drift, and starts the mapping over). A frame's time is the one it got when it arrived; nothing is rewritten.
4. **The videos record every frame of every camera, and `_frames.tsv` says everything about each:** its raw `hw_timestamp` and `host_time` as now, plus its time (`time`, a new last column: the format only grows, so its version stays 1, and a reader takes a file without it) and its frame set (`set`, empty for a frame in no set). The sidecar keeps each camera's mapping as it was when the recording stopped (`source.cameras[].clock_map`: `method`, `latch` or `arrivals`, and the line through `hw`, `host` at `rate`).
5. **Tracking and the analyses work on frame sets.** How a set is made depends on what the source says of its cameras:
   - **Triggered together** (a source that wired one camera to trigger the others says so): by frame number, as now. A frame is out of step when it is more than a period from its partners beyond the clocks' slow drift (D544 point 4 as revised on 2026-11-30), and the engine says so.
   - **Not triggered together:** by mapped time. Each frame of the first camera takes from each other camera the frame nearest in mapped time within half a period. A frame left in no set (the faster camera's extra frame, every few minutes) is in the video and in `_frames.tsv` with an empty `set`, and is counted (`unpaired` in the `frames` log entry). How far apart a set's frames were follows from their `time`s in `_frames.tsv`; it is expected, so not warned of.
   - A frame whose partner was lost (triggered cameras that lost frames) is recorded the same way now, with an empty `set`.
6. **A replay uses the recorded times** (`_frames.tsv`'s `time`); it does not fit again. A frame in no set is never another camera's partner in a replay; the first camera's plays with the next set's frames.

## Not decided

- Whether binocular outputs (vergence, the conjugate gaze) interpolate one eye to the other's moment when the cameras aren't triggered together, up to half a period apart (1 ms at 500 Hz, half a degree during a 500°/s saccade). Until then the advice for binocular work at high speed stays the trigger cable.
- The window and update rate of the fit (30 s; once a second, closing over 10 s) were chosen, not measured; the cameras will say whether they need changing. The transfer time a source could give for the arrivals' fit is not built.
