# D427. The rotation as buttons with arrows

- **Date:** 2026-11-25
- **Who:** the PI
- **Spec:** [UI-SPEC 5.2](../spec/UI-SPEC.md#52-cameras-view), [UI-SPEC 13.3](../spec/UI-SPEC.md#133-setting-controls)

**The rotation as buttons with arrows** ([5.2](../spec/UI-SPEC.md#52-cameras-view); the PI: *"the rotation could be some other type of buttons side by side maybe with an arrow pointing in the up direction to be more obvious what the rotation is instead of a drop down"*): a choice whose values are clockwise turns in degrees (`ParamDesc::turns`, declared with `Settings::AsTurns`: a camera's rotation) draws as buttons side by side, each an up arrow turned by it and its degrees (↑ 0°, → 90°, ↓ 180°, ← 270°), the arrow being where the top of the camera's sensor ends up in the image shown; the one in effect in the accent color, and a note to their right when there is room ("arrow: the camera's up", the PI: *"add a note to the right (there is room) arrow points up"*). Wherever the setting is drawn, the Cameras tab and Settings · Rig.

Related: [D424](424-camera-mounting-rotation-and-what-shows.md) (the rotation these buttons set).
