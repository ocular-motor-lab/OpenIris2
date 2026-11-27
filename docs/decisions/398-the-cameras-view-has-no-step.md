# D398. The Cameras view has no step marks

- **Date:** 2026-11-17
- **Who:** the PI
- **Spec:** [UI-SPEC 5.2](../spec/UI-SPEC.md#52-cameras-view), [UI-SPEC 8.2](../spec/UI-SPEC.md#82-subject-parameters)

**The Cameras view has no step marks** (the PI): the whole frames as the cameras give them, with the eye regions (and a face camera's eye squares) to place the eyes; the marks are on the Eyes view and the Monitor's thumbnails.

From UI-SPEC 5.1: until 2026-11-17 a face camera in the Cameras view showed the face step's marks (the face's outline with its score, the square it was searched in) and each eye's square; its eyes are found on every frame, so it has no eye regions to drag. Since 2026-11-17 it shows each eye's square only.

From UI-SPEC 8.2: the PI, 2026-11-17: *"the cameras view should not have overlays"*. The Cameras view shows the frames as the cameras give them, with only the eye regions; the marks go wherever an eye's image is drawn (an eye's crop, a Monitor thumbnail, the eye image a step resampled from a tilted square), not there. It revises [D372](372-a-webcams-iris-eyelids-and-face.md), by which the Cameras view drew every step's marks on the whole sensor.

Revises [D315](315-webcams-in-the-interface-head-following.md).
