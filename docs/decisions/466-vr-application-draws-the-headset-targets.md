# D466. The VR application draws a headset's calibration targets, as a presenter over the remote API

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [VARJO-SPEC 11](../spec/VARJO-SPEC.md#11-targets-in-the-headset-draft), [PLUGINS-SPEC 8.3](../spec/PLUGINS-SPEC.md#83-targets-and-who-shows-them), [ENGINE-SPEC 5.11](../spec/ENGINE-SPEC.md#511-calibration-targets-three-places), [ENGINE-SPEC 13](../spec/ENGINE-SPEC.md#13-open-questions)
- **Was cited as:** VARJO-SPEC 11 decision 1 (before the log)

Question 11 of VARJO-SPEC 9 (2026-11-10) said that OpenIris doesn't draw into the headset: a calibration's targets have to be shown by the VR application, following OpenIris's procedure over the remote API, or leading it ([ENGINE-SPEC 13, question 3](../spec/ENGINE-SPEC.md#13-open-questions); the roadmap's *Presenters*); until then, calibration in the headset needs that application. VARJO-SPEC 11 (draft for review, from the PI, commit 4e7bf01, 2026-11-11) laid out what a headset changes (the display fixed to the head, so a target's direction from each eye comes from where it's drawn; depth is free; a target can be shown to one eye; the display's field of view bounds the targets, part of the rig: [D87](087-rig-parts-fixed-to-world-or-head.md)) and three ways to draw the targets. Question 1 asked: *who draws: (a), (b), (c), or which first?*

- **(a) The VR application,** told by OpenIris over the remote API (a presenter: it registers, draws each target OpenIris asks for and says when it appeared, or leads with its own). Works with any headset and any engine (Unity, Unreal, a custom one); each experiment adds it.
- **(b) OpenIris itself,** drawing the targets as its own layer in the headset through Varjo's SDK, over whatever application is running: nothing to add to the experiment, and *Run* in Calibrate works as on a desktop. Varjo's compositor combines several applications' layers by priority, so this might be possible: to check in the SDK and on the headset (that a second application can draw over the first, and its timing). Varjo only.
- **(c) A ready-made package for Unity** (later Unreal) that an experiment adds: it is (a) written once, registering as the presenter and drawing OpenIris's targets itself.

**Decision 1 (2026-11-11, commit d24fe1b): the VR application draws the targets,** over the remote API, as a presenter (option (a)): it registers with its display (head-fixed, each eye's field of view), draws each target OpenIris asks for and says when it appeared in the engine's time, or leads with its own targets ("target at … now"), as presenters do ([PLUGINS-SPEC 8.3](../spec/PLUGINS-SPEC.md#83-targets-and-who-shows-them), [D23](023-calibration-targets-go-through-a-presenter.md), [D445](445-presenters-register-and-report-in-engine-time.md)). OpenIris doesn't draw into the headset itself, and ships no Unity package for now. So the presenters' messages (ENGINE-SPEC 13, question 3) are what a headset's calibration waits for.

Revised by [D487](487-openiris-draws-the-headset-targets-itself.md) (2026-11-20): the PI chose option (b), OpenIris drawing the targets itself; the presenter path (a) stays possible later, and (a) and (c) are not built.

Revised by [D563](563-a-program-that-shows-the-targets-follows-the-run-openiris-leads.md) (2026-11-30), in its path (a): a VR application that draws the targets itself follows the run's events; it does not register or lead.
