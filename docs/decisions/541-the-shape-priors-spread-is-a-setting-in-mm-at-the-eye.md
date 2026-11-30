# D541. The shape prior's strength is a spread in mm at the eye: `pipeline.pupil.harmonics_spread` replaces `harmonics_prior`

- **Date:** 2026-11-29
- **Who:** the PI (#99, asked whether the prior's pixels were right: "make it mm, thanks")
- **Spec:** [SPEC 10.2](../spec/SPEC.md#102-pupil)
- **Revises:** [D534](534-the-pupil-shape-is-fitted-harmonics-of-the-radius-in-a-new-output.md) item 2
- **Status:** built (#99)

**What was wrong.** D534's prior was a precision in the fit's px⁻² (0.8 at order 2, per 32 angles, against 1 for each ray seen): a spread of 1.1 px at order 2. A size at the eye is in mm, by the globe's scale (D523, the PI's rule of 2026-11-26), and a pixel is a different size on each camera, so the same setting held a small pupil looser than a large one and a Varjo's pupil tighter than a webcam's.

**The decision.**

1. `pipeline.pupil.harmonics_spread` (0.05 mm, 0.005 to 5) is the spread of the ellipse's amplitude (order 2) the fit expects, in mm at the eye, in pixels by the scale of the globe in view (`px_at_eye`, as `min_radius` and `lid_margin`). The prior's precision is its 1 / spread², an edge point being taken as good to about 1 px: that is what the data's unit weight has always meant. 0.05 mm is the 1.1 px it was, at the scale the defaults were made at (`kSizeDefaultsMmPerPx`). A smaller spread pulls toward round harder; the largest, 5 mm, is no pull (no longer a 0).
2. **No scale at the eye** (no pose, no calibration, no rig): the 1.1 px the prior was; it is said in the setting's help and nowhere else is a guess made.
3. `harmonics_decay` is as it was, and now says what it does to the spread: the spread at order k is the spread at order 2 times (2 / k) to the power of half the decay.
4. The prior is **in mm and not relative to the pupil's radius** (both were offered; the PI chose mm): the spread does not grow with the pupil's size. A real pupil's departure from round partly does (Wyatt 1995: its form is the person's and changes with its size), which the later, calibrated prior per size is for.
5. No alias: `harmonics_prior` is gone from profiles' settings (none set it), the docs and the spec.

**Not decided here:** a prior learned from the person's own frames, with a mean other than round (it has a direction, so it would be kept in an eye-fixed frame and turned into the image's by the camera's roll, the torsion and the view: the spread itself is rotation-free as it is).
