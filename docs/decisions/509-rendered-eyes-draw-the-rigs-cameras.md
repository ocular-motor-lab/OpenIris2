# D509. The rendered eyes draw the rig's cameras and lights, handed to them at Start; every camera draws every light

- **Date:** 2026-11-26
- **Who:** the PI ([D289](289-simulators-take-eye-and-rig-from-settings.md)); Claude for the choices below that 8.15 did not make, for the PI to confirm (issue #72)
- **Spec:** [PLUGINS-SPEC 8.15](../spec/PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft), [RENDERED-EYE-SPEC 6.2](../spec/RENDERED-EYE-SPEC.md#62-the-rigs-cameras-and-lights), [UI-SPEC 13](../spec/UI-SPEC.md)

Step 2 of 8.15, second half: the rendered source keeps no arrangement of its own. `open()`, which Start calls, hands it the rig as a value
(`hand_rig`); it draws that until the next Start. The settings `source.rendered.setup`, `rig`, `eye`, `lights` and the custom cameras' and LEDs'
(about 120) are gone; the presets stay in code for what draws without a tracker.

Choices 8.15 did not make:

- **How it is handed over:** through `open()` (least invasive: Start already calls it, and no source interface changes). A source that
  was never opened and is asked for a picture (an idle *Center eye*) takes the rig the first time; a source built from params alone (a tool,
  a test) draws those params.
- **Sensor size:** each camera draws at the rig's `sensor_width|height`; `source.rendered.width|height` stay as the sensor of a camera whose
  rig entry gives none (a camera added in the Rig tab has 0), so the three places of the sensor size (8.15) are still three.
- **Limits:** 8 cameras (the rig's most; the renderer's was 6) and 8 lights; a rig with more lights is refused at Start with the number.
- **A camera that sees no eye** (`sees` is scene, face, nothing…) shows the sensor's noise on black.
- **`source.rendered.eye`** (the eye of a one-eye rig) goes with the rig presets; the rig's `sees` says it.
- **`ipd` places no camera:** the subject's eyes are the world's, the cameras are where the rig puts them.
- **`led_radius`** stays the world's, one for all lights; the profiles whose presets had other discs carry it (the bar 5 mm, the camera
  for both eyes 6 mm, the DPI bench 5 mm).
- **Camera names** follow what each draws (*rendered left eye*, *rendered camera 3*) rather than the preset's role.

**Every camera draws every light** (8.15): the rig has one list of lights, and a rig that has a light by each eye's camera has both lights in
each camera's picture, the other eye's reflected in the cornea too, and the light on the face is different (the power of all the lights together is
the same, shared among them). Tests measured with one light per camera moved; the PI's direction was to update the tests to find both lights where
they measure glints:

- The DPI tests on rendered eyes compare what the tracker finds with the lights' pattern in the truth (the mean of the P1s that show, the mean of
  their P4s), as the eye model does (`glints_center`); the DPI bench has one light now (D300), so its pattern is that light's: *the tracker with its profile follows P1 and P4* and *P1 and P4 looked for where the eye model
  puts them* pass at their original tolerances (P1 within 0.08 px, P4 within 0.05 px).
- *DPI on the goggles' rendered eyes, tracked* sets the glint step to keep one glint (`max_count` 1, the glint work's, #12) and compares each glint found
  with the nearest light; in some frames the step returns none with a light showing, and the test fails there. Not retuned.
- *`camera.center_roi` on rendered eyes* and *torsion with the goggles rolled far* do not measure a glint: with two lights the picture is lit
  differently (the face is brighter, a second reflection lies on the iris), and the pupil threshold of 60, which the profiles without one had, lets the shaded
  lids join the pupil's dark disc: the pupil search from the full frame lands on the lashes, and the iris torsion's error is 0.38 deg where it was under 0.15.
  **The pupil threshold of the profiles that had none (one camera per eye, one camera on one eye, and the other eyes' profiles made from the first) is 40**,
  as the three-camera and five-camera rendered profiles have it; choosing the threshold from the picture is issue #77. What the lights' directions
  ([D300](300-a-light-has-a-direction-and-a-beam.md)) did to these and other tests is there.

When the glint work (#12) gives each camera the list of lights it sees, those are indices into the one list.
