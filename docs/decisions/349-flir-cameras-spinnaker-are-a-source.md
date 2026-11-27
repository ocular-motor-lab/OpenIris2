# D349. FLIR cameras (Spinnaker) are a source in the dropdown

- **Date:** 2026-11-09
- **Who:** the PI
- **Spec:** [UI-SPEC 4](../spec/UI-SPEC.md#4-setup), [UI-SPEC 5.2](../spec/UI-SPEC.md#52-cameras-view)

**FLIR cameras** (Spinnaker) is a source in the dropdown, next to Webcam: disabled with "needs the Spinnaker SDK" in builds without it; its card lists the connected cameras on demand (*Look for cameras*, only while stopped). The Cameras view shows each FLIR camera's input line 0 (high/low) to check a sync signal. (Since 2026-11-11 every plugin's source is listed as it describes itself, *Teledyne cameras*, with *Look for devices*: PLUGINS-SPEC 21.11.)

Revised by [D428](428-the-source-is-not-changed-in.md).
