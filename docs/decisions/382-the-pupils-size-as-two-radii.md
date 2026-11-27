# D382. The pupil's size is two radii: min_radius replaces min_area

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [UI-SPEC 13.3](../spec/UI-SPEC.md#133-setting-controls)

**The pupil's size as two radii** (the PI, in the review of the Settings window): `pipeline.pupil.min_area` (px²) became `pipeline.pupil.min_radius` (px), default 4 (the 50 px² it was is a radius of 4.0 px), so that the pupil's size range is one range whose two ends are both radii (before: a minimum area and a maximum radius).

With no conversion, everything that names `min_area` changed with it: the pupil stages and Center eye (which finds the eye with them), the preview shorthands (*size-area* went: one range, both ends radii), the tests, the Python client's test, the docs. A profile that sets `min_area` reports it as unknown. The commit that made the change says it plainly: *"min_radius replaces min_area"*.

Also in [D375](375-settings-for-anyone-profiles-plugins-system.md), which gives `min_radius` and `max_radius`.

Revised by [D175](175-the-largest-pupil-is-the-iris.md) (the largest radius went: the largest pupil is the iris).
