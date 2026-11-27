# D93. A headset's world keeps gravity's up and zeroes only the heading at rest

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.11](../spec/PLUGINS-SPEC.md#811-frames-and-references)
- **Was cited as:** PLUGINS-SPEC 8.11 decision 2 (before the log)

Open question 2 of 8.11, answered: gravity's up, the heading zeroed at rest. The head's pitch and roll are relative to gravity (what counter-roll and the otoliths care about), its yaw relative to where the subject faced at rest. Varjo's tracking space is taken to have gravity's up: to check on the headset (still to check on a real one). A desktop's world is the screen's, as 8.5 had it (since then the rig's: the head's axes facing the screen squarely; nothing to zero).

The zeros are applied by rotations, never by subtracting angles: relative = rest⁻¹ × now, then its Fick angles, exact for any rest posture, pitched or rolled (VARJO-SPEC question 9, the head reference with a tilted rest posture); this replaced subtracting yaw, pitch and roll. In the spec now: a tracker's head in the world is Rz(−heading at rest) × its pose, its position less the one at rest turned the same way.
