# D509. The sync is cut: the rig is the profile's, what a camera sees has declared defaults, a file's reader gives its file's rig

- **Date:** 2026-11-26
- **Who:** the PI (the direction, [D288](288-rig-is-settings-sources-deliver-frames.md)); Claude for the choices below that 8.15 did not make, for the PI to confirm (issue #72)
- **Spec:** [PLUGINS-SPEC 8.15](../spec/PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft), [PLUGINS-SPEC 8.9](../spec/PLUGINS-SPEC.md#89-the-camera-calibration), [UI-SPEC 5](../spec/UI-SPEC.md)

Step 2 of 8.15, first half. `Tracker::sync_rig` and what it kept (`rig_given_`, `rig_given_by_source_`, `rig_keys_`, `rig_shared_key_`),
`rig_origin()` and `rig.origin` in `calibration.list` (it has no meaning without the sync), the rig's part of `kept_through_reset`,
`camera_view_defaults_`, `sync_camera_views` and `default_camera_view` are removed: a profile that loads puts the whole rig back as it has it, and a
value it does not give is the declared default.

Choices 8.15 did not make:

- **The declared default of `rig.camera<N>.sees`:** camera 0 the left eye, camera 1 the right, the others nothing, all eight declared when the
  tracker is made (before, each was declared by whichever source was installed first, which depended on the order). The built-in profiles carry
  the `sees` that differs (a webcam's face, the bar's both eyes).
- **The offers are read once, explicitly,** by *New* and by a camera added in the Rig tab (`Tracker::give_rig_from_offers`), so those keep working until
  step 3 gives them the declared defaults; and by the test helper `tests/rig_support.hpp` and the profile writer (`[.write_rig_values]`), which
  also go in step 3. `camera_key()` and `rig_key()` are no longer read by anything.
- **A file reader gives its file's rig** in its session's settings (`RecordedSession::sidecar["settings"]`), as a recording's sidecar does:
  the OMLab plugin's is one camera that sees the face, placed as a camera that sees both eyes is by default.
- **User profiles** are not changed. A profile that lacks rig values now has the declared defaults where the source's geometry used to
  come in; `OPENIRIS_WRITE_RIG_FOLDER` writes the missing values into a copy of a folder of profiles the same way.
- The simulated Varjo headset's profile sets no `subject.population`, as before (its source gave none); it stays "human".

Considered, not taken: keeping `rig.origin` one more step (nothing sets "the source's" any more); declared defaults for `sees` that follow the
camera's role (a webcam's face): that is the source's idea of what a camera sees, which is what this step cuts.
