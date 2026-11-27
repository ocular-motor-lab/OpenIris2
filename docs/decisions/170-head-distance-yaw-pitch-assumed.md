# D170. The head's distance, yaw and pitch are typed in or assumed

- **Date:** 2026-11-17
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)
- **Was cited as:** PLUGINS-SPEC 8.12 decision 11 (before the log)

**The head's distance, yaw and pitch are typed in, or assumed:** the distance is the screen's (`rig.screen.distance`, and the rig's distance from each camera); yaw and pitch are 0 for now (typed in later, when a setup needs them).

Written 2026-11-17 with the screen's distance as `calibration.display.distance`; the screen became the rig's (`rig.screen.distance`) on 2026-11-22. So the head's forward distance is not measured: each eye is placed on its camera's line of sight at the screen's distance as the rig says ([D171](171-head-place-and-roll-from-eyes.md)), and the head's yaw and pitch are 0. Typing in the head's distance, yaw and pitch is *not built*: it waits for a setup that needs it. The slip does not measure forward and back, yaw or pitch either (the slip's data structure holds six numbers and `head.slip` measures three: left, up and roll; [D178](178-the-globes-in-3d-rigid-with.md)).
