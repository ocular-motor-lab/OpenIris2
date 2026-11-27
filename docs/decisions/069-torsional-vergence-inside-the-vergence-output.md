# D69. Torsional vergence is the `t` of `oi/gaze/vergence`, in Fick angles

- **Date:** 2026-11-10
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 20.2](../spec/PLUGINS-SPEC.md#202-the-outputs), [PLUGINS-SPEC 20.1](../spec/PLUGINS-SPEC.md#201-whats-there-and-whats-missing)
- **Was cited as:** PLUGINS-SPEC 20.6 decision 5 (before the log)

Decision 5 of the 2026-11-10 review of section 20: torsional vergence (cyclovergence) lives inside `vergence` as its `t`, in the same angles as h and v: Fick by default, as eye orientation. At the time of the first build only Fick was built: no profile chooses the angles (the draft said "or the angles the profile chooses for eye orientation (Helmholtz...)"); that choice is still not built and is listed as missing in 20.1. `t` is left minus right of each eye's torsion (`oi/gaze/eye_orientation`), NaN unless torsion is measured in both eyes.
