# D535. The recording's text files promise their keys and columns

- **Date:** 2026-11-29
- **Who:** the PI (#63, #80: "Yes, apply" to the review's split)
- **Spec:** [file-formats.md](../file-formats.md), [interfaces](../interfaces.md), [SPEC 15](../spec/SPEC.md)
- **Follows:** [D526](526-one-version-integer-for-the-recordings-text-files.md) (the one version integer), [D533](533-the-iris-center-is-promoted-alone-the-iris-size-is-the-models.md)

**The decision.** From the 0.2 freeze the recording's text files promise a small part of themselves, which only grows; the rest stays `changing`.

- **Sidecar:** the top-level keys `openiris2_recording`, `software`, `session`, `started`, `finished`, `host_time_zero`, `conventions`, `source`, `columns`, `record`, `outputs`, `calibration_record` and `summary` (`finished` and `summary` when the recording stopped cleanly). Not promised: `plugins`, `model_files`, `files`, `settings` (its contents), `pacing`, `profile`, `analysis`, `lookaheads`, `derived_from`, and what is inside `source` beyond `cameras`.
- **Samples:** tab-separated with a header row, `NaN` for a missing value, the six timing columns, and the columns of the stable outputs. Not promised: the columns of the other outputs, the geometry columns, the decimals.
- **Events:** the seven columns, in order. Not promised: the event types, the fields in `data`, `message`.
- **Frames:** the twelve columns, in order.
- **Log:** the keys `time`, `level`, `category`, `thread`, `message`, `frame`, `host_time`, `data`. Not promised: the category names, what is in `data`, the texts.
- **How it is kept:** the lists are in `recording.hpp` and the writers and the inventory use them; `promised.txt` carries them as `format  recording.<file>` facts, a name and never a value; a test records a session and checks each file against its list.
- **Taken out:** the `_frames.tsv` reader no longer accepts a file with columns missing (it filled them in "for a file from before"): it refuses it, naming the column ([D63](063-no-backward-compatibility.md)). The doc's sidecar paragraph listed `pipeline` and `calibration` keys the code does not write; it is corrected.

**Why:** a recording from the first release must open in the last, and a reader needs to know what it can count on. The parts still moving (the other outputs, the plugins' and profile's keys) are not promised.
