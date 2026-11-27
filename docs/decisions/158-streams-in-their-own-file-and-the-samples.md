# D158. A stream in its own file, and the value each frame set read in the samples file too

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 23.3](../spec/PLUGINS-SPEC.md#233-the-direction)
- **Was cited as:** PLUGINS-SPEC 23.7 decision 5 (before the log)

The draft asked whether a stream the pipeline reads also has its frame-time values in the samples (the question 3 of [9.2](../spec/PLUGINS-SPEC.md#92-sensors-are-sources-draft)). The PI decided on 2026-11-16: *"Yes, both files"*.

A stream the pipeline reads is recorded whole in its own file (`<session>_<stream>.tsv`), and the value each frame set read is in the samples file too, next to gaze, so analyzing them together needs no matching by time (as the Varjo head's columns are). It answers the question 3 of 9.2.
