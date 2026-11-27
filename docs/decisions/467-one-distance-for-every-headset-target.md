# D467. One distance for every target in a headset; targets at several depths aren't offered

- **Date:** 2026-11-11
- **Who:** the PI
- **Spec:** [VARJO-SPEC 11](../spec/VARJO-SPEC.md#11-targets-in-the-headset-draft), [PLUGINS-SPEC 8.12](../spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)
- **Was cited as:** VARJO-SPEC 11 decision 2 (before the log)

Question 2 of VARJO-SPEC 11 asked about depth. On a screen every target is at the screen's distance; in a headset a target can be drawn at any distance, and each eye's direction to it differs by the eyes' separation (Varjo gives the IPD it's set to), so a headset's target is a direction from between the eyes plus a distance. The question: *every target at one distance (a setting, say 1 m), or targets at two or more distances, which shows the fit where each eye is (from how the directions change with depth) and calibrates vergence?*

**Decision 2 (2026-11-11, commit d24fe1b): one distance for every target:** a setting, 1 m by default, the headset's counterpart of a screen's viewing distance, sent with each target; each eye's direction to it follows from the eyes' separation (the IPD Varjo reports). Targets at several depths aren't offered.

As built (VARJO-SPEC 11.1, [D487](487-openiris-draws-the-headset-targets-itself.md)): the distance is the rig's `rig.screen.distance`, a flat plane straight ahead that far, the only one of the screen's settings the headset uses; the 1 m default is not set by the plugin (the rig's default distance is the screen's, 600 mm), and PLUGINS-SPEC 8.12 lists a headset's targets at 1 m as not built. Parallax from the point between the eyes: [D108](108-parallax-each-eye-own-direction.md).
