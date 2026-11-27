# D377. A camera's rig numbers are in its block of the Settings view, under Place and lens

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [UI-SPEC 13.2](../spec/UI-SPEC.md#132-the-settings-view)
- **Was cited as:** UI-SPEC 13.7 decision 4 (before the log)

**A camera's rig numbers are in its block** in the Settings view, under *Place and lens*, as in its card in Rig (the PI's answer 4, 2026-11-14; in the first version it was already written "as in its card in Rig (the PI)"). The block is titled with what the camera sees and its sensor; it holds what the camera sees (`rig.camera<N>.sees`), the region of each eye it sees (`eyes.<eye>.*`), the source's settings for that camera (`source.<name>.camera<N>.*`), and last *Place and lens*: the camera's rig numbers (`rig.camera<N>.*`: what it's fixed to, the mirror, its place, the lens).

The group that holds the blocks was first called *Cameras* (the source's own settings, then a block per camera), with the calibration's screen (`calibration.display.*`) under Calibration, and the rig's other numbers (the distance between the eyes, the lights and what they're fixed to) and the System tab's groups in groups of their own at the end. In the second round of the review (the same day, 2026-11-14, the PI: one group called Rig, as Settings, Rig has it) it became one group, **Rig**: the source's own settings, a block per camera, then the lights and the screen; the System tab's groups left the view ([D374](374-profiles-no-longer-choose-the-adjust.md)).

Part of [D375](375-settings-for-anyone-profiles-plugins-system.md).
