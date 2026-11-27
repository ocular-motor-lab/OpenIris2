# D144. A reference away from primary position is discounted by Listing's law

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5.2](../spec/PLUGINS-SPEC.md#852-raw-torsion-and-torsion-in-3d), [PLUGINS-SPEC 8.5.1](../spec/PLUGINS-SPEC.md#851-torsion-from-the-iris-pattern)
- **Was cited as:** PLUGINS-SPEC 8.5.2 decision 2 (before the log)

The draft of 8.5.2 (2026-11-16) asked it as its question 2, "The reference's own torsion": taken looking at the center, a reference's torsion is zero. Taken looking elsewhere (the demo's steadiest look), is its torsion zero in Fick coordinates at its gaze (as the design then had it), or what Listing's law gives at its gaze (the draft's recommendation if the reference isn't at the center: an eye that follows Listing's law has some Fick torsion at an oblique gaze)?

The PI decided the same day, *"Ideally we should try to get a reference near primary position, but we may not and if thats the case we discount it"*. A reference is best taken near primary position (*Set torsion reference* then showed the center target), and its torsion is then zero. When it isn't (the demo's steadiest look, a subject who can't look straight ahead), its torsion is taken as what Listing's law gives at its gaze, primary position straight ahead, and the torsion in 3D is measured from that. Read on the eye with Listing's law's turn undone, a reference's torsion is what Listing's law gives at its gaze by construction.

Not tested yet: the draft's test, a reference taken looking 15° aside and up, the 3D torsion still right everywhere, against the rendered eyes' truth.

Related: [D196](196-kappa-a-turn-fixed-in-the.md) (the eye turned as Listing's law says for its line of sight, torsion the deviation from it) and [D244](244-the-torsion-reference-from-the-3d.md) (torsion is zero at the reference's moment, while a grid's kappa is fitted at the targets' mean torsion: the limit that remains).
