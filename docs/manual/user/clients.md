# The clients: Python, MATLAB, C and the rest

A client is a program or a file you put in your own program to talk to the engine: control it
(start, record, mark) and receive what it measures, live. OpenIris 2 comes with three, one for each
language labs use, and speaks plain JSON, so any other language can do the same.

## Which one

| You are writing | Use | Why |
|---|---|---|
| A script that runs an experiment: start, record, mark, calibrate | [Python](#python) or [MATLAB](#matlab) | Commands over the network, a line each |
| A stimulus that reacts to where the eye is, on the **same computer** | [Shared memory](#shared-memory-from-c-and-python) | Microseconds from the tracker to you, no network |
| The same, from another computer | [UDP](#python) | One datagram a sample, as it is made |
| A recording to line up with EEG or other devices | [Lab Streaming Layer](#lab-streaming-layer) | LSL aligns its clocks |
| Anything else (R, Julia, Unity…) | [JSON-RPC](script-the-engine.md#below-the-clients) | A TCP socket and one JSON object a line |

For gaze-contingent control use shared memory or UDP; LSL is for logging and synchronizing, not for control.

## Python

[`clients/python/openiris2.py`](../../../clients/python/openiris2.py): one file, standard library only. Copy it next to your script. Connecting, commands and marks:

```python run
import time
from openiris2 import OpenIris

with OpenIris() as oi:                      # 127.0.0.1, port 9010
    oi.call("settings.set", path="source.cameras.synthetic.frame_rate", value=100)
    oi.call("tracking.start")
    time.sleep(1)
    oi.event("stimulus on")                 # a mark; with a recording on, it is in its log
    print(oi.status()["state"])
```

```text output
tracking
```

`oi.call(command, **parameters)` is every command there is ([the reference](../reference/commands.md) lists them);
it raises `OpenIrisError` when the engine refuses. [Script the engine](script-the-engine.md) goes through them.

**Samples as they are made** come by UDP: `oi.samples()` tells the engine to send them to this computer and gives
you the stream (`outputs=[…]` asks for others than the default pupil, gaze and head columns):

```python run
from openiris2 import OpenIris

with OpenIris() as oi, oi.samples() as stream:
    batch = list(stream.take(20, timeout=5))
    last = batch[-1]
    print(len(batch), last["left_pupil_center_status"], "left_eye_angles_h" in last)
    print(stream.latest(timeout=5)["frame_number"] >= last["frame_number"])   # the newest, for control
```

```text output
20 good True
True
```

A sample is a dict named like the recording's columns (`frame_number`, `left_pupil_center_x`,
`left_pupil_center_status`…); `None` is a value not measured. The same object, as one JSON line, is what
goes by UDP to any program that listens.

The client also has the eye images, a few a second, each with the sample of the same frame, for drawing what the
tracker sees ([remote.md](../../remote.md#eye-images)):

![Both synthetic eyes as the camera sees them, a circle at the size of the pupil the tracker found and a cross at its center, moving as the eyes do](../media/eye-tracking.gif)

*Made by [eye-tracking.py](../media/eye-tracking.py): `oi.images()` and the pupil's columns of each sample, drawn with Pillow.*

**A calibration your program draws** (PsychoPy and the like): `oi.calibrate(component, procedure)` starts the run with the targets shown
by your program and follows it, `fick_to_screen` turns each target's angles into millimeters on the screen. [Script the
engine](script-the-engine.md#a-calibration-your-program-draws) shows it.

**A recording's sidecar,** with its version checked first: `read_sidecar(folder)` returns it as a dict, and raises
`RecordingFormatError` for a recording of a newer format than this file reads, naming both numbers
([the recording folder](recording-folder.md#the-version)). Reading the folder's other files comes after.

## Shared memory, from C and Python

A stimulus program on the tracking computer can read each sample from shared memory the instant it is made.
The engine writes a ring of records to the object `openiris2_samples` (setting `remote.shm`); a reader copies the newest and
checks that the writer did not overwrite it meanwhile. The fields are named like the samples' columns, and a
status is a number: `OI2_STATUS_GOOD` is 1, and the rest are in the header.

From Python, the client does it:

```python run
from openiris2 import SharedMemorySamples

with SharedMemorySamples() as shm:             # "openiris2_samples"
    s = shm.latest(timeout=5)
    print(s["left_pupil_center_status"] in ("good", "no_pupil", "blink"), type(s["left_pupil_center_x"]).__name__)
```

```text output
True float
```

From C, one header, [`clients/c/openiris2_shm.h`](../../../clients/c/openiris2_shm.h), C99 or C++, no library:

```c run
#include <stdio.h>
#include "openiris2_shm.h"

int main(void) {
    oi2_shm shm;
    if (oi2_shm_open(&shm, "openiris2_samples") != 0) {
        fprintf(stderr, "OpenIris 2 is not running\n");
        return 1;
    }
    int status = oi2_shm_field(&shm, "left_pupil_center_status");
    int x = oi2_shm_field(&shm, "left_pupil_center_x");
    if (status < 0 || x < 0) {                                 /* the steps in use do not make it */
        fprintf(stderr, "no pupil center in these samples\n");
        return 1;
    }
    double values[OI2_MAX_FIELDS];
    for (long tries = 0; tries < 100000000L && !oi2_shm_latest(&shm, values); ++tries) {
    }                                                          /* a stimulus program asks again every frame */
    printf("left pupil %s\n", values[status] == OI2_STATUS_GOOD ? "good" : "not good");
    printf("x is %s\n", values[x] == values[x] ? "a number" : "not measured (NaN)");
    oi2_shm_close(&shm);
    return 0;
}
```

```text output
left pupil good
x is a number
```

The fields depend on the steps in use: when tracking starts with other steps, `oi2_shm_generation()` changes and
you look your fields up again. Only one OpenIris 2 on a computer can have the name; a second runs without shared
memory and says so.

## MATLAB

[`clients/matlab/OpenIris.m`](../../../clients/matlab/OpenIris.m): one class, R2020b or later, no toolboxes.
Commands go over TCP, samples over UDP:

```matlab
oi = OpenIris();                                 % 127.0.0.1:9010
oi.call("tracking.start");
oi.call("recording.start", struct("name", "subject01"));
oi.event("stimulus on");
oi.startSamples();                               % UDP, one datagram per sample
s = oi.latestSample();                           % the newest, for gaze-contingent use
fprintf("%.2f %.2f\n", s.left_eye_angles_h, s.left_eye_angles_v);
oi.stopSamples();
oi.call("recording.stop");
oi.call("tracking.stop");
```

A sample is a struct named like the columns (`s.left_pupil_center_x`); `[]` is not measured.

**A calibration your program draws.** With Psychtoolbox, or anything that draws on a screen the subject looks at, OpenIris 2
leads and your program draws each target it is told. `startCalibration` starts the run, `nextCalibrationEvent` takes what has come
(`nextCalibrationEvent(0)` never waits, for the display loop), a `target` event says where (`ev.at`, Fick degrees `[h v]`) and
for which eye (`ev.seen_by`), an `end` event says it is over, and `OpenIris.fickToScreen` turns the angles into millimeters on the
screen:

```matlab run
oi = OpenIris("127.0.0.1", 9010);
if oi.status().state ~= "idle", oi.call("tracking.stop"); end              % a profile loads while idle
oi.call("profile.load", struct("name", "Basic synthetic eyes, 1000 Hz"));
oi.call("settings.set", struct("path", "source.cameras.synthetic.frame_rate", "value", 100));
oi.call("settings.set", struct("path", "calibration.gaze.eye_model.settle", "value", 0.3));
oi.call("settings.set", struct("path", "calibration.gaze.eye_model.collect", "value", 0.2));
oi.call("tracking.start");
pause(1);
distance = oi.call("settings.get", struct("path", "rig.screen.distance"));   % mm, from the eyes to the screen
oi.startCalibration("oi.gaze.eye_model", "grid");
shown = 0;
ended = [];
while isempty(ended)
    ev = oi.nextCalibrationEvent(0.05);
    if isempty(ev), continue, end
    if ev.event == "target"
        [x, y] = OpenIris.fickToScreen(ev.at(1), ev.at(2), distance);        % mm from the screen's center, y up
        shown = shown + 1;                                                   % draw a dot at (x, y) here
    else
        ended = ev;
    end
end
fprintf("%d targets; %s %d\n", shown, ended.ended, ended.ok);
oi.call("tracking.stop");
```

```text output
10 targets; done 1
```

[`clients/matlab/psychtoolbox_calibration.m`](../../../clients/matlab/psychtoolbox_calibration.m) is the whole thing with
Psychtoolbox: it opens the screen, draws a disc and a dot where each target goes, stops on Esc, and returns the end event.
Where Psychtoolbox is not installed it cannot run; the tests run it against stand-ins that draw nothing, so the protocol is
tested and the drawing is not.

```matlab
result = psychtoolbox_calibration("ScreenWidthMm", 520, "DistanceMm", 600);   % this screen's width and its distance from the eyes
```

The Python and C examples on this page are run by OpenIris 2's tests, and the MATLAB ones too where MATLAB is installed
(`scripts/manual.py examples` says when it could not run one). `clients/matlab/test_client.m` and
`test_calibration.m` do the same against a running engine, by hand:
`matlab -batch "port=19010; cd('clients/matlab'); run('test_client.m')"`.

## Lab Streaming Layer

`openiris2-lsl` is a separate program that publishes a running OpenIris 2's data as two LSL streams, `OpenIris2`
(type `Gaze`, one channel for each shared-memory field, so it needs `remote.shm`) and `OpenIris2-Events`
(type `Markers`, the events as text), timestamped on LSL's clock so it can align them with your other
devices. Start it after OpenIris 2:

```bash
build/bin/openiris2-lsl              # Ctrl-C to stop
build/bin/openiris2-lsl --rate 1000  # declare the nominal rate
```

[remote.md](../../remote.md#lab-streaming-layer) has the details.

## Another language

Everything above is JSON on a socket, so a client is an afternoon's work: connect to `127.0.0.1:9010`, write
`{"jsonrpc": "2.0", "id": 1, "method": "status", "params": {}}` and a newline, read a line.
[Script the engine](script-the-engine.md#below-the-clients) shows it with nothing but a socket. Start by
calling `remote.hello` and checking `api`, the scripts' API number, is one you wrote for.
Samples by UDP are one JSON object a datagram to the address you give `remote.udp`.
