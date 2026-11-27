# D143. Separate panels in the Monitor for torsion in 3D and raw torsion

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5.2](../spec/PLUGINS-SPEC.md#852-raw-torsion-and-torsion-in-3d)
- **Was cited as:** PLUGINS-SPEC 8.5.2 decision 1 (before the log)

The draft of 8.5.2 (2026-11-16) asked it as its question 1, "Monitor's torsion panel": show the torsion in 3D (the eye orientation's third angle) when the eye model is in effect, else the raw angle, labelled which (the draft's recommendation)? Or always the raw angle, with the 3D torsion as a panel of its own? The PI answered the same day: separate panels.

*Torsion* is a panel kind like *Gaze horizontal* and *Gaze vertical*: the torsion about the line of sight in degrees, each eye, from the eye orientation, once an eye model is in effect. The raw angle stays a panel of its own (*Any measure*, `oi/torsion/angle`), named as raw: the iris's rotation in the image. A profile chooses either or both; the demo videos' profile shows both.

Built 2026-11-21, with the name *Raw torsion* on the output's definition. UI-SPEC's log has the PI's words from that day: *"The monitor is missing a torsion from the 3D gaze. The other maybe should be labeled raw torsion"* ([UI-SPEC 6.1](../spec/UI-SPEC.md#61-trace-panels)). Related: [D228](228-torsion-only-with-an-eye-model.md) (after which the raw angle is read through the eye model, in the camera's frame, and the torsion in 3D is the third angle of the eye's orientation in the head).

From UI-SPEC 10 (UI-SPEC 6.1, 2026-11-21): in the interface the panel kind *Torsion* plots each eye's torsion in the head, the third angle of the eye model's orientation (`oi/gaze/eye_orientation`: Listing's law and the torsion measured together, as the subject sees it); `oi/torsion/angle`, the iris turned in the image against the reference, is named *Raw torsion*.
