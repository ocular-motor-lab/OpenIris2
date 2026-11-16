# The realistic synthetic eyes' profiles

Each file is a profile this plugin brings (PLUGINS-SPEC 22.4), listed under *Realistic synthetic
eyes* on the start screen; the basic synthetic eyes are the core's own. Why their settings are what
they are:

- **One camera per eye:** a 320 × 240 region on each eye, 4 times faster to render. The rig, and so
  where the calibration starts, is the goggles' geometry, from the source (PLUGINS-SPEC 8.9).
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
