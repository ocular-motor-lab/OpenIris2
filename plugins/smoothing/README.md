# smoothing: gaze smoothed with zero phase

One eye step, **`smoothing.gaze.smooth`**: each eye's angles in the head (`oi/eye/angles`, `h` and `v`; the torsion is not smoothed) averaged over the samples within
±`pipeline.smoothing.gaze.smooth.window` ms of each one (20 ms by default), as `smoothing/gaze` (its own
output: `h`, `v`, the window it used and how many samples it averaged). Less noise, and no lag,
since it reads as far ahead as back.

It's the first step that **reads ahead** ([PLUGINS-SPEC 23.3](../../docs/spec/PLUGINS-SPEC.md#233-the-direction),
23.8 step 3): it declares how far back and ahead it reads (one setting, both sides), and the core
runs it that far behind the newest frame, on a thread of its own beside the live path, so it never
delays tracking. Its outputs come that much later than the live path's: the recording, the
listeners that read them and the Monitor's plots get them then, stamped with their sample's time;
everything else gets the sample when it's published, as before. Live and reprocessed, the same
samples give the same numbers. Where the samples stop before the window does (a recording's start
or end, a seek), the window is cut to the shorter side, both sides alike so it stays zero phase,
and the status says `cut_short`.

A moving average turns a saccade into a ramp as long as the window: it's for fixations and slow
movements, not for saccades' speed.

Off at first: turn it on in Settings, Plugins, and add the step to a profile (Settings, Data
pipeline). It needs a gaze calibration. Settings and outputs:
[docs/plugins.md](../../docs/plugins.md#smoothinggazesmooth). Tests: `tests/test_smoothing.cpp` (a ramp
unchanged, a sine in phase, the window cut at the start, the end and a seek, a blink left out),
and the core's `tests/test_lookahead.cpp`. Needs nothing beyond the core.
