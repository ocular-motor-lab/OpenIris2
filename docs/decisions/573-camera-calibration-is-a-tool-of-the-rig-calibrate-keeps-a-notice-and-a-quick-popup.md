# D573. Camera calibration is a tool of the Rig; Calibrate keeps a notice and a quick popup

- **Date:** 2026-12-01
- **Who:** the PI
- **Spec:** [UI-SPEC 12](../spec/UI-SPEC.md#12-calibrate), [UI-SPEC 4](../spec/UI-SPEC.md#4-setup), [PLUGINS-SPEC 8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)

A hardware test of a FLIR rig showed the same camera procedures living in Calibrate and in the Rig, with their steps opening in Calibrate's gaze field when asked from the Rig. The PI decided: **camera calibration is a tool of the Rig; eye calibration stays in Calibrate.**

- The Rig's *Camera calibration* card (how the cameras are known, the two ways, Forget) is the only place a camera is calibrated. A way opens a **tool that takes the place of the Rig's 3D view** (and the previews under it) until it is closed; both ways look alike and differ in their instructions and steps (by the iris: put real or fake eyes at the expected position; the printed dot grid: put the page there, its three steps).
- Calibrate loses its Cameras card. Every camera calibrated by the dot grid or typed in: nothing. Only approximated by the iris: one muted line saying so and pointing to Settings, Rig. A camera not calibrated: a notice with **Quick, by the iris** (a popup over Calibrate, the same view as the Rig's iris tool) and **Set up the cameras…** (Settings, Rig).
- Asked for from Calibrate, closing the tool (or Settings) returns to Calibrate with nothing left half open; a failed or cancelled calibration never leaves a view switch pending (the stuck state of 51f7043a's era).
- The dot grid's *Done* with its save question and the *Open Settings, Rig / Profile* buttons are gone: the tool is already in Settings, whose Profile tab counts the unsaved changes and whose closing asks (D422 kept: a camera calibration is a change like any other).

Replaces where D409, D249 and D254 put the procedures' view (Calibrate's gaze field); their procedures, steps and numbers are unchanged. D254 (for the whole rig) and D421 (the Rig's details) stand.
