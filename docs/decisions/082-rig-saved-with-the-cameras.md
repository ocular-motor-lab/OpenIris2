# D82. The rig is saved with the cameras, on their computer

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.9](../spec/PLUGINS-SPEC.md#89-the-camera-calibration), [PLUGINS-SPEC 8.10](../spec/PLUGINS-SPEC.md#810-what-a-calibration-reads)
- **Was cited as:** PLUGINS-SPEC 8.10 decision 4 (before the log)

Question 10 asked where the rig is kept; the answer was with the cameras, on the computer (*"Answered (decision 4): with the cameras, on the computer"*). The rig is saved on the computer the cameras are attached to, for the source and its cameras (by serial number), so every profile that uses those cameras gets it, as the old OpenIris's system settings. A source that knows its own geometry (Varjo, the rendered eyes, the synthetic eyes) gives it as the start. The screen is part of the rig (Calibrate's *Targets are shown on* shows the same numbers). Every recording and calibration file keeps a copy of the rig it used.

Built 2026-11-11: `rigs.json` in the preferences folder, by each source's `camera_key()` (Teledyne cameras by serial, webcams by index, the rendered eyes by setup and rig, the synthetic eyes by camera), a person's edits kept at once; machine settings, so a profile neither saved nor reset them and they were no unsaved change; `rig.reset {"camera": N}` forgot what was kept; tests got their own preferences folder.

Revised 2026-11-23: the rig went into the profile, and what survives of this decision is the source's geometry as the start, the screen being the rig's (its settings kept with the profile), and the copy in every recording and calibration record: [D251](251-rig-kept-with-the-profile.md).
