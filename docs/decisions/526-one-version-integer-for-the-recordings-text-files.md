# D526. One version integer for a recording's text files, in the sidecar

- **Date:** 2026-11-28
- **Who:** the PI
- **Spec:** [SPEC 15.3](../spec/SPEC.md#153-data-files), [file-formats.md](../file-formats.md), [interfaces.md](../interfaces.md)

**The decision** (the PI, 2026-11-28, issue #63, after the plan was put in front of them with an example: "Sounds good"): the five text files of a recording folder (`_samples.tsv`, the sidecar `_samples.json`, `_events.tsv`, `_frames.tsv`, `_log.jsonl`) have **one version integer between them**, written once, in the sidecar, as **`openiris2_recording`**. It is **1** for the format as it is after the 0.2 conventions (the frame x forward, y right, z down, D520-D525).

- **A reader checks it first** (playback, reprocessing, `openiris2-process`, `openiris2-convert`, the Python client's `read_sidecar`) and refuses a number newer than it knows, naming both: *this recording is format version 2, newer than the version 1 this build of OpenIris 2 reads*. A sidecar with none (a recording from before it existed, whose conventions were the earlier ones) and a value that is no whole number from 1 are refused too, each saying what is wrong.
- **The rule:** as long as the format only grows (a new column, a new key, a new file, a new status value) the number stays and a reader ignores what it does not know; a change that would break a reader raises it, and later builds still open the older one (the reader keeps a way for each number below its own).
- **The name** follows the other JSON files' (`openiris2_profile`, `openiris2_settings`, `openiris2_eye_models`): `openiris2_` and what it is the version of. That the key has this name and is in the sidecar is **stable** (a `format` fact in `promised.txt`); the number is not a fact, because it rises for a break. The files stay `changing` until each is decided (#53).
- **The binary files keep their own versions:** the calibration record's (6), the shared memory's (2), `.oivid`'s (changing).

**Not taken:** a version integer in each file (five numbers to keep in step, and the TSV files would need a comment line or a column for it, which every reader that reads the file by name would have to skip); the program's version (`software.version`) as the format's (it changes with every release, the format does not); accepting a recording with no number as version 1 (they are not: the conventions changed while 0.2 was built, and there is no compatibility to keep before the freeze).
