# The standard cameras plugin (`standard_cameras`)

Profiles for **infrared cameras of any make** that the system reaches without a driver (UVC), on the core's source `oi.cameras.standard`
([D610](../../docs/decisions/610-standard-cameras-are-a-core-source-on-the-systems-own-camera-api.md),
[D611](../../docs/decisions/611-the-standard-ir-profiles-are-a-profile-only-plugin-on-from-the-start.md), issue #152). **On from the start**: the plugin has no code and no components, and the profiles need no camera but yours.

- **One camera per eye**, **one camera for both eyes**, **one camera on one eye** (monocular): the rigs of the realistic synthetic eyes with the same names, the cameras the source's: which device each is (`source.cameras.standard.camera<N>.device`, the system's list order), its size and the rate (30 Hz) are the source's settings.
- **The rig is assumed:** a typical lens and distance, no lights. Pupil and torsion are as good as the image; gaze in degrees is approximate until a calibration fixes it. Add the lights to the rig to get glints; use *Auto threshold* for the pupil.
- **The camera's own automatic exposure** is used for now (setting it is a later step: macOS has no exposure control for such cameras in AVFoundation).
  On Windows the camera keeps the frame rate: while it is open, its automatic exposure may not lower it
  ([D614](../../docs/decisions/614-standard-cameras-on-windows-are-media-foundations-at-a-rate-the-camera-keeps.md)).
- The same profiles reprocess videos whose camera is unknown: the profile's rig stands in for it.
