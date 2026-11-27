# D81. Settings · Rig draws the rig in 3D and edits it

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.9](../spec/PLUGINS-SPEC.md#89-the-camera-calibration), [PLUGINS-SPEC 8.10](../spec/PLUGINS-SPEC.md#810-what-a-calibration-reads)
- **Was cited as:** PLUGINS-SPEC 8.10 decision 3 (before the log)

A tab before Data pipeline draws the rig in 3D with its measurements (cameras, eyes, head, lights, screen) and edits them; a button there opens the camera calibration tool. The camera settings leave the eye model's card for it. In the data flow, a *Rig* box at the start of the calibration band, next to *Target display*, with dashed model lines to the steps that read it; clicking it opens the tab.

Built 2026-11-11 (8.9.1 as built, UI-SPEC 4) except the button: the tool was still to come, a greyed item of the menu. The 3D view drew the head, the eyes, each camera with its line to the eye (dashed through a mirror), the lights, the screen with each eye's line of sight to its center, head-fixed and world-fixed parts by color, turned by dragging, zoomed and moved; a card per camera with what it would see (`rig.preview`, drawn by a source that simulates eyes, `SourceInfo::preview`), its pixel size and distance at each eye it sees, and its settings. The previews and the lights' place were the same day's follow-up ([D78](078-lights-are-the-rigs-not-cameras.md)).

Since: Settings · Rig is a view of the profile ([D251](251-rig-kept-with-the-profile.md)); 8.14 added an eye-distance slider for display only ([D185](185-the-cameras-models-and-the-head.md)); a *Camera calibration* card for the whole rig (by the iris, with the printed dot grid, *Forget*) is in it since 2026-11-23 ([D249](249-with-the-printed-dot-grid.md)).

From UI-SPEC 4: the spec's first text of the Rig tab, a draft of 2026-11-11 (the PI), superseded by the Rig tab as built the same day ([D81](081-settings-rig-draws-the-rig-in-3d.md)) and by what followed. It read:

- **Rig** (draft 2026-11-11, the PI; *superseded* by the built Rig tab, the next item; not built
  from this draft: the three views to snap to, a scene camera's and a chin rest's outlines, where
  each number came from, and **Calibrate the cameras…**), before Data pipeline: the hardware's geometry,
  drawn in 3D with its measurements, and edited there ([PLUGINS-SPEC 8.9](../spec/PLUGINS-SPEC.md#89-the-camera-calibration)).
  - **The drawing:** the head with its two eyes, each camera (with the cone of what it sees, to its
    eye or the face), its lights, the screen (or a headset's displays), a scene camera; a chin rest,
    bite bar or headset outline. Each camera and display is **fixed to the world or to the head**
    (a desktop screen and eye tracker, or a VR headset, the two most distinct cases): the
    head-fixed parts are drawn with the head and move with it. Labeled measurements on it: the
    distance from each eye to its camera and the camera's direction seen from the eye, the distance
    between the eyes, the screen's size and distance, the lights' places. Drag to turn it; three
    views to snap to (from above, from the side, from the subject). Drawn as lines in the window
    (no 3D engine), only while the tab is open: no cost to tracking.
  - **The card** at the side, as in Data pipeline: clicking a camera shows its numbers (fixed to
    the world or the head, lens, mirror, place), the screen its size and distance (the same settings as Calibrate's *Targets are
    shown on*), the head the distance between the eyes and where the eyes usually are. Changes
    redraw at once. Each number says where it came from: typed in, the source (a headset that
    knows its cameras), or the camera calibration tool, with its date.
  - **Calibrate the cameras…** opens the camera calibration tool (PLUGINS-SPEC 8.9; later), here,
    not in Tools: it measures what this tab shows. (*As built,* the ☰ menu has a greyed *Camera
    calibration (later)*, as 7 says. **[open]** Where the tool opens: here, or the ☰ menu.)

Of the draft, the spec keeps as *not built*: a scene camera's and a chin rest's outlines, where each number came from, and **Calibrate the cameras…** (with its open question). The three views to snap to were built later (2026-11-24, Reset, Front, Side, Top: [D421](421-rig-and-eyes-details.md)).

From UI-SPEC 10 (the row of 2026-11-11): the button in the Rig tab was to be called *Calibrate the cameras…*, and the camera calibration tool was to open from it, not from the Tools menu; until the tool was built it was the ☰ menu's greyed *Camera calibration*.

Revised by [D371](371-rig-every-cameras-view-together.md) (what each camera would see is shown for all the cameras together under the drawing, no longer in each camera's card).
