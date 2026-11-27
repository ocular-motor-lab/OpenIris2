# D112. The rig's eyes are approximate; their exact place is calibrated

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)
- **Was cited as:** PLUGINS-SPEC 8.12 decision 5 (before the log)

**The rig's eyes are approximate:** the rig shows where eyes usually are; their exact place is calibrated. The PI: *"the rig should indicate that the position of the eyes is approximately, eyes will never sit exactly there and exact position needs to be calibrated."*

What it answered (the first draft of [8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head), 2026-11-14): the rig took the eyes as exact. It said where an eye usually is, and its help said *usually*, but the drawing showed each eye as a point, nothing kept where this subject's eyes were, and the targets used neither. The draft proposed drawing each eye as a region around where it usually is, not a point, with the Rig tab's captions and the settings' help saying *usually*, and this subject's eyes drawn over the regions, with the distance between them, once fitted.

Built 2026-11-17 as the Rig tab drawing a typical head's eyes dashed, with a caption that no subject's eyes sit exactly there, and this subject's eyes solid over them (later, where the head model has them, moved with the head). Related: [D110](110-eyes-places-default-from-the-rig.md) (a strong default from the rig), [D171](171-head-place-and-roll-from-eyes.md) (the places from the eye models).
