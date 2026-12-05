# D611: the standard IR profiles are a profile-only plugin, on from the start

- **Date:** 2026-12-04
- **Who:** the PI (issue [#152](https://github.com/ocular-motor-lab/OpenIris2/issues/152): go ahead with the profiles)
- **Spec:** [PLUGINS-SPEC 22.4](../spec/PLUGINS-SPEC.md#224-profiles-from-plugins), [UI-SPEC 4](../spec/UI-SPEC.md)
- **Builds on:** [D610](610-standard-cameras-are-a-core-source-on-the-systems-own-camera-api.md), [D599](599-the-dpi-profiles-are-the-dpi-plugins.md)

**Decided.**
- **`plugins/standard_cameras/`, titled *Standard cameras*,** brings three profiles on `oi.cameras.standard` with `infrared` on: *Standard IR cameras, one camera per eye*, *one camera for both eyes* and *one camera on one eye*. The source is the core's; a plugin holds the profiles because the profile list groups by plugin and *Demo* is the core's four-and-a-video group.
- **On from the start** (unlike the other profile plugins): the cameras are the person's own and nothing else is needed.
- **Made from the realistic synthetic eyes' rigs** (the goggles, the remote band at 55 cm, the monocular one), with an assumed lens and no lights, the pipeline of the quick pupil and the centroid, and the eye model for the calibration. Sizes and rate are the source's settings (640 × 480 for the goggles' cameras, 1280 × 720 for the remote one, 30 Hz). The non-infrared (webcam) profiles are to move to the same section later.
