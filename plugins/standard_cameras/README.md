# The standard cameras plugin (`standard_cameras`)

Profiles for **infrared cameras of any make** that the system reaches without a driver (UVC), on the core's source `oi.cameras.standard`
(D610,
D611, issue #152). **On from the start**: the plugin has no code and no components, and the profiles need no camera but yours.

- **One camera per eye**, **one camera for both eyes**, **one camera on one eye** (monocular): the rigs of the realistic synthetic eyes with the same names, the cameras the source's: which device each is (`source.cameras.standard.camera<N>.device`, the system's list order), its size and the rate (30 Hz) are the source's settings.
- **The rig is assumed:** a typical lens and distance, no lights. Pupil and torsion are as good as the image; gaze in degrees is approximate until a calibration fixes it. Add the lights to the rig to get glints; use *Auto threshold* for the pupil.
- **The exposure is a setting** (`source.cameras.standard.camera<N>.exposure`, D623): 0, the profiles' value, is manual exposure as long as the
  frame allows, so the pupil's brightness does not follow the room. macOS sets it over USB video class requests (not yet tried on a camera);
  Windows through its camera control, in powers of two of a second (31.25 ms at 30 Hz), and gives the camera its own exposure back when it closes
  (D627). The camera's report says the exposure it took, or why it has none.
- **On Windows the camera keeps the frame rate** (D614), and a camera that its USB connection hasn't the bandwidth for, beside the cameras already
  streaming there, is opened in MJPEG at the same size and rate; where that fails too, the message says to use another USB port (D627).
- The same profiles reprocess videos whose camera is unknown: the profile's rig stands in for it.
