# D196. Kappa a turn fixed in the eye; Listing's law

- **Date:** 2026-11-19
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5](../spec/PLUGINS-SPEC.md#85-the-basic-sets), [PLUGINS-SPEC 8.5.1](../spec/PLUGINS-SPEC.md#851-torsion-from-the-iris-pattern)

**Kappa a turn fixed in the eye; Listing's law** ([8.5](../spec/PLUGINS-SPEC.md#85-the-basic-sets), [8.5.1](../spec/PLUGINS-SPEC.md#851-torsion-from-the-iris-pattern)): the eye turned as Listing's law says for its line of sight, then its torsion about it, kappa from the line of sight to the pupil's axis in every position; back from the pupil's axis exactly; torsion the deviation from Listing's law; gaze and torsion read from one orientation, the measured torsion in it (the PI: "Yes, start with kappa", "Listing's law"). It was an offset of the Fick angles: gaze up to 0.8° off at 30° up. Built.

From PLUGINS-SPEC 8.5: kappa as an offset of the Fick angles, as it was until 2026-11-19, put gaze up to 0.8° off at 30° up and torsion 0.4° (the PI: *"Yes, start with kappa"*, *"Listing's law"*). Kappa is now a turn fixed in the eye (`eye_orientation()`, `kappa_turn()`; back from the pupil's axis, `line_of_sight()`, exactly in a few iterations).
