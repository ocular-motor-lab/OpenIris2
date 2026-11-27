# D78. The lights are the rig's, not each camera's

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.9](../spec/PLUGINS-SPEC.md#89-the-camera-calibration)

The PI, on the Rig tab (2026-11-11): lights belong to the rig, not to a camera. Until then the spec (8.9) had each camera's lights as part of the camera: "where its lights are (the glints' LEDs), relative to the camera", and when the rig was first built (8.9.1 as built, earlier the same day) a camera's `lights` were given as the camera's own place is, seen from the eye (azimuth, elevation, distance): "what goggles' LEDs around the lens are measured as". Nothing read them yet.

The lights became what the cameras share: `rig.lights` (each in mm from the point between the eyes, the head's frame: x forward, y left, z up) and `rig.lights_fixed_to` (the head or the world, together for all the lights), with `rig.eye_distance` (63 mm then), kept on the computer by the source's `rig_key()` (`FrameSource::rig_shared()` gives the source's: the rendered eyes' LEDs). `rig.reset {}` forgot them. The cameras no longer had lights. The 3D eye model reads them to place the globe by hand from the glints, for the cornea's center the slip follows, and for where DPI looks for P1 (`eye_glint`).

On 2026-11-18, 8.14's decision 2 in its first form ([D201](201-the-lights-stay-the-rigs.md): each camera lists its lights, those whose reflections it sees, placed as the camera is, a light two cameras see listed by both; the PI: *"maybe it is ok to replicate each light in each camera, that may be cleaner"*) revised this; the 8.9.1 sentence "To change: each camera will list the lights it sees" is from that stretch. On 2026-11-19 the PI revised that in turn and the lights stayed typed once as here, copied into each camera's part: [D201](201-the-lights-stay-the-rigs.md). The sentence was taken out of the spec 2026-11-26 as superseded (every camera has every light; which lights make glints in which camera isn't said).

Revised by [D201](201-the-lights-stay-the-rigs.md) (the lights copied into each camera's part of the cameras' model; the typing is the rig's as here).
