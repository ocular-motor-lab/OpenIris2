# D506. While tracking, the steps are changed by making the live side's data again; the sync thread never stops and holds the frame sets meanwhile

- **Date:** 2026-11-25
- **Who:** the PI
- **Spec:** [SPEC 7.3](../spec/SPEC.md#73-paths-and-threads), [UI-SPEC 4](../spec/UI-SPEC.md#4-setup)

The PI, 2026-11-25, asked for the pipeline to change while tracking (see
[D425](425-steps-and-a-cameras-rotation-change.md) for the request and its UI side). The engine's side, written
in SPEC 7.3 as *Three layers, and the live side made again*: a run is *hardware* (the source and its
acquisition), *threads* and *data*. The data is what the steps run on: the steps and their state,
the sample layout and its pool, the queues after the sync thread, the window of the past. Changing
the steps, or a camera's mounting (`rotation`), while tracking makes the data again, and the camera
threads and the sync thread never stop, so there is no gap in the samples.

First form (commit d1b70be, the morning of 2026-11-25): the live threads that were paused included
the sync thread (a mark in the ingest queue stopped it; what was queued was processed first). The
cameras kept grabbing into the ingest queue, which held what came meanwhile (64 frames or more), and
frame numbering went on. The spec said of the steps' state: *"Every step's state starts again (a
later refinement: keep the state of the ones left alone)"*.

Refined the same day (commit 22dfd92, "gapless"): rebuilding no longer stops sync. From the moment a
rebuild starts, sync puts each frame set it makes in a held list (it sets `holding_` under the lock
it puts sets under, so a set is the old live thread's or held, never lost); the old live thread
processes what is queued and ends; the new one replays the held sets in order, then takes what sync
delivers. Every frame set becomes a sample in order, with its sequence number (a test with offline
pacing checks that the sequence numbers stay consecutive across two edits); the rebuild only delays
the samples by the time it takes. A rotation change still drops the sets with frames of the old
mounting: a frame says by which rotation it was turned, and that is the one change that drops, by
what the images are. The run's views go to sync through a locked copy. The same refinement settled
the step's state, by the PI: *carrying it over isn't needed*, so every step's state starts again
(echoing what the PI said of the rotation, in the UI entry: *"it would never ever happen that you
would change the rotation or the mirroring and expect to carry over a calibration"*).

Refined again on 2026-11-26 (commit 5b824b6): after the live side is made again, the new live thread
replays the held sets, and sync goes on holding sets until a replay finds none. Offline, with
cameras faster than the steps take frame sets, that never happens, so a second change made during
the replay (a change a moment after another) waited, in `join_live_side`, for as long as the run
lasted. That showed as the test *steps change while tracking offline ... (gapless)* failing, or
hanging to its watchdog, whenever the computer was busy (also on main). A replaying live thread now
stops when the live side is being paused again (`pausing_`) and puts what it has not taken back in
front of the sets held since: in order, none lost. Checked with a test that makes the same change six
times in a row against cameras faster than a live path made slow, with the samples' sequence checked
for gaps: on the old code it ran into its 60 s watchdog; the gapless test, run beside tests that
load the computer, passed 6 times in 6 (it failed 2 in 5 before).

Not while recording or while a calibration runs (they keep what they run on; refused with why,
[D250](250-nothing-changes-while-a-recording-records.md)), nor when a step's use of color changes what the
cameras send, nor when the steps don't fit together (the run goes on as it was). A camera's mounting
or mirror changed by a person forgets the models and turns the eyes' regions with the image.
