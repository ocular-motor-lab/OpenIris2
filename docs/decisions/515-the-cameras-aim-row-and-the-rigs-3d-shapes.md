# D515. A camera has an Aim row like a light; the Rig graphic draws oriented shapes; the pupil threshold is its own work

- **Date:** 2026-11-27
- **Who:** the PI (issues #78, #79, #77)
- **Spec:** [UI-SPEC 13.3](../spec/UI-SPEC.md), [PLUGINS-SPEC 8.15](../spec/PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft)

Completes what [D511](511-a-light-has-a-direction-and-a-beam.md) began for the lights.

- **A camera's Aim** is a row under its Pose, the control a light has (`draw_aim_control`): *At the left eye*, *At the right eye*, *At the point between the
  eyes*, *Custom angle*. As for a light, the choice only computes the stored yaw and pitch from the camera's place and the typical head's eyes (never the subject's
  measured eyes); nothing else is stored, so no setting holds a choice and a recording has nothing to special-case. Choosing an eye writes yaw and pitch together as one change.
- **The Rig graphic draws oriented shapes with little text:** a camera is a body with a frustum for what it sees and a tab on its top, in its pose; a light is a cone
  along its axis with its sides at the beam. Names and numbers are in the rows beside it.
- **The pupil threshold the brighter rendered pictures need is not part of the rig work.** Choosing it from the picture is issue #77; the rig steps only keep the
  profiles' values that D511 lists.
