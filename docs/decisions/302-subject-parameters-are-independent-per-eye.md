# D302. Subject parameters are independent per eye, with a copy-to-the-other-eye button

- **Date:** 2026-11-08
- **Who:** the PI
- **Spec:** [UI-SPEC 5.3](../spec/UI-SPEC.md#53-subject-parameters)

Subject parameters are **independent per eye**, with a *copy to the other eye* button. For the current stages: pupil threshold, pupil softness, pupil size range, glint threshold.

From UI-SPEC 8 and 8.1: the section was written when the interface needed three things the core did not have yet, all useful remotely too: per-eye settings, previews, and panels in profiles. All three were built. Before the first, a setting such as `pipeline.pupil.threshold` had one value for both eyes. A setting is now declared **per eye** once and holds two values, addressed as `pipeline.pupil.threshold.left` and `pipeline.pupil.threshold.right` in the interface, profiles, the remote API and the logs; the bare path sets both eyes, for a script that doesn't need them apart; a stage reads the value for the eye it is processing from the same per-frame snapshot as everything else. The eye region (`eyes.<eye>.x` …) was per eye already but could change only while idle; it had to become **dynamic** (change while tracking) so it could be dragged in the Cameras view, and it was built dynamic and as one rectangle ([13.3](../spec/UI-SPEC.md#133-setting-controls)). For an eye seen by several cameras (2026-11-10): [D64](064-extra-views-numbered-after-the-eye.md), [D65](065-subject-parameters-are-each-views-own.md).

Revised by [D406](406-pupil-smoothing-is-a-subject-parameter.md).

Revised by [D175](175-the-largest-pupil-is-the-iris.md).
