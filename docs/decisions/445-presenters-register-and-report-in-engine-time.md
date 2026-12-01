# D445. Presenters register with their screens; one on another computer reports in engine time

- **Date:** 2026-11-09
- **Who:** the PI, confirming a proposal of Claude's first draft
- **Spec:** [ENGINE-SPEC 5.11](../spec/ENGINE-SPEC.md#511-calibration-targets-three-places)

Proposal 13 of the engine design (added in c55727c with the three places of the targets, [D41](041-calibration-targets-are-shown-in-one.md)), confirmed on 2026-11-09 (0def1a6): presenters register with their screens when they connect, and a presenter on another computer reports when each target appeared, in engine time.

An interface that can show targets, and a program that will, registers as a presenter when it connects, with its screens (size in pixels and millimeters); that is what the Calibrate tab's *Targets are shown on* lists, and where `oi/model/viewing` gets the screen's geometry. A procedure is started with the presenter it uses, and while it runs only that presenter's keys (Esc) stop it. A presenter on another computer says when each target appeared on its screen in the engine's time, through its clock offset ([7.2](../spec/ENGINE-SPEC.md#72-the-clock)), so the samples collected for a target are the right ones; its round trip, well under a millisecond on a local network, is small next to the settling time of hundreds of milliseconds.

Before c55727c the draft said only that calibration targets and, in v2, the latency test's own window need a screen the subject or the camera faces, go through a presenter ([PLUGINS-SPEC 14](../spec/PLUGINS-SPEC.md#14-decisions): local or remote), and that the interface is one presenter and follows `calibration.status` and the events, in engine time. Not built (step 10): the app shows the targets full screen in its own window, the engine times each target itself, and nothing comes back from the window; the exact messages are open ([PLUGINS-SPEC 15](../spec/PLUGINS-SPEC.md#15-open-questions), question 1; question 3 of [13](../spec/ENGINE-SPEC.md#13-open-questions)). See also [D23](023-calibration-targets-go-through-a-presenter.md).

Revised by [D563](563-a-program-that-shows-the-targets-follows-the-run-openiris-leads.md) (2026-11-30): a program does not register its screen or report when a target appeared; the engine counts from its own announcement, and the rig's `rig.screen.*` describes the screen.
