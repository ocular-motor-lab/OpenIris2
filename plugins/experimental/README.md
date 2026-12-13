# The experimental plugin (`experimental`)

The profiles that are not the demo's ([D609](../../docs/decisions/609-the-cores-profiles-are-the-demo-group-the-rest-are-the-experimental-plugins.md)): rigs and settings that stretch the core.
**Off until someone turns it on** in Settings, Plugins. It has **no code and no components**; it brings the four profiles in `profiles/` (PLUGINS-SPEC 22.4), as `dpi` and `other_eyes` do. Their
tests are the core's (they load the profiles by name, with the plugin on).

Why their settings are what they are:

## Noisy basic eyes

- **Basic synthetic eyes, 250 Hz, noisy:** a harder case: a lower rate, strong sensor noise, large eye movements.

## Recording rates (AVI by default, `.oivid` where the disk can't keep up)

On a MacBook Pro (M2 Pro) whose disk writes 2.1 GB/s, with `openiris2-bench --profile NAME --record DIR --video-format avi` for 10 s:

- Basic synthetic eyes, 250 Hz: 38 MB/s, under what the 1000 Hz one (150 MB/s) did.
- Simple synthetic eyes, five cameras, 500 Hz: 720 MB/s. It keeps up while nothing else runs (peak 227 of 2500); with the computer busy, the recording fell behind and lost 1550 frames.

**The simple five cameras profile keeps `oivid`.** At 720 MB/s an uncompressed AVI needs a fast
internal SSD to itself: a SATA SSD (about 500 MB/s), a USB drive or a network drive cannot take it,
and frames are lost. `.oivid` writes 2.4 GB where the AVI writes 7.2 GB (3 times less), and kept
up with the computer busy. Any profile at that rate, with that many cameras, does the same.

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
