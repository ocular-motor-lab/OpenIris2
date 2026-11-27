# D127. Every eye's place is three numbers, in every rig, and the head's roll is not forgotten

- **Date:** 2026-11-15
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)
- **Was cited as:** PLUGINS-SPEC 8.12 decision 9 (before the log)

**Every eye's place is three numbers, in every rig:** sideways, up and down, and depth all matter, some more than others (part 1b), and the head's roll, which moves one eye up and the other down, is not forgotten.

It answered the first draft's question 4 of [8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head), "The eyes' places in a headset": whether the IPD alone is enough, or the eyes also sit higher, lower, nearer or farther (the eye relief) than the headset's eye boxes. All of it: three numbers per eye in every rig, a headset's too. The PI, of the head's roll: *"that moves one eye up and the other down"*.

What matters most, as the draft of 2026-11-15 worked it out. *Sideways:* each eye's horizontal direction to a target (3 mm at 60 cm: 0.3°). *Up and down, one eye against the other:* the head's roll, a head tilted in a chin rest or a headset tilted on the face. 5° of roll puts one eye 2.7 mm up and the other 2.7 mm down: each eye's vertical direction to a target is 0.26° off at 60 cm, in opposite directions, an apparent vertical vergence of about 0.5° if it is left out, as large as the deviations some studies measure. The roll also turns the head's frame against the rig's (the open question 5 of 8.12). *Depth:* for the targets, little (10 mm at 60 cm changes the angles about 2 %); for the cameras, the most: the eye's distance sets the pixel size at the eye, and so a one target's gain (10 mm nearer a camera at 50 mm is 20 %).

Tested (`test_parallax.cpp`): the geometry, 0.52° apart vertically for a head rolled 5°. Related: [D171](171-head-place-and-roll-from-eyes.md) (the places come from the eye models).
