# D512. AVI is the default camera video format; `.oivid` stays as a choice and is marked changing

- **Date:** 2026-11-26
- **Who:** the PI
- **Spec:** [SPEC 15.1](../spec/SPEC.md#151-session-folder), [SPEC 15.4](../spec/SPEC.md#154-video), [SPEC 16.3](../spec/SPEC.md#163-what-any-file-does)

**The question** ([#88](https://github.com/ocular-motor-lab/OpenIris2/issues/88), asked while planning the milestone *0.2: Interfaces frozen*): `.oivid`, OpenIris's own frame file, was the default for the camera videos. Whatever the default is, is part of what a new recording is, and an own format is a promise: a version, a reader for every later build, a pixel-format field before color is recorded.

**The decision** (the PI, 2026-11-26: *"i think i want to get rid or make not the default one the oivid format. went for avi."*; asked which of the two, *"Keep, not default"*; then 2026-11-27: *"mark changing, that's fine"*):

- **`recording.video_format` defaults to `avi`**: an uncompressed 8-bit gray AVI that OpenIris writes itself, lossless, opened by every video player, MATLAB, Fiji and Python ([#89](https://github.com/ocular-motor-lab/OpenIris2/issues/89)).
- **`.oivid` stays as a choice**, for capture at rates an uncompressed AVI cannot keep up with, and is **marked changing**: not promised at the freeze, no pixel-format field now, no later build owes it a reader. A recording meant to be kept is converted afterwards (`openiris2-convert`, to MKV or MP4). The inventory ([#62](https://github.com/ocular-motor-lab/OpenIris2/issues/62)) lists it as changing.

**Checked** (`openiris2-bench --record`, 10 s, a MacBook Pro with an M2 Pro whose disk writes 2.1 GB/s): the 1000 Hz profile (two cameras, 320 × 240, 150 MB/s) and two cameras of 720 × 540 at 500 Hz (360 MB/s) keep up as AVI with nothing dropped, the first even with the computer busy. The five cameras of *Simple synthetic eyes, five cameras, 500 Hz* write 720 MB/s: AVI kept up while nothing else ran, and fell behind (1550 frames lost to the recording) with the computer busy; `.oivid` wrote 2.4 GB where AVI wrote 7.2 GB and kept up. That profile keeps `oivid` in its own settings, with the reason in `src/core/profiles/README.md`.

**What it changed.** The setting's default and its help text, the recorder's default and the fallback when the setting names no format; the tests that read `.oivid` files after recording now say their format; `docs/file-formats.md`, SPEC 15.1, 15.4 and 16.3, `docs/remote.md` and the app's *Camera videos* text say AVI is the default and `.oivid` is for capture and not promised. A session recorded as `.mkv` or `.mp4` is told to convert `--to avi` to play.
