# D324. Fixed values are plugins: Head fixed and Gaze (fixed gain)

- **Date:** 2026-11-08
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head), [PLUGINS-SPEC 8.8](../spec/PLUGINS-SPEC.md#88-one-target-and-a-model-from-the-start)

**Fixed values are plugins**: what a setup doesn't measure comes from a step's settings, so what depends on it works. *Head fixed* (whole-frame step: the pose and distance set, for a chin rest) and *Gaze (fixed gain)* (calibration: pixels per degree and one look at the center). Later: a typed model, fixed eye regions. (*Gaze (fixed gain)* is gone: one target and a model from the start, 2026-11-11, PLUGINS-SPEC 8.8.)

Revised by [D73](073-every-calibration-has-a-default-model.md).
