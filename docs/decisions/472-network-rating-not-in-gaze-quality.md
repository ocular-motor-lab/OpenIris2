# D472. The webcam network's rating does not reach the gaze's quality yet: not now

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [OMLAB-SPEC 5.1](../spec/OMLAB-SPEC.md#51-arkit-as-the-teacher)

Found on the second recording taught by ARKit (`file_2026-11-11_213409`, 12.5 s): at blinks ARKit's vertical angle is dragged down by the lids (-10° to -17° at 5.9 s; SaccadeJS less), and SaccadeJS's own rating falls to 0.1. The rating is the network's own usability, low in a blink. It weighs a frame down in the fit of the teacher ([D471](471-arkit-teaches-the-webcam-regression.md)), but it doesn't reach the quality the gaze is given: `GazeRegression::apply` writes only the fallback ratio, so a frame in a blink is good gaze. Carrying the rating through would flag such frames.

The PI, 2026-11-11: *"not now"*. The spec keeps it as an open note.
