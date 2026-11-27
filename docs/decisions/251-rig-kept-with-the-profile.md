# D251. The rig is kept with the profile, not with the cameras on the computer

- **Date:** 2026-11-23
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.9](../spec/PLUGINS-SPEC.md#89-the-camera-calibration), [PLUGINS-SPEC 8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft), [PLUGINS-SPEC 8.15](../spec/PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft)

The PI, 2026-11-23, working on the Varjo XR-4, in place of decision 4 of 8.10 ([D82](082-rig-saved-with-the-cameras.md)), which kept the rig on the computer by camera: *"lets put the rig settings in the profile … it does not depend on the user so it is calibrate once and keep with the profile. Maybe in the future we'll add ways to export just the rig and copy to other profiles"*.

The `rig.*` settings are the profile's like any other: saved and loaded with it, and a change to them (typed, or a camera calibration) is an unsaved change; a built-in profile is kept by *Save as…*. Where the profile gives none, the source's geometry (`FrameSource::camera_rig()`, `rig_shared()`: the synthetic and rendered eyes, the sample videos, a webcam, a simulated Varjo headset), else the defaults: a profile loads the rig the source gives (`sync_rig`), then its own over it. A camera the source names differently (`camera_key()`: a FLIR camera's serial found) keeps a rig that was set, and takes the source's if it was the source's. `rig.reset {"camera": N}` puts a camera's back as the profile has it, `rig.reset {}` what they share. The cameras' model says where the rig came from: "the profile's", "the source's" or "defaults" (later `calibration.list`'s `rig.origin`, see [D269](269-the-rig-on-the-settings-snapshot.md)).

What the first form was (decision 4, built 2026-11-11, with the 8.9.1 "Kept with the cameras" paragraph the spec then had): `rigs.json` in the preferences folder, each camera by its source's `camera_key()` (a FLIR camera by serial, which a rig typed in before the serial is known follows; a webcam by index), what the cameras share by `rig_key()`; a person's edits were kept at once. With nothing kept, the source's geometry, else the defaults. They were machine settings: a profile neither saved nor reset them, they were no unsaved change, a rig number reset to the source's, `rig.reset {"camera": N}` forgot a camera's and `rig.reset {}` what they share. Tests got their own preferences folder (`$OPENIRIS_PREFERENCES`) so they never touched the computer's choices. With this decision `rigs.json` and the per-camera bookkeeping went; nothing is kept on the computer.

Recordings and calibration records keep a copy of the rig as before (a recording's rig is the cameras' while it plays, the profile's set aside; a calibration record's runs have the `rig.*` settings and each view's camera, `frames.cameras`, and a refit uses both).

The draft 8.15 would end the source's part in this: the source stops offering a rig, and the rig is the profile's values ([D296](296-step-0-of-8-15-built.md) built its first step).

Revises [D82](082-rig-saved-with-the-cameras.md).

Revises [D371](371-rig-every-cameras-view-together.md) (a rig number's reset went back to the source's number).
