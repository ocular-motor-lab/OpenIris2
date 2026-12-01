# Script the engine

Everything the app does, a program can do too: start tracking, record, change a setting, calibrate,
mark the moment a stimulus came on. The app is a client of an engine, and so is your script. This page
takes you from nothing to a recording made from a script, and says what you can rely on.

## What you need

An engine that is running. The app starts one when it opens; without a screen, `openiris2-serve` is the
engine alone ([building.md](../../building.md#running)). Either listens for commands on
`127.0.0.1:9010` (setting `remote.port`).

> **Safety.** Anyone who can connect controls the tracker. It listens on this computer only, until you set
> `remote.bind` to `0.0.0.0` to listen on the network: do that on a network you trust.

The commands travel as JSON-RPC 2.0 over a TCP connection, one JSON object per line, so any language
can talk to the engine. The lab's Python client (one file, standard library) and MATLAB client wrap it
([the clients](clients.md)); this page uses Python.

## The first command

Copy [openiris2.py](../../../clients/python/openiris2.py) next to your script.

```python run
from openiris2 import OpenIris

with OpenIris() as oi:                  # 127.0.0.1, port 9010
    print(oi.status()["state"])
    print(sorted(oi.call("version")))                  # what a build says about itself
```

```text output
idle
['build', 'commit', 'dirty', 'version']
```

`oi.call(command, **parameters)` runs a command and returns its reply, which is whatever the command gives:
a number, text, or an object. `oi.status()` is `oi.call("status")`. A command the engine refuses (say, the
wrong moment for it) raises `OpenIrisError`; [Errors](#errors) says what is in it.

## A first recording

The synthetic eyes need no camera. They run at 1000 frames a second, more data than a first try needs, so
this slows them to 100.

```python run
import time
from openiris2 import OpenIris

with OpenIris() as oi:
    oi.call("settings.set", path="source.cameras.synthetic.frame_rate", value=100)
    oi.call("tracking.start")
    time.sleep(1)                                        # tracking takes a moment to settle
    folder = oi.call("recording.start", name="first")["folder"]
    oi.event("stimulus on")                              # a mark: the moment, with the frame it was on
    time.sleep(1.5)
    oi.call("recording.stop")
    oi.call("tracking.stop")
    print("recorded in", folder)
```

```text output
recorded in …first_…
```

`recording.start` answers with the new folder. It is made in `recording.folder` (set it first: where
you want your data), named `first_` and the date and time, and starts with the participant, if
`recording.participant` has one. [The recording folder](recording-folder.md) says what is in it.

## What each command takes and gives

The commands you will use first, in the order of an experiment. All of them are in
[the reference](../reference/commands.md), with the states they are allowed in; asking in the wrong
state is an error that says so (`recording.start isn't allowed while idle`).

| To | Command | You give | You get |
|---|---|---|---|
| Check the engine | `version` | | `version`, `commit`, `dirty`, `build` of the program running |
| See what it is doing | `status` | | `state` (`idle`, `starting`, `tracking`, `recording`, `calibrating`, `stopping`, `error`), `recording`, `recording_folder`, `latency_ms`, `now` (the engine's clock, in seconds: the time every sample and event is on), and more |
| See how long each step takes | `pipeline.timing` | `seconds`, the window (10 by default) | `process_ms`, the `parts` of a frame set that add up to it (each frame-set step, `eyes`, each calibration step, `other`), the steps of each `eye`, and the steps `off_path`, each with `mean_ms` and its `share` of the frame period; changing: it may still change |
| Start and stop tracking | `tracking.start`, `tracking.stop` | `pacing`: `"real_time"` (default) or `"as_fast_as_possible"` (for files) | nothing |
| Record | `recording.start`, `recording.stop` | `name` | `recording.start`: `folder` |
| Mark a moment | `event.add` | `message`; `source`, who says it (a stimulus program's name) | nothing; the mark is in the recording's log |
| Read a setting | `settings.get` | `path` | its value; with no `path`, every setting |
| Change a setting | `settings.set` | `path` and `value`; or `values`, `{path: value, …}`, applied together or not at all | nothing |
| Put one back | `settings.reset` | `path` | `values`: what it went back to |
| List the settings | `settings.describe` | | `settings`: for each, `path`, `type`, `units`, `default`, `range` (when it has one), `value`, `help`, `mark` and more |
| Keep and load settings | `settings.save`, `settings.load` | `file`, a path on the engine's computer | `settings.load`: `problems`, a list of texts |
| Profiles | `profile.list`, `profile.load`, `profile.save`, `profile.rename`, `profile.delete` | `name`; `description`; `new_name` | `profile.list`: each profile's `name`, `description`, `built_in`; `profile.load`: `problems`; `profile.save`: `file` |
| Calibrate | `calibration.start`, `calibration.stop`, `calibration.status` | `component` and `procedure`: `{"component": "oi.gaze.eye_model", "procedure": "grid"}`; `shown_by` `program` when your program draws the targets ([below](#a-calibration-your-program-draws)) | the procedure's state: `active`, `phase`, `target`, `targets`, `at`, `progress`, `shown_by`, and `result` when it ended |
| Keep a calibration | `calibration.save`, `calibration.load` | `file`, a path on the engine's computer | `calibration.save`: `file`, and the `models` and `runs` it wrote; `calibration.load`: the `models` now in effect |
| Check the disk | `recording.check` | | `level` (`ok`, `warn`, `bad`), `problems`, `free_bytes`, `bytes_per_second` |
| What a recording will hold | `recording.columns`, `recording.outputs` | `recording.outputs`: `outputs`, a list of output IDs (`oi/pupil/*`) | `columns`: the samples file's column names; `outputs`: the list as set |

The settings of a subject's eyes are one value per eye: `pipeline.pupil.threshold.left` and `.right`.
`settings.set` and `settings.reset` take the path without the eye to do both; `settings.get` wants one
eye's path.

```python run
from openiris2 import OpenIris

with OpenIris() as oi:
    oi.call("settings.set", path="pipeline.pupil.threshold", value=70)       # both eyes
    print(oi.call("settings.get", path="pipeline.pupil.threshold.left"))
    print(sorted(oi.call("settings.reset", path="pipeline.pupil.threshold")["values"]))
```

```text output
70.0
['pipeline.pupil.threshold.left', 'pipeline.pupil.threshold.right']
```

(Any setting works the same way; the pupil threshold is only an example. `settings.reset` puts back what the
profile says, or the default, and answers with what it set.)

### Calibrate

A calibration shows the subject targets one after another and fits what it collects, so the eyes' places become
gaze angles. From a script it is `calibration.start` and then asking `calibration.status` until it is no longer
`active`. The engine needs a profile loaded first (it carries the rig the targets are placed by): with none,
`calibration.start` is refused. With the synthetic eyes the pauses can be short; for a person, keep the defaults.

```python run
import time
from openiris2 import OpenIris

with OpenIris() as oi:
    oi.call("profile.load", name="Basic synthetic eyes, 1000 Hz")
    oi.call("settings.set", path="source.cameras.synthetic.frame_rate", value=100)
    oi.call("settings.set", path="calibration.gaze.eye_model.settle", value=0.4)   # seconds on each target
    oi.call("settings.set", path="calibration.gaze.eye_model.collect", value=0.3)
    oi.call("tracking.start")
    time.sleep(1)
    oi.call("calibration.start", component="oi.gaze.eye_model", procedure="grid")
    while oi.call("calibration.status")["active"]:
        time.sleep(0.5)
    result = oi.call("calibration.status")["result"]
    print(result["ok"], len(result["models"]) > 0)                  # the models it fitted are now in effect
    oi.call("tracking.stop")
```

```text output
True True
```

`calibration.save` writes what is in effect to a file, and `calibration.load` puts it back; every recording
keeps the one it started with ([the recording folder](recording-folder.md#the-calibration)).

### A calibration your program draws

When the subject looks at your program's screen (Psychtoolbox, PsychoPy, a VR application), your program draws the targets.
OpenIris 2 still leads: it picks the targets, their order and how long each stays. Your program draws the one it was last told,
starts the run, and learns when it is over. Start it with `shown_by` `program`: the app and the web client then draw no target
of their own. The client does the rest: `oi.calibrate()` starts the run and follows its events, `poll()` takes what has come
(a display loop calls it every frame, and it never waits), `run.target` is the one to draw, `run.ended` and `run.result` say how it
ended, and `fick_to_screen` turns the target's angles into millimeters on a flat screen at the distance in `rig.screen.distance`.

```python run
import time
from openiris2 import OpenIris, fick_to_screen

with OpenIris() as oi:
    oi.call("profile.load", name="Basic synthetic eyes, 1000 Hz")
    oi.call("settings.set", path="source.cameras.synthetic.frame_rate", value=100)
    oi.call("settings.set", path="calibration.gaze.eye_model.settle", value=0.3)
    oi.call("settings.set", path="calibration.gaze.eye_model.collect", value=0.2)
    oi.call("tracking.start")
    time.sleep(1)
    distance = oi.call("settings.get", path="rig.screen.distance")      # mm, from the eyes to the screen
    shown = 0
    with oi.calibrate("oi.gaze.eye_model", "grid") as run:
        while not run.ended:
            target = run.poll(0.05)
            if target:
                x, y = fick_to_screen(target.h, target.v, distance)    # mm from the screen's center, y up
                shown += 1                                             # draw a dot at (x, y) here
    print(shown, "targets;", run.result["ended"], run.result["ok"])
    oi.call("tracking.stop")
```

```text output
10 targets; done True
```

Each target is a Fick angle pair `[h, v]` in degrees, from straight ahead as seen from the point between the eyes, and `seen_by`
says which eye sees it (`both`, or one while the other is covered: `calibration.target_eyes`). The nine of the grid come with the
center again last, so ten. The engine times each one from when it announces it; your program sends nothing back. If your program
closes its connection before the last target, the run stops and nothing is fitted; leaving the `with` block early stops it too.
`calibration.stop` from anywhere ends it, with `ended` `stopped`. [remote.md](../../remote.md#a-calibration-whose-targets-your-program-draws)
has the events themselves, for another language.

## The data, live

Each tracked frame makes a *sample*: where the pupils are, the gaze, how good each measure was. Three
ways to have them as they are made, from slowest to fastest:

| Channel | Use it for | How |
|---|---|---|
| JSON-RPC notifications | A display, a log | `remote.subscribe` with `samples: true`; one `sample` notification per sample (`decimate` keeps every n-th) |
| UDP | A program on another computer | `remote.udp` sends one datagram per sample to a host and port; the Python client's `oi.samples()` does it |
| Shared memory | A stimulus on the same computer, reacting within microseconds | the C header, or `SharedMemorySamples` in Python |

[The clients](clients.md) show each one. A sample is one flat object, named like the columns of the
recording's samples file (`frame_number`, `left_pupil_center_x`, `left_eye_angles_h`…); `null` means not
measured. Events come the same way with `remote.subscribe` and `events: true`: the commands run, the
state changes, your marks, and what the analysis found (a saccade).

## Below the clients

The client is a convenience: what it sends is one line a command. This program uses nothing but the
standard library, and shows the notifications.

```python run
import json, socket

sock = socket.create_connection(("127.0.0.1", 9010))
wire = sock.makefile("rw", newline="\n")
count = 0

def call(method, **params):
    global count
    count += 1
    wire.write(json.dumps({"jsonrpc": "2.0", "id": count, "method": method, "params": params}) + "\n")
    wire.flush()
    while True:                                      # notifications may come before the reply
        message = json.loads(wire.readline())
        if message.get("id") == count:
            return message
        if message.get("method") == "event" and message["params"]["source"] == "mark":
            print("mark:", message["params"]["message"])

print(call("remote.hello", client="my script")["result"]["api"])
call("remote.subscribe", events=True)
call("event.add", message="stimulus on", source="my script")
print(call("nothing.here")["error"]["code"])
```

```text output
1
mark: stimulus on
-32601
```

A reply has the `id` of the request and a `result`, or an `error`. A request without an `id` is
a notification: it runs, and nothing comes back. `remote.hello` says who you are and answers with
`api` (the scripts' API number, 1) and `protocol` (the app's, which the app checks and a script does not need); a
script that needs a certain version checks `api` first.

## Errors

| Code | Means |
|---|---|
| `-32700` | the line was not JSON |
| `-32600` | it was JSON, not a request |
| `-32601` | no such command |
| `-32000` | the command was refused or failed: the message says why (`recording.start isn't allowed while idle`; a path that is not a setting) |

The Python client raises `OpenIrisError` with the `code` and the message.

```python run
from openiris2 import OpenIris, OpenIrisError

with OpenIris() as oi:
    try:
        oi.call("recording.start")                 # not tracking yet
    except OpenIrisError as e:
        print(e.code, e)
```

```text output
-32000 recording.start isn't allowed while idle…
```

## The reference, and the rest

- **Build your scripts on the reference:** the commands in [the reference](../reference/commands.md), the settings in
  [the settings list](../reference/settings.md), the framing above, `remote.hello`, `remote.subscribe`, `remote.udp` and
  `remote.commands`, the `event`, `sample`, `settings` and `status` notifications, and the shared-memory layout (version 2).
- **A new field may appear** in a reply or a notification: read what you need by name and ignore the rest.
- **The rest** works the same way: the commands only the app uses, the other settings, the columns the samples have (they
  follow the steps in use) and the names of the output IDs. A version may change them, so after an upgrade check them
  with `remote.commands` and `settings.describe`, which list everything the engine has, and read the release notes.

## More

[remote.md](../../remote.md) is the complete reference of the channels, including the commands only the app
uses, the eye images, and what `remote.subscribe` takes. It is a reference, not a tutorial.
