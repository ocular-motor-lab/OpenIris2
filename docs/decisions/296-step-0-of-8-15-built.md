# D296. Step 0 of 8.15 built: what a camera used is on its frame, and it reports what it applied

- **Date:** 2026-11-26
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.15](../spec/PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft)

**Step 0 of 8.15 built: what a camera used is on its frame, and it reports what it applied** ([8.15](../spec/PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft), step 0; the PI, 2026-11-24: *"if the spinnaker cameras are using autoexposure they should record that"*): `FrameInfo::exposure_ms` and `gain_db` (NaN where the camera can't say, never the setting in its place), two columns in `_frames.tsv` (`NaN` written, as the samples file writes it), played back from an `.oivid` recording through `OividReader` (which also gives `lines` back now), and `CameraReport` in `source.describe`; the Cameras tab shows the applied value under the request where they differ. The simulators limit the window and the frame rate, not exposure or gain; the Teledyne source is unrun on a camera.

From PLUGINS-SPEC 8.15, on *requested and actual*: the PI, 2026-11-24, agreed then: *"the one weird thing is the ROI that can change over time. Specially when the hardware sets the ROI."*, and *"if the spinnaker cameras are using autoexposure they should record that"*, a duality of auto and manual that depends on the camera. A setting is what was requested and stays so; the frame carries what the camera actually used, never the request in its place. Before this step the Spinnaker source clamped a request and said nothing, and what it kept as `applied_` was the request; that field is now `asked_`, as its name now says.
