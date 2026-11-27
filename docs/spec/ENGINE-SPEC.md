# OpenIris 2: the engine and its interfaces

**Status:** 2026-11-09. The design is decided ([12](#12-decisions)): the first decision, the
answers to the first open questions, and the proposals of the first draft, confirmed. Items marked
**[open]** still need a decision ([13](#13-open-questions)). Built: steps 1 to 8 of [9](#9-steps),
which gives the order (the latency test's command left for later); steps 9 to 11 (downloads,
presenters, WebSocket) aren't. Reviewed against the code on 2026-11-15: where the code differs, the
section says so (*as built*, *not built*).

This document says how the tracker runs as a library, independent of any user interface, and how
the interface controls it: in the same process (local) or over the remote API (remote), through one
interface. It extends [SPEC 7](SPEC.md#7-architecture) (architecture),
[14](SPEC.md#14-commands-and-remote-control) (commands and remote control) and
[18](SPEC.md#18-user-interface) (user interface), and the [interface specification](UI-SPEC.md).
The remote API as built is in [docs/remote.md](../remote.md).

## Contents

1. [Goals](#1-goals)
2. [Terms](#2-terms)
3. [Where things stand](#3-where-things-stand)
4. [The shape](#4-the-shape)
5. [The interface protocol](#5-the-interface-protocol)
6. [The client](#6-the-client)
7. [Who owns what](#7-who-owns-what)
8. [Versions and compatibility](#8-versions-and-compatibility)
9. [Steps](#9-steps)
10. [Testing](#10-testing)
11. [Changes to the other specifications](#11-changes-to-the-other-specifications)
12. [Decisions](#12-decisions)
13. [Open questions](#13-open-questions)

---

## 1. Goals

- **The tracker runs without an interface.** In another program, as `openiris2-serve`, on an
  embedded board ([SPEC 22.2](SPEC.md#222-embedded-linux-boards)). Nothing in it assumes a window.
- **The interface never reaches into the tracker.** Everything it shows comes from a command or a
  notification; everything it does is a command. [UI-SPEC 1](UI-SPEC.md#1-goals) says *nothing only
  the interface can do*; this adds **nothing only the interface can see**. A MATLAB tool, a second
  copy of the app, or a web page later can show and do what the app does.
- **One code path in the app.** The app doesn't know whether the engine is in its process. There
  is no "remote mode" of each screen.
- **Local costs nothing.** In the same process, frames, samples and settings are shared, not
  copied, and the live path does no more work than today.
- **Remote is good enough to run a session from another computer** on a local network: eyes a few
  times a second up to 15, traces at full rate, settings live. It isn't the data channel: stimulus
  programs keep shared memory and UDP ([SPEC 14.2](SPEC.md#142-protocols)).
- **The engine outlives its interface.** A remote interface that crashes or disconnects doesn't
  stop a recording.
- **Several interfaces at once.** Often one on the tracking computer and one on another: both
  control the engine and each sees what the other does ([7.6](#76-several-interfaces)).
- **A remote program can run a whole experiment:** the stimulus, the tracking, and fetching the
  data at the end ([7.4](#74-downloading-recordings)).

## 2. Terms

| Term | Meaning |
|---|---|
| **core** | The library `openiris::core`, as today: the tracker, plugins, recording. |
| **engine** | A running tracker with its channels: one `oi::Tracker`, the JSON-RPC server, shared memory, the OpenIris protocol, its log and its clock. `openiris2-serve` is an engine and nothing else; the app can start one in its own process. |
| **interface** | Whatever shows an engine to a person and lets them control it. The app is one. |
| **client** | The C++ object an interface talks to: **local** (the engine is in this process) or **remote** (JSON-RPC to an engine elsewhere, or on this computer in another process). |
| **interface protocol** | The commands and notifications an interface needs. Part of the remote API: every command is in the registry, so scripts get them too. |

## 3. Where things stand

Checked against the code at commit 2691177 (the eye-image feed), before step 3: the starting point
the steps of [9](#9-steps) set out from, kept as it was.

**Since step 8 (as built, 2026-11-15)** the app reads the tracker only for the simulated latency
test (`run_latency_simulation`, left for later, [5.10](#510-history-and-the-rest)); everything
else goes through its client. It still calls the core without the tracker in four places: to draw
the steps' marks (`OutputCatalog`, `read_point_of_view`, `read_output_of_view`, on the sample the
client gives), `record_list_has`, and `describe_components` and `component_kinds` for `--describe`, which
runs without an engine. The engine object, not the app, creates the channels and declares the
remote settings, for the app and `openiris2-serve` alike ([7.1](#71-the-engine-object)).

**Already true.** `openiris::core` is a static library with no interface dependencies (OpenCV and
FFmpeg are private to it), and `-DOPENIRIS_BUILD_APP=OFF` builds without the app.
`openiris2-serve` runs the tracker headless. The app runs most actions through
`commands().invoke` (start, stop, record, sources, pipeline, calibration, profiles, playback), and
[SPEC 18](SPEC.md#18-user-interface) already requires it. Remote clients get events, samples and
eye images (`remote.subscribe`).

**What the app reads directly.** `src/app/main.cpp` makes 118 calls on its `oi::Tracker`:

| Need | Calls | Remote today |
|---|---|---|
| Settings schema and values | `settings()` 40: `descriptors`, `snapshot`, `index_of` | `settings.get` (values only); `components.describe` lists components' settings without type or label, and no core settings (`recording.*`, `cameras.*`, `eyes.*`, `remote.*`, `ui.*`) |
| Edits | `set(…, ChangeOrigin::Ui)`, `begin_edit`, `end_edit`, `profile_value` (reset) | `settings.set` always counts as a remote change; no edit start and end, no reset target, no notification of changes |
| Plugins in use | `pipeline_config` 10, `analysis_config` 6, `calibration_config` 6, `calibration_list` 2 | `pipeline.list`, `analysis.list`, `calibration.list` |
| Calibration | `calibration_status` 4 | `calibration.status` |
| Profile state | `current_profile` 6, `profiles` 3, `unsaved_changes` 2, `load_profile` 2, `adjust_parameters` 4, `monitor_panels` 3, `set_monitor_panels` 3 | `profile.list`, `profile.load`; nothing for the current profile, unsaved changes, the Adjust list or the panels |
| Status | `stats` (each frame), `stats_json` | `status`, without `seekable`, `paused`, `position`, `frame_count`, `frameset_rate` and most recorder counters, so the playback bar can't work remotely |
| Source and cameras | `source()->cameras()` 3 (sensor size, rate, role), `eye_mapping` 2, `source_contract` | `source.describe`: names and what each camera sees |
| Recording | `record_outputs` 2, `produced_outputs`, `record_columns` | `recording.outputs` |
| Images | `latest_frames`, `latest_sample` 3 | eye images with their sample, at most 15 Hz; no whole frames |
| Overlays | `SampleBlock::read<…>`: pupil contour, glints, iris ellipse, eyelid and face outlines, view corners | samples carry columns, not shapes |
| History | `trace_since` 2 (10 s), `recent_events` 2 | live samples and events only, no backfill |
| Actions | `commands().invoke`, `available`, `stop` | the same commands |

**What the app knows from its own build.** 24 more calls go to the core without the Tracker, and
would answer for the wrong computer or build when the engine is elsewhere: the plugin registries
(`StageRegistry`, `FrameSetStageRegistry`, `CalibrationRegistry`, `AnalysisRegistry`: 9 calls),
`describe_components` and `component_kinds`, `OutputCatalog` and the output definitions compiled into the
app, `camera_views`, `video_files_supported`, `face_tracking_supported`, `find_sample_videos`,
`read_point`, `record_list_has`, and the latency test, `run_latency_simulation(Tracker&)`.

**Who owns what.** The app's constructor declares `ui.eye_order` and the remote settings, and
creates the `RemoteServer`, `ShmWriter` and `LegacyServer` (main.cpp:349-385). `openiris2-serve`
creates its own and doesn't declare the remote settings. Times are `oi::now()`, seconds since the
process started.

**A detail found on the way.** The app's images and the sample it draws over them are read
separately: the sync thread sets the newest frames before processing, the live thread the newest
sample after, so overlays are usually drawn one frame late. The eye-image feed already pairs a
frame with its own sample.

## 4. The shape

```
┌──────────────── engine: the app's process, or openiris2-serve ────────────────┐
│  Tracker ── command registry ── change notices ── sample and frame listeners  │
│  channels: JSON-RPC · shared memory · UDP · OpenIris protocol · log           │
└──────┬───────────────────────────────────────────────────┬────────────────────┘
       │ local client: calls, shared references             │ remote client: JSON-RPC over TCP
       ▼                                                    ▼
  the app, same process                       the app on another computer, or on this
  (default, as today)                         one in its own process
```

Three ways to run:

- **The app with its own engine** (default): as today, one process. The app starts an engine and
  talks to it through a local client. Scripts, and other interfaces, connect to that engine's
  channels.
- **The app connected to an engine elsewhere** (`openiris2 --connect host:port`): the engine is an
  `openiris2-serve`, or another copy of the app, on the tracking computer.
- **The app connected to an engine on this computer, in another process:** the same, to
  `127.0.0.1`. A crash of the interface then leaves the engine, and the recording, running. Possible,
  not the default: on one computer the engine runs in the app's process.

## 5. The interface protocol

### 5.1 Rules

- **Every fact is a command or a notification.** The interface protocol is commands in the
  registry ([SPEC 14.1](SPEC.md#141-one-command-registry)) and notifications from the JSON-RPC
  server. New commands are remote commands the moment they exist, listed by `remote.commands`.
- **State is mirrored, not polled.** The interface draws 60 times a second and must never wait on
  the network. The client fetches each piece of state once and keeps it; when the engine says it
  changed (a `changed` notification naming a topic, [5.2](#52-change-notices)), the client fetches
  it again. The interface reads the client's copy.
- **What changes fast is pushed:** setting values (each change), status (a few times a second, and
  at once on a state change), samples, images, events.
- **Commands don't block the interface,** local or remote: it sends one and carries on; the reply
  comes later ([6.1](#61-what-the-app-sees)). Today the app runs slow commands (loading a profile,
  opening a camera) on a thread of its own; the client does it for every command.
- **Nothing in the protocol is in-process only:** no pointers, no callbacks, no types only C++ can
  read. Paths, screens and cameras are the engine's computer's ([7.3](#73-files-and-paths)).

### 5.2 Change notices

`remote.subscribe {"changes": true}` sends `changed` notifications:

```
← {"jsonrpc": "2.0", "method": "changed", "params": {"topics": ["profile", "steps"]}}
```

| Topic | Changes when | The client fetches again |
|---|---|---|
| `settings.schema` | Settings are declared (a plugin or the source changes, an interface declares one) | `settings.describe` |
| `profile` | A profile is loaded, saved, renamed or deleted; the steps in use, the subject parameters or the Monitor panels change; any setting changes (the unsaved changes may have) | `profile.status`, `profile.list`, `monitor.panels` |
| `steps` | The source, the pipeline, the analysis or calibration steps in use change | `pipeline.list`, `analysis.list`, `calibration.list`, `outputs.produced`, `recording.columns`, `source.describe`, `profile.status`, `monitor.panels`, `samples.layout`, `plugins.list` |
| `plugins.on` | A plugin is turned on or off ([PLUGINS-SPEC 21](PLUGINS-SPEC.md#21-turning-plugins-on-and-off)) | `plugins.list`, `components.describe`, `profile.list`, `engine.describe`, `pipeline.list`, `analysis.list`, `calibration.list` |
| `source` | The source changes, or a setting under `source.`, `cameras.`, `eyes.` or `rig.` | `source.describe`, `recording.columns`, `profile.status` |
| `recording` | What recordings keep changes, or a setting under `recording.` | `recording.outputs`, `recording.columns` |
| `calibration` | A procedure starts, starts collecting, moves to the next target, ends; a model is fitted or reset; the steps in use change; a setting under `calibration.` (the targets) | `calibration.status`, `calibration.list`, `models.list` |
| `engine` | The engine's channels open or close; `recording.folder` or `profiles.folder` changes | `engine.describe` |
| `latency` | The latency test starts or ends. *Not built:* comes with `latency.simulate` ([5.10](#510-history-and-the-rest)) | `latency.status` |

Notices are merged: a server sends one `changed` for what changed within 20 ms, naming each topic
once. `status` and `calibration.status` change all the time (rates, a procedure's progress): a
client fetches them again whenever it shows them; `components.describe` changes only when a plugin is
turned on or off (`plugins.on`). **Built** (step 5): `Tracker::on_change` is what clients and the
server listen to; the map from topics to queries is `queries_for_topic` in the client library.
**As built,** `outputs.describe` isn't constant, as this section first said: a plugin turned on
loads its module and its definitions, and a recording or calibration record brings the definitions
it carries. The client doesn't fetch it again on `plugins.on` (a remote interface gets what it
needs to draw from `samples.layout`'s definitions, [5.9](#59-overlays-samples-in-full)).

### 5.3 Hello and what the engine is

- **`remote.hello`** (remote only, handled by the server): the client says what it is,
  `{"client": "openiris2", "version": "…", "role": "interface"}`. The reply has the protocol
  version ([8](#8-versions-and-compatibility)), the engine's version and build, the hash of its
  output definitions, the computer's name and system, and the engine's clock (`now`). A connection
  whose role is `interface` makes its setting changes count as changes from the interface
  (`ChangeOrigin::Ui`), as the app's are today; other connections' stay remote changes.
  **As built:** the reply has `protocol`, `openiris` (the build), `host`, `system`, `now`, the
  connection's `client` number and its `role`; not the hash of the output definitions (each
  output's hash comes in `samples.layout`), and the app sends no `version` and doesn't check the
  protocol's ([8](#8-versions-and-compatibility)).
- **`engine.describe`:** what this engine can do, for the interface to offer only that:

  ```json
  {"capabilities": {"video_files": true, "plugin_sources": ["spinnaker"],
                    "plugin_source_info": [{"name": "spinnaker", "title": "Teledyne cameras", "summary": "…",
                                            "description": "…", "lists": true}],
                    "sample_videos": ["…/left.mp4", "…/right.mp4"]},
   "plugins": [{"name": "webcam", "title": "Webcam", "version": "0.1.0", "status": "loaded",
                "on": true, "shipped": true, "provides": ["face.mediapipe", "eyes.mediapipe", "iris.mediapipe"], …}],
   "camera_views": ["left eye", "right eye", "both eyes", "face", "scene", "retina", "nothing"],
   "endpoints": [{"name": "JSON-RPC (TCP)", "address": "127.0.0.1:9010", "ok": true}, …],
   "folders": {"recordings": "…", "profiles": "…", "log": "…"}}
  ```

  It replaces `video_files_supported`, `face_tracking_supported`, `find_sample_videos`,
  `camera_views` and the app's own list of endpoints.

### 5.4 Status

- **`status`** gets what the app reads from `stats()` and lacked: `seekable`, `paused`,
  `position`, `frame_count`; the recorder's `queued`, `events`, `data_dropped`, `raw_bytes`,
  `stored_bytes`, `queue_depth` and `queue_capacity`; when the recording started
  (`recording_started`, engine time, null when not recording); connected remote clients
  (`clients`, added by the engine, which owns the server); and the engine's clock (`now`).
  **Built** (step 2). The frame-set rate stays out: the tracker doesn't compute it yet (the app's
  Details show 0 Hz).
- **Pushed:** `remote.subscribe {"status": 4}` sends `status` notifications at that rate (Hz, at
  most 30; 0 stops them): one at once, then at that rate, and one at once on every state change.
  The interface asks for 4 Hz; its rate and latency figures don't need more. **Built** (step 5).

### 5.5 Settings

**The schema.** `settings.describe` lists every declared setting, the core's and the plugins',
one entry per stored path (a per-eye setting gives two, with their `base` and `eye`), as the app has
them from `descriptors()`:

```json
{"version": 71, "schema": 12, "editing": [],
 "settings": [{"path": "pipeline.pupil.threshold.left", "base": "pipeline.pupil.threshold", "eye": "left",
               "label": "threshold", "type": "double", "default": 60, "range": [0, 255], "units": "",
               "help": "…", "live": "recording", "preview": {"tint": "below"},
               "value": 58, "profile": 60}, …]}
```

`live` is the busiest state the setting can change in: `"idle"` (only while not tracking),
`"tracking"` (not while recording: the rig's) or `"recording"` (any time); a change in a state it
can't be made in is refused, with why. `value` is the current value, `profile` what reset goes back to: the profile's value, or for the
rig's numbers (which profiles don't keep) the source's; null when neither gives one: reset then
goes to `default`. A typed number says `"typed": true`; values that mean something
special, `"named": [{"value": 0, "words": "All cores"}]`; a text that is a list of points, its
fields, `"points": ["forward", "left", "up"]`; a part of a group, its `part` and its
`group` ([UI-SPEC 13.3](UI-SPEC.md#133-setting-controls)): `{"path": "eyes.left", "kind":
"rectangle", "label": "Left eye region", "parts": [{"part": "x", "path": "eyes.left.x"}, …],
"eye_camera": "left", "named": [{"value": 0, "words": "Automatic"}]}` (a rectangle or a size on a
camera says `camera`; on the camera that sees an eye, `eye_camera`; a per-eye group, its `base`). A text that is a path on the engine's computer says so:
`"path_kind": "folder"` or `"file"`, and for a file `"file_types": ["onnx"]` (its extensions), so an
interface on that computer can offer its dialog to choose one (`Settings::declare_folder`,
`declare_file`). `schema` changes when settings are declared; `version` is the
settings version every sample carries ([SPEC 13.4](SPEC.md#134-applying-and-logging-changes)).

**Values as they change.** `remote.subscribe {"settings": true}` sends a `settings` notification
after each change:

```
← {"jsonrpc": "2.0", "method": "settings", "params": {"version": 72, "schema": 12, "origin": "interface", "client": 3,
     "values": {"pipeline.pupil.threshold.left": 59}, "editing": ["pipeline.pupil.threshold.left"]}}
```

Changes by the same origin within 5 ms of each other go out as one notification, so a profile
loading sends one or a few. `schema` says when settings were declared, as the `changed` notice
`settings.schema` does. Starting or ending an edit alone sends nothing: the list comes with the next
value. The SPEC already promises settings-change notifications ([14.2](SPEC.md#142-protocols));
this is their form. **Built** (step 4), with the commands below; `Settings::on_change` is what
the server listens to, and the caller of a command (`CommandRegistry::caller()`) is who made a
change.

**Edits** ([SPEC 13.4](SPEC.md#134-applying-and-logging-changes)):

| Command | Does |
|---|---|
| `settings.set {path, value}` | As now; the change's origin is the connection's role ([5.3](#53-hello-and-what-the-engine-is)) |
| `settings.set {values: {path: value, …}}` | Several as one change (a group's parts): one version, one line in the log; each value checked, then each group touched as a whole (a range's smallest at most its largest, and the group's own check); all applied or none. Built 2026-11-14 |
| `settings.begin_edit {path}`, `settings.end_edit {path}` | An interactive edit (a dragged slider): values apply live, only the start and the final value are logged. A group's path edits all its parts |
| `settings.reset {path}` | Back to the profile's value, or the default if the profile doesn't set it. The engine decides, so every interface resets the same way; the app's `reset_value` goes. A group's path resets its parts as one change |
| `settings.declare {setting}` | Declares a setting under `ui.` only, described as in `settings.describe`. For the interface's own choices, which profiles keep for now (`ui.eye_order`; [13](#13-open-questions)) |

An edit that a client started and didn't end is ended by the engine when that client
disconnects, with the last value. While a control is being dragged, the interface shows its own
value and ignores the echoes of its own changes; when the drag ends it shows the engine's value
again. A rejected value is an error reply, shown as a notice, as now.

### 5.6 Profile state

- **`profile.status`:** `{"current": "…", "built_in": false, "unsaved": ["pipeline",
  "pipeline.pupil.threshold.left"], "adjust": [paths], "monitor_panels": ["horizontal",
  "vertical"], "values": {…}}`. It replaces `current_profile`, `unsaved_changes`, `adjust_parameters` and
  `monitor_panels`. `adjust` lists the subject parameters the steps declare (profiles no longer add
  or hide any, UI-SPEC 8.3); `values` is what reset goes back to: the profile's values, and the
  source's rig numbers.
- **`monitor.panels {panels, axes}`** sets the panels for the session (saved with the profile), as
  `set_monitor_panels`, and their y axes (`{panel: {"span": fixed range, "center": fixed
  middle}}`, either or both; a panel not listed fits its data; checked, `monitor_axes_problem`);
  without them it returns them. A panel removed takes its axis with it.
- `profile.list`, `profile.load`, `profile.save`, `profile.rename`, `profile.delete` exist.

### 5.7 Plugins, outputs, source and cameras

The interface lists what the **engine's** build has, never its own:

- **Components and plugins:** `components.describe` replaces `describe_components`,
  `component_kinds` and the four registries; `pipeline.list` (exists) gives every stage with its
  scope, and the steps in use with their connections
  ([PLUGINS-SPEC 18.8](PLUGINS-SPEC.md#188-files-names-and-commands)). Each component says which
  plugin gives it (`plugin`: `core` or a plugin's name, [PLUGINS-SPEC 18.1](PLUGINS-SPEC.md#181-the-words)),
  its short line (`summary`) and, when it draws on the eye, its `overlay` (marks from its outputs,
  [PLUGINS-SPEC 10](PLUGINS-SPEC.md#10-what-every-component-can-declare)); `plugins.list` lists
  the plugins found, on or off, loaded or not and why
  ([PLUGINS-SPEC 17](PLUGINS-SPEC.md#17-loading-plugins)).
- **Outputs:** `outputs.describe {ids}` returns the output definitions the engine has (the
  definition files, with their hashes, and each one's `source`: the core or a module), in place of
  the copy compiled into the app (*as built,* it takes no `ids` and returns them all);
  `outputs.produced` the outputs the steps in use produce; `recording.columns` the columns the
  next recording's samples file will have.
- **Source and cameras:** `source.describe` grows to what the Cameras view needs. Each camera:
  name, role, sensor width and height, frame rate, whether it gives color, what it sees, its
  hardware ROI; the source's
  capabilities (`seekable`, `movable_roi`, `exposure_control`, `hardware_timestamps`); and where each
  eye is (`eyes`: camera, region, corners). It replaces `source()->cameras()` and `eye_mapping()`.
  *As built,* a camera's hardware ROI isn't in it: each camera has its name, what it sees, its
  role, sensor size, frame rate and whether it gives color; the views have each eye's region and
  corners. A camera also has its **`report`** when its source gives one
  ([PLUGINS-SPEC 8.15](PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft),
  `FrameSource::report`, not blocking): `device`, `serial` (where there is one), `sensor` (width, height),
  `roi` (the window it sends now), `exposure_ms` and `gain_db` as it applied them (`null` where it can't
  say), and a `note` where they differ from what was asked ("exposure limited by the frame rate"). The
  settings stay what was requested; each frame carries the same two values (`FrameInfo`). `source.describe` also
  gives the profile's **`camera_type`** (`type`, `title`, and how many cameras the type can have, `min_cameras` and
  `max_cameras`): what the Rig tab names, and the limits of its *Add camera* and *Remove camera*; the count itself is the setting
  `rig.cameras` ([PLUGINS-SPEC 8.15](PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft)).

### 5.8 Images and samples for display

What the interface draws its images from. Locally there's nothing to send: the client hands out the
newest frames and **the sample of those frames**, shared ([6.2](#62-local-no-copies)). Remotely,
the eye-image subscription ([remote.md](../remote.md#eye-images)) grows:

```
→ {"method": "remote.subscribe", "params": {"images": {"rate": 15, "eyes": ["left", "right"],
     "cameras": [{"camera": 0, "step": 4}, {"camera": 1, "step": 4}], "sample": "full"}}}
```

- **`cameras`:** whole frames of these cameras, for the Cameras view (`step` 1) and the Monitor
  thumbnails (`step` 4), in the same notification as the eyes, with the same formats.
- **`sample: "full"`:** the frame's sample in full ([5.9](#59-overlays-samples-in-full)) instead of
  chosen columns, so the interface can draw every overlay.
- The interface changes the subscription as its view changes: the Eyes view asks for eyes, the
  Cameras view for whole frames, Monitor for thumbnails, nothing while idle.
- At most 15 images a second, base64 in the JSON messages, as now: enough to see and adjust.

**Engine change (built, step 2):** the live path keeps the frames of each published sample with
it (a reference copy under the lock it already takes), and `Tracker::latest_display()` gives them
together, so a local interface also draws each overlay on its own frame, as the eye-image feed
does. Before, at 1000 Hz, about a third of the app's reads drew a sample over the next frame.

### 5.9 Overlays: samples in full

The interface draws overlays itself, from the geometry in the sample: pupil contour, glints, iris
ellipse, eyelid outline, face outline and squares, the views' corners
([PLUGINS-SPEC 14](PLUGINS-SPEC.md#14-decisions): each geometry type has a built-in drawing). The
app reads them with `SampleBlock::read<…>()`. Since 2026-11-14 which outputs to draw, and how, is
what each step declares (its overlay, [PLUGINS-SPEC 10](PLUGINS-SPEC.md#10-what-every-component-can-declare),
in `components.describe`), not a list the app keeps. For that code to work unchanged on a remote sample,
the remote client rebuilds the same sample:

- **`samples.layout`** returns how samples are laid out: the outputs in the order the layout holds
  them (ID, definition hash, instances, producer, how many numbers they have), the producers, each
  view's eye, and a generation that changes when the layout does. The client builds the same
  `SampleLayout` from its own generated output types: the same definitions give the same layout.
- **A full sample** is `{"info": {…}, "fields": "…"}`: `info` the sample's frame number, times,
  settings version and views (tracked, camera, region, corners, display size); `fields` the layout's
  field table (status, held, quality, then every field, arrays included, PLUGINS-SPEC 3.10) as
  float64 in table order, zstd-compressed and base64, as shared memory does for its fields. The
  client writes the numbers back into a block of its own.
- An output whose definition the interface's build doesn't have, or has with another hash, is left
  out of the client's layout: not drawn, and named in the Help as unknown to this interface.
  *As built,* one the interface's build doesn't have is registered from `samples.layout`'s
  `definitions` and drawn; only an ID this build defines with another hash is left out.
- A sample block is about 2 kB; a full sample at 15 Hz is a few tens of kB/s.
- **Built** (step 7): `sample_codec.hpp` in the core (`describe_layout`, `layout_from_description`,
  `full_sample_json`, `sample_from_json`); a full sample also says its layout's generation
  (`"layout"`), so a client knows when to fetch `samples.layout` again (also on the `steps`
  notice). An output with another hash is left out and named; the Help doesn't name them yet.

### 5.10 History and the rest

- **Traces follow the panels' outputs.** Each Monitor panel names the output it plots
  ([UI-SPEC 6.1](UI-SPEC.md#61-trace-panels)); its trace is that output's columns (both eyes,
  horizontal or vertical, the head's three angles), not a fixed set of measures. The engine used
  to keep `TracePoint`s, fixed fields (pupil x, y and size, head, gaze); its history now keeps
  columns: up to 32 channels of float32, the rows allocated once. The base columns are always
  there (each eye's pupil position and size and gaze, the head's yaw, pitch and roll: the default
  panels and the Calibrate tab's trail); then each panel's (a panel added while tracking starts its
  trace from then; a channel that changes column starts over). **Built** (step 6): the panel kinds
  and what each plots are the engine's (`monitor.hpp`; `monitor.panels` gives them, with each
  panel's lines: its trace column, its name and whose it is, for the panel's key), and a panel can
  be any output by its ID (`oi/torsion/angle`), plotting its numbers, named by the eye and, when
  it has several, the field; the Monitor offers the outputs being produced.
  - **`traces.recent {since, max_points}`** returns that history:
    `{"t": [...], "file_t": [...], "position": [...], "columns": {"left_gaze_angles_h": [...], …}}`, thinned evenly
    like `trace_since`. A remote interface calls it when it connects.
  - **A file playing** (SPEC 16; the PI, 2026-11-17: the Monitor "does not behave as you want when
    you are scrolling and pausing"): each row also has its frame's time in the file (`file_t`, the
    frame's timestamp; null for live cameras) and its frame (`position`, -1 live), and a frame processed again (paused: the frame shown
    is processed over and over) takes its row's place with its new numbers instead of adding rows,
    so a pause neither fills the history with copies nor pushes the rest out. What's kept is the
    file around the frame shown, not the last seconds: 40 s of it either side
    (`kTraceFileSpanSeconds`, four times the Monitor's longest window), whenever processed, at
    most 100 000 rows; `trace_of_file(before, after)` gives the window by time in the file, the
    newest of each frame (the remote client keeps and answers the same from `traces.recent`).
  - **Then the remote client keeps its own:** it subscribes to samples at full rate with the panels'
    outputs (`remote.subscribe {"samples": true, "outputs": […]}`, exists) and keeps the last 10 s
    in the same form. A sample per message is fine at 1000 Hz on a local network (about 0.5 MB/s);
    several per message can come later.
- **Events:** `event` notifications (exist), and **`events.recent`** for the ones before the
  interface connected (the engine keeps the last 500).
- **Log:** `log.recent` (exists).
- **The simulated latency test** would become a command on the engine, **`latency.simulate
  {display_hz, added_ms, seconds}`**: it runs the engine's own tracker, returns when started, and
  `latency.status` gives progress and the result (`changed` `latency` when it ends). **Left for
  later** (2026-11-09, the user's call): the app still calls `run_latency_simulation` on its
  tracker from its own thread, the one place it reaches into the tracker; a remote interface has no
  latency test until it moves.
### 5.11 Calibration targets: three places

Targets need a screen the subject faces. They go through a **presenter**
([PLUGINS-SPEC 8.3](PLUGINS-SPEC.md#83-targets-and-presenters)), which can be in three places:

| Targets shown by | Where | Typical use |
|---|---|---|
| **The tracking computer** | Full screen on the computer the engine runs on, by the interface running there (the app with its own engine), as today | One computer, or the subject in front of the tracking computer |
| **A remote interface** | Full screen on the computer of an OpenIris interface connected remotely: the app on another computer shows them in its own window | The subject's screen is on another computer that runs the OpenIris app |
| **A separate program** | A stimulus program (PsychoPy, Psychtoolbox, a VR application) shows them and talks to the calibration over the remote API, following OpenIris's targets or leading with its own | Experiments that calibrate inside their own display |

- **Presenters say they're there.** An interface that can show targets, and a program that will,
  registers as a presenter when it connects, with its screens (size in pixels and millimeters):
  that's what the Calibrate tab's *Targets are shown on* lists, and where `oi/model/viewing` gets
  the screen's geometry. A procedure is started with the presenter it uses; while it runs, only
  that presenter's keys (Esc) stop it.
- **Timing is in engine time.** A presenter on another computer says when each target appeared on
  its screen in the engine's time, through its clock offset ([7.2](#72-the-clock)), so the samples
  collected for a target are the right ones. Its round trip (well under a millisecond on a local
  network) is small next to the settling time (hundreds of milliseconds).
- The exact messages are still open in
  [PLUGINS-SPEC 15](PLUGINS-SPEC.md#15-open-questions) (question 1).
- **As built (2026-11-15):** none of the three is a presenter yet (step 10). The app shows the
  targets full screen in its own window, on the screen `calibration.display.monitor` names, with
  its own engine or connected to one elsewhere; the engine times each target itself, and nothing
  comes back from the window. A stimulus program can follow `calibration.status` and the events
  ("calibration target k at (h, v) deg"), but can't lead or report when a target appeared.
- The latency test's own window (milestone 2) is the same kind of thing: a screen the camera faces.

### 5.12 The protocol at a glance

| Need | Command or notification | |
|---|---|---|
| Who's there | `remote.hello`, `engine.describe` | built |
| Changes | `changed` (topics) | built |
| Status | `status`, `status` notification | built |
| Settings | `settings.describe`, `settings` notification, `settings.begin_edit`, `settings.end_edit`, `settings.reset`, `settings.declare` | built |
| | `settings.set`, `settings.get` | exist (origin from the connection) |
| Profile | `profile.status`, `monitor.panels` | built |
| | `profile.list`, `.load`, `.save`, `.rename`, `.delete` | exist |
| Components | `components.describe`, `pipeline.list`, `analysis.list`, `calibration.list` | exist |
| | `plugins.list`, `plugins.set` ([PLUGINS-SPEC 21](PLUGINS-SPEC.md#21-turning-plugins-on-and-off)) | built |
| Rig | `rig.reset`, `rig.preview`, `rig.templates`, `rig.template` ([PLUGINS-SPEC 8.9](PLUGINS-SPEC.md#89-the-camera-calibration)); the rig itself is settings (`rig.*`) | built |
| Outputs | `outputs.describe`, `outputs.produced`, `recording.columns`, `samples.layout` | built |
| Source | `source.describe` | built |
| Images | `remote.subscribe` `images` with `cameras` and `sample: "full"` | built |
| History | `traces.recent` (the panels' columns), `events.recent` | built |
| Latency test | `latency.simulate`, `latency.status` | later |
| Calibration targets | presenters registering, target shown (messages open in PLUGINS-SPEC) | step 10, not built |
| Downloads | `recording.list`, `recording.files`, `files.read` ([7.4](#74-downloading-recordings)) | step 9, not built |
| Playback, reprocessing | `playback.*`, `processing.run` ([SPEC 16](SPEC.md#16-offline-processing)) | local only: not listed, refused remotely |
| Everything else | the commands of [remote.md](../remote.md) | exist |

## 6. The client

### 6.1 What the app sees

One C++ interface, two implementations. The commands, queries and status are built
(`src/client/include/openiris/client.hpp`, steps 3 to 8, the connection included). *As built,*
`Client` has no `engine()` (the engine's description is the `engine.describe` query) and no
`want()` (still a sketch, [6.3](#63-remote-json-rpc)):

```cpp
class Client {
 public:
  [[nodiscard]] virtual bool local() const = 0;  // the engine is in this process
  [[nodiscard]] virtual Connection connection() const = 0;  // connecting, ready, lost (and why)
  [[nodiscard]] virtual std::shared_ptr<const Json> engine() const = 0;  // remote.hello + engine.describe

  // Commands. run() never waits: the reply comes back through poll(), on the interface's thread.
  // call() waits for the reply: for worker threads.
  virtual void run(std::string command, Json params = Json::object(), Done done = {}) = 0;
  virtual Json call(const std::string& command, const Json& params = Json::object()) = 0;
  [[nodiscard]] virtual bool available(const std::string& command) const = 0;  // from the state

  // Settings: the schema and values together, versioned; and the edits of 5.5.
  [[nodiscard]] virtual std::shared_ptr<const SettingsView> settings() const = 0;
  virtual void set(const std::string& path, const Value& value) = 0;
  virtual void begin_edit(const std::string& path) = 0;
  virtual void end_edit(const std::string& path) = 0;
  virtual void reset(const std::string& path) = 0;

  // Mirrored state, read every frame: never blocks.
  [[nodiscard]] virtual TrackerStats status() = 0;
  [[nodiscard]] virtual std::shared_ptr<const Json> query(const std::string& command) = 0;  // "pipeline.list"…

  // What is drawn.
  virtual void want(const DisplayRequest& request) = 0;  // eyes, cameras, rate, step
  [[nodiscard]] virtual Display display() const = 0;     // frames and the sample of those frames
  // A step's debug image, newest, and that it's looked at (PLUGINS-SPEC 10): local only, a remote
  // client has none.
  [[nodiscard]] virtual std::shared_ptr<const DebugImage> debug_image(int view, const std::string& step,
                                                                      const std::string& id) = 0;
  [[nodiscard]] virtual Traces trace_since(double since, std::size_t max_points) const = 0;  // the panels' columns
  [[nodiscard]] virtual std::vector<Event> recent_events() const = 0;
  [[nodiscard]] virtual double now() const = 0;  // the engine's clock (7.2)

  // Once per frame, on the interface's thread: delivers replies and change notices.
  virtual void poll() = 0;
};
```

- The types are the core's: `TrackerStats`, `Value`, `Event`, `FrameRef`, `SampleRef`, and
  `Traces` (times and named columns, in place of `TracePoint`). `SettingsView` is a
  `SettingsSnapshot` (descriptors, values, version) with the profile's values and the paths being
  edited.
- The mirrored state is the replies of the **queries**, the commands that take no parameters and
  change nothing (`status`, `pipeline.list`, `analysis.list`, `calibration.list`,
  `calibration.status`, `models.list`, `profile.list`, `recording.outputs`, `source.describe`,
  `components.describe`), as they came (JSON). The registry marks them (`CommandDesc::query`;
  `remote.commands` says which), and a query asked without parameters isn't logged as an event:
  asked every frame, it would fill the event log and a recording's log. The app reads
  `pipeline_config()` and its kin from them, through small helpers. Typed views can come where they help. The local client keeps each reply until a change notice
  makes it stale (5.2) or it runs a command itself; `status` and `calibration.status` are fetched
  again at every `poll()`. A reply is shared (`std::shared_ptr`): code that iterates over one or
  keeps a reference into it holds the pointer, since a command on another thread can replace it.
- **The app still calls commands with `call()`, on its own thread,** as it did with the registry:
  locally that's the same. Before the remote client (step 8), those on the interface's thread move
  to `run()`, with the busy indicator following the pending replies.
- `available` answers from the command list (`remote.commands`, with the states each is allowed in)
  and the state in the status, without asking the engine.
- `display()` is what the interface draws on: the newest frames it asked for, and their sample.

### 6.2 Local: no copies

The local client holds the engine and reads the tracker directly underneath:

- `display()` hands out the newest frames and their sample as shared references (`FrameRef`,
  `SampleRef`): nothing copied, as today. `want()` does nothing: every frame is there already.
- `settings()` is the engine's immutable snapshot, shared, with the profile's values cached until
  the `profile` topic changes.
- `status()` calls `stats()`, as the app does each frame today.
- The mirrored state is refreshed on change notices, not read each frame. That is cheaper than
  today, where the app calls `pipeline_config()` and its kin, each taking a lock and copying JSON,
  several times per frame.
- Commands run through the registry on one worker thread of the client, in order; replies and
  notices queue for `poll()`. The engine's change notices come from its listeners, on whatever
  thread made the change, and are only queued there.
- The live path is unchanged: change notices are made by commands and settings changes, never on
  the live thread; the only addition there is keeping the published sample's frames ([5.8](#58-images-and-samples-for-display)).

### 6.3 Remote: JSON-RPC

- One TCP connection, one thread of its own (asio, like the server).
- On connecting: `remote.hello`, fetch every topic, `settings.describe`, `engine.describe`,
  `remote.commands`, `traces.recent`, `events.recent`; then subscribe to changes, settings,
  status (4 Hz), events, samples for the traces, and the images `want()` asks for.
- Notifications replace the mirrors' copies (immutable copies, swapped under a short lock); replies
  and notices queue for `poll()`.
- Images are decoded into frames of a small pool of the client's own; full samples into blocks of
  its own pool, laid out as `samples.layout` says. The interface gets `FrameRef` and `SampleRef`
  exactly as from the local client.
- When the connection drops, the client says so (`connection()`) and tries again every second; the
  interface shows *Connection lost, reconnecting…* and disables its controls. On reconnecting it
  fetches everything again.
- **Built** (step 8): `src/client/remote_client.cpp`, and `openiris2 --connect host:port`. As
  built:
  - Until the engine has been reached once, the app shows *Connecting to host:port…* and nothing
    else; then everything is fetched (every query `remote.commands` marks, the events, the traces),
    and it's ready. When the connection drops, the status bar says so in red and the app keeps
    showing the last state; commands fail with a notice until it's back. Its controls stay
    enabled (disabling them is still to do).
  - The settings are a mirror: a `Settings` object declared from `settings.describe` (previews
    included), its values kept by `settings` notifications. A change from this interface applies
    to the mirror at once and is sent; a refused one fetches the engine's values again. The
    profile's values (what reset goes back to) come with `profile.status`, so a setting's change
    doesn't fetch every declaration again.
  - The traces come from `traces.recent`, asking every 100 ms for the rows after the last one,
    not from the sample stream: the engine's columns (the head's angles included) and nothing to
    compute twice.
  - While tracking, the images are every camera's whole frame (step 1) and the sample in full, at
    15 a second; the app draws the Eyes, Cameras and Monitor views from them as from its own
    engine. `want()` (eyes only for the Eyes view, thumbnails at step 4 for Monitor, nothing while
    idle) isn't built yet.
  - The clock: the offset from the fastest of the last 8 round trips of replies that carry `now`
    (`remote.hello`, `status` every 2 s).
  - The app still calls commands with `call()` on its own thread: remotely it waits a round trip
    (well under a millisecond on a local network). The simulated latency test runs only with the
    app's own engine (left for later).

### 6.4 Where the code lives

- **`openiris::client`** (`src/client`): `Client`, `LocalClient` and `RemoteClient` (step 8), all
  built.
  It links the core (for its types) and the engine's library (`openiris::remote`); asio comes with
  the remote client. Once the app no longer includes `tracker.hpp`, a build check can hold that
  line.
- **The engine object** lives with the channels (`src/remote`, [7.1](#71-the-engine-object)).
- The app stays one program that can do both: it contains the whole tracker, OpenCV and FFmpeg
  included, also when it only connects to an engine elsewhere. A lighter app for that case alone is
  **[open]** ([13](#13-open-questions)).

## 7. Who owns what

### 7.1 The engine object

`oi::Engine` (built, `src/remote/include/openiris/engine.hpp`) owns everything that runs where
the cameras are: the `Tracker`, the remote settings (`declare_remote_settings`), the channels
opened from them (JSON-RPC, shared memory, the OpenIris protocol), and the list of endpoints with
what failed to open. The log stays the program's ([SPEC 19.1](SPEC.md#191-log)): one per process,
however many engines it runs.

- The app creates one when it runs its own engine, and none when it connects to another.
- `openiris2-serve` is `main()`, an `Engine` and a wait. It declares the remote settings, so its
  channels follow the settings and the profile it loads, as the app's do; `--port` and `--bind`
  take precedence, and JSON-RPC is always on (it's the only way in). A channel that can't open is
  reported and the others open: only JSON-RPC failing stops it.
- The channels read their settings when the engine opens them (`start_channels`), after a profile
  given on the command line ("after restart" in the Settings window). The app opens them before
  the last profile loads, so for it they are the defaults, as before.
- Several engines in one process stay possible ([SPEC 7.5](SPEC.md#75-no-global-state)): each has
  its own tracker; only one can hold the default ports and the shared memory name.

### 7.2 The clock

- `oi::now()` is per process. **Every time in the protocol is the engine's:** samples' `host_time`,
  events' `time` and `happened`, `status` `now` and `recording_started`, calibration phases.
- The interface uses `client.now()` when it compares with engine times (the traces' window, the
  recording timer, the calibration target's animation), and its own clock only for itself (how long a
  notice stays).
- Locally `client.now()` is `oi::now()`: one process, one clock.
- Remotely the client estimates the offset from round trips: a reply that carries the engine's
  `now`, sent at local time *t0* and received at *t1*, gives offset = `now` − (*t0* + *t1*) / 2. The
  client keeps the estimate from the fastest of the last 8 round trips (its error is at most half
  that round trip: well under a millisecond on a local network) and refreshes it every 2 s, which
  keeps clock drift (tens of ppm) negligible. The offset is for display only; data keep the engine's
  times.
- **The recording timer** counts from the engine's `recording_started`, not from when the interface
  noticed: an interface that connects during a recording shows the right time.

### 7.3 Files and paths

- **Every path in the protocol is on the engine's computer:** `settings.save` and `settings.load`
  files, `recording.folder`, `profiles.folder`, the log, the recording folder in the status.
- **Local:** as today: file dialogs, dropping videos or folders on the window, *Open log folder*,
  revealing a recording.
- **Remote:** the interface knows (`client.local()` is false) and doesn't offer what would use its
  own computer's files: no dropping files, no file dialog; path boxes say *on <computer>*; *Open log
  folder* and *Reveal* are hidden (the Log window reads `log.recent`, as now).
- **Playback and reprocessing are local only** ([SPEC 16.6](SPEC.md#166-local-only), decided with
  the user, 2026-11-09): videos or a recording standing in for the cameras, play, pause, seek and
  step, and `processing.run`. A command is marked local only where it's declared
  (`CommandDesc::local_only`); `remote.commands` leaves those out, and the registry refuses them
  from any connection (`Caller::client` not 0) with "… runs only on the engine's computer
  (playback and reprocessing are local only)". Refused rather than unknown, so a script gets the
  reason. A remote interface hides *Open videos*, *Open recording* and *Reprocess*; when the
  engine's own interface plays a file, a remote one shows the status (position, paused) but no
  controls.
- No uploading: files go from the engine to its clients, not the other way.

### 7.4 Downloading recordings

A typical remote use is a program that runs the experiment, controls the tracking, and **fetches
the data at the end**. The remote API lets it download a session's files (*not built:* step 9 of
[9](#9-steps); none of these commands exists yet, nor `download()` in the clients):

| Command | Returns |
|---|---|
| `recording.list` | The sessions in the recordings folder, newest first: folder name, when, how long, size, and whether it's being recorded |
| `recording.files {folder}` | A session's files: name, kind (samples, events, sidecar, shapes, video, log), size |
| `files.read {folder, file, offset, length}` | A piece of a file: `{"data": base64, "bytes", "size", "eof"}`, at most 4 MB per call |

- **Only sessions in the recordings folder.** `folder` is a session's name from `recording.list`,
  `file` a name from `recording.files`; anything else (another folder, `..`) is refused. A session
  being recorded can't be read until it stops.
- **In pieces,** so a large file never holds the connection: other replies and notifications go
  out between pieces.
- **For the data, not the videos.** Samples, events, the sidecar and the shapes file are small
  (megabytes for an hour). Raw eye videos (gigabytes) can come the same way, slowly, but aren't the
  aim: the clients leave them out unless asked, and videos are better copied another way (a shared
  folder, a disk).
- The **Python and MATLAB clients** get `download(session, to_folder, videos=False)`: lists the
  files, reads each in pieces, checks the sizes.
- Playing back or reprocessing a downloaded session is done on the computer it was downloaded to,
  with its own engine (local only, [7.3](#73-files-and-paths)).

### 7.5 Preferences, the last profile, logs

- The app's preferences (the last profile, windows) stay on the interface's computer.
- **The last profile is loaded only when the app starts its own engine.** Connecting to a running
  engine shows the engine as it is: it may be recording.
- Each process writes its own log: the engine its log (read remotely with `log.recent`), a remote
  app its own (connections, errors). Locally there is one process and one log, as now.

### 7.6 Several interfaces

- **Several interfaces can control one engine at once,** and scripts as now. A common case: the
  app on the tracking computer, with its own engine, and the app on another computer connected to
  it. Nobody holds control; every interface can send every command.
- **Each sees the others' changes at once:** settings notifications say the origin and the client,
  state changes come as status and events. When two change the same setting, the last change
  wins; an interface dragging a control keeps its own value until the drag ends
  ([5.5](#55-settings)).
- An interface leaving doesn't stop the engine; its unfinished edits are ended.
- No password or token: anyone who can connect controls the engine. Listening beyond the computer
  stays an explicit setting (`remote.bind`), as now.

## 8. Versions and compatibility

- `remote.hello` replies with the **protocol version**, an integer that goes up when a change would
  break existing clients (adding commands or fields doesn't). The app refuses another version with a
  message naming both. *Not built:* the reply says `protocol` (1); the app doesn't check it yet.
- The **output definitions hash** tells the client which outputs it can rebuild
  ([5.9](#59-overlays-samples-in-full)). Plugins the interface's build doesn't have are still
  listed and described: their descriptions come from the engine. *As built,* there's no such hash:
  each output's own hash comes in `samples.layout` (5.3).
- The interface protocol is part of the remote API and documented in [remote.md](../remote.md)
  as each command is built.

## 9. Steps

Each step lands on its own, keeps the app working with its own engine (nothing changes for users
until step 8), and is checked with `ctest` and before/after screenshots.

| # | Step | The app afterwards |
|---|---|---|
| 1 | **The engine object.** `oi::Engine` owns the tracker, the remote settings and the channels; the app and `openiris2-serve` create one. **Built.** | Same; `openiris2-serve` follows the remote settings |
| 2 | **Status and display.** `status` gets the fields of [5.4](#54-status) and the clock; the live path keeps each sample's frames with it. **Built.** | Overlays on their own frame; the recording timer from the engine |
| 3 | **The client, local only.** `Client` and `LocalClient`; the app holds a client instead of the tracker and moves to it call by call, first where commands exist (`run`, `can`, plugins in use, calibration, profiles list and load, recording outputs, source contract). Can land screen by screen. **Built:** commands, queries and the status; the app's direct calls on the tracker went from 118 to 65. | Same; fewer direct calls |
| 4 | **Settings.** `settings.describe`, `settings` notifications, `begin_edit`, `end_edit`, `reset`, `declare`, the origin from the connection; `SettingsView`. The app's 40 settings calls move. **Built:** the app's direct calls on the tracker went from 65 to 33. | Same; the interface declares `ui.eye_order` itself |
| 5 | **Engine state.** `changed`, `engine.describe`, `profile.status`, `monitor.panels`, `outputs.*`, `recording.columns`, the grown `source.describe`. The registries, the catalog and the capability checks move out of the app. **Built:** the output definitions are compiled into the engine, not the app; the local client keeps replies until a change notice. | Same; it reads only frames, traces and events from the tracker (step 6) |
| 6 | **History by output and long tasks.** The engine's trace history keeps the panels' columns, in place of `TracePoint`; `traces.recent`, `events.recent`, `latency.simulate`. **Built**, without `latency.simulate` (left for later); the client gives the frames, traces, events and the engine's clock. | Any output can have a Monitor panel; only the latency test reaches into the tracker |
| 7 | **Samples in full and whole frames remotely.** `samples.layout`, full samples, `cameras` in the image subscription. **Built.** | Same |
| 8 | **The remote client.** `RemoteClient`, `openiris2 --connect host:port`, the connection shown, local-only conveniences hidden. **Built** (see [6.3](#63-remote-json-rpc)): dropped files are refused with a notice, the Log window shows the engine's log (`log.recent`) without *Open log folder*, the last profile isn't loaded into an engine connected to. | Runs locally or remotely |
| 9 | **Downloads.** `recording.list`, `recording.files`, `files.read`; `download()` in the Python and MATLAB clients. *Not built.* | Remote recordings listed |
| 10 | **Presenters.** Calibration targets on the tracking computer, a remote interface or a separate program, with the calibration's remote messages. *Not built:* the app shows targets in its own window, also when it's connected to an engine elsewhere, and a stimulus program can follow `calibration.status` and the target events. | Targets on a remote interface's screen |
| 11 | **Later:** WebSocket ([SPEC 14.2](SPEC.md#142-protocols)). *Not built.* | |

Steps 1, 2 and 9 don't depend on the rest; 9 helps experiment scripts at once. After step 5
every remote command the app needs exists, and scripts can use them before the remote client
does.

## 10. Testing

- **One test of the client contract, run on both clients:** a `LocalClient` on an engine, and a
  `RemoteClient` connected to the same kind of engine in the same test process (port 0, synthetic
  eyes). The same commands give the same mirrors, settings, samples (field by field) and images.
- **The app's screenshots** (`--screenshot`), taken with its own engine and connected to an
  `openiris2-serve`, compared as the preview change compared its before and after.
- **Latency:** images, full samples and traces sent to a remote interface leave the live path's
  latency unchanged, as measured for the eye images (median and 99th percentile at 1000 Hz).
- **Two interfaces at once:** a local and a remote client on one engine; a change from either
  reaches the other.
- **Downloads:** a recorded session fetched through `files.read` is identical to the files on
  disk; paths outside the recordings folder are refused.
- Nothing needs a camera.

## 11. Changes to the other specifications

| Where | Says | Becomes |
|---|---|---|
| [SPEC 18](SPEC.md#18-user-interface) | Dear ImGui + ImPlot, in the same process as the core | The interface is a client of the engine: in the same process, or connected to one elsewhere (this document). Done in this change. |
| [SPEC 14.2](SPEC.md#142-protocols) | Notifications for state changes, settings changes, errors | Their forms: `changed`, `settings`, `status` ([5](#5-the-interface-protocol)) |
| [SPEC 7](SPEC.md#7-architecture) | The core is a library object | And an engine object owns the tracker and its channels ([7.1](#71-the-engine-object)) |
| [UI-SPEC 7](UI-SPEC.md#7-always-visible) | Output definitions compiled into the app; *Open log folder* | Definitions from the engine; local-only actions hidden when remote ([7.3](#73-files-and-paths)) |
| [UI-SPEC 10](UI-SPEC.md#10-decisions) | | Decision rows: the interface as a client; traces by output. Done in this change. |
| [UI-SPEC 12](UI-SPEC.md#12-calibrate) | Targets show full screen on a second screen if there is one | The screens of the presenters ([5.11](#511-calibration-targets-three-places)). Done in this change. |
| [PLUGINS-SPEC 8.3](PLUGINS-SPEC.md#83-targets-and-presenters) | Local, remote, none | The three places of [5.11](#511-calibration-targets-three-places), and none; a decision row. Done in this change. |

## 12. Decisions

| Date | Decision |
|---|---|
| 2026-11-09 | The tracker runs as a library, independent of any interface (the engine). The interface is a client that controls it in the same process or over the remote API, through one interface, and never reaches into the tracker: everything it shows is a command or a notification. |
| 2026-11-09 | Several interfaces can control one engine at once (often one on the tracking computer and one remote); nobody holds control, and each sees the others' changes ([7.6](#76-several-interfaces)). |
| 2026-11-09 | The interface's own choices (`ui.*`) stay in profiles for now, declared by the interface (`settings.declare`); whether they become each computer's preferences is to be revisited. |
| 2026-11-09 | Images for remote interfaces stay at most 15 a second, base64 in the JSON messages. |
| 2026-11-09 | Recordings can be downloaded through the remote API, in pieces: the data files (samples, events, sidecar, shapes), not meant for large videos. A remote program can run the experiment and the tracking and fetch the data at the end ([7.4](#74-downloading-recordings)). |
| 2026-11-09 | Traces follow the outputs the Monitor panels name, not a fixed set of measures; the engine's history keeps those columns ([5.10](#510-history-and-the-rest)). |
| 2026-11-09 | On one computer the engine runs in the app's process by default; another process (connecting to `127.0.0.1`) stays possible. |
| 2026-11-09 | No password or token on the remote API: anyone who can connect controls the engine, and listening beyond the computer stays an explicit setting. |
| 2026-11-09 | Calibration targets are shown in one of three places: on the tracking computer, on a remote interface's computer (in the OpenIris app), or by a separate program that talks to the calibration over the remote API ([5.11](#511-calibration-targets-three-places)). |
| 2026-11-09 | State is mirrored by the client and refreshed on `changed` notices naming a topic, not polled ([5.1](#51-rules), [5.2](#52-change-notices)). |
| 2026-11-09 | A connection says it is an interface (`remote.hello`); its setting changes then count as the interface's, not remote ([5.3](#53-hello-and-what-the-engine-is)). |
| 2026-11-09 | The engine resets settings (`settings.reset`); interfaces can declare settings under `ui.` only (`settings.declare`) ([5.5](#55-settings)). |
| 2026-11-09 | Remote samples for display come in full, by the layout's field table, so the app reads them with the same code as local ones ([5.9](#59-overlays-samples-in-full)). |
| 2026-11-09 | The live path keeps each sample's frames, so overlays are drawn on their own frame, locally too ([5.8](#58-images-and-samples-for-display)). |
| 2026-11-09 | An `oi::Engine` owns the tracker and its channels; an app connected to another engine starts none ([7.1](#71-the-engine-object)). |
| 2026-11-09 | Every time in the protocol is the engine's; the client estimates the offset for display ([7.2](#72-the-clock)). |
| 2026-11-09 | Paths are the engine's computer's; the interface hides what would use its own files when remote ([7.3](#73-files-and-paths)). |
| 2026-11-09 | Connecting to a running engine loads no profile ([7.5](#75-preferences-the-last-profile-logs)). |
| 2026-11-09 | The client is a library of its own (`openiris::client`) linking the core; the app stops including `tracker.hpp` ([6.4](#64-where-the-code-lives)). |
| 2026-11-09 | The work goes in the order of the steps in [9](#9-steps). |
| 2026-11-09 | Downloads read only sessions in the recordings folder, in pieces of at most 4 MB, not while being recorded ([7.4](#74-downloading-recordings)). |
| 2026-11-09 | Presenters register with their screens when they connect; one on another computer reports when each target appeared, in engine time ([5.11](#511-calibration-targets-three-places)). |
| 2026-11-09 | Playback and reprocessing are local only: the remote API doesn't list their commands and refuses them with the reason ([7.3](#73-files-and-paths), [SPEC 16.6](SPEC.md#166-local-only)). |

## 13. Open questions

1. **Interface choices in profiles, later.** For now `ui.*` settings stay in profiles. To revisit:
   should they become preferences of each computer, so two interfaces on one engine can each show
   the eyes their own way?
2. **A lighter app for remote use only.** The app contains the whole tracker, with OpenCV (image
   processing) and FFmpeg (video), even on a computer that only connects to an engine elsewhere:
   a bigger program to install, and those libraries must build there. An app without them would
   need what the interface shares with the engine (frames, samples, settings, events) moved into a
   small library of its own. Kept open: the design doesn't depend on it, and the split can come at
   any step.
3. **The presenters' messages:** how a presenter registers its screens, how the engine asks it to
   show a target, how it reports the time a target appeared, and how a separate program leads
   ([5.11](#511-calibration-targets-three-places); [PLUGINS-SPEC 15](PLUGINS-SPEC.md#15-open-questions),
   question 1).
