# D422. A camera calibration is a change to the profile, like any other

- **Date:** 2026-11-25
- **Who:** the PI
- **Spec:** [UI-SPEC 12](../spec/UI-SPEC.md#12-calibrate), [UI-SPEC 4](../spec/UI-SPEC.md#4-setup), [PLUGINS-SPEC 8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)

**A camera calibration is a change to the profile, like any other** (the PI: *"it should just follow the same rule as other changes to the profile. Ask at the end if it should be saved. Or have an option always to go to the profiles tab and hit save. It should note there that it has changes that have not been saved"*): applying the printed dot grid (and the iris) puts the lens and pose in the rig, which is the profile's; they are not kept on this computer. The Profile tab already says *N changes not saved*; the dot grid's last page now says it too, offers *Open Settings, Profile*, and *Done* asks the question quitting and closing Settings ask (*Save the profile* / *Save as new profile* for a built-in one, *Keep unsaved*, *Cancel*). The iris's *Apply* says in a toast that the profile has the change. The test that a fresh tracker found the calibration without a saved profile is now one that the calibration is kept by saving the profile (PLUGINS-SPEC 8.14 (d)).

Related: [D251](251-rig-kept-with-the-profile.md) (the rig is the profile's), [D249](249-with-the-printed-dot-grid.md) (the dot grid's last page).
