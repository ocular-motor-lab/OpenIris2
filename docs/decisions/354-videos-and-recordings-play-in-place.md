# D354. Videos and recordings play in place of the cameras

- **Date:** 2026-11-09
- **Who:** the PI
- **Spec:** [UI-SPEC 4](../spec/UI-SPEC.md#4-setup), [UI-SPEC 9](../spec/UI-SPEC.md#9-look-and-interaction), [SPEC 16](../spec/SPEC.md#16-offline-processing)

Videos and recordings play **in place of the cameras**, not as a source of the profile: the source's card opens them (one video per camera; a recording with this profile's steps or its own, *As recorded*), and Setup and the card say what plays, with **Reprocess** and **Back to the cameras**. While reprocessing, the playback bar is a progress bar; on a file, Calibrate's procedures don't run; a remote window can't open or control files ([SPEC 16](../spec/SPEC.md#16-offline-processing)). (On a file, *Calibrate, 1 target* and *on the reference tracker* run: 12.)
