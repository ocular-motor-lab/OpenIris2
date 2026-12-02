# D571. Sensors as sources wait until after the first public release: the form of a profile with sensors is not decided, Varjo does not need it, and a profile keeps needing a camera source

- **Date:** 2026-12-01
- **Who:** the PI ([#58](https://github.com/ocular-motor-lab/OpenIris2/issues/58), [#32](https://github.com/ocular-motor-lab/OpenIris2/issues/32))
- **Spec:** [PLUGINS-SPEC 9.2](../spec/PLUGINS-SPEC.md#92-sensors-are-sources-draft), [PLUGINS-SPEC 9.1](../spec/PLUGINS-SPEC.md#91-a-sources-own-outputs), [PLUGINS-SPEC 23.8](../spec/PLUGINS-SPEC.md#238-built-in-this-order)
- **Follows:** [D113](113-sensors-are-sources-of-their-own.md), [D128](128-reprocessing-reads-a-sensor-as-live.md), [D129](129-varjo-head-pose-is-its-own-source.md), [D158](158-streams-in-their-own-file-and-the-samples.md), [D545](545-every-id-has-three-parts-who-family-what.md)
- **Revises:** [D548](548-an-estimator-is-a-whole-frame-stage-the-regression-moves-to-the-webcam-plugin.md) (point 6: devices and streams are not decided with 0.3), [D130](130-the-first-real-sensor-is-varjo.md) (the first real sensor is Varjo: it is not, and which comes first is open)
- **Build:** nothing built, nothing planned before the first public release. #32 stays in the backlog.

**The question.** #58 asked question 1 of PLUGINS-SPEC 9.2 ([D113](113-sensors-are-sources-of-their-own.md)): whether a device (what a plugin opens once and runs) splits what comes in into sources, a profile listing them in `sources` in place of `source`, and whether a profile may have a sensor and no cameras. D548 (point 6) had it decided with 0.3, *Varjo ready*. On 2026-12-01 the PI first answered that a profile needs a camera source for now (a sensor alone cannot pace samples), took #32 out of 0.3 into the backlog, and said of the form: *"I need to discuss this one more"*. After the explanation below he answered the discussion with all of it.

**Decided.** The PI: *"let's postpone this whole thing. Varjo does not need it. Do it after first public release"*.

1. **Postponed, the form and the build, to after the first public release.** The milestone *0.6: First public release* is what this reads as (Claude's reading of the words; v0.2.0, the release that froze the interfaces, is the freeze and not that milestone). Nothing of devices and sources is decided: D113's proposal stays a proposal, and so does every other form.
2. **Varjo does not need it.** The headset's head pose and gaze stay what the source gives with each frame set ([PLUGINS-SPEC 9.1](../spec/PLUGINS-SPEC.md#91-a-sources-own-outputs), [D463](463-source-gives-the-head-and-varjos-gaze.md), [D464](464-source-outputs-recorded-in-the-samples-only.md), [D465](465-varjos-gaze-stays-one-value-per-frame.md), [D489](489-each-frame-waits-for-varjos-gaze-sample.md)); 0.3 depends on none of this. [D129](129-varjo-head-pose-is-its-own-source.md) (the pose as a source of its own) is not built and not planned, and [D130](130-the-first-real-sensor-is-varjo.md) no longer orders the build: which sensor comes first is open again.
3. **A profile has a camera source, still.** The samples are one for each frame set, and the frame sets are the pipeline's clock ([D134](134-one-pipeline-clock-streams-beside-it.md)); a sensor alone has nothing to pace them. What would reopen it: a use that needs a profile with no camera (an IMU or a DAQ logged alone), and a decision on what paces the samples then. None exists.
4. **#32, the build, stays in the backlog** with no milestone (what it needs is below). #58 was a decision waiting on the PI; this answers it by postponing.

**What the PI was shown, kept so that nobody derives it again** (the explanation of 2026-12-01).

*The alternatives, and what Claude would have chosen.*

- **(a) `sources`, a list with a role for each entry** (D113's proposal; devices): one list; it takes a free camera (a scene camera) and a sensor-only profile later as more entries. It costs the profile version (6 to 7), the 31 profile files of the repository, and the concept of a device.
- **(b) One `source`, sensors ride with the frame set** (what Varjo does): no change. It holds while a sensor gives one value for each frame; a 1 kHz IMU on goggles does not fit (the samples between frames are lost, and there is no whole stream for a VOR gain).
- **(c) `source` stays the cameras, and a list `sensors` joins it:** an addition, no version rise. It is the shape [#92](https://github.com/ocular-motor-lab/OpenIris2/issues/92) named for a new kind (*a list beside the others, an addition, not a break*), and it says in the profile what the engine knows: cameras make the samples, sensors are read at their time. A sensor-only profile later would make `source` optional, also an addition.

Claude's lean was (c), against what 9.2 proposed in November: nothing in the engine needs `sources`, since the camera source is already the special one (and the PI's answer keeps it so), and (a) buys uniformity only. The PI took none. Claude also leaned against *device* as a concept of the engine or the profile: the one need found is opening the headset once for its camera and head sources, on one clock, which can be the plugin's own object (the Varjo plugin's frame record already is), a source saying whose clock it is on. That is a view, not a decision.

*What the freeze says* (`docs/interfaces.md`, `docs/interfaces/promised.txt`, the 0.2 fixtures).

- No form touches what is stable: the stable columns of the samples; the sidecar's top-level keys (a new file and a new key only add); the stable `source.cameras.<type>.camera<N>.*` settings and the sources' `frame_rate` (their addresses stay); the five stable components, none a source. `source.set`, `source.devices` and `pipeline.list` are not in `promised.txt`.
- The profile is the one surface in question. The ledger marks it *changing*, so replacing `source` is allowed. But [#92](https://github.com/ocular-motor-lab/OpenIris2/issues/92) (2026-11-27) said its step lists *"are promised as built once the rig work lands (#72, #73)"*; both are closed, and the row still says *changing* with a parenthetical about them that looks stale. Whether the profile is meant to be promised now was not settled here.
- The 0.2 fixture opens a version-6 profile on every run, and [D567](567-the-fixtures-a-file-of-each-format-from-each-release-made-by-the-engine-opened-by-a-test-never-edited.md) says the first version rise fails that test *until the reader keeps the old one*; with no backward compatibility ([D63](063-no-backward-compatibility.md)), replacing `source` means a reader of version 6 or taking the profile out of the fixtures. A list added beside `source` needs neither.
- Rule 1 says a profile with a key this build does not know loads with a warning; `validate_profile` has no check for it, as far as was found, so an older build would probably ignore a new key without a word. Not run.

*What the Varjo plugin shows against the draft's read.* The draft reads a sensor at the frame set's time as *the newest value at or before it, never waiting* ([D128](128-reprocessing-reads-a-sensor-as-live.md)). On the XR-4 that is worse than what the plugin does: Varjo's gaze sample for a frame arrives about 2.6 ms after the frame (at most 4), which is why each frame waits up to 10 ms for it ([D489](489-each-frame-waits-for-varjos-gaze-sample.md)); a read that never waits finds the previous sample, one period old (5 ms at 200 Hz). The head pose comes from the headset's frame loop at 75 Hz (its frames carry none) and the plugin interpolates it to the frame's time; a newest-before read could be up to 13 ms old, about 2.7° of head at 200°/s. So a sensor source needs either a latency it declares (the read waits at most that) or the interpolating read of [PLUGINS-SPEC 23](../spec/PLUGINS-SPEC.md#23-time-streams-and-steps-that-read-over-time-draft) (a lookahead of one sensor period), and until one exists Varjo's way is the better. This is question 2 of 9.2 now.

**What the build, #32, would need** (L), in the order 9.2 gave, Varjo no longer first:

1. The form of a profile with sensors, and the version it needs (the profile's promise, above, decides whether it is a break); the profile code, the shipped profiles and the fixtures.
2. A sensor's buffer, its declared rate and clock, and the read at the frame set's time, with the read rule of question 2.
3. Recording and replay: a file for each sensor (`<session>_<source>.tsv`, [D158](158-streams-in-their-own-file-and-the-samples.md)), the value each frame set read in the samples, a recording giving a sensor back by its times; videos alone leave the sensors *not measured* (SPEC 16.1).
4. A first sensor on a simulated device (its truth tests the rest), then a real one: the goggles' IMU is the case that needs it; `oi.head.sensor` reading a sensor's head.
5. The app (a box in the Data pipeline for each source, *Add*), remote clients by stream name at its own rate ([D159](159-streams-reach-remote-clients-at-their-rate.md)), the manual and the interface ledger.

**Not taken.** Deciding the form with 0.3, as D548 had it: the form does not serve Varjo. Keeping #58 in 0.3 as a decision waiting on the PI.

**A consequence, said after the decision.** The form is cheapest to choose while the profile is not promised; if it is promised before the form is decided, only an addition (a list beside `source`, as #92 says of a new kind) stays free of a break, and replacing `source` by a list becomes one (a new integer version and the old reader kept, D567).
