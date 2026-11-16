# Cameras and wiring

## Teledyne cameras (Spinnaker)

OpenIris 2 uses Teledyne cameras (Blackfly S and others) through Teledyne's **Spinnaker SDK**: one
camera, or **two cameras wired so that one triggers the other**, so both take each image at the
same moment. This is the setup of OpenIris's "Spinnaker Dual Camera" system, with the same wiring.

### Installing the SDK

The SDK is proprietary and needs a free Teledyne login to download, so it isn't included. OpenIris
2 builds without it, and then says so when the Teledyne source is chosen.

- **macOS** (Apple Silicon, macOS 14 or later): Spinnaker 4.x for macOS. It needs Homebrew and
  `brew install pkg-config libomp libusb ffmpeg@6` (exactly ffmpeg 6) first. The installer isn't
  signed: allow it in System Settings → Privacy & Security ("Open Anyway"). Its README then
  suggests `sudo xattr -r -d com.apple.quarantine /usr/local/lib/` so programs can load the
  libraries.
- **Windows and Linux:** Spinnaker 4.x from the same page.

Then configure and build again: CMake prints `Spinnaker SDK: …` when it finds it (in
`/usr/local`, `/Applications/Spinnaker`, `/opt/spinnaker` or `C:/Program Files/Teledyne/Spinnaker`;
elsewhere, set `OPENIRIS_SPINNAKER_DIR`).

A copy of OpenIris 2 made to run on another computer (`docs/building.md`, "Packages") doesn't
include the SDK: its license agreement lets only equipment manufacturers pass its libraries on, in
their own products. Install the SDK on that computer too.

Reading the input lines with every frame (below) needs camera firmware **2306.0.653.0 or later**;
the log says each camera's firmware when it opens, and warns if it's older. Update it in SpinView
(right-click the camera, Update Device Firmware), one camera connected at a time.

### Checking the cameras

```bash
build/bin/openiris2-spinnaker                  # lists the cameras, tracks 5 s, prints what came in
build/bin/openiris2-spinnaker --rate 500 --seconds 10 --record /tmp/check
```

Every second it prints the frames grabbed per camera, the frame sets made, **unpaired** frames and
**camera gaps** (frames dropped), the input lines and the latency. With two cameras wired
correctly, unpaired stays at 0: every frame of one camera has its partner from the other. If one
camera grabs nothing, its trigger isn't arriving: check the red wires and the grounds.

### Wiring two cameras

All cameras are wired the same way; the software picks which one leads (setting
`source.spinnaker.leader`). The wires of the GPIO cable (line numbers as the software uses them):

| Color | Line | Function |
| --- | --- | --- |
| Black | 0 | Opto-isolated input: free for a sync signal |
| White | 1 | Opto-isolated output (strobe) |
| Red | 2 | Non-isolated input/output: **the trigger** |
| Green | 3 | Non-isolated input |
| Blue | – | Opto-isolated ground |
| Brown | – | Camera ground |

Connect:

- **Grounds:** all blue and brown wires of all cameras together.
- **Trigger:** all red wires together. The leader drives its line 2 with its exposure signal; the
  others take a frame on each rising edge.
- **Strobe:** all white and green wires together (the leader's white line drives them; the others
  hold theirs high).

### Synchronizing with other hardware

The black wire (line 0) of each camera is free: connect a signal from a stimulus computer (its
ground to the brown wires). The state of the input lines at the end of each exposure is recorded
with every frame (the `lines` column of `_frames.tsv`, bit 0 for line 0; see
[file-formats.md](file-formats.md)).

### Settings

`source.spinnaker.*`: the number of cameras (1 or 2), the frame rate, which camera leads, and per
camera its serial number (filled in when it first opens, so the left and right cameras stay put),
the image size read from the sensor (applies at Start), its position on the sensor (moves while
tracking, and `camera.center_roi` centers it on the eye), exposure (0: as long as the frame rate
allows) and gain. Smaller images, shorter ones especially, allow higher frame rates.

When tracking stops, the cameras are set back to running on their own, so SpinView finds them
working.

## Varjo headsets

The `varjo` plugin tracks the eyes from a Varjo headset's own eye cameras. The source also gives the
head's pose from the headset's tracking with each frame, and Varjo's own gaze
([VARJO-SPEC](spec/VARJO-SPEC.md)). Not yet run on a headset: what to check first is in VARJO-SPEC 9.

- **Windows only:** Varjo Base installed and running, the headset connected. Varjo's own eye
  tracking calibrated in Varjo Base if you want its gaze beside OpenIris's (`varjo/gaze`).
- **Varjo's Native SDK** (from Varjo's developer site): configure with
  `-DOPENIRIS_VARJO_SDK_DIR=<the SDK's folder>` (the one with `include/Varjo.h` and
  `lib/VarjoLib.lib`); CMake prints `Varjo SDK found` when it finds it, and copies the SDK's
  `bin/VarjoLib.dll` next to the plugin. A package leaves `VarjoLib.dll` out unless built with
  `-DOPENIRIS_BUNDLE_VARJO=ON`: put it next to `openiris2.exe`
  ([Packages](building.md#packages-running-on-another-computer); GitHub's *Windows package* workflow
  builds one by hand).
- **The eye camera stream** may need allowing in Varjo Base (or a license): without it, Start says
  the headset offers no eye camera stream.
- **Settings** `source.varjo.*`: `swap_eyes` if the left and right eyes come out swapped (close one
  eye to check), `gaze` to leave out Varjo's gaze. The profile "Varjo headset (simulated)" runs the
  same steps on a simulated headset, on any computer.
