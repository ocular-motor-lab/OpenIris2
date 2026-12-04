# D601: a file with no profile of its own plays under the current one, and the changes made to its rig are the profile's

- **Date:** 2026-12-03
- **Who:** the PI ("For video playback without a profile there is no doubt what we should do. We run with the current profile and edits are saved to the current profile. For playing openiris recordings that have a profile is trickier. And I don't want to decide yet")
- **Spec:** [SPEC 16.2](../spec/SPEC.md#162-replaying-a-recording), [PLUGINS-SPEC 8.15](../spec/PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft)
- **Revises:** the rule that while a file plays the profile's rig and eye regions are set aside whole, saved from the aside and given back when the file closes, for the files that have no profile

**What happened.** On 2026-12-03 the PI opened a converted OpenIris 1 calibration session (cal09) with the profile "labDPI postprocess", ran *By the iris* (camera 0 to 13301 px, camera 1 to 11351 px, as the log says) and saved the profile three seconds later: the saved file had the old lens (`focal_px` 1333.33, `typed`). While a file plays `profile_content` writes the rig the profile had when the file opened, so the calibration was dropped from the save, was not listed as an unsaved change, and was undone again when the file closed.

**Decided.**
- **A file with no profile of its own** (the videos, and a recording whose calibration record carries no steps, which is what a conversion of other software's files is) **owns only what opening it set:** the keys of its sidecar's settings, the eye regions it cleared and the camera count a source follows (`PlaybackState::given`). **The rest of the rig and the eye regions are the profile in use:** a change made to them while the file plays is the profile's, listed as an unsaved change, written by Save, kept when the file closes, and a profile loaded meanwhile brings its own for them at once.
- **Unchanged:** a recording with steps of its own, and a file a plugin reads (SPEC 16.8), own the whole rig as before: set aside, saved from the aside, given back at close, and `rig.reset` refused ("its rig is its own").
- **Not decided (the PI, "I don't want to decide yet"):** what a recording that has a profile should do with a rig change made while it plays (the profile's, the recording's, or asked). `rig.reset` and the count of cameras are still refused while any file plays; the videos' and the conversions' messages ("its rig is its own") are as they were.
- **Built-in profiles** cannot be saved over, so a calibration made under one is kept with *Save as…* (as for any change to a built-in profile).
