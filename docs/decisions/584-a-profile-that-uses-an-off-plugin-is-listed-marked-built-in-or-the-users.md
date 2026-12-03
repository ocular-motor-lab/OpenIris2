# D584: A profile that uses an off plugin is listed and marked, built-in or the user's

- **Date:** 2026-12-02
- **Who:** the PI, from the start screen where *Webcam (SaccadeJS)* was missing next to *Webcam (MediaPipe)*: "do that, but also just remove the saccades step from the profile"
- **Spec:** [PLUGINS-SPEC 21.4](../spec/PLUGINS-SPEC.md#214-where-an-off-plugin-goes), [UI-SPEC 4](../spec/UI-SPEC.md)
- **Revises:** [D98](098-off-plugin-profiles-hidden-or-marked.md), which hid the built-in profiles that need an off plugin and marked the user's.

**Found.** The start screen's Webcam group had only *Webcam (MediaPipe)*. *Webcam (SaccadeJS)* has an analysis step, `events.saccades.velocity`, from the `events` plugin, and `events` was off on that computer (`plugins.json`), so D98 hid the profile. It worked as decided, and nothing on the screen said a profile had been left out or why. The same hides SAM's two profiles and the Teledyne cameras' four whenever `events` is off.

**Decided.**
- **Marked, not hidden.** `Tracker::profiles()` gives every built-in profile its `needs` (the plugins it uses that are off), as it did for the user's. The start screen already shows *(needs Events)* beside a profile that has any, and choosing it asks *Turn on and load*; `profile.list` and the web client say it too.
- **The SaccadeJS profile loses its analysis step.** It is the face and the gaze of both eyes on the screen; saccades are one step to add (`events.saccades.velocity`). It no longer uses `events`, so it is listed whether `events` is on or not. The list is empty (`"analysis": []`), not missing: a profile with no `analysis` key gets the default analyses (`default_analysis()`), and the default blinks step needs a pupil that this profile does not have, so tracking would not start. Blinks stay out: they read each eye's pupil, which this profile does not have.

**Not changed.** The profiles an off plugin brings are still not listed while it is off: its module is not loaded at the start (or they were taken out with it), so there is no list to mark. Listing them would need the names of a plugin's profiles without loading it; not asked, not built.

**Considered and not taken.** Keeping them hidden and saying so in a line (*3 profiles hidden: Events is off*). The PI chose to show them, marked, as the user's already were.
