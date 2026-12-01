# D556. The set time is on the computer's clock, with the cameras' precision

- **Date:** 2026-11-30
- **Who:** the PI ("can we get the precision of the hardware time but the accuracy of the computer time?"; "I do not like the idea of having different number of frames for different cameras"; "in the video, record everything")
- **Spec:** [SPEC 9.5](../spec/SPEC.md#95-clocks), [file-formats.md](../file-formats.md)
- **Revises:** [D544](544-the-frame-sets-time-is-the-mean-of-its-cameras-times.md) (point 1, what the set time counts in; point 4, how a set is checked)
- **Build:** not built. The set time is still D544's (each camera's own time from the source's first set, averaged), and the frames are paired by number only.

## Why

D544 made the set time the mean of the cameras' own clocks, each from the source's first set. Those clocks run at rates of their own. Two Blackfly S triggered together, taking every frame at the same moment, drift 7 ppm apart, about 9 ms in twenty minutes, so the set time follows neither camera exactly and neither the computer. Every other program on the computer counts in the computer's clock: the stimulus, marks, other devices, LSL. The engine already fits its own clock against the set time (`clock` in `status`) so that they can convert.

A camera's clock is precise: its timestamps jitter by microseconds. When a frame arrives at the computer jitters by up to milliseconds. So the computer's clock is the right pace, but not frame by frame.

Cameras that aren't triggered together raise the same question more sharply. Their frames are taken at different moments, their frame numbers don't correspond, and at a few ppm apart one camera takes an extra frame every few minutes (at 500 Hz and 7 ppm, every 2 ms / 7 ppm ≈ 5 minutes). Locking the rates in software (a phase-locked loop adjusting a camera's frame rate) was considered: it has worked before, but writing to cameras while they stream is risky, so it is not taken.

## The decision

1. **Each camera's clock is mapped onto the computer's.** The engine fits, for each camera, a line from the camera's `hw_timestamp` to the engine's clock: an offset and a rate.
   - **The fit is on the earliest arrivals.** A frame arrives after it is taken, by its readout and transfer plus a delay that varies and is never negative. So the line follows the lower envelope of arrivals over a window of tens of seconds, not their mean. The shortest delay (about 2 ms for 324 KB over USB 3) is a fixed bias on the offset; the engine subtracts what it knows of it (the frame's size over the link's speed).
   - **A camera that can latch its clock** (Teledyne's `TimestampLatch`) gives the offset directly: the engine reads the computer's clock just before and after latching, every few seconds, and fits through those points, with no transfer delay to subtract. The source says whether its cameras can; the arrivals are the fallback.
   - **The mapped time keeps the camera's precision:** each frame's time is its own `hw_timestamp` through the line, never its arrival.
2. **The set time is the mean of its cameras' mapped times,** in seconds on the engine's clock, from 0 at the source's first set as before. It runs at the computer's pace and is lined up with everything else on the computer without a conversion; `clock` in `status` becomes the identity, kept for clients that read it.
3. **The time never jumps.** A new fit changes only the rate from then on: the mapping is continuous and increasing, a line made of pieces that meet. A frame's time is the one it got when it arrived; nothing is rewritten.
4. **The videos record every frame of every camera, and `_frames.tsv` says everything about each:** its raw `hw_timestamp` and `host_time` as now, plus its mapped time (`time`) and its frame set (`set`, empty for a frame in no set). The sidecar keeps each camera's fit: its pieces (from, offset, rate) and how it was made (`latch` or `arrivals`).
5. **Tracking and the analyses work on frame sets.** How a set is made depends on what the source says of its cameras:
   - **Triggered together** (a source that wired one camera to trigger the others says so): by frame number, as now. A frame is out of step when it is more than a period from its partners beyond the clocks' slow drift (D544 point 4 as revised on 2026-11-30), and the engine says so.
   - **Not triggered together:** by mapped time. Each frame of the first camera takes from each other camera the frame nearest in mapped time within half a period. A frame left in no set (the faster camera's extra frame, every few minutes) is in the video and in `_frames.tsv` with an empty `set`, and is counted (`unpaired` in the `frames` log entry). How far apart a set's frames were is reported (`spread` per set in `_frames.tsv` follows from the frames' times), not warned of: it is expected.
6. **A replay uses the recorded times** (`_frames.tsv` and `_samples.tsv`); it does not fit again.

## Not decided

- Whether binocular outputs (vergence, the conjugate gaze) interpolate one eye to the other's moment when the cameras aren't triggered together, up to half a period apart (1 ms at 500 Hz, half a degree during a 500°/s saccade). Until then the advice for binocular work at high speed stays the trigger cable.
- The window and update rate of the fit, and the bias subtracted for a frame's transfer, are to be measured on the cameras.
