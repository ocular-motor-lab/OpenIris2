# D474. Offline, no camera runs ahead of the slowest by more than the pool can hold: half the pool for the waiting frames

- **Date:** 2026-11-16
- **Who:** Claude, fixing a stall in the offline replay
- **Spec:** [SPEC 7.2](../spec/SPEC.md#72-frame-pool)

Offline, nothing paces the cameras, so a faster camera would grab frames as fast as it can while the
sync thread waits for the slowest camera's partners; the frames it grabs hold pool frames until their
partners arrive. Each camera therefore runs at most a **lead** of frames ahead of the slowest, and
the lead is taken from the pool: pool / (2 x (cameras - 1)), between 1 and 16. The frames waiting in
sync for the slowest camera hold at most half the pool; the other half is for the slowest camera and
the frame sets on their way. Two cameras, and six cameras at 30 Hz (a 180-frame pool), keep the
largest lead, 16; six cameras with the smallest pool (64 frames) get 6. The pool's size is
unchanged (a bigger pool alone would not help where it reaches its 1 GB limit).

How it came about. The first rule, from the first build (2026-11-08, commit 8f6af17), was a fixed
lead of 16 frames: *"Keep offline cameras within 16 frames of each other: one camera could starve the
other of pool frames and its frames were dropped unpaired"*. That worked for two cameras. On
2026-11-16, replaying a six-camera recording as fast as possible stalled one run in ten to twenty
under load, after 0 to 3 frame sets: five cameras 16 frames ahead hold 80 frames in sync. A recording
that had lost frames (about 13 Hz a camera) gets a 76-frame pool, so when one camera started late the
others took every frame, and it waited for a free one for ever, with every other camera waiting for
it. The spec's sentence said it: *a six-camera recording that had lost frames, replayed with a
64-frame pool, stalled this way*.

Checked with a test: six cameras at 1 Hz (pool 64), camera 0 late with every frame. It finishes in
0.2 s with the others holding at most 30 frames; with the old lead it stalls every time after one
frame set, 63 frames held. Under 12 busy loops, the 21-set six-camera recording that stalled: 3 of
30 replays stalled before, 40 of 40 finish now (commit 299b696).
