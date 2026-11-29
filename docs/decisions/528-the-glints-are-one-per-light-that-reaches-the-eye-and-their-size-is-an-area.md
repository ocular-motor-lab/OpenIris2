# D528. The glints are one per light that reaches the eye, and their size is an area

- **Date:** 2026-11-28
- **Who:** the PI (#53, #101); Claude for the choices below that were left open
- **Spec:** [SPEC 10.3](../spec/SPEC.md#103-glints), [PLUGINS-SPEC 8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens), [PLUGINS-SPEC 8.9.1](../spec/PLUGINS-SPEC.md#891-the-lights), [outputs/README](../outputs/README.md), [oi/glints](../outputs/oi/glints.json)

The PI, 2026-11-28, before `oi/glints` is promoted (#53): *"Size is area in px2 of the original image even if measured in a resampled image. Numbers will be rescaled appropriately. Numbers could be more than 8 in total. Lights that an eye does not see. Outside of the beam. Don't get searched for in the pattern and don't get recorded."*

- **A glint's `size` is its area, px² of the sensor's frame** (after the camera's rotation and flip), the unit and meaning of `oi/pupil/size`'s `area`; it replaces the equivalent diameter
  (px). The number is the area of the ellipse with the same second moments as the reflection's light above the threshold, π/4 × major × minor: a uniform disk of diameter *d* is π/4 *d*²,
  so the old number *d* gives the new one exactly (`GlintSpot::area`; the masks of the torsion and the lids take the radius back, `glint_radius`). The glint stage measures the frame's own
  pixels (`up` sub-samples each pixel in the same coordinates), so its factor is 1; a step that measures a resampled image multiplies by the square of the factor (original pixels per
  measured pixel), which the definition says. The glint step's `min_diameter` and `max_diameter` (mm at the eye) stay what they were, widths (the narrowest and widest the spot is), and their help says so: renaming
  them to areas would filter by another quantity.
- **The number of glints is the number of lights that reach the eye, not a capacity of 8.** The definition's list has `"capacity": "lights"`: room for an item per light of the rig, and the rig is
  limited to `kMaxLights` = 32 (`rig.lights` refuses more; the Rig tab's Add greys). A sample is a fixed block per output, so a ceiling remains, but it is the rig's, stated once, not the output's. The
  shared memory's record is 512 fields wide (it was 256): the glints of 32 lights in each eye are 192 columns.
- **A light reaches an eye when the eye is within its beam** (`lights_reaching`, `rig.hpp`): the angle between the light's axis and the direction to the eye is at most the beam, the angle about the axis where the
  intensity is half. The eye is where the rig expects it, the center of the typical head's eye (`usual_eye_places`, `EyeView::place`), so the answer is the rig's alone and the
  recording's columns can be worked out from the settings. (The pupil, `aim_place`, was tried first: the generated profiles of the other eyes aim their LEDs at the center, and an LED 12 mm from its eye was then
  54° off the pupil's direction, outside the beam of its own eye. The center keeps every LED on its own eye, 0 to 12° off, in each shipped profile.) *Claude's reading of "outside of the beam", for the PI to confirm:* the beam is the rig's one number for it, so the edge is the
  half-intensity angle, a hard edge in a falloff that has none (cos³ at 49° is 0.29, a dim light that still makes a glint). Of the shipped profiles: the goggles' one-camera-per-eye keeps each eye's own LED and drops the other's (45° off its axis);
  the three-cameras-per-eye keeps a second LED of each side on the other eye too (30°); the one-camera-for-both and five-camera profiles keep their one light for both eyes; the mouse's and the rat's generated pairs reach both eyes (23° to 25°),
  the marmoset's and the rhesus's only their own.
- **A light that does not reach the eye is neither looked for nor recorded.** The glint stage gives the model's pattern only the lights that reach the eye (the others have no place, so no search circle, no match,
  no overlay cross), and an eye has columns only for them, **numbered by the light** (`left_glints_3_position_x` is light 3: an eye's first column can be light 3). Slot k stays light k in the sample, so
  nothing that reads the glints changed; the recording's table leaves out the slots of lights that do not reach the eye (`FieldDef::by_light_*`, the definition's `by_light`).
- **Which columns an eye has depends on whether the lights are known:** while the glint step's `search` is `model` and the rig has lights that reach the eye, one column per light; otherwise (a blob search around
  the pupil, or no light reaches) the bright spots by nearness to the pupil, `max_count` of them (2 by default), numbered 1, 2 in that order, as before. The sidecar's column description says "light 3" or "item 2".
- **Kept, and said:** where the model cannot place the lights in a frame, or none of the arrangement fits a bright spot, the stage still gives the nearest bright spots (P1 is what the slip and the eye's center are
  found from), now in the columns of the lights that reach the eye from the first, one for each, claiming no light. The definition says so; it is what the stage did (slot 0), written down.
- **P4 mirrors the glint's format** (the PI, after the above): `dpi/p4`'s point is `position` (it was `p4`), as a glint's and `dpi/p4_predicted`'s, and its `size` is the area in px² of
  the sensor's frame, π/4 × major × minor (it was the equivalent diameter in px). The spot is measured on the frame's own pixels (the four times finer resampling is for its position only), so
  nothing is rescaled. The columns are `left_dpi_p4_position_x`, `left_dpi_p4_size`; `dpi/p4` is still a draft.
- **Not done:** the eye model's fit and the calibrations (`nearest_glint`, `GlobeInView::lights`) still take every light of the rig as a candidate for the reflection they predict, including one that does not
  reach the eye. In the shipped profiles that light's reflection is 0.25 of its axis's brightness or less at 51° and does not show above the threshold; a profile that wants the fit to leave it out is a follow-up.
