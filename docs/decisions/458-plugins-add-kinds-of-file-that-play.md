# D458. A plugin can add a kind of file that plays in place of the cameras, opened by one command

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [SPEC 16.8](../spec/SPEC.md#168-files-a-plugin-reads), [OMLAB-SPEC 2](../spec/OMLAB-SPEC.md#2-opening-one), [PLUGINS-SPEC 9.1](../spec/PLUGINS-SPEC.md#91-a-sources-own-outputs), [PLUGINS-SPEC 21](../spec/PLUGINS-SPEC.md#21-turning-plugins-on-and-off)

Decided on 2026-11-11, for OMLab Mobile's recordings ([OMLAB-SPEC](../spec/OMLAB-SPEC.md)); the PI agreed to the draft the same day (commit be4521e, the draft; built the same day, commit 811872b, with the `omlab` plugin). A plugin registers a reader for a recording another program made (a name, a title, whether a folder or file is its own, and a seekable source made from it: its frames and their times, what each camera saw, its own outputs and its messages replayed as events at their frames). Such a file describes the source, like a recording, and a profile the processing; it has no calibration models of its own, so those in effect are the profile's, as with videos.

One command opens any file but videos: `playback.open {path, as_recorded}`. The engine asks each reader, its own recordings' first; a path none knows is refused, naming the kinds it knows. It replaced `playback.recording` and `processing.run`'s `{folder}` became `{path}`; no second name was kept (no alias, the rule of [D63](063-no-backward-compatibility.md)). Videos stay `playback.videos`, one per camera.

Built as `FileReaderRegistry` (playback.hpp): a plugin registers a `FileReaderInfo` (name, title, `recognizes`, `read` giving a `RecordedSession` with `replays_models` false, `open` giving the seekable source), taken out with its plugin. `Tracker::open_file` opened an OpenIris session (`is_recorded_session`: a `<name>_samples.json`) as it always had, else the first reader that recognizes the path. Checked on the PI's OMLab Mobile recording (613 frames, with the *Webcam (SaccadeJS)* profile) and in the app, with tests on a recording made for them. The OMLab Mobile side, the first plugin to use it: [D469](469-omlab-recordings-import-by-a-plugin.md).
