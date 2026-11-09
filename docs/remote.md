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
| `remote.subscribe` | `events`, `samples` (booleans), `decimate`, `outputs` (output IDs) | Notifications on this connection |
| `remote.udp` | `host`, `port`, `outputs` (output IDs), or `enabled: false` | UDP sample push |
| `remote.commands` | | The command list |

`remote.subscribe` changes only what it's given: the rest stays as this connection last set it.
`remote.udp` sets up the server's one UDP stream, replacing whatever any client set up before:
what it isn't given takes its default (`host` 127.0.0.1, the default outputs), not an earlier
call's value.

Errors follow JSON-RPC: `-32700` not JSON, `-32600` not a request, `-32601` unknown method,
`-32000` the command was refused or failed (the message says why, e.g. *"recording.start isn't
allowed while idle"*). A request without `id` is a notification: it runs, with no reply.

### Notifications

After `remote.subscribe`:

```
← {"jsonrpc": "2.0", "method": "event", "params": {"time": 12.3, "happened": 12.3, "frame": 4567, "source": "state", "type": "", "message": "tracking", "data": null}}
← {"jsonrpc": "2.0", "method": "event", "params": {"time": 12.31, "happened": 12.302, "frame": 4570, "source": "saccades.velocity", "type": "saccade_start", "message": "saccade_start", "data": {"eye": "left", "onset_t": 4.5682, "speed_px_s": 344.4}}}
← {"jsonrpc": "2.0", "method": "sample", "params": { …sample… }}
```

Events include commands, settings edits, and state changes (`source: "state"`), and the analysis
plugins' events with their `type` and fields (`data`). `time` is when an event was decided,
`happened` when it happened (host clock): a saccade's start is dated back to its onset. Every
start gets an end; an end cut short says why in `data.ended` (`lost`, `too_long`, `interrupted`).

## Samples (UDP and notifications)

One flat JSON object per sample, keyed like the recording's samples file
([file-formats.md](file-formats.md#samples-_samplestsv)): timing, then each output's status and
fields, named from the output's ID. `null` for values not measured.

```json
{"frame_number": 4567, "source_position": -1, "hw_timestamp": 4.567000, "host_time": 1234.567800,
 "latency": 0.000180, "settings_version": 71,
 "left_pupil_center_status": "good", "left_pupil_center_quality": 0.969,
 "left_pupil_center_x": 160.2500, "left_pupil_center_y": 120.7500,
 "right_pupil_center_status": "good", …,
 "left_pupil_size_status": "good", "left_pupil_size_area": 2471.86, "left_pupil_size_diameter": 56.1000, …,
 "left_gaze_angles_status": "good", "left_gaze_angles_h": 2.3100, "left_gaze_angles_v": -0.8400, …}
```

**Which outputs:** `outputs` in `remote.subscribe` or `remote.udp`, a list of output IDs or
prefixes ending in `*` (`["oi/gaze/angles", "oi/pupil/*"]`, `["*"]` for everything). Without it,
the default: `oi/pupil/center`, `oi/pupil/size`, `oi/gaze/angles`, `oi/head/orientation`, those the
plugins in use produce. Statuses are `good`, `no_pupil`, `blink`, `no_face`…, `held` (repeated from
an earlier frame), `not_tracked` (the eye's camera had no frame). Pupil positions are in
full-sensor pixels (y down); head angles are right-hand Euler angles about the axes of SPEC 9.2
(`head_orientation_euler_z` is yaw, positive to the subject's **left**). UDP datagrams are sent
straight from the live thread, one per sample.

Before 2026-11-09 a sample was `{"frame", "t", "host_t", "latency_ms", "pos", "left": {"status",
"x", "y", "d", "q"}, "right": …, "head": …}`.

## Shared memory

A named object `openiris2_samples` (`/openiris2_samples` on POSIX), version 2, self-describing: a
64-byte header, a table of field names (64 bytes each, named like the samples file's columns), and
a ring of records, one float64 per field. The fields are the default outputs above (the writer can
be given others). A status is a number: 0 not measured, 1 good, 2 no pupil, 3 blink, 4 out of ROI,
5 skipped, 6 failed, 7 no face, 100 held, 101 not tracked; NaN when not measured. The layout is in
[openiris2_shm.h](../clients/c/openiris2_shm.h) and [shm.hpp](../src/remote/include/openiris/shm.hpp).

The writer fills record `i % capacity`, then stores `write_count = i + 1`. A reader copies a record
and checks `write_count` again: if the writer started on that slot meanwhile, it retries. The
fields depend on the plugins in use: when tracking starts with other ones, `generation` changes,
and readers look their fields up again (the C header, Python and the LSL bridge do).

On POSIX a tracker that crashed leaves the object behind; the next tracker replaces it with a new
one. A reader still attached to the old object keeps reading it, but nothing new arrives: it
attaches again, as after any restart. While another tracker is running with the same name, the
second one runs without shared memory and says so (`openiris2-serve` when it starts, the app in
its list of remote channels).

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
| `OpenIris2` | `Gaze` | one per shared-memory field, labeled like the samples file's columns (`frame_number`, `left_pupil_center_x`…; NaN when not measured); made again when the fields change |
| `OpenIris2-Events` | `Markers` | 1 string: events (`source: message`) |

Timestamps are on LSL's clock, from each sample's arrival time, so LSL can align them with other
streams. It's a separate program that reads the shared-memory channel and subscribes to events
over JSON-RPC: liblsl carries its own copy of the networking library OpenIris 2 uses, and the two
can't share one program. LSL is for logging and synchronization; for gaze-contingent control, use
shared memory or UDP.

```bash
build/bin/openiris2-lsl              # Ctrl-C to stop
build/bin/openiris2-lsl --rate 1000  # declare the nominal rate
```
