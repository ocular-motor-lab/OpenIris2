# D383. The webcam's size is what to ask the camera for; the default is 1280 × 720 itself

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [UI-SPEC 13.3](../spec/UI-SPEC.md#133-setting-controls)
- **Was cited as:** UI-SPEC 13.7 decision 7 (before the log)

**The webcam's size** (answer 7 of 13.7, 2026-11-14): the PI asked whether 1280 × 720 is one webcam's. It is not: it is the common HD size ("720p") that nearly every webcam offers, and only what's asked for: the camera gives the size it has nearest, and the source uses what it got (`source.describe` says it, and the Cameras view shows it). The answer was *settled as written unless the PI says otherwise*, and the status line of section 13 listed it as the one item not yet confirmed.

Until 2026-11-14 the settings (`source.webcam.width` and `height`) were 0 by default, and 0 meant "ask for 1280 × 720", so the rows showed *0 px*. The default became 1280 × 720 itself, and 0 went: it was a second way to write the same size. The commit says: *"The webcam asks for 1280 × 720 at 30 Hz, with no 0 standing for them."* When the camera gives another size, the row says so ("asked 1280 × 720, got 640 × 480"). A menu of the sizes and rates this camera offers, listed on demand (*Look for sizes*, as the Teledyne source's *Look for devices*), is later, since a camera is only taken at Start ([4](../spec/UI-SPEC.md#4-setup)).

Part of [D375](375-settings-for-anyone-profiles-plugins-system.md); the width and height are a group of kind size ([D381](381-settings-that-are-one-thing-are-groups.md)).
