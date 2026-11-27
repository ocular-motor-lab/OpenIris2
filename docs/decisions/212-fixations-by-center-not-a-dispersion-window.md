# D212. Fixations are found by distance from the running center, not by a dispersion window

- **Date:** 2026-11-21
- **Who:** Claude, with the PI's feature of 2026-11-19
- **Spec:** [PLUGINS-SPEC 8.8.3](../spec/PLUGINS-SPEC.md#883-n-targets-on-a-files-fixations)

When the fixations on a file were built (commit 91b77cd, 2026-11-21, `fixations.hpp`), a dispersion window, I-DT, was tried first and broke long fixations apart at high rates: its range (the spread of the frames in the window) grows with the frames, so a long fixation passes the threshold in the end. The finding is by the center instead: from a frame, each next frame within 1° (`spread`) of the center so far joins; a frame beyond it is passed over, and the gaze staying beyond for 20 ms (two frames at least) ends the fixation, as do a frame without gaze and a gap of more than 0.1 s; a fixation lasts 0.15 s at least. The 1° widens to 3.5 times the gaze's noise (from the median step between frames): 0.5° of noise makes it 1.75°. Related: [D194](194-n-targets-on-a-files-fixations.md).
