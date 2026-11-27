# D217. Without a target, straight ahead is the eyes' median gaze, along the rig's forward axis

- **Date:** 2026-11-21
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.8.5](../spec/PLUGINS-SPEC.md#885-one-fit-several-kinds-of-evidence-draft)

A drafted rule of [8.8.5](../spec/PLUGINS-SPEC.md#885-one-fit-several-kinds-of-evidence-draft) (not built). From eye movements has no target, so nothing says the direction both eyes share (the cameras' shared turn, held in the binocular fit: [D214](214-joint-fit-holds-what-data-cannot-tell.md)). The PI: *"the only fallback is the average, I think. Assume the average is along the axis expressed in the rig"*, the same convention as `gaze.iris`'s whole file. So when nothing in effect gives that direction, straight ahead is the eyes' median gaze, along the rig's forward axis, set as the cameras' shared turn; gaze then reads its own basis, *movements*, until a target gives the direction. It fails where the task biases the gaze (a screen below the eyes, a monitor aside): a target corrects it ([D216](216-each-procedure-updates-what-it-determines.md)).
