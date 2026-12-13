# D609: the core's profiles are the *Demo* group, four synthetic eyes; the rest are the `experimental` plugin's

- **Date:** 2026-12-04
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 22.4](../spec/PLUGINS-SPEC.md#224-profiles-from-plugins), [UI-SPEC 4](../spec/UI-SPEC.md)
- **Revises:** [D599](599-the-dpi-profiles-are-the-dpi-plugins.md) and [D132](132-profiles-live-in-their-plugins.md) for the profiles that use only the core

**Decided.**
- **The core's group is called *Demo*** (the start screen's list, Settings · Profiles, a profile's help), not *OpenIris 2*, and holds five: *Basic synthetic eyes, 1000 Hz*, the rendered eyes with *one camera for both eyes*, *one camera per eye* and *one camera on one eye*, and *Torsion video* (the demo video profile, renamed by the PI: the sample videos' real eyes with torsion). The one-camera-on-one-eye profile is the monocular profile (one eye, one camera; the left eye isn't tracked): it was already there, so none was added.
- **`plugins/experimental/`, titled *OpenIris 2 experimental*,** a plugin with no code and no components, as `dpi` and `other_eyes` are: it brings *Basic synthetic eyes, 250 Hz, noisy*, *Realistic synthetic eyes, three cameras per eye* and *five cameras*, and *Simple synthetic eyes, five cameras, 500 Hz*. Off until someone turns it on, like the other profile plugins.
- **Profile names are unchanged** (only where the files live and what the group is called); no alias for the old group name. The tests that load these profiles run with every plugin on, as they do for `dpi`.
