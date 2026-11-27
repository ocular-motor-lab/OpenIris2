# D421. Edit opens the Rig; Ctrl-wheel zooms its view; Screen in three cases

- **Date:** 2026-11-24
- **Who:** the PI
- **Spec:** [UI-SPEC 4](../spec/UI-SPEC.md#4-setup), [UI-SPEC 12](../spec/UI-SPEC.md#12-calibrate), [UI-SPEC 13.1](../spec/UI-SPEC.md#131-the-tabs)

**Rig and Eyes details** (the PI): *Edit* on the start screen opens Settings at **Rig**, not the Data pipeline (a missing step still goes to it); the Rig's 3D view zooms with **Ctrl (Cmd) and the wheel**, the wheel alone scrolls the page, and has **Reset, Front, Side, Top** buttons; the camera calibrations in the Rig start tracking themselves when it is stopped and open in Calibrate once a frame is in (the eye calibration still needs tracking started, to set the eyes up first). **Screen**, three cases: a local display has the display to choose, distance and width (0: as the display reports it) and under them its resolution, size and where the size comes from, with **Identify displays** (flashes each display's number, the targets' marked); a source that draws the targets itself (a headset) has no display and no resolution but still distance and **width**; a remote display is to come (a connected client serves as the display, an error and a reminder to connect one if none is; the API to list displays, their resolutions and flash their numbers). The display choice is also in Settings, System.

Revises [D402](402-rig-drawing-kept-large-wheel-zooms.md) (the wheel over the Rig's drawing zoomed it and never scrolled the page).

Related: [D248](248-no-typical-iris-setting-the-screen.md) (the screen is the rig's), [D254](254-camera-calibration-is-for-the-whole-rig.md) (the Rig's camera calibration), [D41](041-calibration-targets-are-shown-in-one.md) (a remote display).
