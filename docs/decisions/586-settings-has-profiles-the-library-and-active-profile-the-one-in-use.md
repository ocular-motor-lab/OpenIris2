# D586: Settings has Profiles, the library, and Active profile, the one in use

2026-12-02. The PI found the profile list in Settings crowded and unclear: names are long sentences and a description needs room.
Proposed in conversation: one tab to choose a profile, as the Plugins tab chooses plugins, and one to edit the one in use.

**Decided.** The tabs are **Profiles · Active profile · Plugins · System** (they were Profile · Plugins · System).
- **Profiles**, master and detail like Plugins (D578): on the left a search and the list (*Most used* as on the start screen, then
  *This recording*, *Yours*, *OpenIris 2* and each plugin, with "(needs …)" for what is off and "in use" or the start count on
  the right), each row with a **radio button** marking the profile in use, which loads the profile when pressed on another (the PI
  preferred it to a Use button; a double click on a row does the same); on the right the selected profile's whole name and description, who brings it, how often it was started, what it needs
  that is off, and **New**, **Copy**, **Export…**, **Load…** and, for yours, **Delete…**.
  Tracking: the list can be read; everything that changes the profile is disabled with *Stop tracking to change the profile.*
- **Active profile**: a heading with the profile's name in the large font, wrapping, its description in dim text under it, the count of
  changes not saved, **Save** and **Save as…**; then Rig, Eye model, Data pipeline and Details. The tab's label is **fixed**: a name
  in a tab would be cut. The picker row and its "ACTIVE PROFILE" label are gone; the start screen keeps its picker.
- Settings opens on Active profile (the ☰ menu on its Rig; Edit the Rig; New and Copy the Data pipeline). `--settings` keeps its
  numbers, 0 now Active profile, and 9 is Profiles.

**Revised by D587:** Copy works on any profile; Export… stays the profile in use's. **Chosen by the builder, not asked.** The engine's `profile.export` and `profile.save` work on the profile in use, and `profile.list` carries no camera type.
So **Copy** and **Export…** are enabled only for the profile in use (the other's say to mark it in use first), and the camera type shows only
for it. **Delete…** works on any of yours by name. **Copy** refuses a name that is taken (Save as… still overwrites, as before);
it writes the profile in use, with changes not saved yet, under the new name and opens the Data pipeline. No engine command changed.

**Not taken.** A profile's name in the tab's label (cut when long). A per-profile camera type and export from the engine, which
would let every action work on the selection: possible later, a change to `profile.list`.

Spec: UI-SPEC 4, 5, 13.1; PLUGINS-SPEC 8.5.4, 21.5 (names of the tabs only).
