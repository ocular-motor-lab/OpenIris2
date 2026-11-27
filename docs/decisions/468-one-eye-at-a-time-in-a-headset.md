# D468. A headset's procedures offer one eye at a time from the start

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [VARJO-SPEC 11](../spec/VARJO-SPEC.md#11-targets-in-the-headset-draft), [PLUGINS-SPEC 20.4](../spec/PLUGINS-SPEC.md#204-which-eye-saw-the-target)
- **Was cited as:** VARJO-SPEC 11 decision 3 (before the log)

Question 3 of VARJO-SPEC 11 asked whether showing a target to **one eye at a time** in a headset ([PLUGINS-SPEC 20.4](../spec/PLUGINS-SPEC.md#204-which-eye-saw-the-target)) should be offered in its procedures from the start. A headset draws each eye's image apart, so it can.

**Decision 3 (2026-11-11, commit d24fe1b): one eye at a time, from the start:** a headset's procedures offer both eyes (the default), left eye only, or right eye only; the application is told which eye sees each target and draws it for that eye alone; each eye's fit uses only the targets it saw, and the covered eye is still recorded (PLUGINS-SPEC 20.4).

Built as `calibration.eyes`, decided with the PI on 2026-11-20, with the four modes and the headset drawing the targets itself: [D209](209-which-eye-sees-each-target.md), [D487](487-openiris-draws-the-headset-targets-itself.md). "The application is told" became the source, which draws the targets itself.
