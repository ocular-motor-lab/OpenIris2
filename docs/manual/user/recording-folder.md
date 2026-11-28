# The recording folder

A recording is a folder. Everything the tracker measured, the moments you marked, and what it needs to
read it all again later, are files in it, written as the recording goes: a crash loses at most the last
moments. This page says what the files are and how to read them from a script.

> **What is promised.** Nothing in a recording is *stable* yet.
> [What is promised](../../interfaces.md) marks every file of the folder `changing`: the samples file's
> columns follow the outputs the steps make (still being decided), and the other files are not
> frozen either. When they are, each file will carry a version number, and later builds will keep
> opening older recordings ([#63](https://github.com/ocular-motor-lab/OpenIris2/issues/63)). Until then:
> read columns **by name, never by position**, and keep the sidecar (it says which build wrote the data).
> A stable surface only grows; a *changing* one may change in any build.

## Make one

The synthetic eyes need no camera. They run at 1000 frames a second, more than a first try needs, so
this slows them to 100. `recording.participant` and the name start the folder's name.

```python run
import time
from openiris2 import OpenIris

with OpenIris() as oi:
    oi.call("settings.set", path="recording.participant", value="P01")
    oi.call("settings.set", path="source.synthetic.frame_rate", value=100)
    oi.call("tracking.start")
    time.sleep(1)
    folder = oi.call("recording.start", name="session")["folder"]
    time.sleep(0.5)
    oi.event("stimulus on")                    # a mark, with the frame it was made on
    time.sleep(1.5)
    oi.call("recording.stop")
    oi.call("tracking.stop")
    print(folder)
```

```text output
…P01_session_…
```

The folder is made in `recording.folder` (by default a folder `OpenIris2` in your home folder: change it to where
your data lives, and not to a folder that a cloud service synchronizes: a recording can be gigabytes). Its name is `<participant>_<name>_<date-time>`, and leaves out what is empty. Inside, every file
starts with the `<name>` alone:

```bash run in=recording
ls
```

```text output
session_calibration.json
session_cam0.avi
session_cam1.avi
session_events.tsv
session_frames.tsv
session_log.jsonl
session_samples.json
session_samples.tsv
```

| File | What it holds | Promise |
|---|---|---|
| `session_samples.tsv` | One row for each frame set that was tracked: the measures | changing |
| `session_samples.json` | The *sidecar*: what made the recording and what the columns mean | changing |
| `session_events.tsv` | What the analysis found: saccades, blinks | changing |
| `session_frames.tsv` | The timing of every recorded camera frame | changing |
| `session_log.jsonl` | The program's log while recording: your marks, setting changes, calibration | changing |
| `session_cam0.avi`, `session_cam1.avi` | The camera images, one video per camera, uncompressed (`recording.video_format`: `avi`, or `mkv`, `mp4`, `oivid`) | changing |
| `session_calibration.json` | The calibration that was in effect when recording started | changing |

The videos are what lets a recording be tracked again with other settings (`openiris2-process`).

## The samples

Tab-separated text with a header. One row for each frame set, and a column for each thing measured: read
them **by name**. The names come from the outputs the steps in use produce, so a recording with other steps has
other columns, and the sidecar lists them.

```python run in=recording
import csv
from collections import Counter

with open("session_samples.tsv", newline="") as f:
    rows = list(csv.DictReader(f, delimiter="\t"))

print(len(rows) > 50)
print(Counter(r["left_pupil_center_status"] for r in rows).most_common(1)[0][0])
good = [float(r["left_pupil_size_diameter"]) for r in rows if r["left_pupil_center_status"] == "good"]
print(f"left pupil, mean diameter {sum(good) / len(good):.0f} px")
```

```text output
True
good
left pupil, mean diameter … px
```

With pandas (`pip install pandas`) or in MATLAB it is one line:

```python run in=recording
import pandas as pd

T = pd.read_csv("session_samples.tsv", sep="\t")
good = T[T.left_pupil_center_status == "good"]
print(len(good) > 0, good.left_pupil_center_x.between(0, 320).all())
```

```text output
True True
```

```matlab
T = readtable('session_samples.tsv', 'FileType', 'text', 'Delimiter', '\t');
good = T(T.left_pupil_center_status == "good", :);
```

What the columns are:

- **Timing, always:** `frame_number` (the camera's count), `hw_timestamp` (the camera's clock, seconds),
  `host_time` (the engine's clock when the frames arrived, seconds: **the clock of every sample, event and
  log line**), `latency` (from the frames' arrival to the sample, seconds), `settings_version` (changes
  when a setting does).
- **A measure** has a column for its **status** and one for each of its values: `left_pupil_center_status`,
  `left_pupil_center_x`, `left_pupil_center_y`. The name is the eye (`left_`, `right_`), the output's ID
  without `oi/`, and the field: `oi/pupil/center` field `center.x` is `left_pupil_center_x`.
  Outputs with a quality (how much of the pupil's edge was seen, say) add a `…_quality` column.
- **A status** says whether to trust the value: `good`; `no_pupil` or `blink` (nothing to measure); `no_face`;
  `not_tracked` (that eye's camera had no frame); `cut_short` (a step that looks over time had less than
  its window, at the end of a recording). A value that was not measured is `NaN`.

Where a column comes from, what it means, and its units are in the sidecar's `columns`, made from the same
definitions as the file, so they always agree.
[file-formats.md](../../file-formats.md#samples-_samplestsv) has the naming rules in full, including what
two steps that make the same output do to the names.

## The sidecar

`session_samples.json` is one JSON object, written when recording starts and completed when it stops. Its
keys:

```python run in=recording
import json

sidecar = json.load(open("session_samples.json"))
print(" ".join(sorted(sidecar)))
print(sidecar["software"]["build"] == sidecar["software"]["version"] + ("+" + sidecar["software"]["commit"] if sidecar["software"]["commit"] else ""))
```

```text output
analysis calibration_record column_names columns conventions files finished model_files outputs pacing plugins profile record session settings software source started summary
True
```

| Key | What it says |
|---|---|
| `software`, `plugins`, `model_files` | The build that made the recording (`version`, `commit`, `build`), the plugins that were loaded, the learned models used |
| `session`, `started`, `finished` | The session's name; the local times it began and ended (a recording cut short has no `finished`) |
| `source` | Where the frames came from: each camera's `name`, `role`, `width`, `height`, `frame_rate`, and which eye each sees |
| `columns`, `column_names` | The samples file's columns: for each, its `name`, `output`, `field`, `eye`, `units` and a `description`; and how they are named |
| `outputs`, `record` | The definition of every output recorded, and the list of what was kept (`record.outputs`; the default is everything) |
| `settings` | The value of every setting when recording started |
| `profile`, `pacing`, `analysis` | The profile in use (empty when none), `real_time` or `as_fast_as_possible`, and the analysis steps |
| `calibration_record` | The calibration file's name and a hash of its contents |
| `conventions` | The units, axes, signs and the pixel and time conventions of the numbers |
| `summary` | Written at the end: the samples, events and frames recorded and **the frames lost, and why** (`frames_lost`) |

A key may appear only when it applies: `derived_from` (a session made by tracking a file again),
`lookaheads` (steps that read ahead). Read what you need by name and ignore the rest.

## Events and marks

`session_events.tsv` has what the analysis found: one line for each event, with the `type` (`saccade_start`,
`blink_end`…), `host_time` (when it was decided), `happened_time` (when it happened: a saccade's onset), the
`frame_number` it was found on, and its `data` as JSON. A start always has an end. It is empty when the
steps in use find nothing, as here.

**Your marks are in the log.** `event.add` writes a line with `category` `mark`, the frame it was made on and
who said it:

```python run in=recording
import json

for line in open("session_log.jsonl"):
    entry = json.loads(line)
    if entry["category"] == "mark":
        print(entry["message"], "from", entry["data"]["from"])
```

```text output
stimulus on from client
```

Each log line is one JSON object with `time` (local), `level`, `category`, `message` and, for a line made
while tracking, the `frame` and `host_time` it was made at. The category says what kind of line it is
(`mark`, `settings`, `command`, `calibration`, `state`, `frames`…); the *texts* of the messages are for
people and may change. The same in a shell, if you have `jq`:

```bash run in=recording
jq -r 'select(.category == "mark") | .message' session_log.jsonl
```

```text output
stimulus on
```

The mark's `frame` is the `frame_number` of a sample, and its `host_time` the same clock as the samples',
so a mark lines up with the data:

```python run in=recording
import csv, json

rows = list(csv.DictReader(open("session_samples.tsv", newline=""), delimiter="\t"))
mark = next(e for e in map(json.loads, open("session_log.jsonl")) if e["category"] == "mark")
row = next(r for r in rows if int(r["frame_number"]) >= mark["frame"])        # the first sample at or after it
print(abs(float(row["host_time"]) - mark["host_time"]) < 0.1)
```

```text output
True
```

![The left pupil's horizontal place against time, from the samples file, with two vertical lines where the log's marks "stimulus on" and "response" were made](../media/samples-and-events.png)

*Made by [samples-and-events.py](../media/samples-and-events.py): it records, marks two moments, reads the folder back and plots it.*

## Frames and videos

`session_frames.tsv` has a row for every frame of every camera that was recorded: `camera`, `frame_number`,
`hw_timestamp`, `host_time`, the region of the sensor (`roi_x`, `roi_y`, `width`, `height`) and the
`exposure_ms` and `gain_db` the camera **actually used** (`NaN` where it cannot say). **Row *i* of a camera is frame
*i* of that camera's video**: the video's own time stamps are only nominal, so take times from this file.

```python run in=recording
import csv
from statistics import median

rows = [r for r in csv.DictReader(open("session_frames.tsv", newline=""), delimiter="\t") if r["camera"] == "0"]
times = [float(r["hw_timestamp"]) for r in rows]
steps = [b - a for a, b in zip(times, times[1:])]
print(len(rows) > 100, abs(median(steps) - 0.01) < 0.002)        # 100 frames a second
```

```text output
True True
```

A frame the camera took and the recording does not have is a gap in `frame_number`, whatever lost it; the
log says which kind (a `frames` line for each second with losses) and the sidecar's `summary.frames_lost` adds
them up. A recording that lost frames is still a recording: the gaps are in the data, not hidden.
Opening the videos from Python or MATLAB, the formats (`.mkv`, `.mp4`, `.oivid`) and `openiris2-convert`
are in [file-formats.md](../../file-formats.md#standard-videos-avi-mkv-and-mp4).

## The calibration

`session_calibration.json` is the calibration that was in effect when recording started (the models that turn
the pupil's place into gaze, and the runs behind them), whether or not anything was calibrated: its `models` is empty
here. It is what lets the recording be tracked again exactly as it was.
[file-formats.md](../../file-formats.md#the-calibration-record-json) describes it.

## Units, axes and clocks

> **To complete (#96).** The units, signs, axes and clocks of every column are being fixed with
> [#96](https://github.com/ocular-motor-lab/OpenIris2/issues/96); this section follows it.

Until then, the recording says what it uses in its sidecar's `conventions`, in words: pixels are of the full
sensor, origin top left, x right and y down; angles are in degrees; the head's frame has x forward, y to the
subject's right, z down; a value not measured is `NaN`. A column's own units are in the sidecar's `columns`
(`units`).

## Reading it again

`openiris2-process SESSION_DIR` tracks a recording again from its videos, as fast as it can, with the
profile you name or as it was recorded: the program's own way to improve an old recording. It writes a new
session (samples and events, no videos) next to the old one, and does not change the old one.
