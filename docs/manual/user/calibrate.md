# Calibrate

A calibration turns what the cameras see (where the pupil is in the picture) into where the eye points. Without it
a recording has the pupil's position in pixels; with it, it also has gaze angles. This page is for the person
running the session: you start the calibration, the participant looks at targets, the app fits the eye. Choosing
*which* calibration a profile uses is [profile setup](data-pipeline.md).

## Before you start

- Tracking must be running (press **Start**), and the pupil found in both eyes (the *Eyes* tab).
- Not while recording: a recording's calibration does not change, so **Calibrate** is grey then. Calibrate, then record.
- Targets appear full screen on a display of their own if the computer has a second one (the setting
  `rig.screen.monitor`; 0 picks a display other than the app's, else the first). On one display, the target window
  covers the app. *Settings, System* has *Identify displays* if you are not sure which is which.
- If the participant looks at your own program's screen (Psychtoolbox, PsychoPy, a VR application), that program draws the
  targets and starts the run itself, and the app shows no target window for it:
  [A calibration your program draws](script-the-engine.md#a-calibration-your-program-draws). The setup is the rig's screen,
  `rig.screen.distance` and `rig.screen.width`, set to the program's display.
- The participant sits where they will sit in the experiment, with the head still.

![The Calibrate tab: the procedures on the left, the gaze and the eyes on the right](../media/app-calibrate.png)

## Run it

1. Press **Calibrate** in the top bar, between *Stop* and *Record*. It starts the profile's first calibration
   that shows targets: for the usual one, *Start calibration*, a grid of targets (the *Calibrate* tab lets you choose
   3, 5, 9 or 13).
2. **Tell the participant:** look at each target until it moves. The target is a white disk that shrinks, on a
   mid-grey screen, and the footer reads the procedure, *target k of N* and *Esc stops*. The app times each target
   itself: by default, 0.6 s to settle and 0.8 s to collect, and a little longer on the first one. Nine targets take under
   fifteen seconds.
3. **Watch the result** on the *Calibrate* tab:
   - green: *Done* with the time and the **gaze error** in degrees for each eye, and the largest;
   - amber: *Not fitted* and the reason: *no pupil for the left eye*, *too few targets seen*, or *the target is out of
     the model's reach (check the camera settings)*. Fix that and run it again.
   The gaze field on the right shows the targets and, once the model is fitted, where it puts the eyes against them.
4. **Esc stops** a calibration that is running (so does the same button, now *Stop calibrating*).

If a target is off the screen the footer says so (*Target k … is off this screen*): stop with Esc and use
**Fit to the screen** in the tab's *Options*.

## Again, and later

- Run it again whenever the participant changes, the cameras are touched, or the head has moved a lot: the status bar says
  *Head moved N mm* or *Cameras slipped N mm*, and *calibrate again* in amber when it matters.
- Once an eye model exists, the tab also offers a quicker one-target correction of drift; *Other ways*
  holds calibrations that show no targets.
- **Save the calibration…** writes it to a file (by default `calibration.json` in the recordings folder),
  **Load a calibration…** reads one, and **Clear the calibration** goes back to none. They are grey while recording.
  A file made with other steps than the profile's asks before changing them.
- Loading a profile starts **uncalibrated** unless the profile names a calibration file.

## The cameras' own calibration

*By the iris* and *With the printed dot grid* calibrate the **cameras** (the lens), not the gaze. They show only when the
cameras are not calibrated, and belong to setting up a profile: [the rig](rig-and-eye-model.md#camera-calibration).
