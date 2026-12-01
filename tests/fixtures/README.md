# Fixtures: files from a release that later builds must still open

A **fixture** is a file of each format that one release's engine wrote, kept as it was. `tests/test_fixtures.cpp` opens
every one of them with the real reader on every run (`ctest -L quick`), so a build that stops reading a file an earlier
release wrote fails a test. They are the proof behind rule 2 of [docs/interfaces.md](../../docs/interfaces.md): *an
incompatible change gets a new integer version, and later builds still open the older one*
([#63](https://github.com/ocular-motor-lab/OpenIris2/issues/63): a recording from the first release still opens in the last).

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
| `recording/<participant>_session_<date-time>/` | the recording folder: `_samples.tsv`, the sidecar `_samples.json`, `_events.tsv`, `_frames.tsv`, `_log.jsonl` (`openiris2_recording`), and the camera videos as uncompressed `.avi` | `read_sidecar`, `read_recorded_session`, `read_frames_tsv`, `playback.open`, `processing.run` (reprocessed as recorded), the Python client's `read_sidecar`; the text files read as the manual shows a person |
| `recording/…/session_calibration.json` and `regression_calibration.json` | the calibration record (`openiris2-calibration`): the first is the eye model's, kept by the recording, the second the regression's, written by `calibration.save` | `read_calibration_record`, `calibration.check`, `calibration.load` with `pipeline: use` |
| `profiles/*.json` | a profile (`openiris2_profile`), as `profile.save` writes it | `profile.list`, `profile.load` |
| `settings.json` | the settings file (`openiris2_settings`), as `settings.save` writes it | `settings.load` |
| `populations/eye-models.json` | an eye model database (`openiris2_eye_models`): the repository's file, as it was | `read_eye_model_database` |
| `outputs/core/`, `outputs/plugin/` | output definition files: `oi/pupil/center`, `oi/glints`, `oi/eye/angles` (stable, in the core) and `dpi/p4` (a plugin's own, in its `outputs/` folder), as the repository's files were | `openiris_outputs_gen`, the build's reader of definition files (with and without `--plugin`) |
| `manifest.json` | the tag, the commit and engine that made them, the command, the hash of each file, what each must still say | `tests/test_fixtures.cpp` |

Not here, on purpose: `.oivid` (marked changing, and `*.oivid` is not in git), `.mkv` and `.mp4` (made and read by ffmpeg, not by the
engine), the live channels (JSON-RPC, notifications, UDP, shared memory, LSL: not files; their transcripts are a later issue), and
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
