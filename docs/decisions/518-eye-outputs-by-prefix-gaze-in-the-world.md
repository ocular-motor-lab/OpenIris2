# D518. The outputs are named by what they say: eye in the head, gaze in the world, exact conjugate and vergence, record version 6

- **Date:** 2026-11-27
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 20](../spec/PLUGINS-SPEC.md#20-gaze-each-eye-both-together-and-vergence), [PLUGINS-SPEC 8.7](../spec/PLUGINS-SPEC.md#87-the-calibration-record), [SPEC 10.1](../spec/SPEC.md#101-core-measures), [UI-SPEC 6.1](../spec/UI-SPEC.md#61-trace-panels), [file formats](../file-formats.md)

**The decision** (the PI, 2026-11-27, issue [#94](https://github.com/ocular-motor-lab/OpenIris2/issues/94)):

- **A column's prefix says what it is about:** `head_` the head, `left_eye_` / `right_eye_` an eye in the head, `left_gaze_` / `right_gaze_` an eye's line of sight in the world, `gaze_` both eyes. Done as an ID rename, with no alias ([D63](063-no-backward-compatibility.md)): `oi/gaze/angles`, `direction`, `eye_orientation`, `reference` become `oi/eye/angles`, `oi/eye/direction`, `oi/eye/orientation` and `oi/eye/reference` (one per eye, another tracker's gaze in the head); `oi/gaze/world` becomes `oi/gaze` (`direction`, `h`, `v`). `oi/gaze/conjugate_angles`, `oi/gaze/vergence` and `oi/gaze/screen_point` keep their IDs; `oi/eye/center` (a draft, in the image) is not renamed. Varjo's own `varjo/gaze` becomes `varjo/eye`.
- **Gaze is always in the world frame** (gravity-fixed, z down): the head's orientation times the eye's line of sight in the head. With no head step in the profile the head is taken at its expected place (the identity); when a head step does not measure the head on a frame, the gaze on that frame is not measured. Every calibration that gives each eye's gaze gives it, and `smoothing/gaze` reads it. `oi/gaze/screen_point` follows it.
- **Both together and vergence are exact rotations.** `oi/gaze/conjugate_angles` is the half-way rotation of the two eyes (the normalized sum of their quaternions, not the mean of their angles) turned by the head, as Fick angles with a torsion `t` (NaN unless torsion is measured in every eye used). `oi/gaze/vergence` is the relative rotation of the eyes, `q_left · q_right⁻¹`, as Fick angles. They differ from the means and differences of the angles by a second-order term that grows with torsion and large angles: the demo clip's vergence differs by up to 7° in v.
- **The calibration record is version 6** (the frame of [D516](516-frame-is-x-forward-y-right-z-down.md)); a version 5 or earlier record is refused with a message and not read.
- **The Monitor's kinds:** *Eye horizontal*, *Eye vertical* (in the head), *Gaze horizontal*, *Gaze vertical* (in the world), *Torsion*, *Head*; the Calibrate tab's trail and the always-kept trace columns follow the eye in the head. Saccades and fixations keep reading the eyes in the head.

**Not taken.** An alias for each old ID, for a release: the rebuild takes none ([D63](063-no-backward-compatibility.md)). Gaze in the head's frame when there is no head step: two meanings in one output.

Revised by [D529](529-the-eye-position-outputs-simplified-before-the-first-batch-is-promoted.md): no gaze in the world (`oi/gaze`) and no world-frame conjugate; the conjugate and the vergence are in the head and have a Listing torsion; `oi/eye/direction` and the orientation's `euler` and `listing_torsion` are gone (the angles are `oi/eye/angles`); the Monitor has no *Gaze* kinds.
