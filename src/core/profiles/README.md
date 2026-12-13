# The core's profiles

Each file is a profile the core brings (PLUGINS-SPEC 22.4), compiled in by
`src/core/CMakeLists.txt` and listed under *Demo* on the start screen, in the order of their
file names (D609): the synthetic eyes and the torsion video. The rest of what used to be here (the noisy 250 Hz basic eyes, three and five cameras, the simple five cameras) is the
[experimental plugin's](../../../plugins/experimental/README.md). Why their settings are what they are:

## Basic synthetic eyes

- **Basic synthetic eyes, 1000 Hz:** the rig, in the profile's `rig.*` values, is the synthetic eyes' own (PLUGINS-SPEC 8.9).

## Torsion video

- **Torsion video:** its `calibration_files` are relative, and a built-in profile's relative path is
  its source's files' folder: beside the sample videos, the eye models first (made by the test
  tagged `[.sample-eye-models]`), then 1 target over the steadiest look, which sets gaze's zero and
  the torsion reference read through them (`[.demo-calibration]`).

## Camera videos: AVI by default, `.oivid` where the disk can't keep up

The camera videos are an uncompressed `.avi` unless a profile says otherwise (`recording.video_format`,
[file-formats.md](../../../docs/file-formats.md)). Checked with `openiris2-bench --profile NAME --record
DIR --video-format avi` for 10 s on a MacBook Pro (M2 Pro) whose disk writes 2.1 GB/s:

| Profile | Written as AVI | Result |
|---|---|---|
| Basic synthetic eyes, 1000 Hz (2 cameras, 320 × 240) | 150 MB/s | keeps up, queue peak 248 of 2000 frame sets, even with the computer busy with other programs |
| The `realistic_*` profiles (20 to 60 Hz) | under 20 MB/s | under what the first one did (from their rates and sizes) |
| 2 cameras of 720 × 540 at 500 Hz (not a profile, the rate of a real pair) | 360 MB/s | keeps up, queue peak 59 of 1000 |

(The 250 Hz and five-camera profiles' rates are in the [experimental plugin's README](../../../plugins/experimental/README.md).)

## Realistic synthetic eyes (`realistic_*`)

The rendered eyes ([RENDERED-EYE-SPEC](../../../docs/spec/RENDERED-EYE-SPEC.md)), one profile per rig (the others are the experimental plugin's).

Every camera draws every light of the rig, so the picture is lit by all of them: the pupil threshold is 40 in the profiles that do not set another (60, the step's default, lets the shaded lids join the pupil; choosing it from the picture is issue #77).

- **One camera per eye:** a 320 × 240 region on each eye, 4 times faster to render. The rig, and so
  where the calibration starts, is the goggles' geometry, in the profile's `rig.*` values, which the rendered eyes draw (PLUGINS-SPEC 8.15).
- **One camera for both eyes:** a 1280 × 480 sensor, a band 240 px tall across both eyes. At 0.1 mm
  per pixel the lashes are thick and dark (40 to 55 gray levels), below the default pupil threshold,
  so it's 32 (the pupil is about 20).
- **One camera on one eye:** the same rendered eyes with a single camera, on the right eye: a monocular tracker; the left eye isn't tracked.

