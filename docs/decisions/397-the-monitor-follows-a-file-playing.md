# D397. The Monitor follows a file playing

- **Date:** 2026-11-17
- **Who:** the PI
- **Spec:** [UI-SPEC 6.1](../spec/UI-SPEC.md#61-trace-panels), [ENGINE-SPEC 5.10](../spec/ENGINE-SPEC.md#510-history-and-the-rest)

**The Monitor follows a file playing** (the PI: it "does not behave as you want when you are scrolling and pausing"): it plotted by when samples arrived, so a pause scrolled the paused frame's numbers across and pushed the rest out, and a seek joined parts of the file as if one. Now the file's time is the axis, and a frame processed again replaces its row.

From UI-SPEC 6.1: the PI, 2026-11-17: playing a file, the panels follow the file, not the clock. 0 is the frame shown and the window is the seconds of the file before it; paused, the plot holds still (a setting changed shows on that frame); a seek or the playback bar moves it with the position, showing what was processed of that part of the file (played again, the newest). Frames more than two apart are not joined by a line, so a part not processed is a gap, and a frame alone between gaps (passed while scrolling) is a dot: the PI, *"I would rather have gaps"* than lines joining a few frames. Saccades, blinks and events sit at their frames. How much the engine keeps: 40 s of the file either side of the frame shown, whenever processed, four times the longest window (the PI: *"4x that before and after"*), so scrolling back over what was played shows it at once; ahead of what was played is empty until it plays. Live cameras went on as before, by the clock, the last 10 s kept.
