# D277. The lights can be added and changed while tracking

- **Date:** 2026-11-25
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.9](../spec/PLUGINS-SPEC.md#89-the-camera-calibration)

The PI, 2026-11-25: *"lights can be added and changed live, they do not affect the data pipeline much"*.

`rig.lights` and `rig.lights_fixed_to` are live like the rest of the rig (not while recording or calibrating). The steps read the lights from the rig in the settings' snapshot, which is decoded again when a rig setting changes, so they follow at the next frame ([D269](269-the-rig-on-the-settings-snapshot.md)). A fit on the glints (the eye model with `use_glints`, DPI's) was made with the other lights, so it is forgotten when a *person* changes them (the interface or a remote client; a source's own sync is not a person); a fit on the pupil alone is not. The glint steps' expected count does not follow the number of lights yet (their `Max count` is a setting).

Done in the commit "One population, live lights, a simulator's world folded in the Rig" (2026-11-25); the tests check the lights live and what is forgotten. Related: [D78](078-lights-are-the-rigs-not-cameras.md).
