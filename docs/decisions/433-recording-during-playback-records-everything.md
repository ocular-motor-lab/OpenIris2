# D433. Recording during playback records everything, the repeats of a paused frame included

- **Date:** 2026-11-09
- **Who:** the PI
- **Spec:** [SPEC 16.4](../spec/SPEC.md#164-playback)

Decided with the user on 2026-11-09 (SPEC 16, commit 9c5a363): when recording is started while a file plays, every processed sample is recorded, the repeats of a paused frame included (a paused frame is processed again and again, about 30 times a second, so that a changed setting shows at once). Each row has its position in the file (`source_position`) and the settings version that made it, so analysis can tell the repeats apart, and the sidecar says what was played (`derived_from`). Reprocessing, which runs every frame once into a new session, is the way to a data set without repeats ([16.5](../spec/SPEC.md#165-reprocessing)).

Frame numbers during playback count the frames delivered (they must keep going up for the frame sets to be matched), and the position in the file links each sample to the recorded frame.
