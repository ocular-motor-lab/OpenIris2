# D300. A light has a direction and a beam, like a camera; no per-camera light lists

- **Date:** 2026-11-27
- **Who:** the PI; Claude for the choices below that were left open (issue #72)
- **Spec:** [PLUGINS-SPEC 8.9.1](../spec/PLUGINS-SPEC.md#891-the-lights), [PLUGINS-SPEC 8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft), [PLUGINS-SPEC 8.15](../spec/PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft), [RENDERED-EYE-SPEC 6.2](../spec/RENDERED-EYE-SPEC.md#62-the-rigs-cameras-and-lights), [UI-SPEC 13.3](../spec/UI-SPEC.md)

Answers what [D299](299-rendered-eyes-draw-the-rigs-cameras.md) found: with every camera drawing every light and each light turned toward the eye drawn, the
other eye's light lit this eye as an eye's own light does (a second reflection, a differently lit face), and five tests measured with one light per camera
moved. The PI: *"lights need a direction! like the cameras"*, and not a list of lights per camera.

A light in `rig.lights` is "x y z yaw pitch beam": its place as before, its **axis** in the cameras' convention (Fick angles with the subject's signs, 180 and 0
facing the subject) and its **beam**, the angle about the axis at which its intensity is half (1 to 89 degrees, 37 by default: the renderer's cos^3 falloff).
A light reaches an eye by its intensity at the angle between its axis and the eye, cos^n with half at the beam, and not at all behind it.

**Only the angles are stored.** The PI wanted a light to be aimed by a choice (at the left eye, at the right eye, at the point between the eyes, custom) and then, for
everything but the interface, "the angles are what matters": the choice is a helper of the Rig tab. Choosing an eye writes the yaw and pitch that point at it from the light's place, at the
typical head's eye (never the subject's measured one: the rig is the setup's, the eye model the subject's); the control shows the choice the stored angles match, else custom; moving
a light that shows an eye re-aims it. So no setting holds a choice, the rig is decoded as it was, and a recording or a calibration has nothing to special-case. The computation (`aim_angles`,
`aim_target_of`, `AimAt` in `rig.hpp`) and the control (`draw_aim_control`) are small and shared, for the cameras to use in the camera step (issue #78, not built here).

- The rendered eyes draw every light for every camera, each with its own fixed axis and beam, not turned toward the eye of the scene. The reflections of
  a light in the cornea and the lens are scaled by the beam toward the eye (the truth has none for a light whose axis the eye is behind).
- The profiles' lights are aimed as the offers did: each at the eye of the camera its LED belonged to (the nearer eye for an LED two cameras share; the point between
  the eyes for the one LED of a camera for both eyes and for the bar), beam 37, written as the angles. The generator of the other eyes' profiles does the same.
- A light added by hand in the Rig tab starts at the last one's place, pointing at the nearer eye, with the last one's beam (Claude's choice, for the PI to confirm), and the
  tooltip says so.
- The old form of three numbers is not read: a profile with it has no lights until it is written again (`OPENIRIS_WRITE_RIG_LIGHTS` on a copy of a folder of profiles
  aims each at the nearer eye).
- The engine's glint prediction is as it was: it predicts every light and a light with no spot has no glint. A test of whether a light reaches an eye belongs to the glint
  work (#12), which is the next piece.

**What the directions did to the rendered tests (the beam 37° the profiles have).** Sixteen tests that passed with every light equally bright on every eye fail, all on the
rendered goggles or the DPI bench: the eye model's grid and what is built on it (*a grid on rendered eyes, the iris not read*, *the head in the rig*, *parallax*, *tracking the slip*,
*drift correction*, *the eye model placed by hand*), the three torsion tests, `camera.center_roi`, `eyelids.edges` (a timeout), the glint stage's several-lights and interface tests and the three DPI
tests that calibrate or track. The cause is the other eye's light. Aimed at its own eye, it reaches this eye 49° off its axis in the goggles (0.27 of its intensity) and 11° off
in the DPI bench (0.95): a second reflection that is dimmer, which the glint step finds in some frames and not in others, and a face lit unequally. Before, each light was turned toward every eye and the
pair was equal. The DPI P4 is the brightness-weighted center of its spots, so a pair that is not equal moves it: with the DPI bench's two lights aimed at the point between the eyes,
which lights each eye equally, the DPI calibration tests pass.

A light's beam is the LED's, and how near it is to the eye matters, so the beam was varied alone (every light of every profile and the default set to the value; nothing else changed) over the
tests that failed at 37°: at 15°, 13 of the 17 still fail; at 60°, 5 (torsion with the goggles rolled far, the eye model placed by hand, the DPI one-target test, the DPI goggles' tracked test, the DPI
eye model against the regression it replaced); at 89°, 2 (the glint stage's several-lights test, the DPI eye model). The whole suite at 60° has those 5 and the ones that fail without these changes
(the crash-log pair, *following the head*, the omlab one). The threshold-bound tests (`camera.center_roi`, the torsion ones with lids) pass at 60° and at 89° with no
change to the pupil threshold. The default stays 37° and the profiles carry it until the beam is chosen.
