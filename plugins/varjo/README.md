# varjo: Varjo headsets

Eye tracking in a Varjo headset from its own eye cameras, with the head's movements
([VARJO-SPEC](../../docs/spec/VARJO-SPEC.md)). Ported from the old OpenIris's plugin
(`ocular-motor-lab/VarjoOpenIris`).

- **The source `varjo`:** the headset's two eye cameras (camera 0 the left eye, camera 1 the
  right), 8-bit images at the stream's size and rate (640 × 480 expected), paired by Varjo's frame
  numbers. Settings `source.varjo.*`; the headset opens when tracking starts.
- **`head.varjo`** (whole-frame step): `oi/head/orientation` and `oi/head/position` from the pose
  that comes with each frame, so the head and the eyes are always the same moment.
- **`eyes.varjo`** (whole-frame step): Varjo's own gaze and pupil size per eye (`varjo/gaze`,
  `varjo/pupil`, this plugin's outputs, in `outputs/`), beside OpenIris's, to compare.
- **A simulated headset** (`source.varjo.input` = `simulated`): synthetic eyes, a moving head and
  Varjo's gaze, with known truth, on any computer.
- **Profiles:** "Varjo headset" and "Varjo headset (simulated)", with the head reference
  (`head.reference`) for head calibration.

**Needs** Varjo's Native SDK for a real headset: Windows only, with Varjo Base running
([hardware](../../docs/hardware.md#varjo-headsets)). Set `OPENIRIS_VARJO_SDK_DIR` to the SDK's
folder when configuring. Without it the plugin is still built, with the simulated headset only;
choosing the headset then says what's missing when tracking starts. Varjo's headers and library
aren't in this repository (they're Varjo's).

**Tested** on the simulated headset only. Not yet run on a headset: see VARJO-SPEC 8 and the open
questions in VARJO-SPEC 9 (which channel is which eye, the pose's timing, the images' orientation).

| File | |
|---|---|
| `plugin.cpp` | the registration |
| `varjo.hpp` | what the pieces share: Varjo's axes to OpenIris's, the frame record, the simulated subject |
| `varjo_record.cpp` | the axes, and the frame record (each frame's pose; Varjo's gaze by time) |
| `varjo_source.cpp` | the source: the headset, or the simulated headset |
| `varjo_headset.hpp`, `varjo_headset.cpp` | the real headset through Varjo's SDK (built only with the SDK) |
| `varjo_headset_none.cpp` | without the SDK: says so |
| `stages_varjo.cpp` | `head.varjo`, `eyes.varjo` |
| `outputs/varjo/` | `varjo/gaze`, `varjo/pupil` |
| `tests/test_varjo.cpp` | the axes, the frame record, each frame's pose against the truth, gaze relative to the head after a calibration, the head reference |
