# Interfaces: what is promised

Everything outside the program that a person or another program writes against is an *interface*:
the commands of the remote API, setting names (and so profiles), output definitions (and so the
columns of recordings), components, the files a recording writes, the calibration record, and the
channels that carry live data. This page says which of them are promised.

## The rules

From the 0.2 tag ([#80](https://github.com/ocular-motor-lab/OpenIris2/issues/80)):

1. A surface marked **stable only grows**: a new column, key, command, file or status value. Readers
   ignore what they do not know; a profile with a key this build does not know loads with a warning.
2. An incompatible change gets **a new integer version**, and later builds still open the older one.
3. Everything marked **changing** may change in any build. An undecided surface is marked changing.
4. The remote API has two tiers
   ([#81](https://github.com/ocular-motor-lab/OpenIris2/issues/81)). The **scripts' API** is stable:
   tracking, recording, `event.add`, settings get, set, describe, save, load and reset, what recordings
   keep (`recording.outputs`, `.columns`, `.check`), profiles, `calibration.start`, `.stop`, `.status`,
   `.save`, `.load`, the subscriptions and the data channels. The **app-to-engine
   protocol** is everything else in `remote.commands` (marked changing): only the `protocol`
   integer of `remote.hello` is promised, and an app and an engine must have the same one.
5. The plugin binary interface (`OI_PLUGIN_API_VERSION`) is not a surface: plugins are rebuilt for
   each OpenIris 2 version. What a plugin *declares as data* (outputs, settings, components, profiles)
   is.

Not interface: the app's screens, the texts of the log's `message` fields, the settings under `ui.`,
debug images.

## Four places to look

| What | Where | Made by |
|---|---|---|
| **Everything**, every command, setting, output, component and file format with its mark and counts | `openiris2-serve --interfaces` (printed, not kept) | the engine: what it describes about itself |
| **What is promised** by the engine's stable items, one fact per line | [`interfaces/promised.txt`](interfaces/promised.txt) | the engine, checked by `tests/test_interfaces.cpp` |
| **The stable commands and settings in words** | [`manual/reference`](manual/reference/commands.md) | the engine, checked by `scripts/manual.py check` |
| **Files and channels**, below | this page | by hand |

A **mark** is `stable` or `changing`, and the default is `changing`. Where each is set:

| Item | Where the mark is set |
|---|---|
| Command | `commands_.set_stable({...})` in `src/core/engine/tracker.cpp`: one list, the scripts' API. Reported by `remote.commands` as `mark`. |
| Setting | `settings.mark("recording.", Mark::Stable)`, by path prefix, next to the declarations; the longest prefix wins, so one setting can stay changing inside a stable block. A setting declared from a **standard** (`ParamDesc::standard`: the sources' frame rate and each camera's device, window, size, exposure and gain, and the calibrations' target grid, [D538](decisions/538-standard-settings-the-core-declares-what-components-share.md)) is marked stable by its declaration: what the core declares as common to a kind of component is what is promised. Reported by `settings.describe` as `mark`. |
| Component | `d.mark(Mark::Stable)` in its `declare()`: the component alone, what the paragraph below the facts lists. Its settings are settings, each marked by its own address. The mark is refused, when the component registers, for one that requires an output that is not stable ([PLUGINS-SPEC 25.7](spec/PLUGINS-SPEC.md#257-the-check)). A calibration's procedure has a mark of its own, `d.mark_procedure("grid", Mark::Stable)`: marking the calibration marks no procedure. Reported by `components.describe` as `mark`, the component's and each procedure's. |
| Output definition | the file's `status` ([outputs/README.md](outputs/README.md)): `stable` is stable, `draft` and `proposed` count as changing. |
| File format | `format_items()` in `src/remote/interfaces.cpp`: the recording folder's text files, whose version key is promised. |

A **fact** is the smallest thing that can be added or taken away, one line, the fields separated by two
spaces. A stable item promises these:

| Item | Facts |
|---|---|
| Command | its name, each state it is allowed in, whether it is a query (`command  tracking.start  state  idle`) |
| Setting | its name, type, units, each choice, and whether it is per eye (stored as `<name>.left` and `<name>.right`); not its default, range or help: a default may change, and the release notes say when |
| Component | its ID, kind and family, each **stable** output it gives (`component  oi.pupil.centroid  provides  oi/pupil/center`) and each input it requires (`component  oi.torsion.iris  requires  oi/pupil/center`); not what it reads when it is there, nor what it gives that is still changing; for each procedure of a calibration that is marked stable, its ID and each input it needs (`component  oi.gaze.regression  procedure  grid  requires  oi/pupil/center`); its settings are settings. A source and a file reader are components too, of the kind `source` (`oi.cameras.webcam`, [PLUGINS-SPEC 25.6](spec/PLUGINS-SPEC.md#256-sources)), all changing |
| Output | its ID, kind and scope, and each field's type, units, allowed values and size (`output  oi/pupil/center  field  center  point  px`); the definition's words (what it means, its signs) are promised with them, not that a build or a recording has it |
| Format | the recording's text files: the key of their version integer and the file it is in (`format  recording  version_key  openiris2_recording`), not the number: it rises for a break (rule 2) and the key stays |

**A stable component** ([D546](decisions/546-a-stable-component-promises-its-stable-outputs-and-no-new-need.md))
promises its ID, kind and family; each **stable** output it gives, a list that grows as outputs are
promoted (it never stops giving one); and that it never comes to require an input it does not
require now. That is what keeps a profile loading and its columns appearing. What it reads when it
is there is not promised, and neither are its own settings: a setting is promised by its own mark.
It may require only stable outputs, so that the IDs a profile's connections name cannot change
under it. Its ID has the form of
[D545](decisions/545-every-id-has-three-parts-who-family-what.md), `<who>.<family>.<method>`, and an
output's `<library>/<family>/<what>` ([PLUGINS-SPEC 25](spec/PLUGINS-SPEC.md#25-names)).

**A calibration** promises the same way, by what the component requires and what its every-frame
part gives. It also promises those of its **procedures** that are marked stable, each by a mark of
its own: the procedure's ID under its calibration, and that the procedure never comes to need an
input it does not need now. A stable procedure is a stable calibration's and needs only stable
outputs; what it can do without is not promised. A procedure that is not marked may change or go,
whatever its calibration's mark.

Five components are stable:

| Component | Stable outputs it gives | Requires | Stable procedures |
|---|---|---|---|
| `oi.pupil.centroid` | `oi/pupil/center`, `oi/pupil/size` | `oi/image/eye` | |
| `oi.glints.blob` | `oi/glints` | `oi/image/eye` | |
| `oi.torsion.iris` | `oi/torsion/angle` | `oi/image/eye`, `oi/pupil/center` | |
| `oi.gaze.eye_model` | `oi/eye/angles`, `oi/eye/orientation`, `oi/gaze/screen_point`, `oi/gaze/conjugate_angles`, `oi/gaze/conjugate_screen_point`, `oi/gaze/vergence` | `oi/pupil/center` | `grid`, `one_point`, each needing `oi/pupil/center` (changing: `by_hand`, `movements`) |
| `oi.gaze.regression` | `oi/eye/angles`, `oi/gaze/screen_point`, `oi/gaze/conjugate_angles`, `oi/gaze/conjugate_screen_point`, `oi/gaze/vergence` | `oi/pupil/center` | `grid`, `one_point`, each needing `oi/pupil/center` |

Only the core's items are promised here; a plugin's start as changing (a plugin's own promise is its
own). `promised.txt` holds the facts of the stable items, and the test compares it with the engine in
three ways:

- A fact in the file that the engine no longer has is a **break**: the test fails. Restore it, or, for a
  break the project decides on, give the change a new integer version (rule 2) and edit the file by hand.
- A stable fact the file does not have is **new**: the test fails until
  `OI_UPDATE_GOLDEN=1 build/bin/openiris_tests "interfaces*"` records it. That run only adds lines.
- **What a component requires, and what a procedure needs, is read the other way.** The engine may
  come to have fewer `requires` facts than the file, never more: one that is gone is no break, and
  its line stays in the file. One the file does not have, of a component or a procedure the file
  already promises, is a **break**: the test fails, and the update run does not record it. A
  component or a procedure promoted now is recorded with what it requires.

**To promote** an item: mark it, run the update, and commit the mark together with the lines it added.

**Replies.** A stable command's reply keeps the fields [remote.md](remote.md#json-rpc-over-tcp) gives it
and only grows (rule 1); `promised.txt` records the command, not its reply's fields. The replies' fields are checked by the live channels'
fixtures: every field and JSON type that the engine of a release sent, for the 28 commands, `remote.hello`, `remote.subscribe`, `remote.udp`,
`remote.commands` and the four notifications, with what each leaves out listed in
[the fixtures' README](../tests/fixtures/README.md#the-live-channels) (most of `status`, `settings.describe`'s entries but seven fields,
what the ledger marks changing); a new field passes, a lost or retyped one fails. One reply is
promised in part: `settings.describe` promises, for each setting in its `settings` list, `path`, `type`,
`units`, `choices` (a choice setting's), `default`, `range` (when it has one) and `live`. The rest of an
entry (`label`, `help`, `preview`, `typed`, `named`, `group`, `part`, `mark`, `value`, `profile`) and the
reply's `version`, `schema` and `editing` are the interface's and may change.
`tests/test_interfaces.cpp` checks those seven.

**Units.** `MB` in a setting's units is 1,048,576 bytes (`recording.keep_free_mb`). A setting's `units` is one of `px`, `mm`, `µm`,
`deg`, `deg/s`, `s`, `ms`, `Hz`, `dB`, `MB`, `gray level`, `per minute`, `×`, or none (a count, a fraction, a choice), spelled so. Every duration and window is
in `s`, except exposure and `live_spin`, which are in `ms`. A size that describes a thing at the eye is in `mm`, as the globe in view
scales it (the head's pose, the calibration's, the slip's); an image filter's kernel (`pipeline.pupil.blur`, `pipeline.glints.blob.blur`,
`pipeline.dpi.p4.blob.blur`, `source.cameras.rendered.optics_blur`) is in `px`, a pixel being what suppresses sensor noise. An angle is in `deg`. See
[SPEC 9](spec/SPEC.md#9-coordinate-conventions) and
[D523](decisions/523-settings-units-seconds-mm-at-the-eye-px-for-filters.md); an output's units and signs are per column
([outputs README](outputs/README.md#units-and-signs)).

## Files and channels

The engine cannot describe these about itself, so this is a ledger. *Version* is the integer the
file or channel carries, and where it is checked. *Fixture* is a file of the format from a release that later builds must still
open: the release's folder in [`tests/fixtures`](../tests/fixtures/README.md), which `tests/test_fixtures.cpp` opens with the real
reader on every run ([#63](https://github.com/ocular-motor-lab/OpenIris2/issues/63)). A fixture is never edited or made again; a
format that gets a new version (rule 2) gets a new folder for the release that brings it, and the old one must still open.
Today each reader of a versioned file refuses every version but its own (nothing is converted before the freeze,
[D63](decisions/063-no-backward-compatibility.md)); from the tag, a build that raises a version without keeping the reader of the old
one fails the fixtures' test. `none` is none planned (the surface is changing). The live channels are not files: their fixture is what a
release's engine *sent*, in [`tests/fixtures/channels`](../tests/fixtures/README.md#the-live-channels), replayed against every build
([D570](decisions/570-the-live-channels-fixtures-what-a-release-sent-replayed-against-every-build-a-reply-only-grows.md)); Lab Streaming Layer's is later ([#144](https://github.com/ocular-motor-lab/OpenIris2/issues/144)).

### The scripts' API (stable)

| Surface | Version | Spec | User doc | Mark | Fixture |
|---|---|---|---|---|---|
| JSON-RPC 2.0 over TCP: the framing, `remote.hello`, `remote.subscribe`, `remote.udp`, `remote.commands`, the error codes | `api` 1 (`remote.hello`) | [SPEC 14.2](spec/SPEC.md#142-protocols), [ENGINE-SPEC 5.3](spec/ENGINE-SPEC.md#53-hello-and-what-the-engine-is) | [Script the engine](manual/user/script-the-engine.md), [remote.md](remote.md#json-rpc-over-tcp) | stable | [0.2 channels](../tests/fixtures/README.md#the-live-channels) |
| The commands marked stable | by name: [`promised.txt`](interfaces/promised.txt) | [SPEC 14.1](spec/SPEC.md#141-one-command-registry) | [the commands](manual/reference/commands.md), [Script the engine](manual/user/script-the-engine.md) | stable | [0.2 channels](../tests/fixtures/README.md#the-live-channels) |
| Notifications `event`, `sample`, `settings`, `status` | `api` 1 | [SPEC 14.2](spec/SPEC.md#142-protocols) | [Script the engine](manual/user/script-the-engine.md#the-data-live), [remote.md](remote.md#notifications) | stable | [0.2 channels](../tests/fixtures/README.md#the-live-channels) |
| A calibration whose targets a program draws: `calibration.start`'s `shown_by`, `calibration.status`'s `shown_by`, the `calibration` events' `data.event` (`target`, `end`) and their fields | none | [PLUGINS-SPEC 8.3](spec/PLUGINS-SPEC.md#83-targets-and-who-shows-them) | [Script the engine](manual/user/script-the-engine.md#a-calibration-your-program-draws), [remote.md](remote.md#a-calibration-whose-targets-your-program-draws) | changing (to be promised with 0.7, [#4](https://github.com/ocular-motor-lab/OpenIris2/issues/4)) | none |
| The grid repeated and the error estimate: `calibration.<component>.repeats` (a setting beside the grid's five), `calibration.status`'s `pass` and `passes` and its `result.estimate`, the `target` events' `pass` and `passes`, the `end` event's `estimate`, `calibration.list`'s `repeats` and `repeats_setting`, a model's `quality.estimate` and a run's `target_pass` in the calibration record | none | [PLUGINS-SPEC 8.8.6](spec/PLUGINS-SPEC.md#886-the-grid-repeated-and-the-error-estimated-on-frames-it-was-not-fitted-on) | [remote.md](remote.md#the-error-estimate), [Calibrate](manual/user/calibrate.md#how-good-is-it) | changing (new in 0.7, [#5](https://github.com/ocular-motor-lab/OpenIris2/issues/5)) | none |
| Step timing: the command `pipeline.timing` and the sidecar's `summary.step_timing` (the means per step, the parts of a frame set, the steps off the live path) | none | [SPEC 17.3](spec/SPEC.md#173-how-long-each-step-takes) | [remote.md](remote.md), [file-formats.md](file-formats.md) | changing (a new command and key start as changing, #137) | none |
| UDP: one JSON object per sample, keyed like the samples file's columns | none | [SPEC 14.2](spec/SPEC.md#142-protocols) | [the clients](manual/user/clients.md#python), [remote.md](remote.md#samples-udp-and-notifications) | stable (the keys follow the outputs' marks) | [0.2 channels](../tests/fixtures/README.md#the-live-channels) |
| Shared memory `openiris2_samples` | 2 (`OISHM002`, read by the C header and the LSL bridge) | [SPEC 14.2](spec/SPEC.md#142-protocols) | [the clients](manual/user/clients.md#shared-memory-from-c-and-python), [remote.md](remote.md#shared-memory) | stable | [0.2 channels](../tests/fixtures/README.md#the-live-channels) |
| Lab Streaming Layer, `openiris2-lsl` | none | [SPEC 14.2](spec/SPEC.md#142-protocols) | [the clients](manual/user/clients.md#lab-streaming-layer), [remote.md](remote.md#lab-streaming-layer) | stable | [#144](https://github.com/ocular-motor-lab/OpenIris2/issues/144) (later) |

### The app-to-engine protocol (only `protocol` is promised)

| Surface | Version | Spec | User doc | Mark | Fixture |
|---|---|---|---|---|---|
| Every command not marked stable; the `changed` and `images` notifications | `protocol` 1 (`remote.hello`; the app compares it with its own before sending anything else and refuses an engine of another, naming both: `RemoteClient`, #66) | [ENGINE-SPEC 5](spec/ENGINE-SPEC.md#5-the-interface-protocol) | [remote.md](remote.md#notifications) | changing | none |

### What a recording keeps

The five text files have **one version integer between them**, `openiris2_recording`, written once in the sidecar ([file-formats.md](file-formats.md)) and
1 for the format as it is now (the frame x forward, y right, z down; the conventions of D520-D525). A reader checks it first and refuses a
number newer than it knows, naming both; one with no number is refused too. As long as the format only grows (a new column, key or
file) it stays 1; a break raises it and later builds still open the older ones (rule 2). That the key is called
`openiris2_recording` and is in the sidecar is **stable** (a `format` fact in `promised.txt`), and so are the keys and columns the
text files promise ([D535](decisions/535-the-recordings-text-files-promise-their-keys-and-columns.md); a name, never a value or a
text, in `promised.txt` as `format  recording.<file>`); the rest of each file stays `changing`. The binary files keep their own versions (the calibration record, shared memory, `.oivid`).

| Surface | Version | Spec | User doc | Mark | Fixture |
|---|---|---|---|---|---|
| `_samples.tsv`: the columns, from the outputs | `openiris2_recording` 1: the one number of the five text files, in the sidecar | [SPEC 15.3](spec/SPEC.md#153-data-files) | [The recording folder](manual/user/recording-folder.md#the-samples), [file-formats.md](file-formats.md#samples-_samplestsv) | stable (tab-separated with a header row, `NaN` for missing, the timing columns, the columns of the stable outputs; changing: the columns of the other outputs, the geometry columns, the decimals) | [0.2](../tests/fixtures/README.md) |
| `_samples.json`, the sidecar | `openiris2_recording` 1: **its key is stable** (written once, read first; `software.version` is the program's) | [SPEC 15.3](spec/SPEC.md#153-data-files) | [The recording folder](manual/user/recording-folder.md#the-sidecar), [file-formats.md](file-formats.md) | stable (the top-level keys `software`, `session`, `started`, `finished`, `host_time_zero`, `time_zero`, `conventions`, `source`, `columns`, `record`, `outputs`, `calibration_record`, `summary`; changing: the others and what is inside `settings`, `plugins`, `analysis`) | [0.2](../tests/fixtures/README.md) |
| `_events.tsv` | the same number (`openiris2_recording`, in the sidecar) | [SPEC 15.3](spec/SPEC.md#153-data-files) | [The recording folder](manual/user/recording-folder.md#events-and-marks), [file-formats.md](file-formats.md#what-the-pipeline-found-_eventstsv) | stable (its seven columns, in order; changing: the event types and the fields of `data`, `message`) | [0.2](../tests/fixtures/README.md) |
| `_frames.tsv` | the same number | [SPEC 15.2](spec/SPEC.md#152-frame-accounting) | [The recording folder](manual/user/recording-folder.md#frames-and-videos), [file-formats.md](file-formats.md#frame-timing-_framestsv) | stable (its twelve columns, in order) | [0.2](../tests/fixtures/README.md) |
| `_log.jsonl` (the keys; the `message` texts are not interface) | the same number | [SPEC 19.1](spec/SPEC.md#191-log) | [The recording folder](manual/user/recording-folder.md#events-and-marks), [file-formats.md](file-formats.md#the-log-_logjsonl) | stable (its keys (`time`, `level`, `category`, `thread`, `message`, `frame`, `host_time`, `data`); changing: the category names and `data`) | [0.2](../tests/fixtures/README.md) |
| `.oivid`, raw frames (gray 8-bit only) | 1 (`OIVID001`) | [SPEC 15.4](spec/SPEC.md#154-video) | [file-formats.md](file-formats.md#raw-frames-oivid) | changing (#88; AVI is the default, #89) | none |
| Standard videos `.avi`, `.mkv`, `.mp4` (the rule: frame i is row i of `_frames.tsv`) | none | [SPEC 15.4](spec/SPEC.md#154-video) | [The recording folder](manual/user/recording-folder.md#frames-and-videos), [file-formats.md](file-formats.md#standard-videos-avi-mkv-and-mp4) | changing | [0.2](../tests/fixtures/README.md) (the `.avi` only: the engine reads no other) |
| `_shapes.bin` | gone: removed (#40, #87) | | | gone | |

### What a person keeps

| Surface | Version | Spec | User doc | Mark | Fixture |
|---|---|---|---|---|---|
| Calibration record `<name>_calibration.json` | `openiris2-calibration` 9 (`calibration_file.cpp`; any other is refused; 8 named the gaze calibrations, their settings and the regression's model before each calibration said its method (`oi.gaze.eye_model`, `oi/gaze/regression_model`), [D553](decisions/553-a-calibration-is-one-component-the-split-is-dropped.md); 7 also named outputs before an ID had its family (`oi/eye/model`: the models, the steps' inputs), [D545](decisions/545-every-id-has-three-parts-who-family-what.md); 6 also named components and their settings before an ID had three parts; 5 also had the earlier frame) | [PLUGINS-SPEC 8.7](spec/PLUGINS-SPEC.md#87-the-calibration-record) | [The recording folder](manual/user/recording-folder.md#the-calibration), [file-formats.md](file-formats.md#the-calibration-record-json) | changing (the rig keys wait for #72, #73) | [0.2](../tests/fixtures/README.md) |
| Profile (`openiris2_profile`): the source, the step lists, the settings by path | `openiris2_profile` 6 (required when a profile loads; a profile of another version is refused; 5 named the gaze calibrations and their settings before each said its method (`oi.gaze.eye_model`, `calibration.gaze.eye_model.*`), [D553](decisions/553-a-calibration-is-one-component-the-split-is-dropped.md); 4 also named its source by a name of its own, with the source's settings at `source.<that name>.`, before a source was a component, [D545](decisions/545-every-id-has-three-parts-who-family-what.md); 3 also named outputs before an ID had its family, in the steps' `inputs` and the record list; 2 also named components and their settings before an ID had three parts; 1 also had its rig in the earlier frame) | [SPEC 13.1](spec/SPEC.md#131-profiles) | [Set up a profile](manual/user/profiles.md): what it holds, how to make, share and switch one (the file's keys are not written down yet) | changing (the rig keys wait for #72, #73; the step lists are candidates, #92) | [0.2](../tests/fixtures/README.md) |
| Settings file of `settings.save` and `settings.load` | `openiris2_settings` 1 (a file of another version is refused; a bare map of values, a profile's `settings`, loads too and has none) | [SPEC 13.1](spec/SPEC.md#131-profiles) | [remote.md](remote.md#json-rpc-over-tcp) | changing | [0.2](../tests/fixtures/README.md) |
| Eye model database `populations/*.json`, and a plugin's | `openiris2_eye_models` 2 (version 1 is refused) | [PLUGINS-SPEC 8.5.4](spec/PLUGINS-SPEC.md) | [populations/README.md](../populations/README.md) | changing | [0.2](../tests/fixtures/README.md) |

### The clients

| Surface | Version | Spec | User doc | Mark | Fixture |
|---|---|---|---|---|---|
| `clients/python/openiris2.py` (JSON-RPC, UDP, shared memory) | none: follows `api` and shared memory 2 | [SPEC 14.2](spec/SPEC.md#142-protocols) | [the clients](manual/user/clients.md#python), [remote.md](remote.md#json-rpc-over-tcp) | changing (thin wrappers) | none |
| `clients/matlab/OpenIris.m` | none: follows `api` | [SPEC 14.2](spec/SPEC.md#142-protocols) | [the clients](manual/user/clients.md#matlab), [remote.md](remote.md#json-rpc-over-tcp) | changing (thin wrapper) | none |
| `clients/c/openiris2_shm.h` (shared memory) | 2 (`OISHM002`) | [SPEC 14.2](spec/SPEC.md#142-protocols) | [the clients](manual/user/clients.md#shared-memory-from-c-and-python), [remote.md](remote.md#shared-memory) | changing (follows shared memory) | none |

### What plugins declare, and what the numbers mean

| Surface | Version | Spec | User doc | Mark | Fixture |
|---|---|---|---|---|---|
| Output definitions: `docs/outputs/**.json` and a plugin's `outputs/` | none per file; each has a `status` | [PLUGINS-SPEC 11.1](spec/PLUGINS-SPEC.md#111-output-definitions) | [outputs/README.md](outputs/README.md) | changing, a file at a time: each file's `status` says stable ([outputs/README.md](outputs/README.md) tags them) | [0.2](../tests/fixtures/README.md) |
| Components: ID, what it reads, produces and signals, its settings | none | [PLUGINS-SPEC 18](spec/PLUGINS-SPEC.md) | [plugins.md](plugins.md) | changing, a component at a time (one list of steps, #7; 18.12): `components.describe` gives each one's `mark`, and five are stable (above, *A stable component*) | none |
| Meaning: units, axes, signs, the clock, the status names, the event types (the sidecar's `conventions`) | none | [SPEC 9](spec/SPEC.md#9-coordinate-conventions) | [file-formats.md](file-formats.md) | changing (#85, #57) | none |
