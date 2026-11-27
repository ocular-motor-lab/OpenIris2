# D279. The head's depth: one variability, held by a calibration, used by a correction

- **Date:** 2026-11-25
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens), [PLUGINS-SPEC 8.11](../spec/PLUGINS-SPEC.md#811-frames-and-references)

The head model's `head` keeps `forward_mm` (the eyes' depth), read by `head.fixed` and by the fit, so a depth move goes into the head and not into each eye's place in the model. `rig.head_tolerance.x` is one setting, how variable the head's positioning may be (how far the head may be from where it was put), now 10 mm by default, and one fit ignores it: a calibration holds the depth, because with one camera on each eye it can't be told from the eyes' distance, so its depth is the reference (0) and the distance is measured at it; a calibration with another way to tell it (more than one camera on an eye, a measured eyes' distance) would not force it, and none of today's has one. A correction uses the tolerance and finds the depth from the eyes' size, with the eyes' distance as the calibration knew it ([D278](278-a-correction-keeps-the-model.md)).

Measured (rendered chin rest, the head moved 3 mm forward with 2 mm left, 1.5 mm down and 2° of roll): the depth found within 0.3 to 0.8 mm; with the depth pinned, the move goes into the height (0.84 mm for 3 mm) and the eyes' distance. Before this commit's wording (14:05 the same day, head moved 3 mm in depth only): free, found within 0.04 mm with the eyes' distance within 0.04 mm; pinned (the default `rig.head_tolerance.x` of 0 then), into the head's height (0.84 mm) and the eyes' distance (0.4 mm). The head's yaw and pitch stay pinned: a pitch looks like a vertical gaze offset in both eyes, and is folded into the height (0.18 mm per degree); a pitch about the chin's axis is not modeled.

Not covered, stated with the decision: goggles with the pupil-to-glint vector get a depth move wrong (3.7° of gaze error before, 6.5° after, the eyes' distance beyond its spread); and the slip step knows nothing of the depth (its reading is off by 0.7 to 1.4 mm in the height when the head also moves forward), which the correction's message shows.

Revises, for the depth, [D271](271-the-eyes-priors-as-ratios-the.md) (where the rig's `rig.head_tolerance.*` were six widths with the depth, yaw and pitch held by default: the depth is now freed by a correction only).
