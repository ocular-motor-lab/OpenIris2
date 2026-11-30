# spinnaker: Teledyne cameras

The source `spinnaker.cameras`: Blackfly S and other Teledyne cameras through Teledyne's Spinnaker
SDK, one camera, or up to eight wired so that one (the leader) triggers all the others
([hardware](../../docs/hardware.md): the wiring, one leader with several followers, USB bandwidth).
Its settings are `source.spinnaker.cameras.*`; the cameras open when tracking starts. The command
`source.devices {"type": "spinnaker.cameras"}` lists the cameras connected (`devices`: each camera's
model as its title, its serial as its detail).

Built only where the Spinnaker SDK is installed (it's proprietary, and needs a login to download;
`OPENIRIS_SPINNAKER_DIR` if it isn't in a usual place). On a computer without the SDK the module
doesn't load, the log says why, and everything else runs.

`openiris2-spinnaker` checks the cameras without the user interface: it lists them, tracks for a
few seconds with every camera connected (or `--cameras N`, `--leader N`) and prints what came in
(frame rate, each camera's dropped frames, frames without all their partners, the input lines),
then each camera's frames, saying which got no triggers.

When the cameras open, each one's USB link is set to carry the most it can
(`DeviceLinkThroughputLimit`, which a power cycle can lower), and the log says what each camera
sends against it, and what the cameras on each of Spinnaker's USB interfaces send together: one
USB 3 controller carries about 320–380 MB/s, two cameras at 720 × 450 and 500 Hz.

| File | |
|---|---|
| `plugin.cpp` | the registration |
| `spinnaker.hpp`, `spinnaker_source.cpp` | the source |
| `spinnaker_plan.hpp` | which connected camera each camera is, the leader, the start order, USB bandwidth: no SDK, tested on every computer |
| `openiris2-spinnaker.cpp` | the check |
| `tests/test_spinnaker_plan.cpp` | the plan's tests; with the SDK, the source's settings for up to eight cameras and the five-camera profile |
