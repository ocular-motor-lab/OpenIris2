# The core's profiles

Each file is a profile the core brings (PLUGINS-SPEC 22.4), compiled in by
`src/core/CMakeLists.txt` and listed under *OpenIris 2* on the start screen, in the order of their
file names. A plugin's profiles are in its own `profiles/` folder. Why their settings are what they
are:

## Basic synthetic eyes and the demo video

- **Basic synthetic eyes:** the rig, in the profile's `rig.*` values, is the synthetic eyes' own (PLUGINS-SPEC 8.9). The noisy one
  is a harder case: a lower rate, strong sensor noise, large eye movements.
- **Demo video:** its `calibration_files` are relative, and a built-in profile's relative path is
  its source's files' folder: beside the sample videos, the eye models first (made by the test
  tagged `[.sample-eye-models]`), then 1 target over the steadiest look, which sets gaze's zero and
  the torsion reference read through them (`[.demo-calibration]`).

## Synthetic DPI rigs (`synthetic_dpi_rig_*`)

The basic synthetic eyes with P4 (`source.cameras.synthetic.p4`) and the rendered eyes' `dpi` bench (a camera
straight ahead at about 39 px/mm, one LED), each with the P4 pipeline (`oi.p4.blob`) and the eye model with `use_p4`
([P4-SPEC 6](../../../docs/spec/P4-SPEC.md#6-profiles-that-use-it)). "DPI" is the kind of rig: they need no camera, and the
real one is the Spinnaker plugin's. The settings are the small eyes' (basic) or Ryan's with the exposure halved (realistic).

## Camera videos: AVI by default, `.oivid` where the disk can't keep up

The camera videos are an uncompressed `.avi` unless a profile says otherwise (`recording.video_format`,
[file-formats.md](../../../docs/file-formats.md)). Checked with `openiris2-bench --profile NAME --record
DIR --video-format avi` for 10 s on a MacBook Pro (M2 Pro) whose disk writes 2.1 GB/s:

| Profile | Written as AVI | Result |
|---|---|---|
| Basic synthetic eyes, 1000 Hz (2 cameras, 320 × 240) | 150 MB/s | keeps up, queue peak 248 of 2000 frame sets, even with the computer busy with other programs |
| Basic synthetic eyes, 250 Hz | 38 MB/s | under what the first one did (from its rate and sizes) |
| The `realistic_*` profiles (20 to 60 Hz) | under 20 MB/s | under what the first one did (from their rates and sizes) |
| 2 cameras of 720 × 540 at 500 Hz (not a profile, the rate of a real pair) | 360 MB/s | keeps up, queue peak 59 of 1000 |
| Simple synthetic eyes, five cameras, 500 Hz | 720 MB/s | keeps up while nothing else runs (peak 227 of 2500); with the computer busy, the recording fell behind and lost 1550 frames |

**The simple five cameras profile keeps `oivid`.** At 720 MB/s an uncompressed AVI needs a fast
internal SSD to itself: a SATA SSD (about 500 MB/s), a USB drive or a network drive cannot take it,
and frames are lost. `.oivid` writes 2.4 GB where the AVI writes 7.2 GB (3 times less), and kept
up with the computer busy. Any profile at that rate, with that many cameras, does the same.

## Realistic synthetic eyes (`realistic_*`)

The rendered eyes ([RENDERED-EYE-SPEC](../../../docs/spec/RENDERED-EYE-SPEC.md)), one profile per rig.

Every camera draws every light of the rig, so the picture is lit by all of them: the pupil threshold is 40 in the profiles that do not set another (60, the step's default, lets the shaded lids join the pupil; choosing it from the picture is issue #77).

- **One camera per eye:** a 320 × 240 region on each eye, 4 times faster to render. The rig, and so
  where the calibration starts, is the goggles' geometry, in the profile's `rig.*` values, which the rendered eyes draw (PLUGINS-SPEC 8.15).
- **One camera for both eyes:** a 1280 × 480 sensor, a band 240 px tall across both eyes. At 0.1 mm
  per pixel the lashes are thick and dark (40 to 55 gray levels), below the default pupil threshold,
  so it's 32 (the pupil is about 20).
- **Three cameras per eye:** the pupil threshold is 40, below the iris on the side away from the
  light: seen 20° from the side, that half of the iris is as dark as the default threshold (60; the
  pupil is 25, that iris 59), and the pupil merged with it, 48 px off, in frames where the eye looks
  that way. The calibration reads each eye's first camera, the goggles' (combining the views is to
  come).
- **Five cameras:** six views ten times apart in scale, so each view has its own pupil size, about
  1.2 times the largest pupil the renderer draws (5 mm seen through the cornea): 16 px in the middle
  camera, 160 in the close-ups, 55 on the sides (the bar 15° below the eyes, 50 cm away). That size is also how far around the first pass
  the pupil step looks: the default 80 reached the lashes, as dark as the pupil, and moved the
  pupil 3 to 8 px up (in the close-ups, 200 did). The middle camera's threshold is 40: its lid
  margin and blurred lashes (36 to 68) were inside 60's soft edge; the pupil is 17, the iris
  beside it 73. Its regions of interest: a band across both eyes in the middle camera, the whole
  close-ups (the pupil crosses them), 400 × 240 around each eye on the sides. 20 Hz: a frame set
  takes about 40 ms to render. The calibration reads each eye's first view, the middle camera's.

## Simple synthetic eyes (`simple_*`)

- **Five cameras, 500 Hz:** the realistic five cameras' profile drawn by the simple model
  (RENDERED-EYE-SPEC 12): the same views' settings (the pupil drawn without the cornea is a little
  smaller, and still within them), 500 Hz, which the drawing keeps up with.
