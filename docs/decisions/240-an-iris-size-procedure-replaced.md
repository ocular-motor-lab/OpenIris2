# D240. An Iris size procedure, built and replaced the same day

- **Date:** 2026-11-22
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.13](../spec/PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand)
- **Was cited as:** PLUGINS-SPEC 8.13 decision 5 (before the log)

Decision 5 of [8.13](../spec/PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand). An *Iris size* procedure was built first, the iris's own calibration with its own model, and replaced the same day: the iris is found by the calibrations (`find_limbus`, on the frames each procedure keeps) and set in Calibrate by hand (the circle about the pupil, [D239](239-iris-circle-stays-on-the-pupil.md)), which is simpler. The PI: *"lets do this only during calibration. Leave an option in the set by hand to also adjust the iris size there … Otherwise all the calibrations will try to find the iris size automatically"*; and on how hard finding it automatically is: *"that's why i didn't do automatic limbus detection, it's hard!"*, hence a finder that asks a calibration's frames to agree before it is used ([D245](245-the-iris-as-it-looks-in.md)). Commit 0b64ceb (2026-11-23): "The Iris size procedure, built first, went the same day."
