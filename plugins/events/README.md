# events: saccades and blinks

Two analysis steps on the samples ([PLUGINS-SPEC 7](../../docs/spec/PLUGINS-SPEC.md#7-analysis-components)),
live, on their own thread, so they never delay tracking:

- **`events.saccades.velocity`**: a saccade starts when the speed of both eyes together in the head (the conjugate angles: the
  head's own turn isn't a saccade) passes a threshold
  (30°/s) and ends when it falls back below it; shorter ones are noise. The start is sent at once,
  for saccade-contingent experiments; the end with the amplitude (deg), the duration and the peak
  speed. It reads calibrated gaze, so there are no saccades until a calibration gives gaze (one
  target is enough), and a profile with no gaze calibration can't run it.
- **`events.blinks.status`**: a blink is the pupil lost for longer than a minimum and shorter than a
  maximum.

Both run by default: a profile that names no analysis runs them (the latency test names none; the
SaccadeJS profile names saccades only, having no pupil). On at first (it's the analysis
every infrared profile uses), and can be turned off in Settings, Plugins, for a lab that uses its
own ([PLUGINS-SPEC 21](../../docs/spec/PLUGINS-SPEC.md#21-turning-plugins-on-and-off)). Needs nothing
beyond the core. Settings and events: [docs/plugins.md](../../docs/plugins.md#eventssaccadesvelocity).
Tests: `tests/test_events.cpp`, against the synthetic eyes' known saccades and scripted blinks.
