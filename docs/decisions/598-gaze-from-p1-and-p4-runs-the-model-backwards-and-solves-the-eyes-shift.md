# D598: gaze from P1 and P4 runs the model backwards on the two as separate measurements, and solves the eye's shift with the line of sight

- **Date:** 2026-12-03
- **Who:** the PI ("P1 (glints) and P4 are always separate entities"; "our lights are not collimated"; "the slip is calculated within the eye model calibration; how it is used, later"; "perfect"); built on `claude/p4-in-core`
- **Spec:** [P4-SPEC 9](../spec/P4-SPEC.md#9-gaze-from-the-eye-model), [PLUGINS-SPEC 8.8.2](../spec/PLUGINS-SPEC.md#882-p4-in-the-eye-model)
- **Revises:** [D590](590-p4-joins-the-eye-models-one-fit-the-second-stage-takes-what-is-left.md) (gaze was the line of sight whose P4 − P1 the fitted eye shows, P1's weight 1: "the head moves both alike")

**Found.** The head moves P1 and P4 alike only for a light at infinity. The rig's lights are tens of mm from the eye, and the model that predicts P1 and P4 (`p1_at`, `p4_at`) already has their real places, so a
shift of the eye moves the two by different amounts, which the model knows. P4 − P1 with P1's weight at 1 left the head's drift in gaze (0.44° and 0.29° at (3°, −2°) after the head moved 1.5 mm left and 1 mm down,
on the rendered eyes) and threw away the model's own weights.

**Decided.**
- **Gaze is the fit's model run backwards on one frame.** P1 and P4 are two measurements (two residuals each), weighted as the fit weights them (P1 0.1 px, P4 0.19 px: `kNoisePx`, `spread_px`), and the
  line of sight (h, v) is solved with the eye's shift across its camera's view (mm, along the image's x and y): four numbers from four, by the shared fit with priors (`fit_with_priors`), the shift with a normal
  prior 10 mm wide (`kShiftPriorMm`, the width of the rig's tolerance on one eye's place) that keeps it well-posed and says nothing of how far a head is likely to move. No P4 − P1 enters.
- **The shift is the slip as this calibration calculates it:** how far the eye is from where it was placed (the head pose's place and the calibrated one), per eye, with its spread. It is returned by `eye_p4::gaze`
  (`Solved`) and **not output and not read by anything yet**: how it is used (the slip box, following the head, the ROI, a regression's invariance) is to be thought through later (the PI).
- **The eye is taken as it is placed** (the head step and the slip, as before); the solve does not move it.

**Measured** (rendered eyes, the synthetic DPI rig, realistic): the head drift 0.05° (left) and 0.08° (right) at (3°, −2°) after the head moved, 0.11° before it (one run; 0.44° and 0.29°, 0.10° and 0.12° with
P4 − P1); the model against the regression within the grid 0.23° against 0.20°, beyond it 0.14° against 0.27° (one run; the check passes with 0.02° to spare, the run-to-run variation D590 measured is 0.21° to 0.25°).
A direct test (`tests/test_eye_3d.cpp`) gives back the turn and the shift to 0.02° and 0.02 mm with a light 25 mm from the camera.

**Left for later.** The shift's output and its name; the slip for the pupil and glint modes (the same solve, with the pupil and the glint as the two measurements); one input setting for the three modes
(pupil, pupil and glint, P1 and P4); the pupil's part in the P1/P4 fit (the globe's place only, or out); the binocular combination of the two eyes' shifts into one head move; `place()` and `center()` still
use P4 − P1.
