# D537. The webcam's settings are named as the other sources' are: `device` and `frame_rate`

- **Date:** 2026-11-29
- **Who:** the PI (#62: "why the special settings for webcam?", then "just clean it up")
- **Spec:** [UI-SPEC 13.3](../spec/UI-SPEC.md#133-setting-controls), [remote.md](../remote.md)
- **Follows:** [D383](383-the-webcams-size-is-what-to-ask-for.md), [D536](536-two-settings-renamed-before-the-freeze-buffer-seconds-and-debug-enabled.md)

**The decision.** `source.webcam.camera` is `source.webcam.device` (it is the system's device number, not a camera of the rig, which `camera<N>` names), and `source.webcam.fps` is `source.webcam.frame_rate`, as `source.synthetic.frame_rate` and `source.samples.frame_rate` are. The `source.webcam` command takes `device` and `frame_rate` for the same reason (it took `index` and `fps`). The label of the first stays "Camera". `width`, `height` and the size group stay as D383 has them. No alias for the old names ([D63](063-no-backward-compatibility.md)); all are `changing`.

**Not done:** moving the webcam's device and size under the per-camera settings (`source.<kind>.camera<N>.*`) with the rig; that waits for the rig and source steps (#72, #73).
