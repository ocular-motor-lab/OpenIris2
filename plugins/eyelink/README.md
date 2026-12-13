# eyelink: EyeLink eye images

Plays the eye images of an **EyeLink 3** (500 Hz) or an **EyeLink Glasses** (250 Hz), saved as a folder
of JPEGs, in place of the cameras, to process them again with any profile that has one camera that
sees both eyes ([SPEC 16.8](../../docs/spec/SPEC.md#168-files-a-plugin-reads)). It reads pictures
and their times, nothing else: no EyeLink software, no EDF files, no hardware, and none of the
vendor's own gaze files. It brings two profiles to process them with ([Profiles](#profiles)).

Open the image folder (the one that holds the JPEGs, not the folder around it) in the source's card,
*A recording*, or drop it on the window; play, pause and scroll it, or **Reprocess** it into a new session.
From a terminal: `openiris2-process FOLDER --profile "…"`. The session is named by the folder
(`images_261204101208_000`, `sync`); reprocessing takes a `name`.

Two readers, one for each device, because they keep their times in different places and lay their
pictures out differently:

| | EyeLink 3 (`eyelink.cameras.eyelink3`) | EyeLink Glasses (`eyelink.cameras.glasses`) |
|---|---|---|
| The folder | `0.jpg`, `1.jpg` … and `index.csv` | `sync_<counter>_<time>_<counter>_<time>.jpg` |
| Recognized by | `index.csv` whose first line is `File Name, Time (ms)`; or, with no index, a folder named `images_<12 digits>_<3 digits>` holding `0.jpg` | a picture named so |
| The frame's time | `index.csv`, milliseconds, on the device's clock | the first time in the name, microseconds |
| The frame's number | the picture's own (`0.jpg` is 0) | the counter |
| The picture | both eyes side by side, **mirrored left to right** | both eyes side by side, not mirrored |
| Seen in the example | 1024 × 384, 500.000 Hz | 640 × 240, 250.05 Hz |

- **One camera, the whole picture, in gray.** The camera sees both eyes (`rig.camera0.sees` = *both eyes*),
  the source gives the left eye the picture's left half and the right eye the right half. Opening the
  recording sets that rig (`rig.cameras` 1, `sees`, `mirror`, `rotation` 0); closing it brings the
  profile's back. The EyeLink 3 sets `mirror` on, so the engine flips each picture back before any step
  sees it, and the left eye then falls on the right half, the engine's own default for a camera that
  faces the subject. The lens, the camera's place and the lights are not in the files: the profile's stay.
- **Where the mirror comes from.** Not from the files (a JPEG here carries only its JFIF header): from
  one recording of each device, by the pupil's place in the picture against the vendor's own gaze for the same
  frames (about 2,000 each). The EyeLink 3's picture runs the opposite way to the gaze, the Glasses' the same
  way; both are upright. Another EyeLink 3 set-up may differ: set the rig's *Mirror* in the profile.
  Which half is which eye is read from the nasal corners and the mirror, not proved.
- **Times.** Each frame is on the device's own clock (the source's clock kind is `hardware`), numbered
  by the device's own numbers when reprocessing, so the samples line up with its other files. The
  Glasses' name has two times, one for each half; this reads the first, and refuses a name whose two
  differ by more than 1 ms (the example's differ by 1 µs on 39 of 8,399 frames) or whose two counters
  differ. It refuses times that do not rise, a picture the index does not list, an index line for a
  picture that is not there, and a picture whose size is not the first's, saying which.
- **A folder with no times** (an `index.csv` missing, a numbered folder named like EyeLink's own): it plays at a
  frame rate you state, in the source's settings, *Frame rate*, in Hz. It starts only when one is stated, and
  says which setting; the camera's name and the session's log say that the times come from the stated
  rate, not from the device (the clock kind is `file`).
- **Macs and USB drives** leave a file `._<name>` beside each file. They look like JPEGs and are not: names
  that begin with a dot are skipped.
- **Not given:** the vendor's gaze (`EL3_Samples.xls`, `gaze_scene.csv`; not read, not given as a reference),
  the Glasses' scene camera (the example's video is a screen recording of the vendor's viewer, with no time
  on the eye clock), the lights, a lens (the profiles assume them, below).
- On at first. Needs OpenCV's `imgcodecs` module.

## Profiles

*EyeLink 3* and *EyeLink Glasses* ([D615](../../docs/decisions/615-the-eyelink-profiles-are-on-the-standard-cameras-with-the-pictures-own-size-and-one-assumed-scale.md)),
listed under this plugin. Load one, then open the folder. A profile can't name a file reader as its source: the file plays in
place of the profile's cameras and they come back when it closes, so the source of both is the core's *standard cameras*
(`oi.cameras.standard`, as the *Standard IR cameras* profiles). Starting a profile with no folder open would use the computer's own
camera, which is not an EyeLink.

| | EyeLink 3 | EyeLink Glasses |
|---|---|---|
| The picture (the rig's sensor, the stand-in camera's size) and the rate | 1024 × 384, 500 Hz | 640 × 240, 250 Hz |
| `mirror` (the file sets the same on opening) | on | off |
| The camera | fixed to the world, 750 mm in front of the eyes, 15° below | fixed to the head, 40 mm in front of the eyes, level |
| The lens | 7979 px | 426 px |

Both: one camera that sees both eyes, no lights, the pipeline of the quick pupil and the centroid, and the eye model for the
calibration; no glints, which are lost when the eye looks up. Use *Auto threshold* for the pupil.

- **Assumed, not in the files:** the lens and the place of the camera. The one number behind them is the scale at the eye,
  **0.094 mm per pixel**: in an example of each device the iris is about 125 px wide (read by eye on a picture, not by a
  program), a typical 11.7 mm. The lens is the distance over that scale. The EyeLink 3's 750 mm is the vendor's own head distance in that one recording
  (about 755 mm) and the 15° below is the *Standard IR* remote rig's; **the Glasses' 40 mm and level are a guess**: the
  files say nothing of where the camera is. No lights: the EyeLink 3's pictures show two glints per eye, but where the lights are is not in the files.
- **What that touches:** sizes in mm and calibrated gaze. The pupil's and the iris's pixels, the torsion and the times do not
  depend on it (the pupil columns of the two examples are the same with these profiles as with *Standard IR cameras, one camera for both eyes*).
- **Noticed, not resolved:** the pupils are 444 px (EyeLink 3) and 351 px (Glasses) apart in the examples, 42 and 33 mm at
  this scale, not an interpupillary distance of about 63 mm. The two halves look like a crop around each eye (the Glasses
  perhaps two cameras), not one camera's view of both, while the rig has one camera. What a calibration does with it is not tried.

| File | |
|---|---|
| `plugin.cpp` | the registration: the two file readers, which are also the IDs of the sources they open |
| `eyelink.hpp`, `eyelink_files.cpp` | reading a folder: which device's it is, the order of its pictures, each one's number and time, the refusals |
| `eyelink_source.cpp` | the seekable source: decode, gray, pacing, seek, pause, loop |
| `profiles/eyelink_3.json`, `profiles/eyelink_glasses.json` | the two profiles |
| `tests/test_eyelink.cpp` | folders made in the test, 64 × 24 (the profiles' own picture sizes for the profile test), two "eyes" of known grays: no vendor data is in the repository |

**Checked** on one EyeLink 3 recording (8,034 pictures, 16 s) and one EyeLink Glasses recording (8,399 pictures,
34 s), both from the PI, on a Mac, by reprocessing each with *Standard IR cameras, one camera for both eyes*
(`openiris2-process`): every picture became a sample, on the device's times (0 to 16.066 s and 0 to 33.585 s),
the pupil found in 99 % / 91 % (EyeLink 3, left / right eye) and 98 % / 100 % (Glasses) of the frames, the left
eye on the half the rig says. A picture took 1.6 ms to decode and make gray for the EyeLink 3 (1024 × 384; 2.1 ms
the first time from a USB drive) and 0.5 ms for the Glasses (640 × 240), on one thread; reprocessing ran at 381
and 888 samples a second with that profile. At 500 Hz a picture is due every 2 ms.
**Not checked:** playing in the app's window (the app did not build where this was made; the playback was run
through the engine's commands and the tests), which hardware or firmware made the recordings (only the folder
names are known), recordings longer than these, other EyeLink 3 set-ups' mirror, the name rule for a folder with
no index (from one folder's name), and the Glasses' second time (taken to be a second camera's; the name does
not say). The profiles were run on the two examples (processed, the rig of the session is the profile's lens and sensor with the file's mirror), but nothing here calibrates (there are no targets), so **gaze in degrees and sizes in mm are not checked**: the lens and the place are assumptions.
