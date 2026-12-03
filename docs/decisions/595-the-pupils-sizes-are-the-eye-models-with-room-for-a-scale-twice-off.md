# D595: The pupil's sizes are the eye model's, with room for a scale twice off; the setting went

- **Date:** 2026-12-02
- **Who:** the PI, asked whether the eye model's pupil range was used by either pupil step (it was not): *"I think the range from the model plus minus 30%? may be good then setting can go away … just in case we got the scale wrong"*, then *"so maybe account for 2x scale off ... not sure"*
- **Spec:** `docs/plugins.md` (`oi.pupil.centroid`, `oi.pupil_approx.blob`), UI-SPEC 13.3, SPECIES-SPEC, `docs/eye-populations/README.md`
- **Builds:** [D266](266-pupil-range-in-the-eye-population.md), whose range was to say "where the pupil step looks for it" and was not used for that
- **Revises:** [D382](382-the-pupils-size-as-two-radii.md) and [D175](175-the-largest-pupil-is-the-iris.md): `pipeline.pupil.min_radius` went, and the rays look past the iris

**Found.**
- The eye population has had the real pupil's smallest and largest diameter since D266 (`pupil_min`, `pupil_max`, over the globe's radius; for the human, 2.0 and 8.0 mm on a globe 11.4 mm in radius). Only the rendered eyes and the lens's check read them.
- The pupil steps' smallest pupil was a setting, `pipeline.pupil.min_radius`: 0.18 mm by default, the 4 px it was at the scale the defaults were made at, far under any real pupil. The five-camera profiles set their extra cameras' to 0.75 and 0.8 mm by hand.
- The largest pupil was the iris (D175): the rays looked out to its radius, the subject's iris width over the pixel size at the eye.
- On the recording of D594, made with no chinrest and the head moving freely, the pixel size at the eye was 1.6 to 1.8 times off what the cameras gave where the iris had been measured (lenses of 259 and 297 px at 50 mm): the iris's radius came to 38 and 44 px, where the picture shows about 70, and the pupil's reached 43 px. The rays could stop short of the largest pupils' edge.

**Decided.**
- **The pixel size at the eye may be up to twice off, either way** (`kScaleOff`): a camera's distance or lens typed roughly, or an eye nearer or farther than where it was measured, with no chinrest, as on that recording. Both of the pupil's sizes leave that much room.
- **The smallest pupil** is the subject's kind of eye's (`subject.population`, `pupil_min`) as the cornea shows it, halved, in mm at the eye, by the pixel size there (the globe's, else the rig's). The entry is the real pupil, and the camera sees the entrance pupil, `cornea_magnification` times as wide (1.13 for the human). For the human it is 0.57 mm in radius. Halved also covers a pupil seen at an angle, whose area is smaller.
- **Only from a scale someone gave.** With no scale, or with the view's camera not known (`CameraKnown::None`: the default camera a rig starts with, an 8 mm lens on 3.45 µm pixels 50 mm away, which nobody typed in or measured), the smallest pupil is 1 px, as `px_at_eye` has it: "never a guess". A tracker with no profile runs the synthetic eyes, drawn at 0.069 mm a pixel, through that default camera, which says 0.021: 3.3 times off, past the room above. Its 28 px pupils came out as none in the tests that run one (the shared memory's, the client's traces, the sample codec's, the frame-set steps') until the floor waited for a known camera. A profile types its cameras in; the recording of D594's were measured by the iris.
- **Both pupil steps** read it (`oi.pupil_approx.blob` and `oi.pupil.centroid`): the first pass where it read the setting (its candidates also need 3 % of the picture's width, D594), the centroid as the smallest area it takes for a pupil.
- **The largest stays the iris (D175), and the rays look twice as far.** Seen through the cornea, the human's largest pupil is 9.1 mm across, inside the iris (11.8 mm); with the room asked for first (30 %), 11.8 mm, the iris's own width, so the iris stays the bound. A ray stops where it leaves the pupil, so looking farther costs only on a ray that finds no edge, and in the smoothing's window (pipeline.pupil.blur), which grows with it.
- **`pipeline.pupil.min_radius` went.** A file that names it (a profile, a settings file or a recording of release 0.2) loads without it and with no problem: the settings keep a short list of settings that went on purpose (`kRetired`, settings.cpp), and loading skips them. Any other setting nobody has is still a problem. (D382 reported the `min_area` it replaced as unknown; the fixtures of a release must now load with none.) The three five-camera profiles lose their four values.

**First asked, then widened.** The PI first asked for 30 % each way; a scale off by 1.8 times was then on the table, and 30 % covers 1.43 at most.

**Not changed.** `find_pupil` (Center eyes) reads no setting and no scale (D583): its sizes stay shares of the picture.
