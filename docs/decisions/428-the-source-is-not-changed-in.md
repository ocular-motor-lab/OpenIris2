# D428. The source is not changed in the Data pipeline; one population; lights live; a simulator's world in the Rig, folded

- **Date:** 2026-11-25
- **Who:** the PI
- **Spec:** [UI-SPEC 4](../spec/UI-SPEC.md#4-setup), [UI-SPEC 13.2](../spec/UI-SPEC.md#132-the-settings-view), [PLUGINS-SPEC 8.5.4](../spec/PLUGINS-SPEC.md#854-the-eye-population), [PLUGINS-SPEC 8.9.1](../spec/PLUGINS-SPEC.md#891-the-lights), [PLUGINS-SPEC 8.15](../spec/PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft)

**The source is not changed in the Data pipeline; one population; lights live; a simulator's world in the Rig, folded** ([13](../spec/UI-SPEC.md#13-settings-for-anyone); the PI: *"Change the source type in the data pipeline window does not make sense at all"*, *"maybe the synthetic eyes just go with the choice of eye model"*, *"lights can be added and changed live"*, *"for the rendered settings you can just keep them in the rig but grouped and folded"*, *"fix the alignment of things in the right panel"*): the Source card says which source it is and links to the Rig, with no dropdown and no *Source* add button; the renderer draws the subject's population (`subject.population`, one choice; `source.rendered.population` is gone, a rendered profile says `subject.population`); `rig.lights` and `rig.lights_fixed_to` change while tracking (a fit on the glints is forgotten when a person changes them); a simulator's settings other than its camera's own (`ParamDesc::simulation`, `section`) are in Settings · Rig under *Simulation*, folded and grouped (Setup, Subject's head, Subject's eye, Look, Image, Light, Custom cameras and lights); the source's rows sit in a card of their own, lined up with its text.

From UI-SPEC 4: until 2026-11-25 (as built then) the source's card in the Data pipeline had a dropdown of synthetic eyes, sample videos, a camera and files in place of the cameras. It is now the profile's source, read only. Files dropped on the window (videos, a recording) are still set up in the card, with **Cancel**.

Revises [D333](333-the-source-is-one-dropdown-then.md).

Revises [D349](349-flir-cameras-spinnaker-are-a-source.md).

Revises [D333](333-the-source-is-one-dropdown-then.md) in the source's dropdown: the source is the profile's, not changed in the Data pipeline. Related: [D277](277-lights-change-while-tracking.md) (the lights live, the same words of the PI).
