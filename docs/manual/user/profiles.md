# Set up a profile

A **profile** is everything the app needs to track one setup: which cameras, where they are, which eye, which tracking
steps, and the settings of each. The person who runs sessions only picks one ([record a session](record-a-session.md));
this guide is for the person who makes it: a technician building a rig, a researcher preparing an experiment.

## What a profile holds

- **The camera type**, and the cameras of that type: how many, where each is, which eye it sees (the *rig*:
  [the rig and the eye model](rig-and-eye-model.md)).
- **The eye model**, the kind of eye and its parts ([the same page](rig-and-eye-model.md#the-eye-model)).
- **The steps** that track the eyes, fit the calibration and analyse, in the order they run
  ([the data pipeline](data-pipeline.md)).
- **The settings** of all of those, and of recording (`recording.raw_video`, `recording.video_format`…), the remote
  channels and the interface: every value the engine declares.

It does **not** hold a calibration: loading a profile starts uncalibrated unless the profile names calibration
files to load. It does not hold the recordings folder either (that is the computer's, `recording.folder`).

## Where profiles are

Yours are files, `<name>.json`, in the folder `profiles.folder`: `OpenIris2/profiles` in your home folder unless you
set another (*Settings, System, Profiles*, *Where your own profiles are saved*). The program brings others, which you can
use and copy but not overwrite. Which are listed depends on the plugins that are on (see below).

## Make one

Open **☰, Settings…**. Two tabs are about profiles. **Profiles** is the library: a search and every profile on the left, and
a circle on each row that marks the profile in use (press it on another row to load that profile), and on the right the one you click: its description in full, a summary of what it holds (the cameras, lights and display, the eye model, and the steps of the pipeline), what it needs that is off, how many times you started it, and the
buttons **New**, **Copy**, **Export…**, **Load…** and, for your own, **Delete…**. **Active profile** is the profile in
use: its name, its description and **Save** and **Save as…** on top, then four views of it; the last, **Details**, is where you
write its description (shown when you hover it in the list) and, for your own, rename it.

- **New** asks for a name and a **camera type**, then *Create*: the profile is saved at once, loaded, and the *Data
  pipeline* view opens. It has that type's cameras at their default places, no lights, and **no steps**: you add them.
- **From one that exists:** Click the nearest profile in the library (the built-in ones are below) and press **Copy**: any profile can be copied (or change
  what is different and **Save as…** with a new name). A built-in profile cannot be saved over: *Save* is only for your own, and
  its tooltip says *Save as… keeps the changes as a new profile*.
- Changes are not saved until you save: Active profile says *N changes not saved*, and closing Settings or quitting asks.
- **Switching profiles** (the circle on its row in Profiles, or a double click on it) is only possible while not tracking (*Stop tracking to change the profile*), and happens at once, without
  asking about unsaved changes in the one you leave.

The profile has three views: **Rig**, **Eye model** and **Data pipeline**. A good order is the one they are in: where
the cameras and lights are, which eye, then what tracks it.

### Camera types

| Camera type | Cameras | Notes |
|---|---|---|
| Basic synthetic eyes | 1 to 2 | Fast simple eyes with exact truth, for trying things |
| Realistic synthetic eyes | 1 to 8 | Ray-traced eyes lit by the rig's lights |
| Torsion video | fixed by its files | The sample videos: real eyes, looping like live cameras |
| Webcam | 1 | MediaPipe and SaccadeJS profiles |
| Teledyne cameras | 1 to 8 | Needs Teledyne's Spinnaker SDK on the computer |
| Varjo headset | 2 | The plugin is off at first |

## The profiles that come with the program

A profile that can only play files (the EyeLink ones) has **Start** off, and hovering it says why; open a file with **Play** or
**Process** instead. Your copy of such a profile can only play files too.

They are listed under *Demo* on the start screen, and under the name of their plugin for the others. A profile that a plugin
brings is hidden while that plugin is off; any profile that uses a plugin that is off says *(needs …)*, and choosing it offers to
turn the plugin on.

| Profile | For |
|---|---|
| Basic synthetic eyes, 1000 Hz | Trying the program with no camera |
| Realistic synthetic eyes: one camera per eye, one camera for both eyes, one camera on one eye | Rigs of rendered eyes; the last is a monocular tracker |
| Torsion video | Real eyes from the sample videos, with torsion and the lids |
| *Standard cameras* (a plugin, on): Standard IR cameras, one camera per eye, one camera for both eyes, one camera on one eye | Infrared cameras of any make that need no driver (UVC); the rig is assumed, so gaze in degrees is approximate until calibrated |
| *EyeLink eye images* (a plugin, on): EyeLink 3, EyeLink Glasses | To process the eye images of an EyeLink 3 or an EyeLink Glasses saved as folders of JPEGs: load the profile, then open the folder; the rig is assumed, so gaze in degrees is approximate until calibrated |
| *OpenIris 2 experimental* (a plugin, off at first): Basic synthetic eyes, 250 Hz, noisy; Realistic synthetic eyes, three cameras per eye and five cameras; Simple synthetic eyes, five cameras, 500 Hz | Harder and larger rigs |
| Blackfly cameras (Teledyne): one per eye, both eyes, one eye, five on a bar | Real cameras |
| Webcam (MediaPipe), Webcam (SaccadeJS) | A webcam: face, eyes, iris, gaze on the screen |
| Varjo, SAM, species (marmoset, cat, ferret, mouse, rat, macaque) | The plugins of those names, off at first |

## Share a profile

In **Settings, Profiles**, **Export…** writes the profile in use (with changes not yet saved) to a `.json` file you choose, and
**Load…** on the other computer reads it: a copy goes into your profiles folder and loads. If a profile of that name is
already there it asks to *Replace* it, *Keep both* or *Cancel*. Or copy `<name>.json` into the other computer's `profiles.folder`
yourself: it is listed there if it is of version 6 and has a name. A profile loaded either way loads even if a plugin or a camera is missing (the missing step is marked). A real camera's serial number is one
of the profile's settings, so a profile made for one rig names that rig's cameras.

## A recording and its profile

A recording does not keep the profile file. Its sidecar has the profile's **name**, every **setting** at the moment recording
started and the steps, and the calibration record has the rest ([the recording folder](recording-folder.md)).
In the start screen, *As recorded* makes a profile from an open recording.
