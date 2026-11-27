# D418. Eye model view: the kind of eye, edited in mm and degrees

- **Date:** 2026-11-24
- **Who:** the PI
- **Spec:** [UI-SPEC 13.1](../spec/UI-SPEC.md#131-the-tabs), [PLUGINS-SPEC 8.5.4](../spec/PLUGINS-SPEC.md#854-the-eye-population)

**Settings · Eye model** ([13](../spec/UI-SPEC.md#13-settings-for-anyone), PLUGINS-SPEC 8.5.4; the PI: *"add a new tab to settings that is eye model … select the animal model (or ethnic model, or age model) … everything editable should not show the ratios it should show in mms or deg … transparently save it as ratios, changing the globe size would change all other parameters"*, *"part of the profile … pull from an eye model database file shipped with openiris"*): a view of Settings · Profile beside Rig. The kind of eye, from the database (`populations/eye-models.json`); then its numbers in millimeters, degrees and the reach ratio: the eyeball's radius (the one size, which moves every part with it), the pupil's distance, the cornea's center and radius, the iris, the eyes' distance, the pupil's range, kappa and the reach up and down; and, folded, how far a calibration may move each (±). A change makes "<kind> (edited)", kept whole in the profile (`subject.population_edited`), with *Reset to <kind>*. Not built: *Save as…* a new kind in the user's folder, the lists by species (the selector is flat).

Related: [D271](271-the-eyes-priors-as-ratios-the.md) (the eye population and what a profile keeps of it), [D262](262-millimeters-and-pixels-never-ratios.md) (the numbers shown in millimeters and degrees).
