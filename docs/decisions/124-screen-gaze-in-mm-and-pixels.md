# D124. Gaze on the screen is in the screen's units: mm from its center and pixels, no degrees

- **Date:** 2026-11-15
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head), [PLUGINS-SPEC 9.2](../spec/PLUGINS-SPEC.md#92-sensors-are-sources-draft)
- **Was cited as:** PLUGINS-SPEC 8.12 decision 6 (before the log)

**Gaze on the screen is in the screen's units:** mm from its center and pixels, no degrees. [SPEC 9.2](../spec/SPEC.md#92-3d-frames-calibrated-data)'s screen frame says so.

It answered the first draft's question 1 of [8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head), "Gaze on the screen, in what units". Proposed, and accepted: the screen's own, mm from its center (x right, y up) and pixels (from the top-left), as before, and no degrees. Degrees on a screen need a "seen from where" (each eye, the point between them, the rig's usual place) and a formula (an arc tangent per axis, or a stimulus program's own: PsychoPy's `deg` is linear in pixels, its `degFlat` is not), while the head's angles already are the degrees: with the head where the rig puts it, the conjugate angles are zero at the screen's center. The converters ([SPEC 9.4](../spec/SPEC.md#94-converters)) give a stimulus program's own degrees from mm. SPEC 9.2's screen frame, which said "mm and degrees of visual angle", was changed to say mm and pixels. Related: [D109](109-head-gaze-zero-is-parallel.md).

Revised by [D529](529-the-eye-position-outputs-simplified-before-the-first-batch-is-promoted.md): gaze on the screen is in pixels of the display, y down, one `point`; no mm.
