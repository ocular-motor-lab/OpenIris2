# dpi: dual Purkinje imaging

Three eye stages and a calibration for a dual Purkinje (DPI) tracker, after **Ryan Ressmeyer's** OpenIrisDPI plugin
for OpenIris ([github.com/ryan-ressmeyer/OpenIrisDPI](https://github.com/ryan-ressmeyer/OpenIrisDPI);
Ressmeyer et al., *J. Neurosci. Methods* 2026, 110693), re-implemented from a reading of it with no
code copied:

| Stage | Slot | Gives |
|---|---|---|
| `glints.p1` | glints | P1, the corneal reflection (`dpi/p1`), also as the eye's glint labeled P1 |
| `pupil.hull` | pupil | the pupil as the convex hull of its dark pixels: center, size, ellipse |
| `dpi.p4` | extras | P4, the reflection from the back of the lens (`dpi/p4`), and the DPI signal P4 − P1 (`dpi/p4_p1`) |
| `gaze.dpi` | calibration | gaze in degrees from P4 − P1, fitted on a grid of targets (`oi/gaze/angles`, model `dpi/model/gaze`) |

It needs nothing beyond the core. The built-in profiles "DPI rig" (Teledyne cameras, through the
[spinnaker](../spinnaker/README.md) plugin), "Synthetic eyes, DPI" and "Rendered eyes, DPI" (no camera
needed; the last with the [rendered](../rendered/README.md) plugin's ray-traced eyes) use it.
The method, its settings and what differs from Ryan's plugin are in
[DPI-SPEC](../../docs/spec/DPI-SPEC.md). Not yet checked on real DPI images.

Ryan's repository is licensed GPL-3.0; his agreement to this re-implementation, and how to credit
him, should be confirmed before OpenIris 2 is published.

| File | |
|---|---|
| `plugin.cpp` | the registration |
| `dpi.hpp`, `stages_dpi.cpp` | the algorithms and the three stages |
| `calibration_dpi.cpp` | `gaze.dpi` |
| `outputs/dpi/` | the definitions of `dpi/p1`, `dpi/p4`, `dpi/p4_p1` (compiled into the core) and of the model `dpi/model/gaze` |
| `tests/test_dpi.cpp` | tests on synthetic DPI images with known positions, and the calibration |
| `tests/test_dpi_rendered.cpp` | tests on the rendered eyes' DPI setup, against their exact truth (built with the rendered plugin) |
