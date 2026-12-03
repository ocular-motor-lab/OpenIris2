# D592: The rendered eyes' free movement converges on the screen at the rig's distance

- **Date:** 2026-12-03
- **Who:** the PI ("our simulator of eye movements does not converge on the screen?... I think it should, otherwise it is very confusing"; "make the free motion converge at the rig's screen distance")
- **Spec:** [RENDERED-EYE-SPEC](../spec/RENDERED-EYE-SPEC.md) (the movement), [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md)
- **Revises:** the rendered eyes' free movement as "targets at infinity, no vergence" (both eyes the same angles). [D246](246-the-simulated-subject-once.md) already had the eyes converge on a calibration's targets.

**Found.** After a calibration the Calibrate tab drew each eye's line of sight from its own place to the screen. The rendered eyes moved freely with the same Fick angles in both, which are parallel lines of sight, so the left, right and conjugate dots stood about half the eye spacing over the distance (2.8° each side at 614 mm) apart, with a good calibration.

**Decided.**
- **The free movement's (h, v), the same sines and steps as before, is the direction from between the eyes to a point on the screen at the rig's distance** (`rig.screen.distance`, read when the source starts); each eye turns to it from its own place (`eye_target`), as it does to a calibration's target. At 600 mm the eyes differ by about 3° each way in h, nothing else about the movement changes.
- `RenderedEyeParams::look_distance_mm` holds the distance; infinity (the default for a caller that does not read the rig) keeps the old parallel movement. Only the rendered eyes' source reads the rig; the synthetic eyes keep their own pixel vergence, and the simulated Varjo is not touched.
- The simulated subject's tremor and the targets' behaviour are as they were.

**Changes under the PI's eyes (not silent).** Every recording or run of the rendered eyes with free movement has each eye's angles 3° apart in h, each toward the other, in place of equal; the pupil's pixels in each camera move accordingly. The 0.2 fixtures are not touched, and every fixture test passes. The rendered-eye parameters default to the rig's default screen distance, so the tests that work out the truth from default parameters agree with the source; one test (the camera's rig as of Start) moves the camera 25 mm and now asks for a pupil shift above 1 px, not 5, since the converged eye shifts less in the picture.
