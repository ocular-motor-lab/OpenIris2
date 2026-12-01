# D564. Each step's time is a mean, always on, from clock reads in the threads that run it; shown in Details and kept in the recording as a summary

- **Date:** 2026-11-30
- **Who:** the PI (#137)
- **Spec:** [SPEC 11.4](../spec/SPEC.md#114-overlays-and-timing), [SPEC 17.3](../spec/SPEC.md#173-how-long-each-step-takes), [ENGINE-SPEC 5.4](../spec/ENGINE-SPEC.md#54-status), [UI-SPEC 7](../spec/UI-SPEC.md#7-always-visible)

**The question.** The PI asked whether there is a way to profile how long each step takes ("I think we should"). What existed was the whole frame set: arrival, processing start and end and published per sample (`latency_ms`, `process_ms_median` in `status`, the top bar's Latency, the samples file's `latency`, the latency test). SPEC 11.4 said "each step's own time isn't measured yet" and SPEC 17.1 promised per-stage timestamps. `Pipeline::process` ran each step with no clock; the steps that read ahead and the analysis steps, on their own threads, were untimed too.

**The decision.**

1. **Always on.** Two clock reads a step (the end of one step is the start of the next) and a record a frame set. Measured (`tests/test_step_timing.cpp`, 2026-11-30, a Mac with other sessions running, the least of several runs): a clock read 28 to 35 ns, a record of 21 columns 28 ns, eight steps in a pipeline 284 ns more than the same eight called bare (35 ns a step), about 0.5 µs a frame set for a profile of eight eye steps and a calibration, against a frame of 1000 µs at 1000 Hz and a process time of about 180 µs (SPEC 14). No setting to turn it off.
2. **A mean, not percentiles.** The PI: *"I think just mean."* The means of the parts of the live path add up to the process time; medians and percentiles do not. Each step reports `mean_ms` (when it ran), `ran` (the fraction of frame sets it ran on) and `share` (its mean times `ran`, over the cameras' frame period). What is stored is each frame set's value, so a percentile or a histogram later changes the reading, not the threads.
3. **The last 10 seconds, whatever the frame rate.** The rings hold about ten seconds at the cameras' rate (a quarter more); the command takes `seconds`. Not the Latency numbers' 10 000 samples: at 30 Hz that is five and a half minutes, and a change to a step would show late.
4. **The live path adds up.** A frame set's process time = the source's own outputs + each frame-set step + the eyes + each calibration's `apply` + everything else. The left eye runs on the live thread and the right on a helper, at the same time, so *the eyes* is, frame by frame, the sum of the **slower eye's** steps; each eye step is listed for each eye. *Everything else* is what is left: waking the right eye's thread and waiting for it, locks, the views of a camera that sees both eyes. It is computed from the measured parts, so the shares always add up (a test checks it, on a running tracker).
5. **Off the live path, apart.** The steps that read ahead (a column per view), the analysis steps, and what a calibration's procedure does with each sample, each in the ring of its own thread: never added to the process time.
6. **Where it shows.** `pipeline.timing` (a query, *changing*; not in `status`, which is pushed at 4 Hz to every client, while these means are computed only when asked), and a **Timing tab in Details** (the PI: *Details tab only*), asked twice a second while it is open. Not on the Data pipeline's step cards.
7. **A summary in the recording.** The sidecar's `summary.step_timing`: the same reply over the whole recording (the rings' totals when it starts and when it stops; the steps cannot change while recording). Not a column per step per sample: each profile would have its own columns, each to document, about +9 % a row.
8. **What it cannot tell.** Wall-clock time, from a step's start to its end: waiting for another thread, a lock or the operating system counts, and the figure cannot say working from waiting. Fits and other one-off work of a calibration are not timed.

**Not taken.**

- A setting to turn it off (on or off, by default): saves well under a microsecond a frame, and costs a setting, its documentation, a branch on the live path and the first step of every investigation ("turn it on and reproduce it").
- Median, 99th percentile, maximum, a histogram: asked, the PI chose the mean. A maximum over a window is mostly one operating-system hiccup landing on whichever step was running.
- A window of the last 10 000 frames, or since tracking started with a reset.
- Timing on the Data pipeline's step cards, and remote only.
- Per-sample step times in `_samples.tsv`.
- Step times inside `status`.

**What is built.** `Pipeline::process` times each live step; `Lookaheads::run` times the steps that read ahead; the live and analysis loops time the source, the frame-set steps, the calibrations and the analysis steps and write the rings (`step_timing.hpp`); `pipeline.timing`; `summary.step_timing`; the Timing tab; tests in `ctest` (a ring, a tracker with steps that sleep a known time live, ahead and in analysis, the parts adding up, the recording's summary, the cost); `docs/remote.md`, the manual's script page, `docs/file-formats.md`, `docs/interfaces.md` (changing).

**Found on the way.** The synthetic source reports its default rate (1000 Hz) to the engine at start whatever its rate setting was edited to while idle, until it has drawn a frame (`SyntheticEyeSource::cameras()` reads the parameters as they were): the shares of such a run are of 1 ms. Not touched here.

Not verified: a real camera at its rate; a clock read on Windows (the same steady clock, not measured there).
