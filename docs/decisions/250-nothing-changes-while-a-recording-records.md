# D250. Nothing that defines a recording's data changes while it records

- **Date:** 2026-11-23
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.7](../spec/PLUGINS-SPEC.md#87-the-calibration-record)
- **Was cited as:** PLUGINS-SPEC 8.7 decision 2 (before the log)

The question was how a recording copes with calibrations that run, load, reset or change while it records: replay the changes (the sidecar kept the models in effect at the start and each change as an event, and every run during the recording was written to the session's `calibrations/` as it ended, so playback could replay the session, SPEC 16.2), or forbid them. The PI, 2026-11-23: *"I lean towards locking"*. The same day the PI worried that the abstraction had "too many things linking to each other", and the rule of the consolidation was one owner per fact.

So no procedure starts, no calibration loads, no model resets, no camera is calibrated and no `rig.*` setting changes while recording: `calibration.start`, `calibration.load`, `models.reset`, `cameras.by_iris` and `cameras.by_target` are refused; every setting declares the busiest state it can change in (its `live` level: idle, tracking or recording, replacing the bare `dynamic` flag; the rig's settings change while tracking at most, [SPEC 13.4](../spec/SPEC.md#134-applying-and-logging-changes)); and a recording doesn't start while a procedure runs. A recording's models are then the ones in effect when it started, for every frame, so its calibration record says what its data was made with and nothing is replayed: playback's model-change replay and the session's copy of the runs went with it (commit 817b9e8, 2026-11-23), and the log rework no longer had to carry model changes.

Parked: drift correction, which may become a per-frame output like the slip, not a change to a model; and recording a calibration (the targets shown, the fit after it stops), which is a session of its own, open. Related: [D268](268-the-calibration-record.md) (the record that holds what the models were).

Revises [D432](432-replays-use-the-recordings-own-models.md): a recording is replayed with the models in effect when it started, for every frame, no longer with each fit and reset made during the session.
