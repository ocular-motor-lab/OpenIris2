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
   tracking, recording, `event.add`, settings get and set, profiles, `calibration.start`, `.stop`,
   `.status`, `.save`, `.load`, the subscriptions and the data channels. The **app-to-engine
   protocol** is everything else in `remote.commands` (marked changing): only the `protocol`
   integer of `remote.hello` is promised, and an app and an engine must have the same one.
5. The plugin binary interface (`OI_PLUGIN_API_VERSION`) is not a surface: plugins are rebuilt for
   each OpenIris 2 version. What a plugin *declares as data* (outputs, settings, components, profiles)
   is.

Not interface: the app's screens, the texts of the log's `message` fields, the settings under `ui.`,
debug images.

## Three places to look

| What | Where | Made by |
|---|---|---|
| **Everything**, every command, setting, output and component with its mark and counts | `openiris2-serve --interfaces` (printed, not kept) | the engine: what it describes about itself |
| **What is promised** by the engine's stable items, one fact per line | [`interfaces/promised.txt`](interfaces/promised.txt) | the engine, checked by `tests/test_interfaces.cpp` |
| **Files and channels**, below | this page | by hand |

A **mark** is `stable` or `changing`, and the default is `changing`. Where each is set:

| Item | Where the mark is set |
|---|---|
| Command | `commands_.set_stable({...})` in `src/core/engine/tracker.cpp`: one list, the scripts' API. Reported by `remote.commands` as `mark`. |
| Output definition | the file's `status` ([outputs/README.md](outputs/README.md)): `stable` is stable, `draft` and `proposed` count as changing. |

A **fact** is the smallest thing that can be added or taken away, for example `command  tracking.start`
or `command  tracking.start  state  idle`. `promised.txt` holds the facts of the stable items, and
the test compares it with the engine in two ways:

- A fact in the file that the engine no longer has is a **break**: the test fails. Restore it, or, for a
  break the project decides on, give the change a new integer version (rule 2) and edit the file by hand.
- A stable fact the file does not have is **new**: the test fails until
  `OI_UPDATE_GOLDEN=1 build/bin/openiris_tests "interfaces*"` records it. That run only adds lines.

**To promote** an item: mark it, run the update, and commit the mark together with the lines it added.

## Files and channels

The engine cannot describe these about itself, so this is a ledger. *Version* is the integer the
file or channel carries, and where it is checked. *Fixture* is a file from the first release that
later builds must still open ([#63](https://github.com/ocular-motor-lab/OpenIris2/issues/63)).

### The scripts' API (stable)

| Surface | Version | Spec | User doc | Mark | Fixture |
|---|---|---|---|---|---|
| JSON-RPC 2.0 over TCP: the framing, `remote.hello`, `remote.subscribe`, `remote.udp`, `remote.commands`, the error codes | `api` 1 (`remote.hello`) | [SPEC 14.2](spec/SPEC.md#142-protocols), [ENGINE-SPEC 5.3](spec/ENGINE-SPEC.md#53-hello-and-what-the-engine-is) | [remote.md](remote.md#json-rpc-over-tcp) | stable | #63 |
| The commands marked stable | by name: [`promised.txt`](interfaces/promised.txt) | [SPEC 14.1](spec/SPEC.md#141-one-command-registry) | [remote.md](remote.md#json-rpc-over-tcp) | stable | #63 |
| Notifications `event`, `sample`, `settings`, `status` | `api` 1 | [SPEC 14.2](spec/SPEC.md#142-protocols) | [remote.md](remote.md#notifications) | stable | #63 |
| UDP: one JSON object per sample, keyed like the samples file's columns | none | [SPEC 14.2](spec/SPEC.md#142-protocols) | [remote.md](remote.md#samples-udp-and-notifications) | stable (the keys follow the outputs' marks) | #63 |
| Shared memory `openiris2_samples` | 2 (`OISHM002`, read by the C header and the LSL bridge) | [SPEC 14.2](spec/SPEC.md#142-protocols) | [remote.md](remote.md#shared-memory) | stable | #63 |
| Lab Streaming Layer, `openiris2-lsl` | none | [SPEC 14.2](spec/SPEC.md#142-protocols) | [remote.md](remote.md#lab-streaming-layer) | stable | #63 |

### The app-to-engine protocol (only `protocol` is promised)

| Surface | Version | Spec | User doc | Mark | Fixture |
|---|---|---|---|---|---|
| Every command not marked stable; the `changed` and `images` notifications | `protocol` 1 (`remote.hello`; the app does not check it yet, #66) | [ENGINE-SPEC 5](spec/ENGINE-SPEC.md#5-the-interface-protocol) | [remote.md](remote.md#notifications) | changing | none |

### What a recording keeps

| Surface | Version | Spec | User doc | Mark | Fixture |
|---|---|---|---|---|---|
| `_samples.tsv`: the columns, from the outputs | none | [SPEC 15.3](spec/SPEC.md#153-data-files) | [file-formats.md](file-formats.md#samples-_samplestsv) | changing (follows the outputs, #53) | #63 |
| `_samples.json`, the sidecar | none (`software.version` is the program's) | [SPEC 15.3](spec/SPEC.md#153-data-files) | [file-formats.md](file-formats.md) | changing | #63 |
| `_events.tsv` | none | [SPEC 15.3](spec/SPEC.md#153-data-files) | [file-formats.md](file-formats.md#what-the-pipeline-found-_eventstsv) | changing | #63 |
| `_frames.tsv` | none | [SPEC 15.2](spec/SPEC.md#152-frame-accounting) | [file-formats.md](file-formats.md#frame-timing-_framestsv) | changing | #63 |
| `_log.jsonl` (the keys; the `message` texts are not interface) | none | [SPEC 19.1](spec/SPEC.md#191-log) | [file-formats.md](file-formats.md#the-log-_logjsonl) | changing | #63 |
| `.oivid`, raw frames (gray 8-bit only) | 1 (`OIVID001`) | [SPEC 15.4](spec/SPEC.md#154-video) | [file-formats.md](file-formats.md#raw-frames-oivid) | changing (#88; AVI is the default, #89) | none |
| Standard videos `.avi`, `.mkv`, `.mp4` (the rule: frame i is row i of `_frames.tsv`) | none | [SPEC 15.4](spec/SPEC.md#154-video) | [file-formats.md](file-formats.md#standard-videos-avi-mkv-and-mp4) | changing | #63 |
| `_shapes.bin` | gone: removed (#40, work in #87) | | | gone | |

### What a person keeps

| Surface | Version | Spec | User doc | Mark | Fixture |
|---|---|---|---|---|---|
| Calibration record `<name>_calibration.json` | `openiris2-calibration` 5 (`calibration_file.cpp`; any other is refused) | [PLUGINS-SPEC 8.7](spec/PLUGINS-SPEC.md#87-the-calibration-record) | [file-formats.md](file-formats.md#the-calibration-record-json) | changing (the rig keys wait for #72, #73) | #63 |
| Profile (`openiris2_profile`): the source, the step lists, the settings by path | `openiris2_profile` 1 (checked when a profile loads) | [SPEC 13.1](spec/SPEC.md#131-profiles) | not written yet | changing (the rig keys wait for #72, #73; the step lists are candidates, #92) | #63 |
| Settings file of `settings.save` and `settings.load` | `openiris2_settings` 1 (not checked on load) | [SPEC 13.1](spec/SPEC.md#131-profiles) | [remote.md](remote.md#json-rpc-over-tcp) | changing | #63 |
| Eye model database `populations/*.json`, and a plugin's | `openiris2_eye_models` 2 (version 1 is refused) | [PLUGINS-SPEC 8.5.4](spec/PLUGINS-SPEC.md) | [populations/README.md](../populations/README.md) | changing | #63 |

### What plugins declare, and what the numbers mean

| Surface | Version | Spec | User doc | Mark | Fixture |
|---|---|---|---|---|---|
| Output definitions: `docs/outputs/**.json` and a plugin's `outputs/` | none per file; each has a `status` | [PLUGINS-SPEC 11.1](spec/PLUGINS-SPEC.md#111-output-definitions) | [outputs/README.md](outputs/README.md) | each file's `status`; none is stable yet | #63 |
| Components: ID, what it reads, produces and signals, its settings | none | [PLUGINS-SPEC 18](spec/PLUGINS-SPEC.md) | [plugins.md](plugins.md) | changing (one list of steps, #7; 18.12) | none |
| Meaning: units, axes, signs, the clock, the status names, the event types (the sidecar's `conventions`) | none | [SPEC 9](spec/SPEC.md#9-coordinate-conventions) | [file-formats.md](file-formats.md) | changing (#85, #57) | none |
