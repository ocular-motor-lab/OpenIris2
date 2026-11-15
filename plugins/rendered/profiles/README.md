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
