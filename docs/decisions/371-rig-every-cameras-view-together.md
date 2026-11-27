# D371. Rig: every camera's view together

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [UI-SPEC 4](../spec/UI-SPEC.md#4-setup), [UI-SPEC 13.2](../spec/UI-SPEC.md#132-the-settings-view), [UI-SPEC 13.3](../spec/UI-SPEC.md#133-setting-controls)

**Rig: every camera's view together** under the drawing, as if facing the subject, a row per eye when they don't fit in one; clicking one shows its card (the PI: they were one per card). A rig number's reset goes back to the source's number; the buttons that reset a whole camera (*Back to the source's*) are gone. In the Data pipeline, the source's card has open rows (no sections, no search of its own), and **Remove this step** is a button at the card's end. System's groups are always open. Every setting row has its reset at its end (the PI). All settings and System in two columns when the window is wide enough (the PI).

From UI-SPEC 4: *what every camera would see* was in each camera's card (the PI, 2026-11-14) and is one view under the drawing, scrolled to; clicking one scrolls to its camera's card and marks it. Each rig number's reset arrow goes back to the source's number (2026-11-14): the rendered and synthetic eyes know where their cameras and lights are; a webcam or a FLIR camera says nothing, so the defaults. The buttons that forgot a whole camera's numbers, or the eyes' and lights', at once (*Back to the source's*, then *Use the source's numbers*) went: the PI didn't see their point, and on a source without lights one emptied them. `rig.reset` stays a command.

In the Data pipeline, a step card's **Remove** used to sit between the inputs and the settings as plain text, where the PI missed it (2026-11-14); it is a small button, under a rule, at the card's top right (the bottom of the card until [D420](420-the-settings-view-is-gone-the.md)). The source's card has open rows, as the Settings view's Rig group has them: no sections to open and no search of their own (the PI, 2026-11-14; the Settings view has the search). System's groups are each always open, under a group header, not a section to open (the PI, 2026-11-14), with a search above.

From UI-SPEC 13.3 (every row's reset at its end): *2026-11-14, the PI: the arrows seemed to be only on sliders.* A checkbox, a menu, a typed number or a group has its reset where a slider has it, at the row's right end, shown when the value differs.

From UI-SPEC 13.2 (two columns): the Settings view in **two columns** when the window is wide enough (1000 points or more; the PI, 2026-11-14): whole groups in each, split so the columns are as even as they can be; narrower, one column. A block's rows start where its title's text starts, after the arrow, so they read as its own.

Revises [D81](081-settings-rig-draws-the-rig-in-3d.md) (what each camera would see was in each camera's card).

Revised by [D251](251-rig-kept-with-the-profile.md) (a rig number's reset goes back to the profile's value, the rig being the profile's, no longer to the source's number).
