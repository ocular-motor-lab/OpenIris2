# The webcam plugin's profiles

Each file is a profile this plugin brings (PLUGINS-SPEC 22.4), listed under *Webcam* on the start
screen.

- **Webcam (MediaPipe):** the face, then each eye's image from it, then the iris in each
  (PLUGINS-SPEC 19.4). The calibration is a regression on the iris center (oi.gaze.regression) until the
  eye model reads the view's scale (a webcam's changes with the distance) and the eye corners
  (PLUGINS-SPEC 8.5).
- **Webcam (SaccadeJS):** the face, then one image of both eyes for SaccadeJS's network: the eyes
  aren't split, so there are no eye steps and no analysis: add `events.saccades.velocity` in the
  Data pipeline if you want saccades from both eyes' gaze (its calibration gives it); blinks read each
  eye's pupil, which this profile doesn't have. Gaze on the screen is the first Monitor panel: what
  this profile is for, once calibrated (both eyes, mm). Listed only in a build with ONNX Runtime.
