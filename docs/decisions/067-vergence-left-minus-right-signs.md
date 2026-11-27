# D67. Vergence is left minus right: h > 0 converging, v > 0 left eye higher

- **Date:** 2026-11-10
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 20.2](../spec/PLUGINS-SPEC.md#202-the-outputs)
- **Was cited as:** PLUGINS-SPEC 20.6 decision 2 (before the log)

Decision 2 of the 2026-11-10 review of section 20: the signs of vergence are left minus right, so h > 0 is converging and v > 0 is the left eye higher. The reason is in the geometry: with h positive to the subject's right, converging turns the left eye right and the right eye left, so left minus right is then positive and convergence is positive without a sign flip. The first draft also had the angles chosen by the profile for eye orientation (Helmholtz and others) as an option; with decision 5 the angles are Fick only ([D69](069-torsional-vergence-inside-the-vergence-output.md)). The torsion part, t, is positive for incyclovergence (the first build, commit 9c2a803).
