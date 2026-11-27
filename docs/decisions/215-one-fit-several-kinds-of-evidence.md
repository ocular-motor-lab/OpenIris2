# D215. One eye model, one fit, with each kind of evidence weighed by its own spread

- **Date:** 2026-11-21
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.8.5](../spec/PLUGINS-SPEC.md#885-one-fit-several-kinds-of-evidence-draft), [PLUGINS-SPEC 8.8.4](../spec/PLUGINS-SPEC.md#884-the-eye-model-fitted-from-eye-movements-by-the-iris)

[8.8.5](../spec/PLUGINS-SPEC.md#885-one-fit-several-kinds-of-evidence-draft) was drafted on 2026-11-21 from the PI's decisions, in the same commit as the binocular fit ([D213](213-both-eyes-fitted-as-one-rigid-model.md)); it is not built. The PI asked: *"I am thinking also how this should be part of the normal calibration too, the n points. Do we gain anything from doing the iris fit on top of just the targets? should we combine the two? with some weights depending on how sure they are? … So there could be a separate procedure to calibrate with random movements."*

The answer drafted: one eye model and one fit; each procedure gives the fit its evidence and the fit is the same. Each kind of evidence (the targets, the iris over many frames, the two lines of sight meeting) determines some of the model better than the others (the table of 8.8.5). Each term is weighed by its own spread: the targets' gaze errors, the disparity's measured spread, and each globe's iris fit by its sandwich ([D214](214-joint-fit-holds-what-data-cannot-tell.md)) plus a floor for the model's mismatch (the sandwich measures the frames' noise: ±0.3 px against 1 to 8 px off on the rendered eyes when it was drafted), the floor a setting like the eye model's priors (`prior.*`). The separate procedure for random movements became [D242](242-from-eye-movements-a-procedure.md) the next day.

Open then and still: the iris's floor measured per setup, or a typed setting; the movements' stretch live (how long, what to ask the subject).
