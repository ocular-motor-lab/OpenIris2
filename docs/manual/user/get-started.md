# Get started

OpenIris 2 tracks eyes in video, live from cameras or from files, and records what it measures. It is a program
with a window (the *app*) and an engine that can run without one, for scripts. It comes from the
[Ocular Motor Lab](https://omlab.berkeley.edu/) at UC Berkeley, as a redesign of
[OpenIris](https://omlab.berkeley.edu/OpenIris/). This page installs it and takes you through a first run with no camera.

> **What is promised.** The app's screens are not promised (the words below are this version's). The files it writes
> and the commands scripts use are: [what is promised](../../interfaces.md).

## Install

There is **no release yet**: OpenIris 2 is at version 0.1, in development. The packages below are what the first release
will offer, and their links are not there yet.

| System | Package | Download |
|---|---|---|
| **macOS** (Apple silicon) | A zip with `OpenIris2.app` | *link to the macOS package, to come with the first release* |
| **Windows** (64-bit) | A zip with `openiris2.exe` and what it needs | *link to the Windows package, to come with the first release* |

Linux is not built yet. A package carries everything the program needs: its plugins, the libraries they use and the learned
models. It runs from any folder, and nothing else needs installing for a first run.

### macOS

1. **Download the zip** and open it: it holds `OpenIris2.app`. Move it to *Applications*, or leave it where you like.
2. **Open it.** The program is signed ad hoc, not with an Apple developer ID, so when it arrives by download, AirDrop or email
   macOS refuses the first time. Allow it once in *System Settings, Privacy & Security* (*Open Anyway*), or clear the quarantine
   in a terminal:

   ```bash
   xattr -dr com.apple.quarantine /Applications/OpenIris2.app
   ```

3. **Wait the first time.** macOS checks every new program and library when it first opens, which can take a few minutes;
   later launches take seconds.
4. **Allow the camera** if you use a webcam: macOS asks, as it does for every new program.

The release notes of each package say the oldest macOS it runs on.

### Windows

1. **Download the zip** and unzip it into a folder of your choice. It holds `openiris2.exe`, its libraries, the plugin modules in
   `plugins`, the models and the licenses.
2. **Run `openiris2.exe`.** There is no terminal window: what the program would print goes to a log in the `OpenIris2` folder of
   your home folder, which ☰, *Log…* shows in the app.

The Windows package is built but has not been tested on a clean computer yet.

### Cameras

- **Synthetic eyes, the demo and webcams** need nothing more.
- **Teledyne (FLIR) cameras** need Teledyne's *Spinnaker* SDK installed on each computer that has them, accepting Teledyne's
  license there: its terms do not let a package carry it. Without it the Teledyne plugin does not load and the rest works;
  ☰, *About OpenIris 2* and the log say why.
- **Varjo headsets** (Windows) need Varjo's `VarjoLib.dll`, from Varjo's SDK, next to `openiris2.exe`.

Recordings and your own profiles go in the `OpenIris2` folder of your home folder. To remove the program, delete the app: that
folder, with your recordings, stays.

## A first run, with no camera

1. **Open the app.** It opens on the *Setup* screen, with a list under *Choose a profile*.
2. **Pick a profile:** *Realistic synthetic eyes, one camera per eye* (under *OpenIris 2*). It draws two eyes with a
   physical model, lit by an infrared light, and tracks them as if two cameras filmed them.

   ![The Setup screen: Choose a profile, with Start, Play and Process](../media/app-setup.png)

3. **Press Start.** The app opens on the *Cameras* tab: one picture for each eye.
4. **Open the Monitor tab.** The eyes are on the left with what the tracker found drawn on them, and the traces of
   their positions are on the right, moving as the synthetic eyes look around.
5. **Press Record**, wait a few seconds, then **Stop recording**. The app says where the recording was saved.
6. **Press Stop,** then open the ☰ menu and choose *Open recordings folder*. The recording is a folder with the
   samples, the marks, the frames and the calibration that was in effect.

That is a session. [Record a session](record-a-session.md) goes through it with a real participant, and
[the recording folder](recording-folder.md) says what every file holds.

## Where to go next

- To **run sessions** with a setup that already exists: the [recording guide](record-a-session.md).
- To **set up** cameras, an eye model and the tracking steps: the [profile guide](profiles.md).
- To **control the tracker from your own program** (a stimulus, MATLAB, Python): [script the engine](script-the-engine.md).
- To **write a plugin**: the [SDK manual](../sdk/README.md).
