# D523. Units of settings: seconds, millimeters at the eye, pixels for filters, one spelling

- **Date:** 2026-11-27
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head), [DPI-SPEC 8](../spec/DPI-SPEC.md), [plugins.md](../plugins.md), [interfaces.md](../interfaces.md)
- **Related:** [D175](175-the-largest-pupil-is-the-iris.md), [D382](382-the-pupils-size-as-two-radii.md)

**The decision** (the PI, 2026-11-27, issue #85, built in #96): a setting's unit cannot change once it is stable (#80), so it is decided before the marks.

- **Every duration and window is in seconds, except exposure and `live_spin`, which stay in ms** ("camera times people think of in ms"): the slip's, the DPI center's and the smoothing's windows move from ms to s (`pipeline.head.slip.window` 2 s, `pipeline.dpi.center.window` 2 s, `pipeline.gaze.smooth.window` 0.02 s). A step that reads the past or ahead through a setting of its own (`reads_past_setting`, `reads_ahead_setting`) names it in seconds; the declaration's own `reads_past(ms)`, the sidecar's `lookaheads` (`past_ms`…) and `exposure_ms` say their unit in their names and stay. The output `smoothing/gaze.window` follows its setting (s). `oi/face/detection.process_time` stays ms (a duration the face step measures, not a setting).
- **Sizes that describe a thing at the eye are in mm,** through the scale the globe in view gives (`eye_scale`, `GlintSearch::mm_per_px`: the head's pose, the calibration's, the slip's, else the rig's where it expects the eye; none: no limit): the glints' smallest and largest diameter, the pupil's smallest radius, DPI P4's smallest and largest diameter, the P1 exclusion and the edge margin.
- **Their defaults** are what the pixels were, at the camera the defaults were made for, the rendered source's (6 µm pixels, an 8 mm lens, 59.6 mm to the pupil: 0.0447 mm a pixel): 1.5 px → 0.067 mm, 40 px → 1.8 mm (the largest glint and the P1 exclusion), 4 px → 0.18 mm (the pupil), 0.5 px → 0.022 mm and 3 px → 0.13 mm (P4). A profile's own numbers were converted at its own cameras: the five-camera profiles' 40 px (close-up, 0.0188 mm a pixel) and 15 px (side camera, 0.0531) are 0.75 and 0.8 mm; the DPI profiles' P1 and P4 sizes at the DPI camera's 0.0255 mm (rendered, realistic) or 0.0693 mm (synthetic, basic) or the default rig's 0.0171 mm (binocular). The center-eye command takes the pupil's smallest radius at the rig's scale for its camera.
- **Image filter kernels stay in px,** with the unit stated: `pipeline.pupil.blur`, `pipeline.glints.blob.blur`, `pipeline.dpi.blur`, `source.rendered.blur` suppress sensor noise, which is per pixel.
- **One spelling per unit:** `gray level` (the noise settings said `gray levels` and nothing). `MB` is binary, 1,048,576 bytes (`recording.keep_free_mb`, #62), stated in docs/interfaces.md with the other units.

**Not taken.** Keeping px for the glint and pupil sizes ("px is so arbitrary"); a conversion of old profiles (rebuild mode: the values are rewritten in the built-in profiles).
