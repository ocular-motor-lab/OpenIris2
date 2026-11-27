# D132. A profile that uses a plugin comes with that plugin

- **Date:** 2026-11-15
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 22.4](../spec/PLUGINS-SPEC.md#224-profiles-from-plugins)

Decided by the PI on 2026-11-15 (commit 85a95c0, "Profiles by plugin"; it was question 1 of 22.8, "Decided (the PI, 2026-11-15): the shipped plugins' profiles are in their plugins (22.4)"): the core keeps only the profiles that use only the core (the basic synthetic eyes, the *Demo video* with torsion on, the *Latency test*); every other profile comes with its plugin, in the plugin's `profiles/` folder, and one that uses two plugins comes with the one it's for. In that commit that meant the realistic synthetic eyes' four (they moved to the core with the rendered eyes on 2026-11-16, [D154](154-rendered-eyes-in-the-core.md)), the webcam's two, SAM's two, Varjo's two, DPI's three (*DPI binocular rig*, *Synthetic DPI rig basic* and *realistic*) and three for Teledyne (FLIR) cameras. `profile.list` names the plugin that brings each, the start screen and the Profiles tab group them by it, and a test checks the rule.

The Teledyne cameras' profiles came from the PI's remark that *"we are missing a bunch of profiles for IR cameras"*; they are `spinnaker`'s four now.
