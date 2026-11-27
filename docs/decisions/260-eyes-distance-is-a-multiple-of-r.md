# D260. The eyes' distance is the eyes' own, a multiple of the eyeball's radius

- **Date:** 2026-11-24
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5.3](../spec/PLUGINS-SPEC.md#853-the-eye-model-in-3d-through-the-cameras-lens)

In the fit of the 3D eye model the two eyes' places were each fitted alone (their left and up, with a width in mm). With the head as a pose in all six dimensions ([D259](259-head-pose-in-six-dimensions-with-widths.md)), the eyes' places become the head's pose and one more number: the distance between the centers of the eyeballs, which is the eyes' own, not the head's (the PI). Each eye's center is the head's pose applied to (0, ±eyes' distance / 2, 0); both eyes are fitted together.

The PI: *"IPD should be also written as a proportional constant to the eyeglobe size … otherwise we could end up with two different sources of scale"*. So the eyes' distance is `ι · R̄`, a multiple `ι` of the eyes' mean radius, prior from the population (5.34 for the human: 63 mm, ANSUR II's 63.3 ± 3.6). The reason, as built: the eyes' lateral positions scale with `R`, so a wrong distance to the camera, absorbed by `R`, takes the eyes' distance with it and nothing fights it; the rig's typed distances stay the one other scale (the depth, held). With one eye seen, the eyes' distance and the roll are held (one eye's place has nothing to say of them).

Built 2026-11-24 with the head fit of both eyes together (`fit_eyes`, `fit_jobs`; the PI: *"ok do the head fit next"*), which reports the head (`head.priors` in the head model: each dimension it moved and the eyes' distance in mm, with the prior's width, the spread after and the data's share). Checked on the rendered eyes with the head 2 mm left and 1.5 mm low, rolled 3° and the eyes 3 mm closer: the eyes' places within 0.15 mm and the roll within 0.04°. A fit's starting eyes' distance is still the population's, not the head model in effect's (not built).

Part of [D271](271-the-eyes-priors-as-ratios-the.md).
