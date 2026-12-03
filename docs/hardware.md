# Cameras and wiring

## Teledyne cameras (Spinnaker)

OpenIris 2 uses Teledyne cameras (Blackfly S and others) through Teledyne's **Spinnaker SDK**: one
camera, or **up to eight cameras wired so that one triggers all the others**, so all take each
image at the same moment. With two, this is the setup of OpenIris's "Spinnaker Dual Camera" system,
with the same wiring; more cameras are more followers on the same trigger wire.

### Installing the SDK

The SDK is proprietary and needs a free Teledyne login to download, so it isn't included. OpenIris
2 builds without it, and then says so when the Teledyne source is chosen.

- **macOS** (Apple Silicon, macOS 14 or later): Spinnaker 4.x for macOS. It needs Homebrew and
  `brew install pkg-config libomp libusb ffmpeg@6` (exactly ffmpeg 6) first. The installer isn't
  signed: allow it in System Settings → Privacy & Security ("Open Anyway"). Its README then
  suggests `sudo xattr -r -d com.apple.quarantine /usr/local/lib/` so programs can load the
  libraries.
- **Windows and Linux:** Spinnaker 4.x from the same page.

Then configure and build again: CMake prints `OpenIris 2: Spinnaker SDK found (…)` when it finds it
(in `/usr/local`, `/Applications/Spinnaker`, `/opt/spinnaker` or
`C:/Program Files/Teledyne/Spinnaker`; elsewhere, set `OPENIRIS_SPINNAKER_DIR`).

A copy of OpenIris 2 made to run on another computer (`docs/building.md`, "Packages") doesn't
include the SDK: its license agreement lets only equipment manufacturers pass its libraries on, in
their own products. Install the SDK on that computer too.

Reading the input lines with every frame (below) needs camera firmware **2306.0.653.0 or later**;
the log says each camera's firmware when it opens, and warns if it's older. Update it in SpinView
(right-click the camera, Update Device Firmware), one camera connected at a time.

### Checking the cameras

```bash
build/bin/openiris2-spinnaker                  # every camera connected (up to 8), tracks 5 s, prints what came in
build/bin/openiris2-spinnaker --cameras 5 --leader 0 --rate 500 --seconds 10 --record /tmp/check
```

Every second it prints the frames grabbed per camera, the frame sets made, **unpaired** frames,
each camera's **camera gaps** (frames it dropped), the input lines and the latency. At the end it
prints each camera's frames and losses, and exits with 1 if a camera got no frames or frames went
unpaired. A frame set is complete when every camera's frame of a trigger has arrived; a frame whose
partner some camera lost is unpaired. With the cameras wired correctly, unpaired stays at 0.

- **A follower grabs nothing:** its trigger isn't arriving. Check its red wire and the grounds.
- **Unpaired grows every second:** a follower missed a trigger, and its frames are numbered behind
  the others' from then on. Check the trigger line (below), then start again.
- **Camera gaps:** frames a camera took that never arrived. The check says which were lost by the
  cameras (on their side, usually USB bandwidth: below) and which for want of a free frame here.

**Without the trigger.** `--free` (the setting `source.spinnaker.cameras.trigger` off) runs each camera on
its own clock at the frame rate, the trigger wire unused. Their frames are then taken at different
moments, up to half a period apart, and OpenIris pairs them by time, on each camera's clock mapped onto
the computer's ([D560](decisions/560-the-set-time-is-on-the-computers-clock.md)); the cameras' first frames
and the faster camera's extra frame every few minutes (their crystals differ by a few ppm) go into no
frame set, and are recorded all the same. For binocular work at high speed keep the trigger: the eyes are
then seen at the same moment.

Either way, the source latches each camera's clock once a second, so each frame's `time` is its camera's
own timestamp on the computer's clock, without the frame's transfer delay.

### Wiring several cameras

All cameras are wired the same way; the software picks which one leads (setting
`source.spinnaker.cameras.leader`). The wires of the GPIO cable (line numbers as the software uses them):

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
- **Trigger:** all red wires together. The leader drives its line 2 with its exposure signal; every
  other camera takes a frame on each rising edge of it.
- **Strobe:** all white and green wires together (the leader's white line drives them; the others
  hold theirs high).

**One leader, several followers.** Teledyne's GPIO pages for the Blackfly S USB3 family
([electrical characteristics](https://softwareservices.flir.com/BFS-U3-200S6/latest/Family/ElectricalGPIO.htm),
read for the BFS-U3-200S6; check the BFS-U3-04S2M's own) give line 2 as an output that is **open drain**:
it pulls the line low and something else must pull it high, and it can sink at most **25 mA**. As
an input, line 2 reads low below 1.4 V and high above 2.6 V (up to 24 V). So the leader doesn't
drive current into each follower: it only sinks what pulls the line up. What more followers change
is more wire and more inputs on the line, which slow its rising edge. Teledyne doesn't say whether
the inputs pull up themselves; two cameras work with the red wires simply joined. With four
followers:

1. Run `openiris2-spinnaker` with all the cameras: every follower should grab as many frames as the
   leader, and unpaired stay at 0.
2. If a follower grabs nothing or misses triggers, add **one pull-up resistor** from the red line to
   a 3.3 V or 5 V supply whose ground joins the brown wires: 1 kΩ to 3.3 V draws 3.3 mA while the
   leader holds the line low, well under its 25 mA. Keep the red wires short.
3. If that isn't enough, give each follower its own copy of the trigger through a logic buffer
   (one input from the leader's red wire, one output per follower, powered as above).

### USB bandwidth

Each camera sends width × height × frame rate bytes (Mono8, one byte a pixel): 720 × 450 at 500 Hz
is **162 MB/s**. A USB 3 host controller carries about **320–380 MB/s in all**, however many ports
it has, and a hub shares its one port's: **at most two such cameras per controller**. Five cameras
at 500 Hz (810 MB/s) need three controllers, for example the computer's own and a PCIe USB 3 card
with a controller per port. Smaller images or a lower rate let more cameras share one.

When the cameras open, the log says what each sends and what its USB link is set to carry, and for
the cameras Spinnaker lists on each of its interfaces, what they send together, with a warning
above 380 MB/s. Each time a camera opens, its link's throughput limit
(`DeviceLinkThroughputLimit`) is set to the most it allows: a camera can come back from a power
cycle with a lower limit, which caps its frame rate.

### Synchronizing with other hardware

The black wire (line 0) of each camera is free: connect a signal from a stimulus computer (its
ground to the brown wires). The state of the input lines at the end of each exposure is recorded
with every frame (the `lines` column of `_frames.tsv`, bit 0 for line 0; see
[file-formats.md](file-formats.md)).

### Settings

`source.spinnaker.cameras.*`: the frame rate, which camera leads (one of
the cameras used: Start says so otherwise), and per camera its serial number (filled in when it
first opens, so each camera stays put), the image size read from the sensor (applies at Start), its
position on the sensor (moves while tracking, and `camera.center_roi` centers it on the eye),
exposure (0: as long as the frame rate allows) and gain. Smaller images, shorter ones especially,
allow higher frame rates. What a camera did with the exposure and gain asked is read back from it, never
assumed: each frame carries them (`exposure_ms`, `gain_db` in `_frames.tsv`; the camera's own chunk data if the
model sends it, else the values read back after they were set) and the Cameras tab shows them beside the
request where they differ (the frame rate cuts an exposure, and a camera has a range and steps).
What each camera sees is `rig.camera<N>.sees`: until it's set, camera 0 sees
the left eye, camera 1 the right, and any others nothing. The profile "Blackfly cameras, five on a bar"
sets up five cameras as the realistic synthetic eyes' five-camera rig.

When tracking stops, the cameras are set back to running on their own, so SpinView finds them
working.

## Varjo headsets

The `varjo` plugin tracks the eyes from a Varjo headset's own eye cameras. The source also gives the
head's pose from the headset's tracking with each frame, and Varjo's own gaze
([VARJO-SPEC](spec/VARJO-SPEC.md)). Not yet run on a headset: what to check first is in VARJO-SPEC 9.

- **Windows only:** Varjo Base installed and running, the headset connected. Varjo's own eye
  tracking calibrated in Varjo Base if you want its gaze beside OpenIris's (`varjo/eye`).
- **Varjo's Native SDK** (from Varjo's developer site): configure with
  `-DOPENIRIS_VARJO_SDK_DIR=<the SDK's folder>` (the one with `include/Varjo.h` and
  `lib/VarjoLib.lib`); CMake prints `Varjo SDK found` when it finds it, and copies the SDK's
  `bin/VarjoLib.dll` next to the plugin. A package leaves `VarjoLib.dll` out unless built with
  `-DOPENIRIS_BUNDLE_VARJO=ON`: put it next to `openiris2.exe`
  ([Packages](building.md#packages-running-on-another-computer); GitHub's *Windows package* workflow
  builds one by hand).
- **The eye camera stream** may need allowing in Varjo Base (or a license): without it, Start says
  the headset offers no eye camera stream.
- **Settings** `source.varjo.cameras.*`: `swap_eyes` if the left and right eyes come out swapped (close one
  eye to check), `gaze` to leave out Varjo's gaze. The profile "Varjo headset (simulated)" runs the
  same steps on a simulated headset, on any computer.
