# D374. Profiles no longer choose the Adjust set

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [UI-SPEC 8.2](../spec/UI-SPEC.md#82-subject-parameters), [UI-SPEC 8.3](../spec/UI-SPEC.md#83-profiles-choose-the-monitor-panels), [UI-SPEC 5.3](../spec/UI-SPEC.md#53-subject-parameters), [UI-SPEC 13.2](../spec/UI-SPEC.md#132-the-settings-view)

**Profiles no longer choose the Adjust set** (the PI): the subject parameters are the settings that declare a **preview** (something to draw on the eye while they change; the role is gone), drawn only while adjusted; a webcam's face score and blink ratio have none, so they aren't in Adjust; the steps declare the labels. **Show all settings** in Adjust · Eyes shows every setting of the tracking steps under the eyes. All settings: **Rig** is one group (the source, the cameras, the eyes and lights, the screen), the tracking and analysis steps apart, System not there; the lights are a list of points.

From UI-SPEC 5.1, on a webcam's face stage: its subject settings (blink ratio, minimum score, field of view) are not per eye, so they were shown once, below both eyes. Since 2026-11-14 none of them declares a preview, so none is a subject parameter: they show with *Show all settings* under the eyes, and in Settings · Tracking (the tab *All settings* was renamed that day).

From UI-SPEC 8.2 and 8.3: before this, a setting had a separate *role*, subject or advanced, which could disagree with its preview; the role is gone, and declaring a **preview** is all it takes to be a subject parameter ("That's all it takes", the PI, 2026-11-14): Eyes is for tuning while watching the eye, so a setting with something to show there is one, and a setting with nothing to show isn't. A new step brings its own subject parameters, and their previews, without any change to the interface.

A profile used to add or hide subject parameters, with `"adjust": {"add": […], "hide": […]}` (8.3). That went the same day (the PI, 2026-11-14): the built-in profiles only hid settings of steps they don't have, which never show anyway, and added a webcam's face score, blink ratio and field of view, and SAM's runtime, which have nothing to show on the eye while they change, so they aren't subject parameters (the PI): they are in the Settings view, and under the eyes with *Show all settings*. A profile with `"adjust"` is refused, with the reason. A note in the spec's 8.3 remarked that the refusal is the one place the core still knows the old key, and that with no backward compatibility such a profile could just as well have the key ignored, as other unknown keys are. Revises [D303](303-stages-declare-which-parameters-are-subject.md).

From UI-SPEC 13.2 (the groups of the Settings view, round two of the review, 2026-11-14): **Rig** (*2026-11-14, the PI: one group called Rig, as Settings, Rig has it*): the source's own settings first, under its name; then a block per camera, titled with what it sees and its sensor; last in the block **Place and lens**, the camera's rig numbers, as in its card in Rig (the PI); then the lights and the screen ([D377](377-a-cameras-rig-numbers-in-its-block.md)). **Tracking steps** and **Analysis steps** apart (the PI): the steps on the whole frame and on the eyes, then those after each sample. **Not the System tab's** (recording, engine, profiles folder, remote control, interface): it has its own tab (the PI, 2026-11-14).

From UI-SPEC 13.3 (lists of points): *2026-11-14, the PI: the lights were one line of numbers to type.* A text that holds points, "40 -14 -24; 40 46 -24", declares its fields (`ParamDesc::points`: forward, left, up) and its units; the row shows the fields' names, a row of number boxes per point, each with a button that removes it, and **Add** (a copy of the last, to change: lights come in pairs). It is still stored as that text, so profiles, scripts and the remote API are unchanged. The rig's lights are the one list of points so far.

Revises [D315](315-webcams-in-the-interface-head-following.md).

Related: [D40](040-a-settings-preview-is-declared-as.md).
