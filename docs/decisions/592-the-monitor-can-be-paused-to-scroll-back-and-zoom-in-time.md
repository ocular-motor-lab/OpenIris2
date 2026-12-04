# D592: The Monitor can be paused: the panels freeze together, drag scrolls back in time, the wheel zooms the time span, and Resume goes back to live at the window it had

- **Date:** 2026-12-03
- **Who:** the PI, in a design discussion of the Monitor ("an option in the monitor to freeze it and then have the option zoom in and maybe scroll back a bit"; "don't keep the zoomed span"; "otherwise good", 2026-12-03)
- **Spec:** [UI-SPEC 6.1](../spec/UI-SPEC.md#61-trace-panels)
- **Revises:** nothing. Follows [D589](589-the-monitors-panels-are-one-signal-each-titled-and-united-from-the-output-definitions.md).

**Decided.**
- **A *Pause* button in the Monitor's row of actions, to the left of the time-window box** (`Pause`, `+ Add panel`, window; the PI: "perfect"; where D591 puts the row of actions, it goes with them), turning into a highlighted *Resume* while paused, with a faint "Paused: drag to scroll, wheel to zoom" over the plots. Paused, all panels freeze together on the one shared time axis. Tracking and recording go on; the events (saccade and blink spans, ticks) stay at their times; each panel's y axis still works (Range, Zero).
- **While paused:** dragging a plot scrolls back in time, the wheel zooms the time span, a double click resets the zoom. Starting to drag or scroll a live plot pauses it, as the button does.
- **Resume goes back to live at the window it had** (2, 5 or 10 s): the zoom and the scroll are not kept (the PI).
- **The time window gains 20 s** (2, 5, 10 and 20 s; the PI, 2026-12-03), which the longer history carries.
- **How far back: 60 s** (proposed, and accepted: "otherwise good"). The engine keeps that much of the traces, not 10 s: at 1000 Hz and 32 channels of float32 about 8 MB. Playing a file already keeps 40 s either side of the frame shown, which is as far as a file scrolls.
- **Zoomed in, the plot asks the engine again** for just the span in view at full resolution (the Monitor asks for at most 2000 points a window, thinned), so a saccade is not drawn coarse.
- **Both clients:** the app and the web client, with the same history behind them.
- **A file playing too** (the PI, 2026-12-03: "i want the play pause in the monitor everywhere"; first it was left to the playback bar): the same button and gestures, in the file's time; 0 is the frame shown when it was paused, and the scroll reaches the 40 s the engine keeps either side. The web client's Monitor does not draw a file at all yet, so it has nothing to pause there.

**Built** on claude/monitor-pause (2026-12-03); files on claude/monitor-pause-file.
**Open:** the history length is one number (60 s); whether it should be a setting waits for a need.

Changes UI-SPEC 6.1 and ENGINE-SPEC 5.10 when built.
