# D264. The head's tolerances are the rig's settings, with a Head card in the Rig tab

- **Date:** 2026-11-24
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens)

A width of the head's prior is how far the head may be from where the rig puts it, ± (the prior's standard deviation about 0; the fit moves a dimension that far for the data's sake before the prior pushes back, and beyond that the t's tail gives way to clear data). The widths are the setup's, not the subject's (a chin rest holds the head to a couple of mm, a headset to ten, a desk tracker less): six settings in the rig, one row like a camera's pose (UI-SPEC 13.3), `rig.head_tolerance.x`, `.y`, `.z` (mm) and `.yaw`, `.pitch`, `.roll` (deg), names still **[open]**. Defaults: left and up 10 mm (the width across of the fit as first built), roll 5° **[open]**, the others 0 ([D259](259-head-pose-in-six-dimensions-with-widths.md)).

The PI, 2026-11-24, once they were in the fit: *"will the tolerances for head position be added to the rig settings?"* Built the same day: saved with the rig (`rigs.json`: `head_tolerance`); a run records them, so a fit again gives the same model; the Rig tab has a **Head** card for them: six rows, forward (depth), left, up, yaw, pitch and roll, under *Screen*, and they are in *Show all settings* too. Not looked at on screen yet.

Related: [D271](271-the-eyes-priors-as-ratios-the.md) (the rig's `head_tolerance.*` replace the six `prior.*` settings of the eye model's fit).
