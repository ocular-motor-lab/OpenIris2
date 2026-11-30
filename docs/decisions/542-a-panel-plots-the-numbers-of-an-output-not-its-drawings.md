# D542. A panel plots the numbers of an output, not its drawings

- **Date:** 2026-11-29
- **Who:** the PI (seeing torsion's panel: "all the wedges of torsion showed up in the monitor! I don't think I want that")
- **Spec:** [ENGINE-SPEC 5.10](../spec/ENGINE-SPEC.md), [D353](353-trace-panels-plot-the-output-they.md)
- **Status:** built.

A Monitor panel that names an output by its ID ([D353](353-trace-panels-plot-the-output-they.md)) draws a line for each **number** field of it. A field of many numbers, which is a drawing and not a trace (a polygon: torsion's two rings of 36 points and its 12 wedges; a radial outline; a vector of weights), has no line. The rule is by the field's type, not by the output: `oi/torsion/angle` gives its angle for each eye and none of its rings, and the same goes for any output that declares such fields. Lists (the glints) and points keep their lines.

**Why:** the rings and wedges are in the output so the overlay can draw them; as lines they made 362 channels of a panel whose history keeps 32, and nothing one can read.
