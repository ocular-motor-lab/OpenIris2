# D449. Paths are the engine's computer's; a remote interface hides what would use its own files

- **Date:** 2026-11-09
- **Who:** the PI, confirming a proposal of Claude's first draft
- **Spec:** [ENGINE-SPEC 7.3](../spec/ENGINE-SPEC.md#73-files-and-paths), [ENGINE-SPEC 5.1](../spec/ENGINE-SPEC.md#51-rules), [ENGINE-SPEC 5.5](../spec/ENGINE-SPEC.md#55-settings)

Proposal 8 of the engine design's first draft (f724c73), confirmed on 2026-11-09 (0def1a6): paths are the engine's computer's, and the interface hides what would use its own files when remote (no dropping files, no file dialog; path boxes say *on <computer>*; *Open log folder* and *Reveal* hidden; the Log window reads `log.recent`).

The draft's list of paths in the protocol included `source.video` files and the `source.recording` and `processing.run` folders; they left the list when playback and reprocessing became local only (9c5a363, [D434](434-playback-and-reprocessing-run-locally-only.md)). Question 4 of the draft asked how to choose a file on the engine's computer: typed paths, a `files.list` browser in the app, or file transfer. The draft first said typed paths at first (**[open]**); the answers of c55727c made recordings to play back or process chosen from `recording.list` and video files elsewhere typed paths, with no uploading: files go from the engine to its clients, not the other way ([D450](450-recordings-can-be-downloaded-in-pieces.md)); and with playback local only, a remote interface no longer chooses videos or recordings on the engine's computer at all. Where a setting is a path on the engine's computer, it says so (`path_kind`, `file_types`), so an interface on that computer can offer its dialog ([D360](360-path-fields-get-a-folder-button.md)).
