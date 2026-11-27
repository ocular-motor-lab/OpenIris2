# D194. N targets on a file's fixations

- **Date:** 2026-11-19
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.8.3](../spec/PLUGINS-SPEC.md#883-n-targets-on-a-files-fixations)
- **Was cited as:** PLUGINS-SPEC 8.8.3 decision 1 (before the log)

**N targets on a file's fixations** ([8.8.3](../spec/PLUGINS-SPEC.md#883-n-targets-on-a-files-fixations); the PI: "a second kind of manual calibration … cluster it into several fixation and then give some UI to enter the position in deg"): on a file, *Calibrate, N targets* runs a stretch of it (a minute at most), finds the subject's fixations in the calibration's gaze (else the pupil through an average eye), groups them by target, suggests each target from the grid; the person types in or corrects the targets, discards clusters, changes the stretch, and the grid's fit runs as live. Built.

From PLUGINS-SPEC 8.8.3: the PI (2026-11-19) asked for it in these words: *"a second kind of manual calibration. This would use data that was recorded during a calibration type of paradigm but we don't have the timeline of the targets. Instead the calibration procedure would get all the data from that recording (max 1 min or so) then try to cluster it into several fixation and then give some UI to enter the position in deg of those fixations. Then it would fit it normally. It should allow to edit the time window and maybe discard clusters."* It is for recordings and videos of a calibration paradigm whose targets the file doesn't say: a clinic's nine positions of gaze, a grid another program showed.

Decision 1, how it shows: ***N targets* on a file, not a procedure of its own.** The PI, asked how it shows, chose "N targets, on a file" over a fourth procedure, *Calibrate from fixations*: the fit is the grid's, so every gaze calibration with a grid has it, and fitting its run again works as it is. (*N targets* on a file that gives its targets stays SPEC 16.9's draft.) Decisions 2 and 3, not asked of the PI, are [D187](187-fixations-rough-gaze-through-an-average-eye.md) and [D188](188-targets-suggested-from-the-grid.md); the way the fixations are found is [D212](212-fixations-by-center-not-a-dispersion-window.md).

From UI-SPEC 10 (the interface, UI-SPEC 12): on a file, *Calibrate, N targets* runs on the subject's fixations, not a procedure of its own (the PI's choice). Its button read *Run on fixations* (it is now the procedure's own button, *Start calibration, on fixations*, [D410](410-start-calibration-and-drift-correction-procedure.md)). In place of the gaze field the view shows the stretch and how fixations are found, the gaze over time with the clusters, the clusters where they were, and a table to keep or discard each and type in its target.
