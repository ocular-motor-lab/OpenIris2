# D490. The Varjo profiles track the glints but do not calibrate on them

- **Date:** 2026-11-23
- **Who:** the PI, working on the XR-4
- **Spec:** [VARJO-SPEC 6](../spec/VARJO-SPEC.md#6-the-built-in-profiles), [PLUGINS-SPEC 18.3](../spec/PLUGINS-SPEC.md#183-connections)

On 2026-11-23 (commit 9bec684, the day of the XR-4 work of [D251](251-rig-kept-with-the-profile.md), [D252](252-the-fits-do-not-read-the-iris.md) and [D253](253-iris-calibration-changes-only-the-focal-length.md)) the PI decided that the Varjo headset's glints are **tracked but not calibrated on**: both Varjo profiles leave the eye model's `oi/glints` input unconnected (`gaze.eye_model` with `"inputs": {"oi/glints": null}`, the way [PLUGINS-SPEC 18.3](../spec/PLUGINS-SPEC.md#183-connections) leaves an optional input unconnected). The glint step `glints.blob` still runs, and the glints are in the samples.

The reason the spec gave: the headset's ring of LEDs is not in the rig yet. With the input connected, a grid fits the cornea from the glints (even with `use_glints` off) as if from one light at the camera, not from the ring.
