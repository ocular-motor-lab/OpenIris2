# spinnaker: Teledyne cameras

The source `spinnaker`: Blackfly S and other Teledyne cameras through Teledyne's Spinnaker
SDK, one camera, or two wired so that one triggers the other ([hardware](../../docs/hardware.md)).
Its settings are `source.spinnaker.*`; the cameras open when tracking starts. The command
`spinnaker.list` lists the cameras connected (`devices`: each camera's model as its title, its
serial as its detail).

Built only where the Spinnaker SDK is installed (it's proprietary, and needs a login to download;
`OPENIRIS_SPINNAKER_DIR` if it isn't in a usual place). On a computer without the SDK the module
doesn't load, the log says why, and everything else runs.

`openiris2-spinnaker` checks the cameras without the user interface: it lists them, tracks for a
few seconds and prints what came in (frame rate, dropped frames, frames without a partner, the
input lines).

| File | |
|---|---|
| `plugin.cpp` | the registration |
| `spinnaker.hpp`, `spinnaker_source.cpp` | the source |
| `openiris2-spinnaker.cpp` | the check |
