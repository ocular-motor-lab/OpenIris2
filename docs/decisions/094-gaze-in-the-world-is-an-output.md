# D94. Gaze in the world is an output whenever the head's pose is measured

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.11](../spec/PLUGINS-SPEC.md#811-frames-and-references), [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)
- **Was cited as:** PLUGINS-SPEC 8.11 decision 3 (before the log)

Open question 3 of 8.11, answered yes (the first draft marked it "new: VARJO-SPEC question 10"). Gaze in the world is an output, per eye and both together, whenever the head's pose is known (a headset, a webcam's face, a head tracker): the head's orientation times each eye's in the head. Not with a chin rest, where it would equal gaze in the head. The names were left for when it was built (for example `oi/gaze/world_direction` and `oi/gaze/world_angles`, with both-eyes forms as in 20.2).

Built as `oi/gaze/world` (per eye, a unit vector and its Fick angles), the 3D eye model's, when the eye's camera is on the head and the head is measured. *Not built:* with the cameras on the world (a webcam); both eyes together (20.2).

Revised by [D529](529-the-eye-position-outputs-simplified-before-the-first-batch-is-promoted.md): no gaze in the world is an output; the head's orientation and the eye's angles in the head say it.
