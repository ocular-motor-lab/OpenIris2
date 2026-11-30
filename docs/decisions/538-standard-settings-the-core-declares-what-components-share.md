# D538. Standard settings: the core declares what components of a kind share; a component says which it has and its limits

- **Date:** 2026-11-29
- **Who:** the PI (#62, reviewing `source.webcam.*` for the freeze: "no shared layer exists for declaring common settings")
- **Spec:** [PLUGINS-SPEC 8.15](../spec/PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft), [UI-SPEC 5.2](../spec/UI-SPEC.md), [UI-SPEC 13.3](../spec/UI-SPEC.md#133-setting-controls), [interfaces.md](../interfaces.md)
- **Follows:** [D288](288-rig-is-settings-sources-deliver-frames.md), [D383](383-the-webcams-size-is-what-to-ask-for.md), [D537](537-the-webcams-settings-are-named-as-the-other-sources-are.md)
- **Build:** [#114](https://github.com/ocular-motor-lab/OpenIris2/issues/114), built on `claude/standard-settings-114` the same day.

**The decision.** Every component declared its own settings, so names, units and meanings matched only where someone copied a convention. Now the core declares, once, a **standard setting**: its name, type, units, help and meaning (and the words for its special values). A component says which standards it has and gives its limits (default, range, which named values it offers), and declares its own extras as before. A setting declared from a standard carries `standard` (for example `camera.exposure`) in `settings.describe`, so an interface or a script finds it by what it is, not by a path suffix (the app found a camera's controls by testing for `roi.x`, `exposure` and `.exposure`). A component can override the default and the range; it cannot change the name, type, units or meaning. The standard marks its own settings `stable`, so a plugin that adopts one cannot break the promise: it has no say in what is promised.

**Cameras.** `FrameSource::camera_controls(camera)` says what each camera offers, with its limits, and `source.<type>.frame_rate` is offered by the source. When the tracker installs a source, the core declares, beside the source's `declare_settings` (its extras), and reads back, for each camera below the type's `max_cameras`:

| Standard | Path | Type, units | Named values (defined once) |
|---|---|---|---|
| frame rate | `source.<type>.frame_rate` | double, Hz | 0: the source's own rate |
| device | `source.<type>.camera<N>.device` | int | none: the device's number in the list the system gives, from 0 (camera N starts at N; the webcam's at 0). `<name>.list` shows what each is |
| window | `.roi.x`, `.y`, `.width`, `.height` (a rectangle group) | int, px | x, y −1: centered; width, height 0: the whole sensor |
| size | `.size.width`, `.height` (a size group) | int, px | none: the size asked for, the camera gives the nearest (D383) |
| exposure | `.exposure` | double, ms | 0: as long as the frame rate allows |
| gain | `.gain` | double, dB | none |

A camera offers window, size, both or neither: Spinnaker the window, the webcam the size, the simulators the window. A device that has a serial number keeps it as an extra, `source.<type>.camera<N>.serial` (Spinnaker's, as now): it names the physical device and wins when it is not empty, and the source writes `device` to match where it found it (it writes the serial back when it was empty, today). Changing `device` from an interface or a remote client clears the serial, as a change that brings another (`Settings::set_brings`), so "use the second camera" is a number and never disagrees with a serial left behind. With no serials, `device` alone orders the cameras: the user swaps 0 and 1. The webcam is a camera like the others: it has a `camera0` level (D537 renamed `camera` to `device` so that it did not read as a rig camera; `camera0.device` says which device camera 0 uses). The core sets what the interface needs from the standard (`with_image` for exposure and gain, the device's place outside the simulation), so sources no longer open `Settings::WithImage` or `AsDevice`. The rig/source split of 8.15 stays: the rig's branch (`rig.camera<N>.*`) is already declared once by the core, and this is the source branch's twin.

**Calibration.** `targets`, `amplitude`, `aspect`, `settle` and `collect` were declared twice, with the same names and units. One core helper declares them under the component's prefix; a component overrides the default (the DPI calibration's 8°, the embedding's 13 targets), the range and the target counts it can fit on. The values stay per component: one shared value would give all calibrations one default, which they do not have. Paths do not change. They are `stable` like the cameras' standards (the PI: *what is common for a component and what we promote should be consistent, for calibration and sources at least*): `Settings::declare` marks every setting declared from a standard stable, so a standard and a promise cannot differ.

**Built.** `standard_settings.hpp`/`.cpp`, `calibration_grid.hpp`, `FrameSource::frame_rate_limits()` and `camera_controls()`, `ParamDesc::standard`; the synthetic, rendered, samples and webcam sources and Spinnaker moved onto them (Spinnaker's `assign_cameras` takes the device numbers and its width and height accept 0, the whole sensor; **`spinnaker_source.cpp` is not compiled or run here, there is no Spinnaker SDK on this computer**: only the assignment, which needs none, is tested); `Settings::AsDevice` is gone; the app finds exposure and gain by their standard. Tests: `tests/test_standard_settings.cpp`.

**Not taken.**
- *Stages and analysis.* Nothing there shares a meaning: `blur` is declared three times but with different defaults and paths, `threshold` is "darker than" for the pupil and "at least as bright" for glints, `step` is px in one stage and degrees in another. A shared declaration would hide those differences. A test keeps the conventions instead: every setting named `blur` is an int in px, and so on.
- *One shared set of values for the calibration grid*, first chosen, then withdrawn when defaults per component came up (above).
- *The webcam left flat* (my first reading of D537), withdrawn: a webcam is a camera.
- *Aliases* ([D63](063-no-backward-compatibility.md)).

**What it breaks.** Spinnaker gains `device` and keeps `serial`; `source.webcam.device`, `width` and `height` are `source.webcam.camera0.device`, `camera0.size.width` and `camera0.size.height` (the `source.webcam` command's arguments keep their names); the synthetic and rendered windows gain the named values (x, y −1; width, height 0), Spinnaker's width and height gain 0 for the whole sensor; and the profiles and tests that name them. The camera paths for exposure, gain and window do not change.

**What it removes and adds** (estimate, not measured): the copies of the window, exposure and gain declarations in the three camera sources and their readers, the scope handling, the app's suffix matching and one copy of the target grid, about 300 lines, against about 250 for the core's standards, `camera_controls()` and the `standard` field.

**Promoted.** `frame_rate`, `device`, window, size, exposure and gain of the core's sources (synthetic, rendered, samples, webcam), where a source offers them, and the calibration grid's five settings of the core's two calibrations (`gaze.eye_model`, `gaze.pupil`): 89 settings stable in all (12 before). A plugin's source or calibration gets the mark for the same names, though `promised.txt` lists only the core's items. Stage settings and a component's extras stay `changing`.

Revised by [D545](545-every-id-has-three-parts-who-family-what.md): the standards stay, their paths follow the components' new IDs (`source.cameras.<type>.*`, and the grid under the calibration's fit); not built, so the paths above are the ones in the code.
