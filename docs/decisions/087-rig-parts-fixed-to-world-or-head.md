# D87. Each part of the rig is fixed to the world or to the head

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.9](../spec/PLUGINS-SPEC.md#89-the-camera-calibration), [PLUGINS-SPEC 8.10](../spec/PLUGINS-SPEC.md#810-what-a-calibration-reads), [PLUGINS-SPEC 8.11](../spec/PLUGINS-SPEC.md#811-frames-and-references)
- **Was cited as:** PLUGINS-SPEC 8.10 decision 9 (before the log)

The PI: cameras can be fixed to the world or to the head, which *"will matter for head movement math and for how we decide what coordinate systems and references we use"*; the most distinct cases are a desktop screen and eye tracker, and a VR headset.

Every camera, with its lights, and every display says which. World-fixed: a desk camera, a webcam, a remote tracker, a screen (a chin rest or bite bar keeps the head still in front of them, but they're still the world's). Head-fixed: a headset's or goggles' cameras, a scene camera, a VR display. A head-fixed camera sees the eye in the head's frame; what a world-fixed one sees needs the head's pose to get there. This sets the head movement math and the coordinate frames (open question 12, taken up in 8.11, whose own decisions are [D92](092-eye-angles-relative-to-the-head.md) to [D95](095-the-one-target-also-zeroes-the-head.md)). The Rig tab draws the two groups, the head-fixed parts moving with the head. **The two most distinct cases** (the PI): a desktop screen and eye tracker (cameras and screen fixed to the world) and a VR headset (cameras and displays fixed to the head); the others (a head-mounted tracker in front of a screen, a webcam) mix the two.

*Not built:* a display fixed to the head (the targets are on the rig's screen, the world's, in every rig).

It also answers [VARJO-SPEC](../spec/VARJO-SPEC.md) questions 9 (the head reference with a tilted rest posture) and 10 (gaze in the world) and 21.9 question 8 (how head movements are calibrated), through 8.11.
