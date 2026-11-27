# D431. Standard videos (FFV1/MKV and H.264/MP4) by running the ffmpeg program, not linking it

- **Date:** 2026-11-09
- **Who:** Claude, with the PI
- **Spec:** [SPEC 15.4](../spec/SPEC.md#154-video)

The first design of recording video ([15.4](../spec/SPEC.md#154-video)) was "record fast, compress later": the OpenIris frame file (`.oivid`, each frame compressed on its own with zstd) while recording, then a conversion to FFV1 in MKV (lossless, standard, seekable) after the session or in the background ("Conversion to FFV1/MKV comes later" in the milestone note). It was built on 2026-11-09 (commit a9c093d): `openiris2-convert SESSION_DIR [--to mkv,mp4,oivid] [--verify] [--overwrite] [--crf N]` writes each camera's video in other formats under a temporary name, renamed when complete; `--verify` reads it back (every pixel for the lossless formats); `--to oivid` turns a `.mkv` or `.mp4` session back into frame files that OpenIris 2 can track again. `recording.video_format` (`oivid` by default, `mkv`, `mp4`) records straight to a standard video; ffmpeg's failures go to the sidecar's summary (`video_errors`) and the log; `openiris2-bench --video-format` checks that it keeps up.

**Two standard formats, not one.** The lab opens videos in MATLAB (macOS and Windows), Python, VLC and QuickTime. MATLAB on macOS and QuickTime cannot read FFV1, so there is FFV1 in `.mkv` (lossless, for analysis) and H.264 in `.mp4` (lossy, opens everywhere).

**ffmpeg is run as a program, through a pipe, not linked.** `FfmpegWriter` and `FfmpegReader` (`camera_video.hpp`) start the `ffmpeg` program and talk to it through a pipe; `find_ffmpeg()` looks for it. No codec library is linked: there is nothing to build or ship, and any ffmpeg build (5.1 or later at the time) works. A video's frame i (from 0) is its camera's i-th row in `frames.tsv`; the video's own times are only nominal. The layout and examples (Python with OpenCV, MATLAB with `VideoReader`) are in `docs/file-formats.md`.
