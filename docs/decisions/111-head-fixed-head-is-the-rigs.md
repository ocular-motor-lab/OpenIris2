# D111. A head-fixed setup's head is the rig's: first with no step, then as `head.fixed`

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head), [PLUGINS-SPEC 8.5](../spec/PLUGINS-SPEC.md#85-the-basic-sets)
- **Was cited as:** PLUGINS-SPEC 8.12 decision 4 (before the log)

**A head-fixed setup's head is the rig's,** where the chin rest or bite bar puts it, facing the screen, as the calibration found it: `head.fixed`, its one head step ([D179](179-the-head-is-fixed-or-measured.md)).

As decided on 2026-11-14 the decision read **`head.fixed` goes**: `head.fixed` was then a step with the head's pose typed in (no built-in profile used it), and with no step giving the head's pose the head would be the rig's, where the chin rest or bite bar puts it, facing the screen squarely, so the world's frame is the screen's ([8.11](../spec/PLUGINS-SPEC.md#811-frames-and-references)); where this subject's head really is would show in the eyes' places ([D110](110-eyes-places-default-from-the-rig.md)). The step went on 2026-11-17 with part 1 of the head calibration (the head was where the rig says).

Reversed the same day by [D179](179-the-head-is-fixed-or-measured.md) (2026-11-17, the PI: "in a head fixed system the head pose is a step that is unique for head fixed systems"): `head.fixed` came back as the head-fixed setup's one head step, giving the rig's head moved to where the eye model's calibration found it (sideways, up, roll; [D171](171-head-place-and-roll-from-eyes.md)), forward as the screen's distance, yaw and pitch 0 ([D170](170-head-distance-yaw-pitch-assumed.md)), level at the origin before a calibration. So a head-fixed profile has the step, everything reads `oi/head/position` and `oi/head/orientation`, and no step means no head, not an implicit rig's head. The decision's text in the spec was rewritten to its final form then. See also [D179](179-the-head-is-fixed-or-measured.md).
