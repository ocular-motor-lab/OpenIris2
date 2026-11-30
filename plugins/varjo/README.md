# varjo: Varjo headsets

Eye tracking in a Varjo headset from its own eye cameras, with the head's movements
([VARJO-SPEC](../../docs/spec/VARJO-SPEC.md)). Ported from the old OpenIris's plugin
(`ocular-motor-lab/VarjoOpenIris`).

- **The source `varjo.cameras`:** the headset's two eye cameras (camera 0 the left eye, camera 1 the
  right), 8-bit images at the stream's size and rate (640 × 480 expected), paired by Varjo's frame
  numbers. Settings `source.varjo.cameras.*`; the headset opens when tracking starts.
- **What the source gives with each frame** (its own outputs, the step *Source*: VARJO-SPEC 10):
  `oi/head/tracker_pose`, the headset's orientation and position in Varjo's tracking space at the
  frame's moment: the pose that comes with the frame if there is one, otherwise (an XR-4: its frames
  come with none) Varjo's head pose from its frame loop, 75 Hz, interpolated to the frame's time (the
  head step `oi.head.sensor` gives the head in the world from it); and Varjo's own gaze and pupil size per eye
  (`varjo/eye`, `varjo/pupil`, this plugin's outputs, in `outputs/`), beside OpenIris's, to
  compare (off with `source.varjo.cameras.gaze`). A recording gives them back when it plays.
- **A simulated headset** (`source.varjo.cameras.input` = `simulated`): synthetic eyes, a moving head and
  Varjo's gaze, with known truth, on any computer.
- **Profiles:** "Varjo headset" and "Varjo headset (simulated)", with the head from the headset's
  pose (`oi.head.sensor`) and its reference (`oi.head.reference_fit`): the gaze calibration's one target sets
  the head at rest, then the head and gaze in the world.
- **Calibration targets in the headset** (VARJO-SPEC 11.1): while a procedure runs, the headset
  shows a black field with the target over whatever application is running, for both eyes or the
  one `calibration.target_eyes` names; Calibrate's *Start calibration* works as on a desktop.

**Needs** Varjo's Native SDK for a real headset: Windows only, with Varjo Base running
([hardware](../../docs/hardware.md#varjo-headsets)). Set `OPENIRIS_VARJO_SDK_DIR` to the SDK's
folder when configuring. Without it the plugin is still built, with the simulated headset only;
choosing the headset then says what's missing when tracking starts. Varjo's headers and library
aren't in this repository (they're Varjo's).

**Tested** on the simulated headset, and run on an XR-4 (2026-11-20, Varjo Base 4.16, SDK 4.14):
both eye cameras at 200 Hz, 640 × 480, upright, no frames lost; the eye cameras stream only while
the headset is worn; its frames carry no pose (the identity), hence the frame loop's. Still open in
VARJO-SPEC 9: which channel is which eye, the pose's timing against a head shake.

| File | |
|---|---|
| `plugin.cpp` | the registration |
| `varjo.hpp` | what the pieces share: Varjo's axes to OpenIris's, the frame record, the simulated subject |
| `varjo_record.cpp` | the axes, and the frame record (each frame's pose; Varjo's gaze by time) |
| `varjo_source.cpp` | the source: the headset, or the simulated headset; the head and Varjo's gaze it gives |
| `varjo_headset.hpp`, `varjo_headset.cpp` | the real headset through Varjo's SDK (built only with the SDK) |
| `varjo_display.hpp`, `varjo_display.cpp` | the calibration targets, drawn in the headset (Direct3D 11; built only with the SDK) |
| `varjo_headset_none.cpp` | without the SDK: says so |
| `outputs/varjo/` | `varjo/eye`, `varjo/pupil` |
| `tests/test_varjo.cpp` | the axes, the frame record, each frame's pose against the truth, gaze relative to the head after a calibration, the head reference, a recording giving the head and Varjo's gaze back |
