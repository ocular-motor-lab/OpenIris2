# D381. Settings that are one thing are declared as a group, drawn as one row and changed as one

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [UI-SPEC 13.3](../spec/UI-SPEC.md#133-setting-controls), [UI-SPEC 13.5](../spec/UI-SPEC.md#135-what-the-core-needs)

The review of the Settings window found that things that are one (a rectangle) were split into rows. They are now declared as a group of a kind (rectangle, size, point, place, angles, range), drawn as one row with one label, one tooltip, one dot and one reset, and changed as one: one settings version, one line in the log, checked as a whole before any part applies (a range's min at most its max, and whatever check the group declares). A group is a declaration over the parts, which stay settings of their own: `eyes.left.x` is still `eyes.left.x` in profiles, scripts, the remote API and the logs. In the core (`Settings::declare_group`, `GroupDesc`; `settings.set {values}`, `settings.begin_edit` and `end_edit` on a group's path; [13.5](../spec/UI-SPEC.md#135-what-the-core-needs)).

**Why one change.** The Cameras view's arrows used to set the ROI's four numbers one at a time: four versions, and a frame could run with the new width and the old x. After the change a region drag in the Cameras view is one change, so a frame never sees half a move. As built, the interface keeps a rectangle on its camera's sensor (its boxes stop at the sensor's edges, and an edge moves back when a size grows past it), and the sources cut an ROI to the sensor, as before; no source declares a sensor check of its own yet. The ROIs and eye regions stay declared from 0 to 100,000, but are no longer sliders.

**Resized, a rectangle keeps its center** (as built): changing its width moves its left edge by half the change, as the Cameras view's size sliders did.

**A group's preview** (as built): each part keeps its own (the pupil's two radii each draw both circles, their own end bold), and the range shows the one of the handle in use.

**Everywhere settings are drawn.** In the Cameras view, the ROI and the eye region became the rectangle row, found by their group (until then the view found the ROI by its settings' names, `roi.x`…; as built, by its group, though finding a camera's settings' prefix still looks for `roi.x` and `exposure` by name); its arrows, step, Center eye and Full sensor stay next to it (commands, not settings).

**The groups to declare** were all found on 2026-11-14 (the table in [13.3](../spec/UI-SPEC.md#133-setting-controls)). As built, most groups have a path of their own, which `settings.reset` and `settings.begin_edit` take; the golden samples file changed only in `settings_version` (111 to 122), because declaring the groups adds settings versions.

The rows' reset at their end was asked for separately, the same day ([D371](371-rig-every-cameras-view-together.md)); the lights as a list of points is in [D374](374-profiles-no-longer-choose-the-adjust.md). Part of [D375](375-settings-for-anyone-profiles-plugins-system.md).
