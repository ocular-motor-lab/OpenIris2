# D89. The lens: room for the full model, with defaults

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.9](../spec/PLUGINS-SPEC.md#89-the-camera-calibration), [PLUGINS-SPEC 8.10](../spec/PLUGINS-SPEC.md#810-what-a-calibration-reads), [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)
- **Was cited as:** PLUGINS-SPEC 8.10 decision 11 (before the log)

Open question 3 was: the lens, orthographic as now, or a focal length and distortion? A headset's cameras are a few cm from the eye behind a wide lens, where it matters; a desk rig's at 50 cm, hardly.

The decision (the PI): the camera model has the full lens, as OpenCV describes it: focal length, principal point, and distortion (k1, k2, p1, p2, k3); some may stay at their defaults (distortion 0, the principal point at the sensor's center, square pixels; the focal length from the pixel size at the eye and the distance) until the tool or the device measures them. What uses them can start simpler (the eye model was orthographic then) and take more of the lens as headsets need it, without the model changing.

Built 2026-11-11 with the rig: `focal_length`, `pixel_size`, `principal_x`, `principal_y`, `k1`, `k2`, `k3`, `p1`, `p2`, kept but nothing used the distortion and the principal point yet (still so: the spec says "not used yet: the distortion"); the pixel size at the eye was a pinhole's at the pupil, `pixel_size × (distance − 10.4 mm) / focal_length`, which reproduced the rendered eyes exactly (0.0447 mm at 70 mm with an 8 mm lens on 6 µm pixels; 0.0255 for DPI's bench). `sensor_width` and `sensor_height` joined the lens settings on 2026-11-17 (8.12). The globes placed in 3D now use the pinhole (focal length, pixel size, principal point, sensor size); the eye model's own gaze is orthographic about the globe ([D205](205-the-eye-model-in-3d-through.md)).
