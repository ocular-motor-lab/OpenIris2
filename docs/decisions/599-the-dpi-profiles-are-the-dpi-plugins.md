# D599: the DPI profiles are the `dpi` plugin's, a plugin that brings only profiles

- **Date:** 2026-12-03
- **Who:** the PI ("Remove dpi the profiles from core and move them to the dpi plugin")
- **Spec:** [PLUGINS-SPEC 22.4](../spec/PLUGINS-SPEC.md#224-profiles-from-plugins), [P4-SPEC 6](../spec/P4-SPEC.md#6-profiles-that-use-it)
- **Revises:** [D597](597-p4-is-an-option-of-the-eye-model-its-stages-are-the-cores.md) (the two synthetic DPI rigs stayed in the core, and the binocular one went to `spinnaker`), and, for these profiles, [D132](132-profiles-live-in-their-plugins.md) (the core keeps the profiles that use only the core)

**Decided.**
- **`plugins/dpi/`, a plugin with no code and no components,** as `other_eyes` is: it brings its profiles (PLUGINS-SPEC 22.4) and the tests that run them. P4 (`oi.p4.blob`, `oi.eye.center`, `oi/p4…`) and the eye model's `use_p4` stay the core's; "DPI" is the kind of rig, and the profiles are where the name lives.
- **Three profiles:** *Synthetic DPI rig (basic)* and *(realistic)* (from the core's `profiles/`) and *DPI binocular rig* (from `spinnaker`, which needs its cameras). Off until someone turns the plugin on, as it was before D597.
- **The tests that run the profiles** (`test_dpi_gaze.cpp`, `test_dpi_rendered.cpp`, and the realistic rig's camera bench in `test_dpi.cpp`) are the plugin's; the core's `tests/test_p4.cpp` keeps what tests the stages and skips the three cases that read a DPI profile where the plugin isn't built.
- **Left as it is:** `RenderedSetup::Dpi` (the rendered source's camera-bench preset, like goggles, headset and desk: a camera 380 mm away looking straight at the eye with a long lens and one LED at 300 mm) is the renderer's, in the core; it is not a profile. Taking it out of the core would mean the profiles setting that bench with the `custom` setup's own values (its light distance and offset would have to become settings).
