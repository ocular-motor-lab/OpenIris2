# D610: standard cameras are a core source on the system's own camera API, with the capture clock

- **Date:** 2026-12-04
- **Who:** the PI (issue [#152](https://github.com/ocular-motor-lab/OpenIris2/issues/152): "core core, nothing more core than this")
- **Spec:** [SPEC 9.5](../spec/SPEC.md), [PLUGINS-SPEC 22.4](../spec/PLUGINS-SPEC.md#224-profiles-from-plugins)

**Decided.**
- **`oi.cameras.standard` is a source of the core,** not a plugin: the cameras a system reaches without a vendor's driver (UVC and the like), one device per camera of the rig, through the system's own camera API (AVFoundation on macOS; Media Foundation on Windows and V4L2 on Linux to come). Its settings are the standard ones (D538: each camera's `device` and `size`, the source's `frame_rate`) and one extra, `infrared`: on, the cameras see eyes (luminance only, the rig says which eye each sees); off, they see a face in color (the webcam's profiles).
- **The infrared / not infrared distinction is the profiles'**, because it changes the pipeline. The profiles for standard IR cameras (one camera for both eyes, one per eye, one on one eye) are not built yet; the OpenCV webcam source goes when both OS backends exist (one source, no old form kept).
- **A new camera clock, `capture`:** the system's capture clock (macOS: host time), when the camera took the frame, on an epoch of its own. It is zeroed at the first frame and mapped onto the computer's clock like `hardware` (D560); it is not a hardware counter, and the sidecar says so.
- **Exposure and gain are not set on macOS yet:** AVFoundation's custom exposure is iOS-only (`API_UNAVAILABLE(macos)`); for a UVC camera they need UVC control requests over IOKit, a later step. The camera keeps its own (usually automatic) exposure until then.
- **Cameras run each on its own clock** (`cameras_triggered_together` is false with more than one): the engine pairs their frames by time, D560.
