# D488. One target over a stretch of a file: every frame of it, the subject looking at the target

- **Date:** 2026-11-21
- **Who:** Claude, with the PI
- **Spec:** [SPEC 16.9](../spec/SPEC.md#169-reprocessing-what-plays-from-the-playback-bar), [PLUGINS-SPEC 8.5.1](../spec/PLUGINS-SPEC.md#851-torsion-from-the-iris-pattern)

Built on 2026-11-21 (commit 91b77cd), with N targets on a file's fixations ([D194](194-n-targets-on-a-files-fixations.md)): `calibration.start {component, procedure, "window": [first, last]}` with a procedure of one target runs those frames through as fast as possible (ten seconds of the file at most, 500 frames), each the subject looking at the target, every one kept with the images its component reads; the component fits them as live, the result says the window, and the file plays again paused where it starts. Without a window the next frame is taken, as before ([D460](460-one-target-on-a-file-any-time-no-window.md)). Choosing the stretch in the app is not built (its progress shows there).

It was made for the torsion reference ([PLUGINS-SPEC 8.5.1](../spec/PLUGINS-SPEC.md#851-torsion-from-the-iris-pattern)), which takes the best of the stretch's frames (the most iris seen, the least distorted): the *Demo video* profile's is of frames 190 to 240, the steadiest look, the PI's choice over the one frame after a pause ([D221](221-the-demo-videos-torsion-reference-the.md)), which measured both eyes in 79 % of frames 0 to 190 against 81 % with the stretch.
