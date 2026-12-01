# D142. Targets are Fick angles, not angles symmetric in horizontal and vertical

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.3](../spec/PLUGINS-SPEC.md#83-targets-and-who-shows-them)

A calibration target is the Fick angles of the line of sight to it, as gaze is ([SPEC 9.3](../spec/SPEC.md#93-rotations)); on a flat screen square to straight ahead at distance d it is drawn where that line meets the screen, x = d·tan H, y = d·tan V / cos H (`fick_to_screen`, `calibration.hpp`; `screen_to_fick` the way back). So a target toward a corner sits a little higher or lower than one straight above or below (5.7 mm at (15°, 15°) and 600 mm), and the corners leave the screen first. The regressions' screen point and the gaze shown on the calibration screen use the same conversion.

The PI chose Fick over angles symmetric in horizontal and vertical: "sometimes there is no screen … I think fick is easier to document".

What it fixed: until 2026-11-16 the target window drew a target at (d·tan H, d·tan V), and the regressions' screen point and the gaze on the calibration screen did the same, while the eye model read the targets as Fick angles. Its fit therefore saw directions about 0.5° off at the corners of a ±15° grid, 1.1° at ±20°. Calibrate's off-screen check now tests each target's own point, *Fit to the screen* offers the largest grid whose every target shows, and the gaze field draws the screen's edges in Fick angles (UI-SPEC says the screen reaches less far up and down toward its sides).
