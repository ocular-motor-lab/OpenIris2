# D234. Debug images and debug mode

- **Date:** 2026-11-21
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 10](../spec/PLUGINS-SPEC.md#10-what-every-component-can-declare), [PLUGINS-SPEC 8.5.1](../spec/PLUGINS-SPEC.md#851-torsion-from-the-iris-pattern)

**Debug images and debug mode** ([10](../spec/PLUGINS-SPEC.md#10-what-every-component-can-declare), [UI-SPEC 14](../spec/UI-SPEC.md#14-debug); the PI: *"a debug image to see the undistorted iris over time"*, *"Those images should not take any cpu and only be active in debug mode, a main system setting. And they are only available locally I think."*): a step declares debug images as data (`d.debug_image`), and in `process()` gets a buffer only while debug mode (`debug.mode`, this computer's) is on and an interface on this computer looked at that image within the last second; otherwise one atomic read. Never in the sample, a recording, a stream or the remote API. The first, `torsion.iris`'s iris now (gray, as compared) and its reference ([8.5.1](../spec/PLUGINS-SPEC.md#851-torsion-from-the-iris-pattern)).

From UI-SPEC 14: **Status:** built 2026-11-21 (the PI: *"a debug image to see the undistorted iris over time"*; *"Those images should not take any cpu and only be active in debug mode, a main system setting. And they are only available locally I think."*).

**Checked in the app** (`--view 4 --debug-open`, with `debug.mode` set): the *Demo video* profile, both eyes, the three images, the left eye's lid and a glint in dull red; the rendered eyes (their eye model and reference from a run of `test_debug_images`), the iris's radial fibres straight down every image, a glint in dull red.

From UI-SPEC 10 (UI-SPEC 14, 2026-11-21): in the interface, debug mode is a system setting, first in System; while it is on, a fifth tab, Debug, shows the steps' debug images by eye, each closed at first and made only while open; only on the computer that tracks. The first, torsion's iris, is in gray, as compared, and the reference.
