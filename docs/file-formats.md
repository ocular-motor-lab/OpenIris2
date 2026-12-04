# File formats

A recording is a folder (spec 15). Everything is written while recording, appended as it goes,
so a crash loses at most the last moments. The JSON sidecar is written when recording starts and
rewritten with a summary when it stops.

```
<participant>_<name>_<date-time>/
  <name>_samples.tsv     one row per tracked frame set
  <name>_samples.json    sidecar: software, plugins, source, columns, outputs, conventions,
                         settings, the analysis steps, the calibration record's name and hash, summary
  <name>_events.tsv      what the pipeline found: saccades, blinks… (the types the record list has)
  <name>_log.jsonl       the log while recording: marks, settings edits, calibration, the program's
                         own lines (one JSON object a line)
  <name>_frames.tsv      timing of every recorded frame, per camera
  <name>_cam0.avi        raw frames of camera 0 (one file per camera): uncompressed AVI, the
  <name>_cam1.avi          default (recording.video_format avi); opens everywhere
  <name>_cam0.oivid      or OpenIris's own compressed frames (recording.video_format oivid), for
                         cameras faster than the disk takes uncompressed; may change (below)
  <name>_cam0.mkv        or standard videos of the same frames: FFV1, lossless,
  <name>_cam0.mp4          or H.264, for viewing; made by openiris2-convert or while recording
  <name>_calibration.json  the calibration record in effect when it started (the last section)
```

The folder's name leaves out what's empty: without a participant (`recording.participant`) it's
`<name>_<date-time>`, and the name is `session` unless one is given (`recording.session_name`, or
the name `recording.start` is given). A folder that already exists gets `-2`, `-3`… The files inside
are named with `<name>` alone. With `recording.raw_video` off, and in a session made by
reprocessing ([SPEC 16.5](spec/SPEC.md#165-reprocessing)), there are no camera videos and
`_frames.tsv` has only its header.

All binary values are little-endian (every supported platform is).

**The version of the text files.** The five text files (`_samples.tsv`, the sidecar `_samples.json`, `_events.tsv`,
`_frames.tsv` and `_log.jsonl`) have **one version integer between them**, written once, in the sidecar, as
**`openiris2_recording`**. It is 1 for the format described here (the frame x forward, y right, z down, the units and signs per
column, the two clocks). A reader checks it **before reading anything else of the folder** and refuses a recording whose number is
newer than it knows, naming both: `this recording is format version 2, newer than the version 1 this build of OpenIris 2 reads`; a
sidecar with no number is refused too (it is from a build before recordings had one). The rule: as long as the format only **grows**
(a new column, a new key, a new file, a new status value) the number stays, and a reader ignores what it does not know; a change that
would break a reader (a column that means something else, a unit that changes, a file that goes) raises it by one, and later builds
**still open the older one**. The engine's readers (playback, reprocessing, `openiris2-process`, `openiris2-convert`) and the Python
client's `read_sidecar(folder)` check it. The binary files keep their own versions: the calibration record's, shared memory's and
`.oivid`'s. A recording from each release is kept in the program's tests (`tests/fixtures`), with a file of each other format, and every build
opens it ([D567](decisions/567-the-fixtures-a-file-of-each-format-from-each-release-made-by-the-engine-opened-by-a-test-never-edited.md)).
[D526](decisions/526-one-version-integer-for-the-recordings-text-files.md)

**What to rely on** (from the 0.2 freeze these only grow, and a reader ignores what it does not know):
The sidecar's keys `openiris2_recording`, `software`, `session`, `started`, `finished`, `host_time_zero`, `time_zero`, `conventions`, `source`, `columns`,
`record`, `outputs`, `calibration_record` and `summary` (the last two on a recording that stopped cleanly; what is inside `source`
beyond `cameras` and inside `software` beyond its keys is not). The samples file's form and its timing columns. `_events.tsv`'s and
`_frames.tsv`'s columns, in order. `_log.jsonl`'s keys. **Not to rely on:** the sidecar's other keys (`plugins`, `model_files`, `files`, `settings`, `pacing`,
`profile`, `analysis`, `lookaheads`, `derived_from`), the contents of `data` in an event or a log line, the names of the log's categories, the
event types, every `message` text, the number of decimals, and the columns of outputs that are not stable.

**The sidecar** (`_samples.json`) has these keys:

| Key | |
|---|---|
| `openiris2_recording` | The version of the text files, once for all five: a whole number from 1 (above). A reader reads it first |
| `software`, `plugins`, `model_files` | The build that made the recording, the plugin modules loaded, the learned models in use (below) |
| `session`, `started`, `finished`, `host_time_zero`, `time_zero` | The session's name; the times it started and stopped, the time of day at `host_time` = 0 and at set time 0 (the source's first set), each with its UTC offset and milliseconds (`2026-11-27T14:32:07.250-08:00`): a sample's time of day is `time_zero` plus its `time`, a frame's arrival's is `host_time_zero` plus its `host_time` ([SPEC 9.5](spec/SPEC.md#95-clocks)). `time_zero` is null until the first set, and a recording played again keeps the recorded one. A recording cut short (a crash) has no `finished` |
| `conventions` | Units, axes, signs and clocks ([SPEC 9](spec/SPEC.md#9-coordinate-conventions)) |
| `source` | Its `name`, `cameras` (each one's `index`, `name`, `role`, `width`, `height`, `frame_rate`, `rotation`, `mirror` and `clock`: below), `eyes`, `views` and `capabilities` |
| `columns`, `column_names` | The samples file's columns, with each one's `units` and `signs`, and how they're named |
| `settings` | Every setting's value when recording started |
| `files` | The data files' names and the camera videos' format (`raw_video_format`) |
| `record`, `outputs` | The record list (`record.outputs`) and the definition of every output recorded |
| `pacing`, `profile` | `real_time` or `as_fast_as_possible`; the profile in use |
| `analysis` | The profile's analysis steps (its pipeline and calibration steps are in the calibration record) |
| `calibration_record` | `file` and `sha256`: the session's calibration record, `<name>_calibration.json`, with the hash of its bytes: the models in effect when recording started, the runs behind them (frames and all) and the steps they work with ([PLUGINS-SPEC 8.7](spec/PLUGINS-SPEC.md#87-the-calibration-record)). None changes while it records. A session whose record isn't the hashed one doesn't open |
| `derived_from` | Only for a session made while a file played: what it came from |
| `lookaheads` | Only when a step reads ahead ([PLUGINS-SPEC 23.3](spec/PLUGINS-SPEC.md#233-the-direction)): for each such step, its `outputs`, the window they were made with (`past_ms`, `lookahead_ms`), how late they were (`delay_ms`: its lookahead, plus those of the steps it reads that read ahead), and `window`: `live`, or `reprocessing` when it used the longer lookahead it declared for reprocessing (23.7, decision 3) |
| `summary` | Written at the end: frame sets recorded, frames lost and why (`frames_lost`), samples, events, bytes, the recording queue's peak, `video_errors` when there were any, and `step_timing` (how long each step took, the mean over the whole recording, as `pipeline.timing` gives it: [remote.md](remote.md); changing) |

Each camera of `source.cameras` says how its frames got to the pipeline and what its `hw_timestamp` is, and where its time starts. `rotation` (0, 90, 180 or
270) is how far the frames were turned clockwise and `mirror` whether they were then flipped left to right (a camera behind a hot mirror),
before anything saw them ([SPEC 9.1](spec/SPEC.md#91-image-coordinates-raw-data)): every position in the files is in the frame as
turned and flipped, and undoing the flip and then the turn maps it to the sensor. A session made from a recording has 0 and `false`; the
recording's sidecar has the camera's. `clock` is what `hw_timestamp` measures: `hardware` (the camera's own counter), `simulated`
(a simulation's time), `file` (a video file's), `arrival` (when the frame reached the program), `arkit` (ARKit's) or `varjo` (the
headset's; [SPEC 9.5](spec/SPEC.md#95-clocks)). `hw_timestamp_zero` is the camera's raw `hw_timestamp` at set time 0, the source's first set (0 for a `file`, `simulated` or `arrival` clock; null until the first set): an unmapped camera's frames' `time` is their `hw_timestamp` less it, and a recording from before D560, played again, reads it, so its sets have the same times. `clock_map` is how a live camera's clock was mapped onto the engine's ([D560](decisions/560-the-set-time-is-on-the-computers-clock.md)), as it was when the recording stopped: `method` (`latch`, the camera's clock latches, or `arrivals`, the frames' earliest arrivals) and the line through `hw` (the camera's clock) and `host` (the engine's) at `rate` (engine seconds per camera second); null for a camera whose clock isn't mapped. `source.set_time_zero_host` is set time 0 on the engine's clock when the clocks are mapped (null otherwise): a frame's `time` is its mapped time less it.

The sidecar's `software` says which build made the recording (spec 5.1): `version` (for example
`0.1.0`), `commit` (the git commit, empty for a build without git), `dirty` (true if built with
changes not yet committed) and `build`, all three in one string: `0.1.0+b427aaf` or
`0.1.0+b427aaf.dirty`. Next to it, `plugins` lists the plugin modules that were loaded
([PLUGINS-SPEC 17.7](spec/PLUGINS-SPEC.md#177-when-a-plugin-is-missing)): each one's `name`,
`version`, `file` and `built_with` (the core build it was built with), and `model_files` the
learned models in use ([PLUGINS-SPEC 16.2](spec/PLUGINS-SPEC.md#162-model-files-are-data)).

A step that reads ahead adds its outputs to a sample after the live path's; the samples file's row
is written once they're there, so it has them all, with the sample's own time. Where the samples
stop before a step's window does (the first and last moments of a recording, a seek), its outputs
there say `cut_short`.

The sidecar's `analysis` is the profile's analysis steps, with their connections (the pipeline's and the calibration's are in the
calibration record, [PLUGINS-SPEC 18.8](spec/PLUGINS-SPEC.md#188-files-names-and-commands)). `outputs`
holds the definition of every recorded output: `id`, `name`, `scope`, `hash`, `fields` and where
each field is (`size`, `offset`…), so the files read without the plugin modules that made them
([PLUGINS-SPEC 18.10](spec/PLUGINS-SPEC.md#1810-output-definitions-load-with-their-module)).

## Samples: `_samples.tsv`

Tab-separated text with a header row. Missing values are `NaN`. The columns come from the outputs
the session's steps produce ([PLUGINS-SPEC 3.10](spec/PLUGINS-SPEC.md#310-at-run-time-the-sample)):
their names, units and descriptions are listed in the sidecar (`columns`, each with its `output`,
`field` and `eye`), made from the same definitions as the file, so they always agree. A profile's
record list (`record.outputs`, also in the sidecar) can leave outputs out, and then their columns
are absent; outputs no step produces have no columns. Read columns by name, never by position.

Each row is a frame set the recording has: its frames are in `_frames.tsv` and the videos, so
reprocessing makes the row again. A frame set the live path skipped while recording (in real
time, the computer busy) has no row; one it was still processing when recording started isn't
the recording's, and has none either.

**Names come from the output's ID** (decided 2026-11-09): the eye (`left_`, `right_`) for per-view
and per-eye outputs, the ID without `oi/`, then the field and its part; a field named like its
facet or family is left out, and list items are numbered from 1. An eye's second view (a second
camera on it) adds its number after the eye: `left_2_pupil_center_x`, `left_2_view_x0`.

| Output, field | Column |
|---|---|
| `oi/pupil/center`, `center.x` | `left_pupil_center_x` |
| `oi/pupil/size`, `area` | `left_pupil_size_area` |
| `oi/glints`, item 2's `position.x` (light 2 with the lights known) | `left_glints_2_position_x` |
| `oi/torsion/angle`, `angle` (the raw torsion; the field is named like its ID's last part, so it is left out) | `left_torsion_angle` |
| `oi/eye/angles`, `h` | `left_eye_angles_h` |
| `oi/eye/angles`, `t` (the third Fick angle) | `left_eye_angles_t` |
| `oi/eye/angles`, `listing_torsion` | `left_eye_angles_listing_torsion` |
| `oi/eye/model_angles`, `h` (the eye model's own, before its second stage) | `left_eye_model_angles_h` |
| `oi/gaze/conjugate_angles`, its quality (1, below 1 with a fallback) | `gaze_conjugate_angles_quality` |
| `oi/eye/orientation`, `quaternion.w` | `left_eye_orientation_quaternion_w` |
| `oi/gaze/conjugate_angles`, `h` (both eyes together, in the head) | `gaze_conjugate_angles_h` |
| `oi/gaze/vergence`, `h` (left against right) | `gaze_vergence_h` |
| `oi/gaze/vergence`, `listing_torsion` | `gaze_vergence_listing_torsion` |
| `oi/head/orientation`, `quaternion.w` | `head_orientation_quaternion_w` |
| `oi/head/angles`, `h` (the head's yaw, in the world) | `head_angles_h` |

**When several steps produce an output** (two glint finders,
[PLUGINS-SPEC 18.6](spec/PLUGINS-SPEC.md#186-several-steps-producing-the-same-output)), the first
step in the order they run keeps the plain names, so the traces, streams and scripts that look for
them still find them. The others' columns end in `__` and their step's ID, every character but
letters and digits made `_`: `left_glints_1_position_x` (oi.glints.blob) and
`left_glints_1_position_x__glints_blob_2`. The sidecar's `columns` say which step made
each column (`step`).

- Timing, always: `frame_number` (the frame set's number, from 0 at the recording's first set: the rows of each camera's `_frames.tsv`
  whose `set` is it are its frames, and row *i* of a camera is frame *i* of its video; a set the live path skipped, or the recorder dropped, leaves a gap), `time` (the set's time, s from the source's first set:
  the mean of its frames' `time` in `_frames.tsv`, so for live cameras with clocks of their own on the computer's clock at their own
  precision; the real time of the measurement, [SPEC 9.5](spec/SPEC.md#95-clocks)), `latency` (arrival to published, s). The
  cameras' own times, the frames' arrival and where a frame is in the file that plays are per frame, in `_frames.tsv`.
- For each output and eye: `…_status` (`good`, `no_pupil`, `blink`, `no_face`…; `not_tracked` when the
  eye's camera had no frame;
  `cut_short` when a step that reads over time had less of its window than it declared, at a
  recording's end or after a seek, PLUGINS-SPEC 23.4), then
  `…_quality` when the output's definition says what its quality means (the pupil center: the
  fraction of its edge seen; both eyes' angles together: 1, below 1 with a fallback model, a
  lost glint), then its fields, in the units of its definition.
- **What a recording carries beside the values** is only what needs the frame's images or the live run
  ([SPEC 10.7](spec/SPEC.md#107-status-and-quality)). Not columns: a list's count (the items that are not
  `NaN`), the slip's `what` and `range`, which gaze models were made how and whether a gaze is outside
  their targets. Lists (glints): with the lights known (`pipeline.glints.blob.search` is `model` and the rig has lights that reach the eye) a list
  has an item for each light that reaches the eye, however many, and item k is light k, so an eye's first column can be light 3 (a light whose eye is outside its
  beam has none); otherwise it has as many items as the step's size setting says (`pipeline.glints.blob.max_count`), the bright spots nearest the pupil first;
  an item with no glint is `NaN` ([`oi/glints`](outputs/oi/glints.json)). A glint's `size` is its area, px² of the sensor's frame. A label with named values would be text in
  lowercase snake_case (`no_pupil`: no spaces, commas, hyphens, capitals or brackets), empty when unknown;
  a label without names is its number. No output of the core has one now.
- **How a gaze was made** ([PLUGINS-SPEC 8.8](spec/PLUGINS-SPEC.md#88-one-target-and-a-model-from-the-start)) is not a
  column: it is `basis` on the model in the calibration record, once (`fitted`, `taught`, `average`, `by_hand`,
  `by_the_iris`). Whether a gaze is outside its model's targets follows from h, v, the eye's
  `range_deg` in the record and 1°. An eye model's second stage is in the record too (`second_stage`
  on each eye's values); what it added to a frame is `oi/eye/angles` less `oi/eye/model_angles`, no column of its own.
- **Geometry** (a contour, an outline, a feature vector) is numbered columns of its declared length,
  only when the record list names its output by its ID (`oi/pupil/contour`): a wildcard (`*`,
  `oi/pupil/*`) gives the output's status and numbers, not its geometry. A *radial* (the pupil's
  r(θ)) is `…_origin_x`, `…_origin_y`, `…_count` (the angles in use), then the radii
  `…_radii_1`…: radius i at θᵢ = 2π (i − 1) / count, from +x toward +y, `NaN` where the edge wasn't
  seen, so the edge point is (x₀ + rᵢ cos θᵢ, y₀ + rᵢ sin θᵢ). A *polygon* is `…_count` and `…_1_x`,
  `…_1_y`, `…_2_x`… (the points), a *vector* is `…_count` and `…_1`, `…_2`… (its values), `NaN` beyond
  the count: `left_pupil_contour_radii_4`, `left_eyelids_outline_3_y`, `eyes_embedding_values_17`.
  A vector that says it is `small` (the pupil shape's harmonics, `oi/pupil/shape`: `…_cosines_1`…, `…_sines_1`…, orders 2 up) is carried by a wildcard too.
  The length is the setting that sizes it (`pipeline.pupil.centroid.angles`, 32 by default), else the
  definition's. What isn't named is not recorded: reprocessing the recording (its videos, settings
  and calibration) makes it again.
- With a face stage, each eye's region as four corners: `left_view_x0`, `left_view_y0` … `left_view_x3`,
  `left_view_y3` (the top-left, top-right, bottom-right and bottom-left of the eye image). They are the columns of
  `oi/eyes/regions`, there when the record list has it (`*` and `oi/*` do).
- Euler angles (the head's, the eyes') are the plain conversion of the quaternion, about the axes of SPEC 9.2
  (x forward, y right, z down; z yaw or horizontal, positive to the subject's right; y pitch or vertical,
  positive up; x roll or torsion, positive clockwise); the sidecar's conventions say so.
- **Each column's unit and sign** are in the sidecar's `columns`: `units` (`px`, `deg`, `mm`, `s`… or empty for a unit vector, a
  score or a count) and `signs`, which says what a positive value means: `+ right`, `+ down`, `+ up`, `+ forward`, `+ clockwise` (as the
  subject sees, for an angle of an eye or head, the raw torsion `oi/torsion/angle` among them; as displayed, for an angle in an image), or a word for what grows (`+ converge`,
  `+ open`), or `none` for a size, a count, a time or a rating, which have no direction. A quaternion's `x`, `y` and `z` carry
  the sign of the turn about that axis when `w` is positive (`q` and `-q` are one rotation). An ellipse's angle is in degrees and its
  center and axes in pixels: the unit is that of the column, not of the field.
- **Precision.** The samples file holds **rounded numbers, not the exact doubles**: each column is written with a fixed number of
  decimals set by its unit: `px` 4, `deg` 4, `px²` and `mm²` 2, `mm` and `ms` 3, `s` 6 (a microsecond), a rating (a quality) 3, a view's
  corner 2, and 6 for everything else (a unit vector, a quaternion, a score). A status, a label, a count and a frame number have none:
  they are text or integers. The sidecar's `columns[].decimals` says each number column's. The decimals are **stated, and may change**: a later build
  may write more or fewer, so read the column's `decimals` rather than assuming; the quaternion columns (6 decimals) are the
  record to convert angles from.

Reading:

```matlab
T = readtable('session_samples.tsv', 'FileType', 'text', 'Delimiter', '\t');
```

```python
import pandas as pd
T = pd.read_csv('session_samples.tsv', sep='\t')
```

## The log: `_log.jsonl`

The program's log (`<data folder>/logs/openiris2_<date>_<time>.jsonl`, one per run) and the session's
copy of it, `_log.jsonl` (every line the log gets while recording), have one form: **JSON Lines**, one
object a line, no header.

```json
{"time": "2026-11-23 15:43:45.123", "level": "info", "category": "model", "thread": "main",
 "message": "model fitted: oi/eye/model (oi.gaze.eye_model)", "frame": 1006, "host_time": 4.54, "data": {"id": "oi/eye/model", …}}
```

| Key | |
|---|---|
| `time` | local time, `2026-11-23 15:43:45.123` |
| `level` | `debug`, `info`, `warning`, `error` |
| `category` | what kind of line it is: `mark` (a message from a stimulus program or an interface), `settings` (an edit), `command`, `calibration`, `model`, `state`, `frames` (frames lost), `disk`, `cameras`, `plugins`, `remote`, `core`, `log` (the program's own)… |
| `thread` | the thread that wrote it |
| `message` | text, for people |
| `frame` | only on the data's timeline (a line made while tracking): the frame set it was at, numbered as `_samples.tsv`'s `frame_number` (0 for a line before the recording's first set); the latest, for a message |
| `host_time` | with `frame`: the engine's clock (s), the same clock as `_frames.tsv`'s `host_time` |
| `data` | only when the line has fields: a model, the counts of lost frames, who made a mark (`{"from": "stimulus"}`) |

Settings changes (spec 13.4) appear as `setting <path> = <value> (<origin>)`, or
`settings a = 1, b = 2 (<origin>)` for several at once (a group's parts); an interactive edit (a
dragged slider) as `edit started <path>` and `edit finished <path> = <value>`, with every part of a
group.

Filtering by category:

```
jq -c 'select(.category == "mark")' session_log.jsonl
```

```python
import pandas as pd
L = pd.read_json('session_log.jsonl', lines=True)
marks = L[L.category == 'mark']
```

```matlab
L = cellfun(@jsondecode, readlines('session_log.jsonl'), 'UniformOutput', false);
```

A crash report in the program's log (`*** CRASH`, then a backtrace) is not in this form; it's not in a
session's copy.

## What the pipeline found: `_events.tsv`

A step that finds events (saccades, blinks) gives them as an output ([PLUGINS-SPEC 3.9](spec/PLUGINS-SPEC.md#39-events)),
and they are not in the log: a recording keeps them in `_events.tsv`, one line each, for the event types
the record list has (`record.outputs`: `*` for all, `saccade_*` for a family, one type by its name).
Tab-separated, with a header:

| Column | |
|---|---|
| `host_time` | when the engine decided it, on its own clock (s); the same clock as `_frames.tsv`'s `host_time`: a debugging link to the log and to other programs, never what data is lined up by |
| `time` | when it happened, in the set time (the samples' `time`, s): an event found after the fact is dated back on it, a saccade at its onset; `NaN` before the first sample |
| `frame_number` | the frame set it was found on: its number as `_samples.tsv`'s `frame_number`, so an event finds its sample's row by it |
| `source` | the component that found it, `events.saccades.velocity` |
| `type` | the event's type, `saccade_start` |
| `message` | text, for people: the type |
| `data` | the event's fields as JSON, `{"eye": "left", "speed_deg_s": 135.1}` |

**Spans** (saccades, blinks) are a start and an end event. Every start gets an end: when one is cut
short, its end says why in `ended`: `lost` (the pupil was lost), `too_long` (a blink longer than
its maximum), `interrupted` (tracking stopped, or the samples jumped: a seek).

## Frame timing: `_frames.tsv`

One row per camera per recorded frame: `camera`, `frame_number` (the camera's own), `source_position`,
`hw_timestamp` (the camera's own clock, raw: what the frame's `time` is made from), `host_time` (when the frame arrived,
the engine's clock: for debugging, never the time of the measurement), `roi_x`, `roi_y`, `width`, `height`, `lines`, `exposure_ms`,
`gain_db`, `set`, `time`. Row i of a camera is frame i of its video. `set` is the frame set the frame belongs to: the samples' and events'
`frame_number` (and the log's `frame`), counted from the recording's first set; empty for a frame in no set (cameras on their own
clocks: the faster one's extra frame; or a frame whose partner was lost), which is in the video all the same
([D560](decisions/560-the-set-time-is-on-the-computers-clock.md)). `time` is the frame's time from set time 0 (s): its camera's clock
mapped onto the engine's less set time 0 for a live camera with a clock of its own (the sidecar's `clock_map`), else its
`hw_timestamp` less its zero; a set's `time` in the samples is the mean of its frames'. It came later: a recording from before
D560 has no `time` column, and is read without it (the format only grew, so its version is still 1). The frames of a set are the rows whose `set` is its
number, from every camera; a row's place is not its set's number, because the recorder can drop a set (a gap in `set`, counted in the
sidecar's `summary.frames_lost.not_recorded`). `roi_x`, `roi_y`, `width` and `height` are the frame's window on
the sensor's image **as turned and flipped** (the frame the pipeline sees, [SPEC 9.1](spec/SPEC.md#91-image-coordinates-raw-data));
a Teledyne camera's hardware ROI settings are in the sensor's own axes.

**Lost frames.** `frame_number` is the camera's own count (with FLIR cameras, the frame ID the
camera gives each exposure, counted from the first frame the session saw), so every frame the
camera took and the recording doesn't have is a gap in it, whatever lost it: the camera, cable or
driver; OpenIris out of memory because the disk fell behind; a frame without its partner from the
other camera; or a frame set the recording's queue had no room for. Which of these it was is in
the log: a `frames` entry for each second with losses, its `data` the counts by
cause (`camera`, `recording_behind`, `no_free_frame`, `unpaired`, `not_recorded`); the sidecar's
`summary.frames_lost` adds them up. A camera that waits for a free frame falls behind the others
while its driver holds its frames, so the others' frames go without partners: those count as the
wait's (`recording_behind` or `no_free_frame`), and `unpaired` is a partner missing for no such
reason (a follower that missed a trigger). Of the cameras' own losses, a `frames` entry also gives
what the cameras and their drivers say, where they can (FLIR cameras do): `camera_overflow` (never
sent: the camera's own transmit queue overflowed, the USB link not taking its frames fast
enough), `camera_incomplete` (arrived with data
missing: the USB link), `camera_no_buffer` (the driver had no free buffer, or the frame never
arrived whole), `camera_dropped` (dropped before OpenIris read it), and `camera_thread_away_ms`,
each camera thread's longest time away from its camera that second: a thread away longer than the
driver's buffer lasts (200 frames, 0.4 s at 500 Hz) is OpenIris reading too slowly, not the link.
A trigger the camera missed altogether (hardware triggering)
makes no frame and no number: it shows as a step in `hw_timestamp` of two periods or more with no gap
in `frame_number`.

`lines` is the state of the camera's digital input lines at the end
of the exposure, bit i for line i (Teledyne cameras; line 0 is free for a sync signal, see
[hardware.md](hardware.md)), or -1 if the camera doesn't report them.

`exposure_ms` and `gain_db` are what the camera **actually used** for the frame: its exposure time in
milliseconds and its gain in dB, **not what was asked** (the profile's `source.<the source's ID without oi>.camera<N>.exposure`
and `.gain` stay what was requested; a camera cuts a request to its range, its steps and the frame
rate). The same as a frame's region (`roi_x`, `roi_y`, `width`, `height`) is what the camera sent,
whatever was asked for. **`NaN` is written where the camera can't say**, as in the samples file; never
the setting, nor 0, in its place. A Teledyne camera gives what it reports (with each frame if the model
sends it, else what it reports after the value was set; its automatic exposure and gain are off); the
synthetic and rendered eyes give what they simulate; a webcam, a headset, a video file and a recording of
a source that didn't say give `NaN`. A blank cell reads as `NaN` too (pandas and MATLAB's `readtable` take both as a
missing value). The engine refuses a `_frames.tsv` that lacks one of the columns above.

An `.oivid` holds each frame's number, times, region and size, not these three: a recording plays them
back from this file (row i of the camera is frame i; a frame whose row is missing or isn't its own plays
with `lines` -1 and `NaN`).

## Raw frames: `.oivid`

**`.oivid` may change.** It is a choice (`recording.video_format` `oivid`) for capture
at rates an uncompressed AVI cannot keep up with, the default being the `.avi` (below); the layout
here is what this build writes, and no later build owes it a reader. To keep a recording for the long
term, convert it afterwards (`openiris2-convert`, to `.mkv` or `.mp4`: see
[below](#standard-videos-avi-mkv-and-mp4)). It has no pixel-format field.

One file per camera. Each frame is compressed on its own with zstd (lossless), so the file can be
written fast enough at 1000 Hz, read from any frame, and read up to the last complete frame after
a crash. Standard videos (`.avi`, `.mkv`, `.mp4`) can be made from it, and it from them: see
[below](#standard-videos-avi-mkv-and-mp4).

```
header (64 bytes):
  char[8]  "OIVID001"
  uint32   version (1)
  uint32   camera index
  uint32   maximum width
  uint32   maximum height
  uint32   role (0 eye, 1 scene, 2 retina, 3 other, 4 face)
  uint32   compression (1 = zstd)
  …        zero padding to 64 bytes

each frame (68-byte header, then the pixels):
  uint32   magic "FRM1" (0x314D5246)
  uint64   frame_number
  float64  hw_timestamp (s)
  float64  host_timestamp (s)
  int64    source_position (-1 if live)
  int32    roi x, roi y, roi width, roi height
  int32    width, height
  uint32   compressed size (bytes)
  uint32   reserved
  bytes    zstd-compressed 8-bit grayscale pixels, width × height, rows top to bottom
```

To find a frame, read the 68-byte headers in order, skipping each frame's pixels. A last frame
whose pixels are cut short is ignored.

**Color isn't recorded yet.** A camera that gives color ([SPEC 8.1](spec/SPEC.md#81-pixels-and-color))
is recorded as its luminance, in the `.oivid` and in the standard videos alike: reprocessing such a
session gives its steps no color.

Python reader (needs the `zstandard` package):

```python
import struct, numpy as np, zstandard
def read_oivid(path):
    d = zstandard.ZstdDecompressor()
    with open(path, 'rb') as f:
        assert f.read(8) == b'OIVID001'
        f.seek(64)
        while True:
            h = f.read(68)
            if len(h) < 68: break
            magic, n, hw, host, pos, rx, ry, rw, rh, w, h_, size, _ = struct.unpack('<IQddqiiiiiiII', h)
            data = f.read(size)
            if len(data) < size: break
            img = np.frombuffer(d.decompress(data, max_output_size=w * h_), np.uint8).reshape(h_, w)
            yield n, hw, img
```

## Standard videos: `.avi`, `.mkv` and `.mp4`

The camera videos are standard video files (spec 15.4), one per camera, that other programs read;
`recording.video_format` is `avi` unless it, or the profile, says otherwise:

| File | What it is | Opens in |
|---|---|---|
| `<name>_cam0.avi` | Uncompressed 8-bit gray AVI: **lossless**, no compression at all, so 2 to 7 times larger than `.oivid` (720×540 at 500 Hz: about 195 MB/s a camera) | Everything: video players (VLC, Windows' Media Player), MATLAB (`VideoReader`), Fiji/ImageJ, Python, ffmpeg. OpenIris plays it back too |
| `<name>_cam0.mkv` | FFV1 in Matroska: **lossless**, every pixel as recorded, about as small as `.oivid` | Python (OpenCV, PyAV), VLC, ffmpeg. *Not* QuickTime or MATLAB on macOS; MATLAB on Windows only with extra codecs |
| `<name>_cam0.mp4` | H.264: **lossy** (close to the original, not exact), much smaller | Everything: MATLAB on macOS and Windows, QuickTime, VLC, Python |

**Recording to `.avi`** (`recording.video_format` `avi`, the default) gives videos that open
anywhere with no conversion afterwards: OpenIris writes them itself (no ffmpeg) and only copies each
frame, so it keeps up with fast cameras as long as the disk does. The price is disk space, and a
rate: 720×540 at 500 Hz is about 195 MB/s a camera, so a few cameras at that rate need a fast
internal SSD, and a built-in profile whose cameras need more than a normal drive takes
(`src/core/profiles/README.md`) records `.oivid` instead. OpenIris plays an `.avi` session back and
tracks it again, with each frame's number and times from `_frames.tsv` (without it: frames numbered
from 0 at the nominal rate).

The `.avi` is an OpenDML AVI ("AVI 2.0"): a header with a 256-gray palette (`BI_RGB`, 8 bits),
rows stored bottom-up and padded to a multiple of 4 bytes, as every AVI reader expects; a new RIFF
part every GiB, each with its own index, so a file can be any length. Each part's index is written
when the part is full, so a recording cut short by a crash keeps every frame written; OpenIris
reads the last part by walking its frames, and most players do too.

Use the `.avi`, `.mkv` (or the `.oivid`) to analyze pixels; the `.mp4` to look at a session, show it, or
read it in MATLAB when an approximate image is enough.

**Making them.** After recording, `openiris2-convert SESSION_DIR` writes `.mkv` and `.mp4` next to the
videos recorded (`--to mkv` or `--to mp4` for one; `--verify` reads each back and compares it with
the original, every pixel for `.mkv`; videos already there are kept unless `--overwrite`). Or record straight to one of them with the setting
`recording.video_format` (`avi`, `oivid`, `mkv`, `mp4`; in the app: the pipeline's Camera videos box).
`.mkv` and `.mp4` need the ffmpeg program ([building.md](building.md#running)).
Writing `.mkv` or `.mp4` takes more processor time than `.avi` or `.oivid`: at high frame rates, record
`.avi` (`.oivid` when the disk can't keep up) and convert afterwards, or check first with
`openiris2-bench --record DIR --video-format mkv` that the recording queue doesn't fill.
`openiris2-convert --to avi` (or `--to oivid`) makes the files OpenIris plays back from a session
recorded as `.mkv` or `.mp4`, so it can track it again (from `.mp4`, the frames are H.264's
approximation).

**Which frame is which.** A camera's video holds that camera's recorded frames in order, and
nothing else: **frame i of `<name>_cam<c>.mkv` (counting from 0) is camera c's i-th row in
`_frames.tsv`**, which has its frame number, timestamps, ROI and size. The video's own times are
only nominal: a constant frame rate (the camera's), so frames the camera dropped (gaps in
`frame_number`) don't leave gaps in the video, and above 1000 Hz an `.mkv` says 1000 frames per
second (Matroska counts time in milliseconds) and plays slower. Never take times from the video.

- The video is the camera's full size. A frame that was smaller (the ROI changed) is at the top
  left, the rest black; its own size is `width` and `height` in its row.
- An `.mp4` has an even width and height (H.264 needs them): an odd one gets a black column or row.
- If a recording was cut short (a crash, ffmpeg stopped), the video may have fewer frames than
  `_frames.tsv` has rows: the first ones still match; the sidecar's summary says what went wrong
  (`video_errors`).
- The `.mkv` is FFV1 version 3, 8-bit gray, each frame on its own (any frame can be read first),
  with checksums. The `.mp4` holds the gray image as H.264's luma (in video range, as players
  expect), quality `--crf 18` by default; readers give it back as gray or as three equal channels.
- Each file's metadata (`title`, `comment`) names the session and camera and says how its frames
  map to `_frames.tsv`.

Python (`pip install opencv-python pandas`; OpenCV reads both, and FFV1 exactly):

```python
import cv2, pandas as pd
frames = pd.read_csv('session_frames.tsv', sep='\t')
cam0 = frames[frames.camera == 0].reset_index(drop=True)   # row i is frame i of the video
video = cv2.VideoCapture('session_cam0.mkv')
i = 0
while True:
    ok, img = video.read()
    if not ok:
        break
    gray = img[:cam0.height[i], :cam0.width[i], 0]        # three equal channels: take one
    t, n = cam0.hw_timestamp[i], cam0.frame_number[i]
    i += 1
```

Count frames by reading them (or from `_frames.tsv`): OpenCV's `CAP_PROP_FRAME_COUNT` is an
estimate for `.mkv`. `video.set(cv2.CAP_PROP_POS_FRAMES, i)` goes to frame i.

MATLAB (the `.avi` exactly, or the `.mp4`; MATLAB counts from 1, so frame k of the video is row k of the camera's rows):

```matlab
frames = readtable('session_frames.tsv', 'FileType', 'text', 'Delimiter', '\t');
cam0 = frames(frames.camera == 0, :);           % row k is frame k of the video
v = VideoReader('session_cam0.mp4');
for k = 1:v.NumFrames
    img = read(v, k);                           % .avi: gray, one channel; .mp4: three equal
    gray = img(1:cam0.height(k), 1:cam0.width(k), 1);
    t = cam0.hw_timestamp(k);
end
```

## A targets file: `*.tsv`

Where the target was on a recording's or a video's frames, written by whatever showed it (a stimulus
program, a converter of another system's sessions): the answer to *Where were this file's targets?*
when a grid is calibrated on a file (`calibration.start {…, "targets_file": path}`,
[PLUGINS-SPEC 8.8.3](spec/PLUGINS-SPEC.md#883-n-targets-on-a-file)). Plain text, tab-separated, a header
and one row where the target changes:

```
frame_number	h	v
4	3.513109	0.000000
759
780	-2.337210	2.335267
1538
```

| Column | |
|---|---|
| `frame_number` | the frame set's number, as the `frame_number` of the recording's `_samples.tsv` (and of the events); a video with no numbers of its own: the frame's index from 0. A row on a set that was dropped holds from the next recorded one. Whole numbers, increasing down the file |
| `h`, `v` | where the target is, in degrees: Fick angles from the point between the eyes, `h` to the subject's right and `v` up, as the calibration's `targets`. Both empty: no target from that frame. Both or neither |

A row holds until the next row; before the first row there is no target. A file that has `frame_number`, `h` and `v`
in its header may have other columns (ignored), a byte order mark, CRLF line ends and blank lines. It is for targets that step: each
position held (at least the settle time and a frame) is a target, in order of appearance, and a place visited again is the next pass at
it; a target that glides would make every position one. Refused, with the line named and a message for people: a
`frame_number` that is not a whole number, `h` without `v`, a value that is not a number or is beyond 90°, rows not in increasing
order, no row that gives a target, or a row after the file's last frame (not this recording's).

```python
import pandas as pd
t = pd.read_csv("session-targets.tsv", sep="\t")      # the target on frame f: the last row at or before it
on = t.set_index("frame_number")[["h", "v"]].reindex(range(0, 10000), method="ffill")
```

## The calibration record: `*.json`

The calibration in effect, saved on request (`calibration.save`, *Save the calibration…*) and kept with
every recording as `<name>_calibration.json`, named in the sidecar with its hash
([PLUGINS-SPEC 8.7](spec/PLUGINS-SPEC.md#87-the-calibration-record)): the models in effect, the runs
behind them with the frames they were fitted on, and the steps they work with. Nothing else is a
calibration file: a procedure's run writes none (it is kept in memory with its models), and what
happens to models besides (loaded, reset) is in the log. It's one JSON object, a key per line, the
models and runs an item per line, a run's frames a row per line:

| Key | |
|---|---|
| `format`, `version` | `"openiris2-calibration"`, 9 (a gaze calibration is named by its method: `oi.gaze.eye_model`, `oi.gaze.regression`; an output's ID is `<library>/<family>/<what>`: a model is `oi/eye/model`; a component's ID is `<who>.<family>.<method>`; x forward, y right, z down; version 8 and before are refused) |
| `time` | local time it was written (`2026-11-24T14:22:33`) |
| `build`, `model_files` | the program's build (`0.1.0+b427aaf`), and the learned models in use: `component`, `name`, `version`, `sha256` |
| `pipeline`, `calibration` | the steps in use: the pipeline (`{"frameset": [...], "eye": [...]}`) and the calibration steps, as `pipeline.set` and `calibration.set` take them. Loading compares them with the steps in use |
| `statuses` | the status codes' names: `{"0": "not_measured", "1": "good", …, "7": "cut_short"}` (the table's `not_tracked` is 100, in shared memory) |
| `models` | the models in effect: `id`, `source`, `by`, `fitted_at` (host seconds, `null` if not fitted here), `time`, `values` (a gaze model's `basis`: how it was made, once; `range_deg`: how far its targets went; the eye model's `second_stage` per eye, when chosen: what a ridge fitted on what the model leaves, its residuals before, after and on targets left out, PLUGINS-SPEC 8.5.3), `quality` (a gaze model's `estimate`: its error on frames it was not fitted on, [remote.md](remote.md#the-error-estimate)), and `run` (the id of the run in `runs` that fitted it) |
| `runs` | the runs behind the models (one that fitted none isn't kept), below |

A run:

| Key | |
|---|---|
| `id` | `P01_20261124-142233_oi.gaze.regression_grid`: the participant (when there is one), the date-time, the component and the procedure (`/`, `\`, `:` and spaces become `-`; one already in the store gets `_2`, `_3`…) |
| `component`, `procedure`, `name` | `oi.gaze.regression`, `grid`, `Calibrate, 9 targets` (the calibration, [PLUGINS-SPEC 18.1](spec/PLUGINS-SPEC.md#181-the-words)) |
| `time`, `participant` | local time it ended, `recording.participant` |
| `ok`, `message` | whether it fitted, and its summary (the left-out errors, or why not) |
| `from` | the id of the run whose model it moved on from: one target on a calibration in effect (`null` otherwise); that run is in the record too |
| `targets`, `settle`, `collect` | `[[h, v], …]` in degrees (Fick angles from the point between the eyes), and the seconds per target (`collect` at least a cycle of a varying background) |
| `target_pass` | which pass of the grid each target is in, in the order of `targets` (`[0, 0, …, 1, 1, …]`: the grid shown `repeats` times, the center's extra look in the last pass; all 0 for one pass): what an error estimate leaves out together ([PLUGINS-SPEC 8.8.6](spec/PLUGINS-SPEC.md#886-the-grid-repeated-and-the-error-estimated-on-frames-it-was-not-fitted-on)); a run without it has one pass |
| `background` | The luminance behind the targets (a fraction of the display's range: 0 black, 1 white): `variation` (`off`, `sweep`, `steps`), `level`, and while it varies `min`, `max`, `period_s`, `steps`; and `pupil`: per eye (`left`, `right`) the pupil's diameter the run covered in mm at the pupil (`n`, `min_mm`, `p5_mm`, `p95_mm`, `max_mm`, `range_mm`); `warning` when it varied and the pupil covered under 1 mm |
| `eyes`, `target_eyes` | which eyes saw the targets ([PLUGINS-SPEC 20.4](spec/PLUGINS-SPEC.md#204-which-eye-saw-the-target)): the run's `calibration.target_eyes` (`binocular`, `monocular`, `left`, `right`), and each target's eyes (`both`, `left`, `right`) in the order of `targets` (monocular: each place twice, left then right). A refit fits each eye on the targets it saw; a run without them: both saw every target |
| `eye_targets` | each eye's own direction to each target, as the fit used it ([PLUGINS-SPEC 8.12](spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)): `[[left h, left v, right h, right v], …]` in degrees, in the order of `targets`, from where the eyes are (the head model's, else a typical head's: [PLUGINS-SPEC 8.14](spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)) and the targets' distance (`rig.screen.distance`); `null` for a target no frame was collected at. A refit works them out again from its settings |
| `placed` | placed by hand ([PLUGINS-SPEC 8.8.1](spec/PLUGINS-SPEC.md#881-the-eye-model-placed-by-hand)): what the person placed on the frame, per eye `center` ([x, y] px), `mm_per_px`, `pupil_distance_mm`, `kappa_deg` ([h, v]), and `zero` (the subject looked at zero); `null` otherwise |
| `fixations` | on a file's fixations ([PLUGINS-SPEC 8.8.3](spec/PLUGINS-SPEC.md#883-n-targets-on-a-file)): `window` (the file's frames, first and last), `gaze_from` (`calibration`: the calibration's gaze; `pupil`: each eye's pupil through an average eye), `spread_deg`, `radius_deg` and `min_seconds` (how fixations were found and grouped), and `clusters`: each `found` (where the rough gaze was, [h, v] in degrees), `seconds` (held), and `target` (its index in `targets`, `null`: discarded). `null` otherwise |
| `targets_file` | on the targets a file gave ([PLUGINS-SPEC 8.8.3](spec/PLUGINS-SPEC.md#883-n-targets-on-a-file)): `{"name": "x-targets.tsv", "rows": [[frame_number, h, v], …]}` the rows of the [targets file](#a-targets-file-tsv) as read (`h` and `v` `null`: no target from that frame), so the run is fitted again from the record alone; or `{"output": "oi/target"}` when the file's own samples gave the targets (its frames carry them). `null` otherwise. The models' `by` ends with "on a targets file" or "on the file's own targets". Added with the version still 9: a stable format only grows |
| `images` | the frame's images, when a frame placed by hand was the zero: each `camera`, `roi` ([x, y, width, height] on the sensor's image as turned and flipped) and `png` (8-bit gray, base64); `[]` otherwise |
| `settings` | `{path: value}`: the calibration's settings (`calibration.<component>.*`), the display's, the rig it used (`rig.*`: each camera's lens and place, [PLUGINS-SPEC 8.9](spec/PLUGINS-SPEC.md#89-the-camera-calibration)) and the subject's |
| `models_before` | the models in effect when it started (one target's base): what its fit read |
| `inputs` | the outputs the frames hold, only the ones its calibration declares it reads: `id`, `hash` (its definition's; a refit refuses a changed one) and `definition` (the whole definition, so a refit works without the module that made it) |
| `frames` | `views` (each view's eye), `cameras` (each view's camera), `columns`, and `rows`: one per collected frame |

The frames' columns: `frame` (the frame number), `time` (when it arrived, host seconds), `target`
(its index in `targets`), `h` and `v` (where it was), `tracked` (per view, whether it was filmed this
frame), then one per field of each input: `<output>[<instance>].<path>`, the instance being the view
(a view's output), the eye (0 left, 1 right) or 0 (the frame set's). `status` and `quality` are the
output's; arrays hold their values in use (`[…]`), and a list's items have a column per field
(`oi/glints[0].glints[0].position.x`). `null` is a value not measured.

```python
import json, pandas as pd
c = json.load(open("P01_calibration.json"))
run = next(r for r in c["runs"] if r["procedure"] == "grid")
frames = pd.DataFrame(run["frames"]["rows"], columns=run["frames"]["columns"])
good = frames[frames["oi/pupil/center[0].status"] == 1]          # 1: good
print(c["models"][0]["quality"], len(good), "good frames of", len(frames))
```
