# Fixtures: files from a release that later builds must still open

A **fixture** is a file of each format that one release's engine wrote, kept as it was. `tests/test_fixtures.cpp` opens
every one of them with the real reader on every run (`ctest -L quick`), so a build that stops reading a file an earlier
release wrote fails a test. They are the proof behind rule 2 of [docs/interfaces.md](../../docs/interfaces.md): *an
incompatible change gets a new integer version, and later builds still open the older one*
([#63](https://github.com/ocular-motor-lab/OpenIris2/issues/63): a recording from the first release still opens in the last).

**Not opened since D626:** the calibration record and the eye model database are marked `changing`, and a recording is opened with its
calibration record. When both went up a version (record 10, database 3) the 0.2 files stayed here as they were and no test opens the
0.2 recording, record or database any more; the rows below say so. The Python client's test still reads the 0.2 sidecar, and the
channels, profile, settings and output definition fixtures are opened as before.

`tests/data/golden` is another kind of test: it checks what this build computes today, and is rewritten when a result changes
on purpose. A fixture is never rewritten.

## The rules

1. **A release's folder is never edited, added to or made again after the release's tag.** `manifest.json` has the hash of every
   file, and the test fails, saying so, when one differs or a file is added. `.gitattributes` keeps git from changing line endings.
   *Before* the tag, a folder is made again when a format it holds changes first: it is not a release's yet.
2. **A format's version goes up, a new folder is added.** Run `scripts/make-fixtures.py` for the new tag into `tests/fixtures/<tag>`
   and keep the old folder. The old files must still open: the reader keeps its way for each version below its own. The
   test then opens both.
3. **They are made by the engine, not written by hand.** `scripts/make-fixtures.py` runs `openiris2-serve` on the synthetic eyes
   (no camera) in a neutral working folder, so no name or path of the computer that made them is in the files. It refuses an engine
   that is not a clean build of the checkout's commit, and a folder that exists.
4. **What a fixture must still say** is in its `manifest.json` (`expect`: the version integers, the counts, the columns a release
   promised, a few values), read when it was made with plain Python and not with the readers the test checks. A later build may
   add (a column, a key, a setting); it may not take away what the file says.

## What each release's folder holds

| Folder or file | Format (version) | Opened by |
|---|---|---|
| `recording/<participant>_session_<date-time>/` | the recording folder: `_samples.tsv`, the sidecar `_samples.json`, `_events.tsv`, `_frames.tsv`, `_log.jsonl` (`openiris2_recording`), and the camera videos as uncompressed `.avi` | `read_sidecar`, `read_recorded_session`, `read_frames_tsv`, `playback.open`, `processing.run` (reprocessed as recorded), the Python client's `read_sidecar`; the text files read as the manual shows a person (not opened since D626) |
| `recording/…/session_calibration.json` and `regression_calibration.json` | the calibration record (`openiris2-calibration`): the first is the eye model's, kept by the recording, the second the regression's, written by `calibration.save` | `read_calibration_record`, `calibration.check`, `calibration.load` with `pipeline: use` (not opened since D626) |
| `profiles/*.json` | a profile (`openiris2_profile`), as `profile.save` writes it | `profile.list`, `profile.load` |
| `settings.json` | the settings file (`openiris2_settings`), as `settings.save` writes it | `settings.load` |
| `populations/eye-models.json` | an eye model database (`openiris2_eye_models`): the repository's file, as it was | `read_eye_model_database` (not opened since D626) |
| `outputs/core/`, `outputs/plugin/` | output definition files: `oi/pupil/center`, `oi/glints`, `oi/eye/angles` (stable, in the core) and a plugin's own in its `outputs/` folder (0.2: the DPI plugin's `dpi/p4`, since moved into the core as `oi/p4`; later releases: the smoothing plugin's `smoothing/gaze`), as the repository's files were | `openiris_outputs_gen`, the build's reader of definition files (with and without `--plugin`) |
| `manifest.json` | the tag, the commit and engine that made them, the command, the hash of each file, what each must still say | `tests/test_fixtures.cpp` |

Not here, on purpose: `.oivid` (marked changing, and `*.oivid` is not in git), `.mkv` and `.mp4` (made and read by ffmpeg, not by the
engine), the live channels (not files: [below](#the-live-channels), in `channels/<release>/`; Lab Streaming Layer is not in yet), and
every surface the ledger in [docs/interfaces.md](../../docs/interfaces.md) marks `none`.

The samples and events files have no reader in the engine (it writes them; people's scripts read them), so the test reads them as the
manual shows and checks that the columns a release promised are still the start of what this build writes, and that reprocessing the
release's recording gives them again. Everything is synthetic: no person's data, and the repository's license covers it.

## 0.2

| | |
|---|---|
| Made | 2026-12-01 |
| Commit | `ca985c622d26990b21611c732d2e79482deebd5e`, built clean (`0.1.0+ca985c6`: made before the version went to 0.2.0, so the files say 0.1.0) |
| Command | `python3 scripts/make-fixtures.py --serve <that build>/bin/openiris2-serve --out tests/fixtures/0.2` |
| Size | 6.4 MB, of which 5.4 MB are the two videos (320 × 240, 32 frame sets at 100 Hz, uncompressed); 2.7 MB compressed in git (the sensor noise of the synthetic frames does not compress: the videos are 45 %) |
| Holds | 32 frame sets and 31 samples (the first frame set was still being processed when recording started, so it has a frame and no sample), a mark, one saccade event, a log of 7 lines, two calibration records of one grid run each |
| Versions | `openiris2_recording` 1, `openiris2-calibration` 9, `openiris2_profile` 6, `openiris2_settings` 1, `openiris2_eye_models` 2 |

Two calibration records, because the two stable calibrations write different models; a standalone copy of the eye model's would be the
recording's own file again (the same writer), so there is none. The profile was saved by `profile.save` before any other calibration was
used (a profile saved after another calibration keeps that one's settings too, which load back as unknown).

## The live channels

JSON-RPC, the notifications, UDP and shared memory are not files, so their fixture is what a release's engine *sent*: the requests of the
scripts' API with the reply each got, the notifications, one UDP datagram, and the bytes of the shared-memory channel
([#138](https://github.com/ocular-motor-lab/OpenIris2/issues/138), D570).
`scripts/channel_fixtures.py check` replays them against `openiris2-serve` of the build under test, on an engine of its own (its own home
folder, ports and shared-memory name), and `ctest` runs it: `channels: a stable reply, notification, datagram and the shared memory keep what
each release sent` (about 4 s, `quick`) and `channels: the replies of a calibration run keep what each release sent` (about 10 s, `full`).
Both are registered where Python 3 is found, as the manual's tests are.

Rules 1 to 4 above hold here too, with one difference: the folder is **`channels/<release>/`, next to the release's own folder**, because
`0.2/` is closed by its manifest (a file added to it fails `test_fixtures.cpp`). `channels/<release>/manifest.json` has the hash of each
file and the same checks.

**What "the same reply" means.** For each recorded reply, every key the release sent must still be there with the same JSON type (number,
string, boolean, object, array; integers and floats are both numbers). A recorded null matches anything, and a scalar that comes back
null still passes (not measured), but an object or an array must stay one. An array is compared by its first element. Values, times,
folders and counts are never compared, so the files hold only types: no name or path of the computer that made them. An error is compared by
its code. **A new field passes**; a field that is gone, or a type that changed, fails with the file, the step, the command and the field.
A reply that must lose a field gets a new `api` number and a new folder for the release that brings it (rule 2); the old folder still passes.

**What a shape leaves out**, each by what the ledger says ([docs/interfaces.md](../../docs/interfaces.md)), in `ONLY`, `DROP`, `UNTYPED` and
`FREE` of the script:

| Reply | Only this counts | Why |
|---|---|---|
| `status`, and the `status` notification | `state`, `recording`, `recording_folder`, `recording_started`, `recorder`, `latency_ms`, the four `*_rate_hz`, `playback`, `seekable`, `paused`, `position`, `frame_count`, `clients`, `now` | `remote.md` names these; the other 21 of its 38 top-level fields are engine statistics (`pool`, `threads`, `camera_gaps`…) that stay free to change. The PI's choice, #138 |
| `settings.describe` | `settings[]`: `path`, `type`, `units`, `default` (that it is there, not its type: it is a number or a string by the setting), `live` | the ledger's seven fields; `test_interfaces.cpp` checks them by their values |
| `calibration.status`, `.start`, `.stop` | everything but `shown_by`, `pass`, `passes`, `result.estimate` | the ledger marks them changing (#4, #5) |
| `remote.subscribe` | everything but `changes` and `images` | the `changed` and `images` notifications are the app-to-engine protocol |
| `calibration.load` | `file`, and that `models` is an array | its entries are those of `models.list`, a command that is not stable |

A UDP datagram and the shared-memory fields are promised whole, and `make` refuses a key that is not a column of a stable output (or a timing
column), so a changing output cannot get into them.

| File | What it holds | How it is replayed |
|---|---|---|
| `jsonrpc.json` | 48 steps: the framing and the four error codes, `remote.hello`, `remote.commands`, and 25 of the 28 stable commands (the others are in `calibration.json`), with the replies' shapes; the shape of each of the four notifications (`event`, `sample`, `settings`, `status`, merged over all that came) | every step sent to a fresh engine; each reply conformed; every notification of those four conformed, and each must come |
| `udp.json` | `remote.udp`, `tracking.start`, one datagram (25 keys), `remote.udp` off | the datagram is received on a socket of the test |
| `shm.bin`, `shm.json` | the written 262 kB of the 16.8 MB `openiris2_samples` segment (header, 25 field names, 56 records; the rest is zeros), what its header and three of its records hold read with plain `struct`, and the status codes of the release's Python client | the segment is made again from the bytes, read by this build's **Python client** and **C header** (compiled as C99, `-Wall -Werror`: if there is no C compiler it says so and goes on without it); then the engine under test writes its own channel, which the same readers open, and every field the release wrote must be there |
| `calibration.json` | 22 steps: `calibration.start` to its end, `.status` during and after, `.save`, `.stop`, `.load`, a run stopped | `full`: a calibration run takes about 10 s |

### 0.2 (channels)

| | |
|---|---|
| Made | 2026-12-01 |
| Commit | `e2d4b999c54bc2e9c1d9e81195e4261e5cd41e3c`, the tag `v0.2.0`, built clean (`0.2.0+e2d4b99`) |
| Command | `python3 scripts/channel_fixtures.py make --serve <that build>/bin/openiris2-serve --tag v0.2.0 --out tests/fixtures/channels/0.2` (a clean build of the tag: `git worktree add --detach <scratch>/engine v0.2.0`, then `cmake` with `-DOPENIRIS_BUILD_TESTS=OFF -DOPENIRIS_BUILD_APP=OFF` and `ninja openiris2-serve`; it refuses an engine that is not, and a folder that exists) |
| Size | 287 kB (the shared memory's bytes are 262 kB of it) |
| Covers | all 28 stable commands (`make` refuses a transcript that leaves one out), `remote.hello`, `remote.subscribe`, `remote.udp`, `remote.commands`, the error codes `-32700`, `-32600`, `-32601`, `-32000`, the notifications `event`, `sample`, `settings`, `status`, UDP, shared memory version 2 |

**Not covered, on purpose:** Lab Streaming Layer (it needs liblsl, and a build without it, `OPENIRIS_WITH_LSL=OFF`, has no LSL test at all; the
bridge is still [#144](https://github.com/ocular-motor-lab/OpenIris2/issues/144)'s), the app-to-engine protocol and the `changed` and `images` notifications (changing), the Python, MATLAB and C clients
beyond the readers above, and Windows (the C header is compiled with `cc`, and the shared-memory test is untried there).
