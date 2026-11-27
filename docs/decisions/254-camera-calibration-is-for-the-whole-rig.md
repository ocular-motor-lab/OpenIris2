# D254. Camera calibration is for the whole rig, not per camera

- **Date:** 2026-11-23
- **Who:** the PI, on the XR-4 recording
- **Spec:** [PLUGINS-SPEC 8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)

The PI, 2026-11-23: *"not per camera, it should be the entire rig"*. Settings · Rig has one *Camera calibration* card for the whole rig, with the two ways to measure every camera at once (*By the iris*, *With the printed dot grid*, each opening its steps in Calibrate while tracking) and *Forget*, which makes every camera's `rig.camera<N>.calibration` `none`; how the rig is known is said in words for the whole rig ("Calibration typed in", "approximated by the iris's size", "with the printed dot grid", "Not calibrated"). The first form of the Cameras stage ([D247](247-the-cameras-stage.md), 2026-11-22) said it per camera, with *Forget its calibration* making that camera's `none`. A person typing one of a camera's measured numbers (its pose, its lens, its distortion; not the mirror or what it's fixed to, which are stated and never measured) types it in: the change brings `rig.camera<N>.calibration` = `typed` with it as one change (the settings' `set_brings`, for changes from the interface or a remote client, never code's). Commit 9bec684 (2026-11-23), which also made the rig the profile's. Same session as [D253](253-iris-calibration-changes-only-the-focal-length.md).

Revises [D248](248-no-typical-iris-setting-the-screen.md) in the Rig's line saying how each camera is known, per camera, with *Forget its calibration*.
