# D205. The eye model in 3D, through the camera's lens

- **Date:** 2026-11-20
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens)

**The eye model in 3D, through the camera's lens** ([8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens), steps 1 to 3): `oi/model/eye` holds the eye's center, shape and kappa and the camera as the model has it (pose and lens) in the head's frame, the lights and, on the vector, the glints' offset; the center in the image, the pixel size and the camera's angles from the eye go. One fit with priors (`fit_with_priors`; settings `prior.*`) for the grid, one target and by hand; `fitted` lists what the data gave more than half of, `priors` each parameter's report. Gaze from the pupil's ray against its sphere, or the vector solved each frame; the camera moves around the eye as the head and the slip say. `center_k` and the k-based cornea measurement go: the glints' reflections measure the cornea directly. Readers not yet through the lens see the eye orthographically about where it is.

From PLUGINS-SPEC 8.5.3: the PI, 2026-11-20: *"wouldn't it be better to just use intrinsic and extrinsic matrices?"*; on the fits, *"I worry some parameters are not identifiable but maybe a way to deal with that is with strong regularizations that may be tunable. Distance to the eyes should go with the typed in value unless there is clear data contradicting"*, and *"for some parameters we have a very strong prior, for others we have a flat prior"*. The model replaced the eye model seen orthographically in the image (a center in px, a gain, the camera's azimuth, elevation and roll as seen from the eye, a pixel size), which moved in the image as the head moved: its center shifted, its camera's angles turned, its gain scaled with the distance.

It was built in four steps (2026-11-20), each leaving every test passing: (1) the eye through the lens and the fit with priors, tested against the rendered eyes; (2) the fits and gaze on the pupil; (3) the pupil-to-glint vector; (4) the readers ([D206](206-the-readers-through-the-eye-in.md)).

Step 1 (`Eye3D`, `eye_project`, `eye_pupil_axis`, `eye_model.hpp`; `fit_with_priors`, `prior_fit.hpp`): through the pinhole and back exactly (1e-9°). Against the rendered eyes (the goggles, 70 mm, the pupil refracted by the cornea), Le Grand's numbers as they are put the pupil within 2.9 px and its axis within 0.97°; fitted to a 5 × 5 grid of where the pupil shows (the center with its priors, the size, kappa), gaze within 0.16° over ±20° × ±15°, with no correction, against 0.74° for the orthographic model placed at the truth. The depth stayed with its prior (9 % the data's), the size was the data's (91 %): the camera is far enough that the two trade off.

Steps 2 and 3 (`gaze.eye_model`): the fits and gaze through the lens, on the pupil and on the pupil-to-glint vector (gaze from the vector solved each frame, Newton's method from the pupil's own axis). Each prior was a normal near its mean with Student's t's tail (4 degrees of freedom): the typed distance held unless the data clearly disagreed (an iris 40 % larger in the image than the rig's distance allows moved the eye there). On the bench's eyes in 3D, by hand and one target after it exact to 1e-3°; a grid with glints gave the cornea's share of the eye's size to 0.5 %, and the size and the depth as the priors split them 50 mm from the camera. The globe moved with the head and the slip, exact to 1e-12 px.

The fit as first built, each parameter with a prior (maximum a posteriori), the widths being settings (`calibration.gaze.eye_model.prior.<name>`) so a setup could trust what it knew; the six `prior.*` widths gave way on 2026-11-24 to a scale and fractions of it ([D271](271-the-eyes-priors-as-ratios-the.md)):

| Parameter | Prior | Width (default) |
|---|---|---|
| The eye's depth (forward) | where the rig says (its cameras' typed distances) | 2 mm: held unless the data clearly say otherwise |
| The eye's place across (left, up) | where the head model or a typical head has it | 10 mm |
| The eye's size (pupil distance) | 10.4 mm | 1 mm |
| The cornea's center | in proportion to the size | from the slip estimator's k when the glints show it (8.5) |
| Kappa | 5° nasal, 0 vertical | 2° |
| The camera's pose and lens | the rig's | held; a by-hand zero turns its axis; its center free when the rig doesn't give the sensor's size |

The figure of the eye model (`docs/images/eye-model.svg`, drawn by `openiris2-render --eye-model-figure`) was made as built on 2026-11-21.
