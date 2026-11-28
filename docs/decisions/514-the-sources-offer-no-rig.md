# D514. The sources offer no rig: a camera added and a New profile take one declared default

- **Date:** 2026-11-27
- **Who:** the PI (the design in 8.15; the single default at step 3); Claude for the details below (issue #73)
- **Spec:** [PLUGINS-SPEC 8.15](../spec/PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft), [PLUGINS-SPEC 8.9](../spec/PLUGINS-SPEC.md#89-the-camera-calibration), [UI-SPEC 5](../spec/UI-SPEC.md)

Step 3 of 8.15. The rig lives in the settings only: the live source object neither holds nor offers it. `FrameSource::camera_rig()`, `rig_shared()`,
`camera_key()`, `rig_key()` and `eye_population()`, and every override of them (the synthetic and rendered eyes, the samples and webcam, a recording, the
Varjo, OMLab and Spinnaker sources), are deleted. The rig says how many cameras there are (`rig.cameras`) and which type they are (the profile's
source type, one for all); a profile is a rig, and to start from a rig like another one copies its profile. There are no rig templates.

A camera added in the Rig tab and a *New* profile take **one** declared default, `default_camera_rig()`: a camera 50 mm in front of its eye, through a
mirror, a headset's. What a camera sees remains the source's own fact (`eye_seen_by`). A *New* profile of the rendered or synthetic type therefore has
no lights and the declared eye population, and a webcam's rig is that default too until a person sets it; other defaults (a desktop camera from below, a
headset camera looking up) may be added later, as defaults, never as templates.

Details Claude chose:

- The presets of the simulators stay as free functions, because the tools that draw without a tracker and the tests use them, and no source offers them:
  `rendered_camera_rig()`, `rendered_rig_shared()` (the old member `rig_shared()`) and `synthetic_camera_rig()` (the old member `camera_rig()`).
  `tests/rig_support.hpp` gives a tracker the rig of a simulated source from them.
- The one-off tool that wrote the built-in profiles' rig values (`tests/test_rig_values_writer.cpp`) is deleted with the offers it read; the values are
  in the profiles.
- `OI_PLUGIN_API_VERSION` stays: it versions the entry points and `OiPluginInfo`, which did not change; a plugin built against another core is refused
  by the core's build fingerprint, which changes with this.
