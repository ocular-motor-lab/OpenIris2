# D409. The Cameras card; Calibrate by hand under Other ways

- **Date:** 2026-11-22
- **Who:** the PI
- **Spec:** [UI-SPEC 12](../spec/UI-SPEC.md#12-calibrate), [PLUGINS-SPEC 8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)

**The Cameras card; Calibrate by hand under Other ways** ([12](../spec/UI-SPEC.md#12-calibrate), [PLUGINS-SPEC 8.14](../spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft) (d)): a card on top while a camera isn't calibrated (By the iris; Typed in and With a ChArUco board shown, not built), one line once they are; the procedures that need the cameras wait. Calibrate by hand moves under *Other ways*.

From UI-SPEC 12: on where the camera calibration goes in the Calibrate tab the PI said: *"Maybe it should appear as a card on top when there is no calibration available with the 3 options. But 90% of the users would never have to do this so it should not crowd the more normal ui for calibrating. Its similar to the calibrate by hand issue."* So the card shows only while a camera isn't calibrated (three procedures laid out as the others are: *By the iris*, *Typed in*, *With the printed dot grid*; the third replaced the ChArUco board of the first draft, [D249](249-with-the-printed-dot-grid.md)), and once every camera is known it is one line that says how they are known ("Cameras: by the iris", "calibrated with the printed dot grid") with **Recalibrate**, which opens it again. Calibrate by hand, which few people need, goes under *Other ways* for the same reason. The card's decision is dated 2026-11-22 (PLUGINS-SPEC 8.14 (d)).

Related: [D247](247-the-cameras-stage.md) (the stage the card is the interface of). Revised by [D249](249-with-the-printed-dot-grid.md) in the card's third way, the printed dot grid in place of a ChArUco board.
