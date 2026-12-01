# The data pipeline, plugins and system settings

The third view of a profile ([set up a profile](profiles.md)) is **what tracks the eyes**: the source, the steps and
where the results go. This page also says what the other two tabs of *Settings*, **Plugins** and **System**, are for.

> **What is promised.** Which steps and settings exist is declared by the engine itself; the stable ones are
> listed in [the reference](../reference/settings.md) and the rest are marked **changing**. The app's screens are not promised.

## The diagram

*Settings, Profile, Data pipeline.* The picture runs from the **source** on the left through the **steps**, one box each, in
the order they run. A line joins a step to each step that reads what it gives, by name (the output's ID): when no step
gives something a step reads, the line says *missing: nothing produces it*; a dim line is not used, a dashed one carries
the last value (a model, a prediction). The boxes are in three bands:

- **Every frame:** the tracking steps (pupil, glints, iris, torsion, lids, head, the eye model's gaze…), run on each set of frames.
- **Calibration:** what fits a calibration, run from the *Calibrate* tab, and its every-frame part.
- **After each sample:** analysis (saccades, blinks), on a thread of its own so it never delays tracking.

On the right of the boxes, the **sinks**, always there: *Samples file*, *Events file*, *Camera videos*, *Monitor* and
*Remote clients*.

![The Data pipeline tab: the source, the steps as boxes joined by what they read, and the sinks](../media/app-pipeline.png)

## Add, change, remove

The buttons are **Tracking step**, **Calibration**, **Analysis step** and **Sink**. Each opens a card with a search, the choices of that
kind, and **Add**. A step already in the profile offers **Another**; one that needs something the profile does not yet give says in
amber *Needs X first*.

Click a box to see its card:

- **Component:** the other steps that give the same outputs (the same job, a different method).
- **Inputs:** where several steps could feed it, the one it reads.
- **Read by,** and **its settings**: each with its unit and, hovering, its help. With no box clicked, the right column
  shows every step's settings, in the order they run.
- **About this step:** what it does and what it needs.
- **Remove.** A step whose plugin is off or missing says *Not available* and offers **Replace with** or **Remove this step**.

Change steps with tracking stopped: the tab says *steps change when stopped*, and they cannot change while recording
or calibrating. Settings that are read when tracking starts are grey while it runs, and their tooltip says so.

## Plugins

*Settings, Plugins.* A plugin adds sources, steps, calibrations and profiles. The list has a search, *N of M on*,
the plugins that come with OpenIris 2 and the ones added on this computer. Each has a switch and unfolds into what
it gives. Turning one on or off is kept **for this computer**; it applies at once, is grey while tracking
(*Stop tracking to turn plugins on or off*) and while the profile uses the plugin (it names the steps). At first the
lab's mobile-recordings plugin, the saccade and blink analysis, Teledyne cameras and webcams are on; DPI, the other species' eyes,
SAM, smoothing and Varjo are off.

## System

*Settings, System* has a search box and the settings of the computer, in groups: **Debug** (*Show the Debug tab*, `debug.enabled`),
**Recording**, **Engine**, **Profiles**, **Remote control**, **Interface** and **Other**, and *Display for the targets* with
*Identify displays*. Among them:

| Setting | What it does |
|---|---|
| `recording.folder` | Where recordings go (the group ends with *Open recordings folder*) |
| `recording.raw_video` | Save the cameras' video with the samples |
| `recording.video_format` | `avi` (uncompressed, the default), `oivid`, `mkv` or `mp4`; where the disk cannot take uncompressed video, a lighter one |
| `recording.keep_free_mb` | Recording stops by itself when this much is left on the disk |
| `remote.enabled`, `remote.port` | The channel scripts use ([script the engine](script-the-engine.md)); changes apply after restarting |
