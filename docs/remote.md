# Remote control and live data

OpenIris 2 offers four channels (spec 14.2). The user interface and `openiris2-serve` start all of
them; settings `remote.*` turn them on and off and choose the address.

| Channel | Use | Default |
|---|---|---|
| JSON-RPC 2.0 over TCP | Commands, replies, notifications | `127.0.0.1:9010` |
| UDP push | Live samples to another computer | off until a client asks |
| Shared memory | Live samples on this computer, microseconds | `openiris2_samples` |
| OpenIris text protocol | Existing OpenIris scripts | TCP `9002`, UDP `9003` |
| Lab Streaming Layer | Synchronizing with EEG and other devices | run `openiris2-lsl` |

Everything listens on `127.0.0.1` by default: anyone who can connect controls the tracker, so
listening on the network (`remote.bind` = `0.0.0.0`) is an explicit choice.

Clients: [Python](../clients/python/openiris2.py) (standard library), [MATLAB](../clients/matlab/)
(no toolboxes), [C](../clients/c/openiris2_shm.h) (shared memory, header-only).

## JSON-RPC over TCP

One JSON object per line (UTF-8, ending in `\n`):

```
→ {"jsonrpc": "2.0", "id": 1, "method": "tracking.start", "params": {}}
← {"jsonrpc": "2.0", "id": 1, "result": {}}
```

`method` is any command from the registry, the same ones the user interface uses.
`remote.commands` lists them with their help and the states in which each is allowed. The main
ones:

| Command | Parameters |
|---|---|
| `status` | |
| `tracking.start`, `tracking.stop` | `pacing`: `"real_time"` or `"as_fast_as_possible"` |
| `recording.start`, `recording.stop` | `name` |
| `event.add` | `message`, `source` |
| `settings.get`, `settings.set` | `path`, `value`. Subject parameters are per eye: `pipeline.pupil.threshold.left` and `.right`; the path without the eye sets both |
| `source.synthetic`, `source.video`, `source.recording` | `files` / `folder`, `loop` |
| `source.samples` | the sample videos as live cameras, looping: `files` (optional, found automatically), `frame_rate` (optional) |
| `source.webcam` | `index`, `width`, `height`, `fps` (all optional; 1280 × 720 at 30 Hz by default) |
| `pipeline.list`, `pipeline.set` | the stages available and in use; `slot`, `stage` |
| `pipeline.frameset` | `stages`: the frame-set stages, run in order on whole frames before the eye pipelines (`["face.mediapipe"]` for a webcam), `[]` for none |
| `playback.pause`, `playback.play`, `playback.seek`, `playback.step` | `position` / `frames` |
| `processing.run` | `files` or `folder`, `name` |
| `profile.list`, `profile.load`, `profile.save` | `name`, `description` |

Remote-only methods:

| Method | Parameters | Effect |
|---|---|---|
| `remote.subscribe` | `events`, `samples` (booleans), `decimate` | Notifications on this connection |
| `remote.udp` | `host`, `port`, or `enabled: false` | UDP sample push |
| `remote.commands` | | The command list |

Errors follow JSON-RPC: `-32700` not JSON, `-32600` not a request, `-32601` unknown method,
`-32000` the command was refused or failed (the message says why, e.g. *"recording.start isn't
allowed while idle"*). A request without `id` is a notification: it runs, with no reply.

### Notifications

After `remote.subscribe`:

```
← {"jsonrpc": "2.0", "method": "event", "params": {"time": 12.3, "frame": 4567, "source": "state", "message": "tracking"}}
← {"jsonrpc": "2.0", "method": "sample", "params": { …sample… }}
```

Events include commands, settings edits, and state changes (`source: "state"`).

## Samples (UDP and notifications)

```json
{"frame": 4567, "t": 4.567, "host_t": 1234.5678, "latency_ms": 0.18, "pos": -1,
 "left":  {"status": "good", "x": 160.25, "y": 120.75, "d": 56.1, "q": 0.97},
 "right": {"status": "good", "x": 158.10, "y": 121.02, "d": 55.8, "q": 1.0},
 "head": null}
```

`x`, `y`: pupil centroid in full-sensor pixels (y down). `d`: equivalent diameter, px. `q`: quality
(0–1). `null` for values not measured, or for an eye that isn't tracked. With a webcam (face
tracking) the iris stands in for the pupil, and `head` is
`{"status": "good", "yaw": …, "pitch": …, "roll": …, "x": …, "y": …, "z": …}`: degrees, positive
toward the subject's right, chin up and right ear down, relative to facing the camera; the nose
tip's position from the camera in mm (to the subject's right, up, distance). UDP datagrams are sent
straight from the live thread, one per sample.

## Shared memory

A named object `openiris2_samples` (`/openiris2_samples` on POSIX) with a 64-byte header and a
ring of 80-byte records. The layout is in
[openiris2_shm.h](../clients/c/openiris2_shm.h) and [shm.hpp](../src/remote/include/openiris/shm.hpp).
The writer fills record `i % capacity`, then stores `write_count = i + 1`. A reader copies the newest
record and checks `write_count` again: if the writer started on that slot meanwhile, it retries.

## OpenIris text protocol

For existing OpenIris scripts, including OpenIris's MATLAB client, which was tested unchanged. One
command per line (TCP) or per datagram (UDP), as `COMMAND` or `COMMAND|data`, any case:

| Command | Reply |
|---|---|
| `STARTRECORDING`, `STOPRECORDING` | none |
| `SETSESSIONNAME|name` | none |
| `RECORDEVENT|message` | the current frame number |
| `GETDATA` | the latest data, in OpenIris's JSON layout (`Left.Pupil.Center.X`…) |
| `WAITFORDATA` | the same, for the next new sample |
| `CALIBRATION|message` | `ack` (calibration comes in v3) |
| `TESEMPTY` | `D` |

Unknown commands are ignored, as in OpenIris.

## Lab Streaming Layer

`openiris2-lsl` publishes a running OpenIris 2's data as two LSL streams:

| Stream | Type | Channels |
|---|---|---|
| `OpenIris2` | `Gaze` | 9: frame, then x, y, diameter, quality for the left and right eyes (px; NaN when not measured) |
| `OpenIris2-Events` | `Markers` | 1 string: events (`source: message`) |

Timestamps are on LSL's clock, from each sample's arrival time, so LSL can align them with other
streams. It's a separate program that reads the shared-memory channel and subscribes to events
over JSON-RPC: liblsl carries its own copy of the networking library OpenIris 2 uses, and the two
can't share one program. LSL is for logging and synchronization; for gaze-contingent control, use
shared memory or UDP.

```bash
build/src/tools/openiris2-lsl              # Ctrl-C to stop
build/src/tools/openiris2-lsl --rate 1000  # declare the nominal rate
```
