# dpi: dual Purkinje imaging

Two eye stages for a dual Purkinje (DPI) tracker, after **Ryan Ressmeyer's** OpenIrisDPI plugin
for OpenIris ([github.com/ryan-ressmeyer/OpenIrisDPI](https://github.com/ryan-ressmeyer/OpenIrisDPI);
Ressmeyer et al., *J. Neurosci. Methods* 2026, 110693), re-implemented from a reading of it with no
code copied:

| Stage | Gives |
|---|---|
| `dpi.p4.blob` | P4, the reflection from the back of the lens (`dpi/p4`), searched where P1 and the pupil put it (`dpi/p4/predicted`), and the DPI signal P4 − P1 (`dpi/p4/minus_p1`); P1 is the core's `oi.glints.blob` (Ryan's P1 method, kept whole: the plugin reads the center of the glints' pattern, `glints_center`) |
| `dpi.eye.center` | the eye's center from P1 and P4 (`oi/eye/center`), which the core's slip estimator (`oi.head.slip`) reads when it is there |

The pupil comes from the core's `oi.pupil.centroid`, which took the idea of Ryan's pupil step: the
pupil is convex, so a reflection over its edge doesn't dent it.

And the calibration **`dpi.gaze.eye_model`**: P1 and P4 to gaze angles with the core's 3D eye model (its
signal, [DPI-SPEC 9](../../docs/spec/DPI-SPEC.md)), so it has placing by hand, one target, the grid,
the globe, the head and the slip.

It needs nothing beyond the core. It brings three profiles of its own (`profiles/`, listed with the
built-in ones while it's on, PLUGINS-SPEC 22.4): "DPI binocular rig" (Teledyne cameras, through
the [spinnaker](../spinnaker/README.md) plugin), "Synthetic DPI rig (basic)" and "Synthetic DPI rig
(realistic)" (no camera needed; the last with the core's ray-traced eyes, the `rendered`
source).
The method, its settings and what differs from Ryan's plugin are in
[DPI-SPEC](../../docs/spec/DPI-SPEC.md). Not yet checked on real DPI images.

| File | |
|---|---|
| `plugin.cpp` | the registration |
| `dpi.hpp`, `stages_dpi.cpp` | the algorithms and the stages |
| `calibration_dpi.cpp` | `dpi.gaze.eye_model` |
| `outputs/dpi/` | the definitions of `dpi/p4`, `dpi/p4/predicted`, `dpi/p4/minus_p1` (generated with the plugin, registered when it loads, PLUGINS-SPEC 18.10) |
| `profiles/` | its three profiles, one file each (PLUGINS-SPEC 22.4) |
| `tests/test_dpi.cpp` | tests on synthetic DPI images with known positions |
| `tests/test_dpi_gaze.cpp` | `dpi.gaze.eye_model` calibrated in the tracker on the synthetic eyes with P4 |
| `tests/test_dpi_rendered.cpp` | tests on the rendered eyes' DPI setup, and on their goggles (the lids in view, the skin lit), against their exact truth (the core's rendered eyes) |
