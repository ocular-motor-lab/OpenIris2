# Record a session

This page is for the person who runs sessions with the app: a participant sits down, the eyes are tracked,
you record. The profile (the cameras, the eye model, the tracking steps) was set up before, by you or by
someone in your lab: [set up a profile](profiles.md) says how. Here, the profile is a given.

> **What is promised.** The app's screens are **not promised**: a later version may move a button or
> rename a tab, so the words below are the ones of this version. What a session *writes* is promised and
> described in [the recording folder](recording-folder.md).

## What you need

- OpenIris 2 on the computer the cameras are plugged into. There is no release yet: installing and
  the first run come with it.
- A profile for your setup (the *Choose a profile* list has the lab's, and the ones that come with the program).
- Room on the disk: about as much as the cameras' video takes (the app warns you; see [what to watch](#what-to-watch)).

## From the start screen to a saved recording

![The Setup screen: Choose a profile, with Start, Play and Process](../media/app-setup.png)

1. **Open the app.** It opens on the *Setup* screen, which is only there while nothing is tracking. It loads
   the profile you used last. To change it, open the list under *Choose a profile* (type in *Search profiles*,
   or look in *All profiles*). Picking one loads it at once.
2. **Type the participant and the session** in the two boxes of the top bar. Both are optional and both
   become part of the recording's folder name. They cannot be changed while recording.
3. **Press Start** (or Enter, or Space). The app says *Starting the camera…* until the first frames arrive
   and then opens the *Cameras* tab. **Start** is grey when a step of the profile is missing (the tooltip says which):
   [when something goes wrong](when-something-is-wrong.md).
4. **Look at the eyes** ([the four tabs](#the-four-tabs)). Ask the participant to look around: the circle should follow the
   pupil, and the traces on *Monitor* should move smoothly.
5. **Calibrate** if your experiment needs gaze angles and not only the pupil's position:
   [calibrate](calibrate.md).
6. **Press Record** (or R). The pill at the top reads *Recording* with a pulsing red dot, and a timer runs
   beside the boxes. Record is grey until tracking has started.
7. **Run your experiment.** To mark a moment in the recording, your stimulus program sends a
   mark ([marks](#mark-a-moment)); the app has no button for it.
8. **Press Stop recording** (or R). The app says *Recording saved in* and the folder. Tracking goes on, so
   you can record again: a new recording is a new folder.
9. **Press Stop** to end tracking and go back to Setup. From the ☰ menu, *Open recordings folder* shows
   where the sessions are.

> **Enter and Space stop tracking.** With live cameras, Enter and Space start and stop tracking, and
> stopping tracking while a recording runs ends the recording too. Keys are ignored while a text box has
> the focus, so click somewhere else after typing the participant's name, or R will be typed into the box.

## The four tabs

The tabs are *Cameras*, *Eyes*, *Calibrate* and *Monitor*; you change tab by clicking. They show the same run in four ways.

**Cameras** shows each camera's picture with its region, the box the tracker works in. If the eye is not in the middle of the
box, drag the box or press *Center eye*; *Full sensor* shows the whole picture. A change here is a change to the profile:
save it, or the app asks when you quit.

![The Cameras tab: one picture for each camera, with its region and the camera's settings](../media/app-cameras.png)

**Eyes** has a panel for each eye with what the tracker found drawn on it, and under it the settings of that eye (the pupil's
threshold, the smallest pupil, the glints' threshold). The label *Pupil not found* appears on an eye where it finds none.

![The Eyes tab: each eye with the pupil and the glints found, and the settings of the eye](../media/app-eyes.png)

**Calibrate** is [the next page](calibrate.md). **Monitor** draws the last seconds of the eyes' positions, one trace
for each eye, with the eyes beside them; *Add panel* adds others (the pupil's size, the speed, the torsion, the head) and the box
at the right sets how many seconds it shows. Saccades and blinks are shaded when the profile has the analysis for them.

![The Monitor tab: the horizontal and vertical position of both eyes over the last five seconds](../media/app-monitor-synthetic.png)

While recording, the *Record* button is red and says *Stop recording*, and a timer runs:

![The app while recording: the pill reads Recording, the timer runs, and the status bar counts what is recorded](../media/app-recording.png)

## Where the recording goes

Into the folder `recording.folder`, which is `OpenIris2` in your home folder unless the lab set another
(*Settings, System, Recording*). Each recording is a folder of its own, named from what you typed:
`<participant>_<session>_<date>-<time>` (an empty part is left out, and an empty session is called
`session`). What is inside is in [the recording folder](recording-folder.md): the samples, the marks,
the frames and the calibration that was in effect.

## What to watch

The top bar shows the **rate** (samples a second) and the **latency** (the median, in milliseconds). The
bar at the bottom shows how the run is going; it should look calm: green dots and zeros.

| You see | It means | You do |
|---|---|---|
| *Source: …*, *Cameras: N Hz* | What is feeding the tracker, and its frame rate | Check it is the rate you expect |
| *Latency 99.9%: x ms* | Nearly all samples were ready this fast. Green under 2 ms, amber under 5, red above | Amber or red: close other programs; tell whoever set up the profile |
| *Pipeline: x ms* | The time the tracking steps take | Nothing: informational |
| *Lost: 0* | Frames that were never tracked or saved. Red while it still rises | Anything but 0: [when something goes wrong](when-something-is-wrong.md) |
| *No frames for N s* (red) | A camera stopped sending | Check the cable and the camera. Tracking resumes by itself |
| *Live: skipping N%* (amber) | The live tracking could not keep up and skipped frames. They are still *recorded* and can be tracked afterwards | Fine for a recording; not for gaze-contingent control |
| *Recording falling behind*, *Videos not saved*, *Not recorded: N* | The disk cannot take the video as fast as it comes | Stop, and record to a faster disk |
| *Disk: N min left* | Recording time left on the drive. Amber under 15 minutes, red under 3 | Free space, or record elsewhere |
| *N remote clients* | Programs controlling this engine (a script, another computer) | Nothing |
| *Error · see the log* (red) | The engine reported an error | ☰ menu, *Log…* |

### The disk, before you record

Beside the participant and session boxes the app may show a chip and put a dot on **Record**: *N min of disk left*,
*Slow disk*, *USB drive* or *Synced folder* (a Dropbox, iCloud, Google Drive or OneDrive folder, which uploads your
recordings and may remove them from this computer). Hover on it to read what it found. Amber is a warning: you can record. When it is
red, **Record** opens *This recording may not go well* with the reasons and two buttons, *Record anyway*
and *Cancel*. Recording stops by itself, with its files closed and whole, before the disk is full; tracking goes on.

## Mark a moment

Marks (a stimulus came on, the participant pressed a key) come from your program through the engine, and are
written with the frame they came at in the recording's log. They show on the *Monitor* tab as ticks with their
text. [Script the engine](script-the-engine.md) shows how to send one in a few lines.

## Closing the app

If the profile has changes you have not saved (moving an eye's region or a threshold counts; the participant
and session do not), the app asks *Save your changes before quitting?*: save them in the profile, save them
as a new profile, quit without saving, or cancel.
