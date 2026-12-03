# D589: The Monitor's panels are one signal each, titled and united from the output definitions; the default is eye angles in degrees, pupil px until a calibration, with a prompt to do a one-point calibration; Velocity goes

- **Date:** 2026-12-02
- **Who:** the PI, in a design discussion of the Monitor ("it's been ignored for a while", 2026-12-02)
- **Spec:** [UI-SPEC 6.1](../spec/UI-SPEC.md#61-trace-panels)
- **Revises:** [D307](307-one-measure-per-trace-panel-panels.md) (what a panel is), [D347](347-with-a-calibration-monitor-shows-calibrated.md) (nothing switches with a calibration), the default panels of UI-SPEC 6.1.

**Decided.**
- **A panel is one signal of one output, for each eye where the output has one.** Left and right eye share a panel, and so does the head's yaw, pitch and roll (the head's one pose). The three angles of an eye movement are never grouped: *Eye horizontal*, *Eye vertical*, *Eye torsion* and *Raw torsion* are four panels.
- **Names and units come from the output definitions, one rule for every panel and both clients:** the output's name and the field's name, and the field's unit (pupil center x, px; eye angles horizontal, deg). The kind table typed in `monitor.cpp` (title, units, help per kind) goes: a kind is a shortcut naming an output and a field, and what it shows is read from the definition. The web client no longer shows an output's ID as a title. *Add panel* is one list grouped by what is measured (the ID's library and family: Pupil, Eye, Head, Gaze…), no "Other outputs" heading.
- **Velocity is removed.** It was the pupil's speed in px/s, not a velocity. Raw torsion stays.
- **A panel keeps one meaning. Nothing switches with a calibration.** An eye-angle panel with no calibration says "needs a calibration" and draws no line, and its lines appear in place once there is one. Adding and removing panels behaves the same before and after.
- **The default for a profile with no panel list, chosen once when it is loaded from what its pipeline produces:** *Eye horizontal* and *Eye vertical* in degrees if eye angles are produced; else the pupil's x and y in px, and the Monitor says that a one-point calibration is enough to get a rough approximation in degrees. A profile's own list always wins.
- **Considered and dropped (the PI, 2026-12-02):** approximate eye angles from the iris size, shown when there is no calibration. It needs a new engine output, not a Monitor change, and the aim is that people do a one-point calibration.
- **Not now:** saccade and blink shading made visible with a legend (no saccade or blink detection yet), a Glints panel, an Eye-opening panel.

**Not built.** Everything above is the design; the Monitor is as before.

Changes UI-SPEC 6.1 when built.
