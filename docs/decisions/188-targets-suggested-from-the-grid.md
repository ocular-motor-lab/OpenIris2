# D188. On fixations, the targets typed in start from the grid's targets as suggestions

- **Date:** 2026-11-19
- **Who:** Claude, not asked of the PI
- **Spec:** [PLUGINS-SPEC 8.8.3](../spec/PLUGINS-SPEC.md#883-n-targets-on-a-files-fixations)
- **Was cited as:** PLUGINS-SPEC 8.8.3 decision 3 (before the log)

Not asked of the PI: what is typed in for each cluster starts from the grid's targets, for the person to check. The kept clusters are matched to the grid's targets (the procedure's, its amplitude as set now), moved and scaled (0.5 to 2 times) together onto them, one cluster per target, none further than half the closest two targets' distance; the matching that places the most fixation time wins, then the closest, the scale nearest 1, the smallest shift. How far the clusters spread against the targets (`scale`) says when the grid isn't what was shown. Targets suggested from a file that gives them (`oi/target`) is not built. Related: [D187](187-fixations-rough-gaze-through-an-average-eye.md), [D194](194-n-targets-on-a-files-fixations.md).
