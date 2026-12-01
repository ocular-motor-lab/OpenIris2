# D563. A program that shows the calibration targets follows the run OpenIris leads: it draws what the events say, and the run stops if it goes away

- **Date:** 2026-11-30
- **Who:** the PI (#4)
- **Spec:** [PLUGINS-SPEC 8.3](../spec/PLUGINS-SPEC.md#83-targets-and-who-shows-them), [ENGINE-SPEC 5.11](../spec/ENGINE-SPEC.md#511-calibration-targets-three-places)
- **Revises:** [D23](023-calibration-targets-go-through-a-presenter.md), [D41](041-calibration-targets-are-shown-in-one.md) (its third place), [D445](445-presenters-register-and-report-in-engine-time.md), [D466](466-vr-application-draws-the-headset-targets.md) (its path (a))

**The question.** Issue #4 asked for targets from another program, for one eye. The designs on file (D23, D41, D445, D466) were presenters: a program registers with its screens, either side may lead, and it reports when each target appeared in engine time. None was built. The test case the PI named is a MATLAB Psychtoolbox script that runs the calibration. The PI's rule: *OpenIris is always in control; the client only knows how to display the target at the right positions, starts the procedure, and knows when it has stopped*, and "not sure" that the client needs to control the presentation at all.

**The decision.** The engine leads, as it always did; a program only draws what the run tells it. It needs no new command:

1. **Positions: Fick degrees, as now.** A target is `at` [h, v], the Fick angles of the line of sight to it from the point between the eyes (D142), as `calibration.status` gives it. The engine sends no millimeters or pixels. The clients carry the conversion to a flat screen (`fick_to_screen` in Python, `OpenIris.fickToScreen` in MATLAB: x = d·tan h, y = d·tan v / cos h), which a program scales to its own pixels with `rig.screen.distance` and `rig.screen.width`.
2. **Timing: the engine's.** The settling and collecting of a target count from when the engine announces it; the program sends nothing back. A display adds at most a frame (17 to 33 ms) to a settle of 600 ms. A program that wants the true flip in the log marks it with `event.add`.
3. **What the program is told: events.** One event for each target shown, one for the end; `calibration.status` stays, for a program that polls. Both are events of source `calibration` with `data.event` `target` (`target` counting from 0 as the status does, `targets`, `at`, `seen_by`: `both`, `left` or `right`; the event's `time` is when the engine showed it) or `end` (`ended`: `done`, `failed`, `stopped` or `disconnected`; `ok`; `message`; `models`). Every run has exactly one `end`, whoever shows its targets. The sequence is known as it comes (monocular repeats each place, the center comes again last); there is no query for it before the run.
4. **If the program goes away: the run stops without fitting.** A run belongs to the connection that started it when it is started with `shown_by` `program`: when that connection closes before every target is collected, the engine stops it, fits nothing, keeps the models as they were, and says so in the `end` event and the result. Once every target is collected the fit goes on. A program that is connected but hung is stopped by the operator with `calibration.stop`, from the app or any client.
5. **The engine's own windows stay off.** `calibration.start` takes `shown_by`: `interface` (the default: the app's or the web client's window, as before) or `program`; `calibration.status` says `shown_by` while a run is active, `interface`, `source` (a headset draws them, D487) or `program`, and the app draws no target window unless it is `interface`. With `program` a source that draws targets (the Varjo display) draws none; a simulated subject still looks at them. `shown_by` replaces the status's `drawn_by_source`; `calibration.list` keeps the source's own `drawn_by_source`, the property of the source before any run. A procedure with no targets (placed by hand, refined from eye movements) or a file refuses `program`.

**One eye or both** is D209, as it was: `calibration.target_eyes` before the run, each target's `seen_by` in the events; a program draws a target for the eyes it names (a stereo display, a haploscope) or draws every one when one display serves both and the other eye is covered.

**What is built.** The engine (`shown_by`, the structured events, the stop when the connection closes), the Python client (`oi.calibrate()`, `fick_to_screen`, `next_event`), the MATLAB client (`startCalibration`, `nextCalibrationEvent`, `stopCalibration`, `OpenIris.fickToScreen`), the Psychtoolbox example `clients/matlab/psychtoolbox_calibration.m`, and the tests: the engine's events and refusals, the stop when the connection closes over a real socket, the Python client following a whole run, and the MATLAB client and the example following one against stand-ins for Psychtoolbox's `Screen` (real Psychtoolbox was not tried). The manual runner runs a MATLAB example when MATLAB is installed and reports it when it is not.

**Not taken.**

- Presenters that register their screens (D445): the rig's `rig.screen.*` is where the display is described, and a program that differs sets it.
- A program that leads with its own targets: the PI wants the engine in control.
- A reply from the program when a target is on screen, with the engine waiting for it (as a headset's display does, `target_shown`): it needs a command, a timeout and a failure path, for an error a fraction of the settle.
- The sequence before the run, millimeters or pixels in the events, the engine's own window on at the same time: asked and not chosen.

Not verified: a real Psychtoolbox, a real display, a headset drawing nothing while a program draws (the Varjo plugin was not run).
