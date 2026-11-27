# D289. A simulator is an eye from the settings, a camera pose with the lights, and rendering

- **Date:** 2026-11-26
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.15](../spec/PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft)

The PI, 2026-11-26: *"simulators should just be things that can get an type of eye model from the settings, a camera pose with the lights and render images. Nothing else."*

So a simulator keeps no arrangement of its own: no count, no placements, no LEDs. The rig says how many cameras there are and where the lights are, and a simulator that kept its own would have a second copy to disagree. Its eye comes from the settings (the eye population and the subject's own), its cameras' poses and the lights from the rig, handed to it once as a value at Start. Changing the rig while tracking then moves what the engine believes and never what the camera sees; a test that wants truth and belief apart sets the rig, starts, then changes it. The basic synthetic eyes are the exception: they draw in 2D from constants, for speed, so the rig their profiles have is their belief. This is the largest piece of the work (step 2 of the order in 8.15).

Part of [D288](288-rig-is-settings-sources-deliver-frames.md).
