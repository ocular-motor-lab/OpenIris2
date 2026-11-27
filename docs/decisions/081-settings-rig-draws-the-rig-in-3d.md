# D81. Settings · Rig draws the rig in 3D and edits it

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.9](../spec/PLUGINS-SPEC.md#89-the-camera-calibration), [PLUGINS-SPEC 8.10](../spec/PLUGINS-SPEC.md#810-what-a-calibration-reads)
- **Was cited as:** PLUGINS-SPEC 8.10 decision 3 (before the log)

A tab before Data pipeline draws the rig in 3D with its measurements (cameras, eyes, head, lights, screen) and edits them; a button there opens the camera calibration tool. The camera settings leave the eye model's card for it. In the data flow, a *Rig* box at the start of the calibration band, next to *Target display*, with dashed model lines to the steps that read it; clicking it opens the tab.

Built 2026-11-11 (8.9.1 as built, UI-SPEC 4) except the button: the tool was still to come, a greyed item of the menu. The 3D view drew the head, the eyes, each camera with its line to the eye (dashed through a mirror), the lights, the screen with each eye's line of sight to its center, head-fixed and world-fixed parts by color, turned by dragging, zoomed and moved; a card per camera with what it would see (`rig.preview`, drawn by a source that simulates eyes, `SourceInfo::preview`), its pixel size and distance at each eye it sees, and its settings. The previews and the lights' place were the same day's follow-up ([D78](078-lights-are-the-rigs-not-cameras.md)).

Since: Settings · Rig is a view of the profile ([D251](251-rig-kept-with-the-profile.md)); 8.14 added an eye-distance slider for display only ([D185](185-the-cameras-models-and-the-head.md)); a *Camera calibration* card for the whole rig (by the iris, with the printed dot grid, *Forget*) is in it since 2026-11-23 ([D249](249-with-the-printed-dot-grid.md)).
