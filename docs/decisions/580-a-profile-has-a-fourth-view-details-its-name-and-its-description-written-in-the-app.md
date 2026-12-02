# D580: A profile has a fourth view, Details: its name and its description, written in the app

2026-12-01. The PI: "maybe we need a 4th tab in a profile: rig, eye model, pipeline and then details
or something like that. That's where the description lives, so someone creating a new profile can
write it or edit it … The rename button could move to details too."

**Found.** A profile file has `name`, `description`, `source`, `pipeline`, `analysis`, `calibration`,
`calibration_files`, `record`, `settings`, `monitor` and the format version. Every one but the
description is shown and edited somewhere. The description could not be written in the app at all, and
**Save erased it**: `profile.save` took the description from its parameters, which the app never sent,
so saving one of yours, or its copy, wrote an empty one. A new profile started with none.

**Decided.**
- **Details**, the fourth view of Settings · Profile, after Data pipeline: **Name** (yours: a text box
  and Rename, the file renamed with it; built in: the name as text, with why), **Description** (a
  multi-line box), and **About**, read only: who brings it (you, OpenIris 2, a plugin) and its camera
  type.
- The description is **live state of the engine** like a setting: loaded with the profile, set by the new
  command `profile.describe`, part of `profile.status` (`description`), an unsaved change until saved
  (`unsaved` lists it), written by `profile.save`. `profile.save`'s `description` stays, and now means
  "set it" when given; absent, the one in use is kept. A built-in profile's description may be edited
  too: Save as… keeps it in the copy, as with any other change.
- **Rename… leaves the Profile row** (no copy left behind). The row is New, Save, Save as…, Delete…;
  Load… and Export… (D575 of the load/export work) go after Delete….
- `profile.describe` is `changing`, not in the stable list (only what is decided is promised).

**Not in Details, on purpose.** `calibration_files` is read when a profile loads but never written by
Save (a copy of Demo video loses them); that is a separate fault, not a thing to type. `record`,
`monitor`, `analysis`, `settings` have their own editors. The format version is not the person's.

Changes UI-SPEC 4 and 13, ENGINE-SPEC 5.6, docs/remote.md.
