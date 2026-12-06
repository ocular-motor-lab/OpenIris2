# D616. The live path is fed from a short line of the newest sets (`engine.live_lag`), not one slot

- **Date:** 2026-12-05
- **Who:** the PI, with Claude
- **Spec:** [SPEC 7.1](../spec/SPEC.md#71-overview), [SPEC 7.3](../spec/SPEC.md#73-paths-and-threads)
- **Related:** [D429](429-live-threads-spin-before-sleeping.md), [D47](047-a-slow-stage-runs-inline-like.md)

**What the PI saw** (Details > Engine, a 1000 Hz synthetic-eyes profile that was recording, on a Mac loaded by
other builds): *Live skipped* 166 (0.2 %) with the pipeline's median at 0.2 ms, nothing lost by the cameras and every
set recorded. "A skipped live frame is a frame the live pipeline never processed: it should be zero when the pipeline is
fast enough. Isn't there a buffer?" ("I don't want drops most of the time.")

**Why it happened.** The sync thread gave the live thread each frame set through a mailbox of **one slot**: a set
the live thread had not taken when the next arrived was replaced, and counted. At 1 kHz a new set comes every 1 ms, so
one wake-up of the live thread later than that (a loaded machine, a busy core) cost a set, whatever the pipeline's own
speed. The other places had room: the pool (1 s of frames), the recorder's line (long, so a slow disk costs nothing), the
sync thread's pending frames. Only the last hand-off had none. The frames themselves never moved: a frame set holds
pointers to the pool's frames, so a longer line costs no copies and no memory but the pool frames it keeps out for a while.

**The decision.** The mailbox is a line of the newest `N` sets, the oldest first, that never makes the sync thread wait.
When it is full the oldest set goes (counted as *Live skipped*). `N` is one plus the sets that fit in the lag allowed:
`N = 1 + floor(engine.live_lag × the cameras' rate)`, at most a quarter of the pool's frames per camera (so queued sets can
never starve the cameras). The setting `engine.live_lag` is in seconds (D523), 0 to 0.25, and **0 is the old one slot**, for
gaze-contingent work that wants no late sample. The default is 20 ms (21 sets at 1 kHz). A late live thread finds the sets it
missed and processes them in order, each late by the time it waited and with its own camera time, so the data is whole and
timed right; the cost is latency after a hiccup instead of a gap, and *Latency* in Details shows it (99.9 % and max
rise). A rebuild of the live side (pause) takes every waiting set, in order, into the held ones. Offline is as before: a
line of 8 sets with a blocking push, so no set is skipped.

**Not taken.**

- *A guarantee of no skip.* Real time cannot wait for the live thread: the sync thread would stall, the cameras would pile
  up in the pool and frames would be lost from the recording too. The line is room for hiccups; an overload that lasts fills
  any line.
- *One queue read by both the recorder and the live thread.* Nothing about the skips needed it, and it would tie the two
  paths together; the copy it would save is a few pointers and counters a set.
- *A second counter for sets that waited.* The latency window already shows them, and *Live skipped* keeps its meaning:
  sets the live path was too late for.
- *Changing the warning* (*Live: skipping N %* from 0.5 %): it now means what it should, an overload past the lag allowed.

**Measured** (`openiris2-bench`, 1000 Hz, two synthetic cameras, real time, on a Mac shared with other sessions' builds; the
machine's load average was 3 to 9). Two ways, because one run says little here:

- *Where the waits are.* Four runs of 60 s with a line of 0.25 s, so that nothing was skipped (`--waits`, which counts
  the frame sets that waited more than X for the live thread; the old one slot would have skipped about those that waited more
  than a period). Each figure is the least to the greatest of the four runs:
  more than 1 ms 1.05 to 1.67 % of the sets; 2 ms 0.64 to 1.31 %; 5 ms 0.42 to 1.09 %; 10 ms 0.30 to 0.98 %; **20 ms 0.12
  to 0.80 %**; 50 ms 0 to 0.51 % (zero in three runs); 100 ms 0 to 0.095 %. The latency's median stayed 0.456 to 0.461 ms: a longer
  line costs nothing when no set waits. The waits come in bursts, a thread that stands still for 10 to 100 ms (the biggest burst of
  the four runs held 304 sets back by more than 50 ms), so a short lag takes the most and the last part needs a long one.
- *Old build and new, alternated* (three rounds of 20 s each, skipped sets of about 20 000; the load differed from run to run,
  so only the order within a round says anything): the old build 562, 968 and 164; the new at lag 0 (the same as the old) 355, 335 and 7;
  5 ms 168, 68 and 2; 10 ms 55, 18 and 0; 20 ms 0, 72 and 97; 50 ms 0, 55 and 70. A few ms take most of the skips in every round; the
  runs at 20 and 50 ms that skipped had a long burst in them (their 99th-percentile latency was 16 to 35 ms): most likely
  the machine's, as the waits above show bursts of that size in a run of their own, but the alternation cannot say.

What is not known: the figures are from a loaded machine; on the reference machine, idle, the bursts are rarer and a smaller lag
would do, but it was not measured. The default of 20 ms is a choice between the 10 ms line (skips about a third to a half as often as one
slot would have, by the waits) and the 50 ms line (rarely skips, and holds a sample back by up to 50 ms); a user of gaze-contingent control sets 0.
The *Latency 99.9 %* mark (green under 2 ms) turns amber or red more often than it did, because the late sets now count in it
where the skipped ones did not.
