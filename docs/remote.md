# Remote control and live data

OpenIris 2 offers four channels (spec 14.2). The user interface and `openiris2-serve` start all of
them; settings `remote.*` turn them on and off and choose the address. `openiris2-serve` reads them
after the profile it's given (`--profile`); its `--port`, `--bind` and `--shm` take precedence, and it
always opens JSON-RPC.

| Channel | Use | Default |
|---|---|---|
| JSON-RPC 2.0 over TCP | Commands, replies, notifications | `127.0.0.1:9010` |
| UDP push | Live samples to another computer | off until a client asks |
| Shared memory | Live samples on this computer, microseconds | `openiris2_samples` |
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
`remote.commands` lists them with their help, the states in which each is allowed, and whether it's
a query (`query`: asked without parameters it changes nothing, and isn't logged as an event). The
main ones:

| Command | Parameters |
|---|---|
| `status` | |
| `version` | (none): `version`, `commit`, `dirty` and `build` of the program running |
| `tracking.start`, `tracking.stop` | `pacing`: `"real_time"` or `"as_fast_as_possible"` |
| `recording.start`, `recording.stop` | `name`; the camera videos are written as `recording.video_format` says (`avi` by default) |
| `event.add` | `message`, `source` (who says it: a stimulus program's name): a `mark` in the log, on the frame it was made on while tracking, replayed there with the recording |
| `settings.get`, `settings.set` | `path`, `value`. Subject parameters are per eye: `pipeline.pupil.threshold.left` and `.right`; the path without the eye sets both. Or `values`, `{path: value, …}`: several as one change, all applied or none (a group's parts, such as `eyes.left.x`, `.y`, `.width` and `.height`). `rig.cameras`, how many cameras the rig has, first makes the source again with that many (idle only, not while a file plays; a camera type's own limit refuses, with the reason, before anything changes) |
| `settings.describe` | every setting as the interface shows it: path, label, type, default, range, units, help, live, preview (a subject parameter has one), per-eye `base` and `eye`, `typed` and `named` values, a group's `part` and its `group` (kind, label, parts), its `value` and the profile's (`profile`, null when the profile doesn't set it); with `version`, `schema` and `editing` |
| `settings.begin_edit`, `settings.end_edit` | `path`: an interactive edit (a dragged slider): values set in between apply at once, and only the start and the final value are logged. Edits a connection leaves open are ended when it closes |
| `settings.reset` | `path`: back to the profile's value, or the default; a per-eye base path resets both eyes, a group's path (`eyes.left`, `pipeline.glints.blob.area`) its parts |
| `settings.declare` | a setting of the interface's own, under `ui.` only, described as `settings.describe` does (`path`, `type`, `default`, `choices`…); profiles keep it |
| `source.set` | `type`: a source's ID (`oi.cameras.synthetic`, `oi.cameras.webcam`, `spinnaker.cameras`; `components.describe` lists them, kind `source`), and what else a profile's `source` object holds for that type (the sample videos, `oi.cameras.samples`: `files`, optional, found automatically, and `frame_rate`, optional; `components.describe` gives each type's keys as `source_object`). A key the type does not hold is refused (a profile that has one loads, and says so). It chooses the profile's cameras, idle only. A source's settings are under `source.<its ID without oi>.` and are set with `settings.set` (a webcam's `source.cameras.webcam.camera0.device` and `.size.width`). A source that plays a person's files is opened with `playback.videos` or `playback.open`, on the engine's computer |
| `source.devices` | `type`: a source's ID. The devices of that source connected now, `{"devices": [{"title", "detail", …}]}`, with what else the type says (whether its SDK is there); refused for a source that lists none (`components.describe`: `devices` false) |
| `pipeline.list` | the steps ([PLUGINS-SPEC 18](spec/PLUGINS-SPEC.md#18-steps-and-connections)): `available` (each frame-set and eye stage: `name`, `description`, `scope`), `in_use` (`frameset`, `eye`), `calibration`, `analysis`, `order` (every step's ID, in the order they run), `steps` (each step's `component`, `list` and `inputs`: per input ID its `name`, `from`, `required` and `candidates`, the steps that could feed it), `missing` (the steps whose components aren't here, kept and not run: `step`, `component`, `list`, `why`; tracking doesn't start while there are any, [PLUGINS-SPEC 21.4](spec/PLUGINS-SPEC.md#214-where-an-off-plugin-goes)). A source that gives outputs of its own is the step `source`, first, with `list` `"source"` ([PLUGINS-SPEC 9.1](spec/PLUGINS-SPEC.md#91-a-sources-own-outputs)) |
| `pipeline.timing` | how long each step takes (changing, [SPEC 17.3](spec/SPEC.md#173-how-long-each-step-takes)). `seconds`: the window, 10 by default (the engine keeps about 10 s of frame sets). `frames` and `span_s` (the frame sets averaged and the time they cover), `window_s`, `period_ms` (the cameras' frame period), `tracking`; `live`: `process_ms` (the mean time of a frame set) and `share` (of the frame period), and `parts` that add up to it: the `source`'s own outputs, each `frame_set` step, `eyes` (the slower eye's steps: the eyes run at the same time), each `calibration` step, and `other` (what the live thread does for each frame set besides the steps: waking the right eye's thread and waiting for it); `eye_steps`: each eye step on each view (`step`, `eye`, `view`), inside `eyes`. `off_path`: each step that reads ahead and each analysis step, on their own threads (`thread`), and the calibration run's per-sample work (`procedure`). Each entry has `mean_ms` (when it ran), `ran` (the fraction of frame sets it ran on) and `share` (its mean times `ran`, over the period, so the parts' shares add up to `live.share`). Wall-clock time: a step that waits counts the wait. `{"tracking": false}` before tracking has started. The recording's `summary.step_timing` has the same figures over the whole recording |
| `pipeline.set` | `frameset`, `eye` (either): lists of steps as the profile has them, each `{"step": ID, "component": ID, "inputs": {output ID: step ID or null}}` or just a component's ID (`["webcam.face.mediapipe"]` for a webcam), `[]` for none |
| `pipeline.add` | `component`: a step of it in the list of its kind, its inputs connected to the first steps that produce them; returns its `step` ID (`oi.glints.blob-2` for a second copy) |
| `pipeline.remove` | `step`: what it fed connects to another step that produces it, if one does |
| `pipeline.connect` | `step`, `input` (an output ID), `from` (the step it comes from, or null for none) |
| `pipeline.replace` | `step`, `component`: another component of the same kind in the step's place; what read outputs the new component also produces keeps reading them. Returns its `step` ID |
| `calibration.set`, `analysis.set` | `steps`: that list's steps, as `pipeline.set` takes them; each calibration or analysis once at most |
| `analysis.list`, `calibration.list` | the analysis components available and running; the calibrations in use (`calibrations`, each with its procedures and their targets (one pass of the grid; `repeats` and `repeats_setting`: how many times the run shows it); `in_use`, the steps) and the models |
| `calibration.start` | `component`, `procedure` (`{"component": "oi.gaze.eye_model", "procedure": "grid"}`): its targets are shown one after another, then the calibration fits its models. `shown_by`: `interface` (the default: the app's or the web client's window) or `program` (the program that sends it draws them: [below](#a-calibration-whose-targets-your-program-draws)). On a file, `window` (`[first, last]`, the file's frames): one target over those frames, or more on the subject's fixations in them |
| `calibration.stop`, `calibration.status` | stop the procedure running without fitting; the procedure running (`target` from 0, `targets`, `pass` and `passes` (which pass of the grid, from 0, of how many), `at`, `seen_by`, `phase`, `progress`, `shown_by`: who shows the targets, `interface`, `source` or `program`) and the last `result`, which has `estimate`: the calibration's error on frames it was not fitted on ([below](#the-error-estimate)). A target is the Fick angles of the line of sight to it, in degrees (h right, v up): a program drawing it on a flat screen straight ahead at distance d puts it at x = d·tan h, y = d·tan v / cos h ([PLUGINS-SPEC 8.3](spec/PLUGINS-SPEC.md#83-targets-and-who-shows-them)) |
| `calibration.save`, `calibration.load` | `file` (a path on the engine's computer): write the calibration in effect (its models, the runs behind them with their frames, and the steps) to a calibration record, over what is there; read one and put its models and runs back in effect, with `pipeline` (`use` or `keep`) when it was made with other steps. Not while recording |
| `calibration.refit` | `run` (a run behind the models in effect), or `file` (a calibration record) and `run` when it holds several; `settings` (`{path: value}`): fit a run's frames again with settings changed; answers the fit and its `estimate`, the models in effect don't change |
| `calibration.check` | `file`: what loading it would do (its models, runs and steps; `problems`, why the steps in use can't use it, and `differences`, a note on how the steps that fed it differ from those in use) |
| `models.list`, `models.reset` | the models in effect; `id`: forget one, or all without it |
| `profile.list`, `profile.load`, `profile.save` | `name`; `description` (save: sets it; absent, the one in use is kept) |
| `profile.describe` | `description`: the profile in use's description, an unsaved change until `profile.save` |
| `profile.new` | `name`, `type` (a camera type, as `engine.describe`'s `camera_types` list them): a profile from scratch, loaded and saved as yours: that camera type with the rig it gives when it is chosen, no steps, every other setting at its default; nothing of the setup in use carries over. Idle only, and not while a file plays |
| `profile.export` | the setup in use as a profile file's content, unsaved changes included: `profile`. Writes nothing; changing ([D581](decisions/581-profiles-export-to-one-json-file-and-load-from-one.md)) |
| `profile.read` | `name`: a profile's content as its file holds it, without loading it: `profile`. The one in use is as `profile.export` gives it. Changing ([D587](decisions/587-the-profiles-page-summarizes-the-rig-the-eye-model-and-the-pipeline.md)) |
| `profile.import` | `profile` (a file's content, any version this build opens), `name` (to keep it under; optional), `replace` (overwrite one of yours of that name): adds it to your profiles and returns `file`, `name`; does not load it. Changing |
| `profile.rename`, `profile.delete` | `name`, `new_name`; `name` (your profiles only) |
| `settings.save`, `settings.load` | `file`: every setting to or from a JSON file (a path on the engine's computer) |
| `recording.outputs` | `outputs` (IDs, or prefixes ending in `*`): what recordings keep, from the next one; without it, returns it |
| `recording.check` | whether the next recording fits and keeps up: free space as minutes of recording, how fast the drive writes, a USB or synced drive; `ok`, `warn` or `bad` |
| `camera.center_roi` | `camera`: moves that camera's hardware ROI so the eye is in its middle; without it, every camera's, answering `cameras`: one entry each, with the new ROI, or `skipped` (it shows no single eye, its ROI can't move), or `error` |
| `log.recent` | `lines` (200): where the log is written, and its last lines |
| `profile.status` | the profile in use: `current`, `built_in`, `unsaved` (what changed since it was loaded or saved), `adjust` (the Eyes tab's subject parameters), `monitor_panels`, `values` (the settings it sets: what reset goes back to) |
| `monitor.panels` | `panels` (`output:field`, as `oi/eye/angles:h`, or an output's ID) sets the Monitor panels for the session, `axes` (`{panel: {"span": fixed range, "center": fixed middle}}`) their y axes; without them, returns them, with the panels `offered` (`{id, title, units, help, group, lines}`, from the output definitions), the same for each panel in use (`info`) and the `lines` each one plots (`{column, label, eye}`: its trace column, its name in the key, and `left`, `right`, `both` or empty) |
| `source.describe` | the source: the profile's `camera_type` (`type`, `title`, and how many cameras it can have, `min_cameras` and `max_cameras`); its `outputs` (its images, and any outputs of its own: a headset's head pose); each camera's `name`, `sees`, `role`, sensor `width` and `height`, `frame_rate`, `color` (it gives color when a step uses it), and its `report` when the camera gives one (what it applied of what was asked: `device`, `serial`, `sensor`, `roi`, `exposure_ms` and `gain_db`, `null` where it can't say, and a `note` where they differ from the request); its `capabilities` (`seekable`…); every view (`views`: `eye`, `camera`, `region`, `corners`; the left eye's first, each eye's in camera order, as samples have them); each eye's first view (`eyes`, `camera` -1 when no camera sees it) |
| `outputs.describe`, `outputs.produced` | the output definitions the engine has, each with its `source` (`core`, or the plugin module that brought it); the outputs the steps in use produce |
| `recording.columns` | the columns the next recording's samples file will have |
| `samples.layout` | how samples are laid out, to read full samples (below): `layout`, null while the steps in use don't fit together, with `views`, `producers` (each step's ID, `step`), `entries` (each output's `id`, definition `hash`, `instances`, `numbers`, `producer`), `definitions` (each output's definition: a client without the module that made one registers it from there), `generation` |
| `engine.describe` | what this engine can do: `capabilities` (`video_files`; `sources`: every source, the core's and those of the plugins that are on, each `id`, `title`, `summary`, `description`, `plugin` and `lists` (it lists its devices); `camera_types`: the ones a new profile can start from, each `id`, `title`, `summary`; `sample_videos`), `plugins` (as `plugins.list`), `camera_views`, `folders`, `endpoints` |
| `plugins.list` | the plugins found, on or off ([PLUGINS-SPEC 21](spec/PLUGINS-SPEC.md#21-turning-plugins-on-and-off)): `name`, `title`, `description`, `status`, `on`, `shipped`, `components` (the IDs of what it gives), `in_use` |
| `components.describe` | every component of the core and of the plugins that are on ([PLUGINS-SPEC 18.1](spec/PLUGINS-SPEC.md#181-the-words)): what it reads and produces, its descriptions, settings and overlay, and the plugin that gives it (`plugin`: `core` or a plugin's name); `id` for one. The sources and the file readers are among them, kind `source` ([PLUGINS-SPEC 25.6](spec/PLUGINS-SPEC.md#256-sources)): each also says `files`, `reader`, `devices`, `camera_type`, `source_object`, `min_cameras` and `max_cameras`, and `problem` when it is refused for where its settings are. `kinds`: what each kind of component is |
| `plugins.set` | `name`, `on`: turn a plugin on or off on the engine's computer, while idle (not one the profile uses) |
| `rig.reset` | `camera`: forget what's kept on the engine's computer for a camera's rig (its lens and place, the settings `rig.camera<N>.*`); without it, for what the cameras share (`rig.eye_distance`, `rig.lights`, `rig.lights_fixed_to`): the source's again, or the defaults |
| `rig.preview` | `camera`, `width` (320): what that camera would see of a typical subject's eyes with the rig as it is: `width`, `height`, `pixels` (base64, 8-bit gray), `by`; drawn by a plugin that simulates eyes |
| `traces.recent` | `seconds` (the last seconds of the set time, from the newest row back: what a plot draws) or `from` and `until` (set times: the rows in between, a short span at full resolution) or `since` (a frame set's number: the rows of the sets after it, to ask for what is new; default all; one beyond the newest is a run that started again: all), `max_points`, `columns`: the traces the Monitor plots, `{"time": [...], "frame_number": [...], "file_t": [...], "position": [...], "columns": {name: [...]}}`, null where nothing was measured; `time`, each row's set time in seconds from the source's first set (the real time of the measurement: a plot draws by it, 0 being the newest row's) and `frame_number`, its frame set's number (the key for `since`); `file_t` and `position`, while a file plays, each row's time and frame in it (null and -1 for live cameras). Kept: live, 60 s; a file, 40 s of it either side of the frame shown, whenever processed (rows in the order they arrived) |
| `events.recent` | `since` (engine `host_time`): the recent events (the last 500), as `event` notifications give them: a log entry has no `type` and its `source` is the log's category (`mark`, `state`, `model`…); what a component found has a `type` and its name as `source` |

`status` gives the state, rates and latency, the recording (`recording`, `recording_folder`,
`recording_started`, the recorder's counters), playback of files and recordings (`playback`,
`seekable`, `paused`, `position`, `frame_count`), the programs connected (`clients`) and the
engine's clock (`now`, seconds: `host_time`, for debugging: the status's and events' `host_time` are on it) and `clock`, the engine's clock
against the set time (null before the first set): `{"offset", "rate"}`, so that `host = time + offset + rate * time`. The data's time is the set
time (SPEC 9.5): the samples', events' and traces' `time`, which a program with a clock of its own converts by `clock`. It is a line fitted through
the least delayed of the recent sets' arrival against their time (arrival only ever lags, so the bursts leave it alone), and it follows a camera
clock that drifts against the engine's.

**Playback and reprocessing are local only** (SPEC 16.6): `playback.videos`, `playback.open`,
`playback.close`, `playback.play`, `.pause`, `.seek`, `.step` and `processing.run` aren't listed
by `remote.commands`, and a connection that sends one gets an error saying it runs only on the
engine's computer. Reprocess sessions there, in
the app or with `openiris2-process`.

Remote-only methods:

| Method | Parameters | Effect |
|---|---|---|
| `remote.hello` | `client` (a name), `role` (`"interface"` for a user interface) | Says who connects. An interface's setting changes count as the interface's, other programs' as remote changes; both are always logged. Replies with `protocol` (1: app and engine, [docs/interfaces.md](interfaces.md); the app checks it before it sends anything else and refuses an engine of another one, saying both numbers), `api` (1: the scripts' API, which a script can require), `openiris` (the build: version and commit, as the `version` command gives them), `host`, `system`, `now` (the engine's clock), `client` (this connection's number, as notifications name it) and `role` (`interface` or `program`) |
| `remote.subscribe` | `events`, `samples`, `settings`, `changes` (booleans), `status` (per second, 0 to 30), `decimate`, `outputs` (output IDs), `images` (see [Eye images](#eye-images)) | Notifications on this connection |
| `remote.udp` | `host`, `port`, `outputs` (output IDs), or `enabled: false` | UDP sample push |
| `remote.commands` | | The command list: for each, `name`, `help`, `allowed` (the states), `query` and `mark` (`stable`: the scripts' API; `changing`: any build may change it) |

`outputs` are output IDs. When several steps produce one (two glint finders), a sample has each
one's fields: the first step's with the plain names, the others' named after their step, as in
the samples file ([file-formats.md](file-formats.md#samples-_samplestsv)); choosing one step isn't
possible yet.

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
← {"jsonrpc": "2.0", "method": "event", "params": {"host_time": 12.3, "time": 4.561, "frame": 4567, "clock": {"offset": 7.738, "rate": -0.00005}, "source": "state", "type": "", "message": "tracking", "data": null}}
← {"jsonrpc": "2.0", "method": "event", "params": {"host_time": 12.31, "time": 4.5682, "frame": 4570, "clock": {"offset": 7.738, "rate": -0.00005}, "source": "events.saccades.velocity", "type": "saccade_start", "message": "saccade_start", "data": {"eye": "both", "speed_deg_s": 135.1}}}
← {"jsonrpc": "2.0", "method": "sample", "params": { …sample… }}
```

Events include commands, settings edits, and state changes (`source: "state"`), and the analysis
components' events with their `type` and fields (`data`). `time` is when an event happened, in the set time (the samples' `time`:
a saccade's start is dated back to its onset; a message or a mark made by a program, the newest sample's time), `frame` the frame set
it was at (the samples' `frame_number`), and `host_time` when the engine logged or decided it, on its own clock (debugging).
`clock` is the engine's clock against the set time (null before the first set, the same as `status`'s): a program that lines
events up with its own clock converts `time` by it: `host = time + clock.offset + clock.rate * time`. Every
start gets an end; an end cut short says why in `data.ended` (`lost`, `too_long`, `interrupted`).

With `settings: true`, every change of a setting's value, whoever made it:

```
← {"jsonrpc": "2.0", "method": "settings", "params": {"version": 72, "schema": 12, "origin": "interface", "client": 3,
     "values": {"pipeline.pupil.threshold.left": 59}, "editing": ["pipeline.pupil.threshold.left"]}}
```

`origin` is `interface`, `remote`, `profile` or `code`; `client` the connection that made it (0: none,
such as the app's own interface). Changes within a few milliseconds of each other, by the same
origin, come as one notification: a profile loading sends one or a few. When `schema` changes,
settings were declared: fetch them again with `settings.describe`.

With `changes: true`, what changed besides settings' values, by topic, so a client fetches again
only what it shows of it (within 20 ms, one notice):

```
← {"jsonrpc": "2.0", "method": "changed", "params": {"topics": ["steps", "profile"]}}
```

| Topic | Fetch again |
|---|---|
| `settings.schema` | `settings.describe` |
| `profile` | `profile.status`, `profile.list`, `monitor.panels` |
| `steps` | `pipeline.list`, `analysis.list`, `calibration.list`, `outputs.produced`, `recording.columns`, `source.describe`, `profile.status`, `monitor.panels`, `samples.layout`, `plugins.list` |
| `plugins.on` | a plugin was turned on or off: `plugins.list`, `components.describe`, `outputs.describe`, `profile.list`, `engine.describe`, `pipeline.list`, `analysis.list`, `calibration.list` |
| `source` | `source.describe`, `recording.columns`, `profile.status` |
| `recording` | `recording.outputs`, `recording.columns` |
| `calibration` | `calibration.status`, `calibration.list`, `models.list` |
| `engine` | `engine.describe` |

With `status: 4`, the `status` command's reply as a `status` notification four times a second
(at once when subscribing, and at once on every state change).

## A calibration whose targets your program draws

A stimulus program (Psychtoolbox, PsychoPy, a VR application) can show the targets of a calibration. OpenIris 2
leads: it picks the targets, their order and how long each stays; the program draws each one where it is told, starts the run
and learns when it is over. `calibration.start` with `"shown_by": "program"` says so: the app, the web client and a
headset's display then draw no target, only your program does ([D563](decisions/563-a-program-that-shows-the-targets-follows-the-run-openiris-leads.md)).

Subscribe to events (`remote.subscribe` with `events`) **before** starting the run, and follow the events of `source`
`calibration` whose `data.event` is:

| `data.event` | When | `data` |
|---|---|---|
| `target` | the engine shows a target | `target` (from 0, as `calibration.status` counts), `targets` (how many the run shows: the grid `repeats` times in the same order, the center again last once, and with `calibration.target_eyes` monocular each place twice), `pass` and `passes` (from 0: which pass of the grid this target is in, of how many; the center's extra look is in the last), `at` (`[h, v]`, the Fick angles of the line of sight to it from the point between the eyes, degrees, h right and v up), `seen_by` (`both`, `left` or `right`) |
| `end` | once, when the run ends | `ended` (`done`, `failed`, `stopped` or `disconnected`), `ok`, `component`, `procedure`, `message`, `models` (the IDs it fitted, none unless `done`), `estimate` (below) |

```
→ {"jsonrpc": "2.0", "id": 5, "method": "calibration.start", "params": {"component": "oi.gaze.eye_model", "procedure": "grid", "shown_by": "program"}}
← {"jsonrpc": "2.0", "method": "event", "params": {"host_time": 31.2, "time": 24.103, "frame": 2411, "source": "calibration", "type": "", "message": "target 1 at (0.0, 0.0) deg", "data": {"event": "target", "target": 0, "targets": 10, "at": [0.0, 0.0], "seen_by": "both"}}}
   … one for each target, a settling time and a collecting time apart …
← {"jsonrpc": "2.0", "method": "event", "params": {"host_time": 38.9, "time": 31.2, "frame": 3105, "source": "calibration", "type": "", "message": "done: oi.gaze.eye_model grid: …", "data": {"event": "end", "ended": "done", "ok": true, "component": "oi.gaze.eye_model", "procedure": "grid", "message": "…", "models": ["oi/eye/model"]}}}
```

- **Draw the target at `at` until the next comes.** On a flat screen square to straight ahead at distance d from the
  eyes (`rig.screen.distance`), it is at x = d·tan h, y = d·tan v / cos h from the screen's center, x right and y up, in
  the unit of d (mm). The Python client's `fick_to_screen` and MATLAB's `OpenIris.fickToScreen` do it. Scale it to your
  display by its pixels per mm; the width the engine was told is `rig.screen.width`, and a program with another screen sets
  it (and the distance) first, because the fit places the eyes' directions by them. A target `seen_by` one eye is drawn for that
  eye only (a stereo display, a haploscope); the other eye is still measured. With one display for both eyes, draw every target.
- **The engine times it.** A target's settling and collecting count from when the engine shows it (the event's `time`, in
  the set time); the program sends nothing back. A display adds at most a frame. To have the true moment of the flip in the log,
  add an event after it (`event.add`).
- **The run belongs to the connection that started it.** If that connection closes before every target is collected, the
  run stops, nothing is fitted and the models stay as they were (`ended` is `disconnected`); once every target is
  collected the fit goes on. Any client can stop it with `calibration.stop` (`ended` is `stopped`), the operator from the app
  for instance. A program that fails while drawing should stop it.
- **What is refused:** a `shown_by` other than the two; `program` on a file, or for a procedure that shows no targets
  (placed by hand, refined from eye movements).
- The background behind the target is the program's. `calibration.status` gives the luminance the engine means (`background`, 0
  black to 1 white); a background that varies during each target is only in the status.

[The clients](../clients/python/openiris2.py) follow a run for you (`oi.calibrate()` in Python, `oi.startCalibration()` and
`oi.nextCalibrationEvent()` in MATLAB), and `clients/matlab/psychtoolbox_calibration.m` is a Psychtoolbox example.
[Script the engine](manual/user/script-the-engine.md#a-calibration-your-program-draws) goes through it.

### The error estimate

Every run that fitted a gaze calibration on targets says how well the calibration does on frames it was not fitted on
([PLUGINS-SPEC 8.8.6](spec/PLUGINS-SPEC.md#886-the-grid-repeated-and-the-error-estimated-on-frames-it-was-not-fitted-on)): in the
`result` of `calibration.status`, in the `end` event, in `calibration.refit`'s answer and, kept with the model, in `quality.estimate` of
`models.list` and the calibration record. It is always an object, and it only grows. Its status is **changing**: it is not part of what
is promised.

| Key | |
|---|---|
| `estimated` | `true` when it was estimated; `false`, with `why` (`one target`, `placed by hand: no targets`, `a fit without a target said: …`), when it could not be |
| `method` | `leave_one_target_out` (one pass: each target left out in turn, every look at it together) or `leave_one_pass_out` (the grid shown `repeats` times: each pass left out in turn) |
| `passes`, `folds` | the passes the run showed, and the refits made |
| `error_deg`, `max_deg`, `targets` | per eye (`left`, `right`; `both` for a calibration fitted on both eyes at once): the RMS over the targets, each counting once, the largest, and how many were scored |
| `per_target` | `[{"h", "v", "extrapolated", "left_deg", "right_deg"}, …]`: where the target is (from between the eyes, degrees) and its error; `extrapolated`: it was outside the others' places, scored by extrapolation (leave one target out only), so it reads high |
| `per_pass` | with passes: `[{"pass", "left_deg", "right_deg"}, …]`: the error of each pass left out, so the pass in which something moved is seen |
| `label`, `summary`, `note` | in words: how it was made, the whole line, and (when some of the fits could not be made, and those targets are not scored) what happened |

A target's error is the angle between the direction the target has for that eye and the gaze of the fit without it, for the
median of the frames collected at the target. The estimate never holds or refuses a fit: the models are in effect when the run ends.
Set `calibration.gaze.eye_model.repeats` (or `calibration.gaze.regression.repeats`; 1 to 10) to show the grid again.

## Samples (UDP and notifications)

One flat JSON object per sample, keyed like the recording's samples file
([file-formats.md](file-formats.md#samples-_samplestsv)): timing, then each output's status and
fields, named from the output's ID. `null` for values not measured. `time` is the set's time (s from the source's first set: the
mean of the cameras' own times, [SPEC 9.5](spec/SPEC.md#95-clocks)) and `frame_number` the set's number.

```json
{"frame_number": 4567, "time": 4.567000,
 "latency": 0.000180,
 "left_pupil_center_status": "good", "left_pupil_center_quality": 0.969,
 "left_pupil_center_x": 160.2500, "left_pupil_center_y": 120.7500,
 "right_pupil_center_status": "good", …,
 "left_pupil_size_status": "good", "left_pupil_size_area": 2471.86, …,
 "left_eye_angles_status": "good", "left_eye_angles_h": 2.3100, "left_eye_angles_v": -0.8400, …}
```

**Which outputs:** `outputs` in `remote.subscribe` or `remote.udp`, a list of output IDs or
prefixes ending in `*` (`["oi/eye/angles", "oi/pupil/*"]`, `["*"]` for everything; `oi/glints/*` includes `oi/glints` itself). Without it,
the default: `oi/pupil/center`, `oi/pupil/size`, `oi/eye/angles`, `oi/head/angles`, those the
steps in use produce. Statuses are `good`, `no_pupil`, `blink`, `no_face`…, `not_tracked` (the eye's camera had no frame), `cut_short` (a step that reads
over time had less of its window than it declared: a recording's end, a seek). Pupil positions are in
full-sensor pixels (y down); angles are the plain conversion of the quaternion about the axes of SPEC 9.2
(`head_angles_h` is the head's yaw, positive to the subject's **right**). UDP datagrams are sent
straight from the live thread, one per sample. The outputs of a step that reads ahead (`smoothing/gaze`, PLUGINS-SPEC
23.3) join a sample after it's sent: in streams they're `null` (not measured) for now; the
recording has them.

## Eye images

A client can see what the tracker sees: each eye's image, a few times a second, with the sample of
the same frame, so it can draw the measures and the settings' previews over it (UI-SPEC 8.2), as
the user interface does. Images are for looking at, not for measuring: at most 15 per second.

```
→ {"jsonrpc": "2.0", "id": 3, "method": "remote.subscribe", "params": {"images": {"rate": 10, "eyes": ["right"]}}}
← {"jsonrpc": "2.0", "id": 3, "result": {…, "images": {"rate": 10.0, "eyes": ["right"], "step": 1, "format": "delta-zstd"}}}
← {"jsonrpc": "2.0", "method": "images", "params": {"frame_number": 4567,
     "eyes": [{"eye": "right", "camera": 1, "frame_number": 4567, "hw_timestamp": 4.567,
               "x": 0, "y": 0, "width": 320, "height": 240, "step": 1, "columns": 320, "rows": 240,
               "resampled": false, "corners": null, "format": "delta-zstd", "bytes": 36812, "data": "KLUv/WAA…"}],
     "sample": {"frame_number": 4567, "right_pupil_center_status": "good", "right_pupil_center_x": 118.32, …}}}
```

`images` is `true` (on, with the options as they were: at first 5 Hz, both eyes, every pixel,
`delta-zstd`), `false` (off), or an object that turns it on and sets any of:

| Option | Values | Default |
|---|---|---|
| `rate` | images per second, more than 0, at most 15 | 5 |
| `eyes` | `["left", "right"]`, one, or `[]` for whole frames only | both |
| `step` | every step-th pixel in x and y, 1 to 16: 2 sends a quarter of the pixels | 1 |
| `format` | `"delta-zstd"` or `"raw"` | `"delta-zstd"` |
| `cameras` | whole frames too: `[0, 1]`, or `[{"camera": 0, "step": 4}]` for a smaller one | none |
| `sample` | `"columns"`: this connection's `outputs`, as `sample` notifications give them; `"full"`: every field, for a client that draws overlays (below) | `"columns"` |

**One notification per frame,** with the eyes asked for (an eye whose camera had no frame is left
out), the whole frames asked for in `frames` (each with its `camera`, its region on the sensor and
its pixels, as the eyes have them), and `sample`, that frame's sample.

**The sample in full** (`sample: "full"`), for a client that draws what the app draws (the
pupil's contour, glints, eyelids, the face): `{"layout": "…", "info": {…}, "format":
"float64-zstd", "fields": "…"}`. `info` has the frame number, times, settings version and each
view's camera and region; `fields` is every number of the sample, in the order `samples.layout`
gives (each output's `numbers`), as little-endian float64, zstd-compressed and base64. `layout`
names the layout: when it isn't the one fetched last, fetch `samples.layout` again. The C++
library reads it back into a sample (`sample_codec.hpp`).

**Where the pixels are.** Each eye's image is the region the tracker looked at for that eye: `x`,
`y`, `width`, `height` in camera pixels (full sensor, as the samples' coordinates), within what the
camera sent. Its pixel (i, j) is camera pixel (`x` + i·`step`, `y` + j·`step`), and a coordinate
names a pixel's center: a pupil at `right_pupil_center_x` = 118.32 is 118.32 − `x` pixels from the
center of the first column. With matplotlib, `imshow(pixels, extent=(x − 0.5, x − 0.5 + columns·step,
y − 0.5 + rows·step, y − 0.5))` puts the image in camera coordinates, and the samples are drawn with
their own numbers. A **resampled** view (a webcam's eye, which follows the head: the app shows it
level and at a fixed size) has `corners`, its four corners in camera pixels (`x0, y0` top left,
`x1, y1` top right, then bottom right, bottom left); the image is their bounding box, unrotated.

**Formats.** `columns` × `rows` 8-bit gray pixels, row by row, base64 in `data` (`bytes` long
before base64):

- `raw`: the pixels.
- `delta-zstd`: each row as differences from the pixel on its left (mod 256; the first pixel as
  is), compressed with [zstd](https://facebook.github.io/zstd/). To decode: zstd, then a running
  sum along each row mod 256 (numpy: `cumsum(rows, axis=1, dtype=uint8)`). Neighbors are alike,
  so this is about 2:1 on eye images, against 1.4:1 for zstd of the pixels; it takes about 0.3 ms
  per eye.

**How big.** With the sample videos (320 × 240 per eye):

| Images | Per eye | Message, both eyes | At 10 Hz |
|---|---|---|---|
| `delta-zstd` | 37 kB | 100 kB | 1 MB/s |
| `delta-zstd`, `step` 2 | 11 kB | 32 kB | 0.3 MB/s |
| `raw` | 77 kB | 206 kB | 2 MB/s |

Base64 adds a third. To keep it light: a low `rate` (2–5 Hz is enough to set a threshold), one
eye, `step` 2, and few `outputs` for the sample.

**What it costs the tracker.** Nothing until someone subscribes. Then the images are taken on the
remote thread, not the tracker's: a timer per client marks it due, the newest frames are held
(shared, not copied) until the live path publishes their sample, and the eyes are cut, compressed
and sent from there. While a client hasn't read the last image, the next ones are skipped rather
than queued, so a slow connection gets fewer images, never a backlog. In tests at 1000 Hz, the
tracker's latency was the same with images at 15 Hz (median 0.26 ms, 99th percentile 0.33 ms);
decoding them in a client on the tracking computer takes that computer's time, so there keep the
rate low or look at them from another computer.

**From Python** ([openiris2.py](../clients/python/openiris2.py)):

```python
from openiris2 import OpenIris, Previews, draw_preview

with OpenIris() as oi, oi.images(rate=5, eyes=["right"]) as stream:
    frame = stream.next()
    right = frame["right"]                      # an EyeImage: .pixels, .array(), .x, .y, .extent()…
    previews = Previews(oi)                     # the settings' previews, from components.describe
    shape = previews.shape("pipeline.pupil.threshold", right, frame.sample)  # with settings.get
    # ax.imshow(right.array(), cmap="gray", extent=right.extent()); draw_preview(ax, right, shape)
```

`Previews.shape` follows the app's rules: a value with no setting is the setting itself; a per-eye
setting is read for the image's eye (`pipeline.pupil.threshold.right`); a tint that names a
smoothing (`blur`) is drawn on the image smoothed by that radius, as the step smooths it; a range's
end that is the setting itself is bold; circles are centered on the point output the preview names (its columns
in the sample, `right_pupil_center_x`), else on the image's center.
[show_preview.py](../clients/python/show_preview.py) draws them:

```bash
python clients/python/show_preview.py                          # right eye: threshold and size range
python clients/python/show_preview.py --eye left pipeline.pupil.blur --save left.png
```

The Python client asks for `delta-zstd` when it can read zstd (Python 3.14, or
`pip install zstandard`) and for `raw` otherwise.

## Shared memory

A named object `openiris2_samples` (`/openiris2_samples` on POSIX), version 2, self-describing: a
64-byte header, a table of field names (64 bytes each, named like the samples file's columns), and
a ring of records, one float64 per field, room for 512 in each (`max_fields` in the header, `OI2_MAX_FIELDS`: the glints of a rig's lights, up to 32 in each
eye, are three columns each). The fields are the default outputs above (the writer can
be given others). A status is a number: 0 not measured, 1 good, 2 no pupil, 3 blink, 4 out of ROI,
5 failed, 6 no face, 7 cut short, 100 not tracked; NaN when not measured. The layout is in
[openiris2_shm.h](../clients/c/openiris2_shm.h) and [shm.hpp](../src/remote/include/openiris/shm.hpp).

The writer fills record `i % capacity`, then stores `write_count = i + 1`. A reader copies a record
and checks `write_count` again: if the writer started on that slot meanwhile, it retries. The
fields depend on the steps in use: when tracking starts with other ones, `generation` changes,
and readers look their fields up again (the C header, Python and the LSL bridge do).

On POSIX a tracker that crashed leaves the object behind; the next tracker replaces it with a new
one. A reader still attached to the old object keeps reading it, but nothing new arrives: it
attaches again, as after any restart. While another tracker is running with the same name, the
second one runs without shared memory and says so (`openiris2-serve` when it starts, the app in
its list of remote channels).

Two engines on one computer (a test engine beside the app, one engine for each rig) each need a name
of their own: `openiris2-serve --port 9011 --shm rig2_samples`, and a program reading that engine
passes the same name (`SharedMemorySamples("rig2_samples")` in Python, `oi2_shm_open(&shm, "rig2_samples")`
in C, `openiris2-lsl --shm rig2_samples`). The app's name is `openiris2_samples`, as set by the engine's
default; it has no flag, so the app takes the default and the engines beside it take the others.

## Lab Streaming Layer

`openiris2-lsl` publishes a running OpenIris 2's data as two LSL streams:

| Stream | Type | Channels |
|---|---|---|
| `OpenIris2` | `Gaze` | one per shared-memory field, labeled like the samples file's columns (`frame_number`, `left_pupil_center_x`…; NaN when not measured); made again when the fields change |
| `OpenIris2-Events` | `Markers` | 1 string: events (`source: message`) |

Timestamps are on LSL's clock: each sample's `time` (set time) and each event's `time`, converted to the engine's clock by the fit of
it against the set time (`clock`, asked of `status` once a second and given with each event), so LSL can align them with other
streams. Before the first set is known, a sample or an event is stamped when it was read. It's a separate program that reads the shared-memory channel and subscribes to events
over JSON-RPC: liblsl carries its own copy of the networking library OpenIris 2 uses, and the two
can't share one program. LSL is for logging and synchronization; for gaze-contingent control, use
shared memory or UDP.

```bash
build/bin/openiris2-lsl              # Ctrl-C to stop
build/bin/openiris2-lsl --rate 1000  # declare the nominal rate
```
