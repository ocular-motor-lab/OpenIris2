# D520. The columns beside the values: a recording carries only what needs the frame's images; the rest is said once or worked out

- **Date:** 2026-11-27
- **Who:** the PI
- **Spec:** [SPEC 10.7](../spec/SPEC.md#107-status-and-quality), [PLUGINS-SPEC 8.8](../spec/PLUGINS-SPEC.md#88-one-target-and-a-model-from-the-start), [PLUGINS-SPEC 3.1](../spec/PLUGINS-SPEC.md#31-measures), [outputs README](../outputs/README.md), [file formats](../file-formats.md)
- **Revises:** [D77](077-one-label-for-how-gaze-was-made.md)

**The decision** (the PI, 2026-11-27, issues [#85](https://github.com/ocular-motor-lab/OpenIris2/issues/85) and [#95](https://github.com/ocular-motor-lab/OpenIris2/issues/95)): the columns beside the values (status, quality, labels, counts) are the ones always written, so they are the ones to reduce.

- **Recorded:** only what needs the frame's images or the live run, so nobody can rebuild it: `status`, and the real qualities (the pupil center's, the embedding's, the skin's, and both eyes' gaze together, where a fallback shows).
- **Said once:** what is fixed per calibration or session goes into the calibration record or the sidecar. A gaze's `basis` is no column of `oi/eye/angles` or `oi/gaze/conjugate_angles`: its provenance (`fitted`, `taught`, `average`, `by_hand`, `by_the_iris`) is the `basis` key of the model's values in the calibration record, once.
- **Not recorded:** arithmetic on recorded columns, the sidecar, the record or a constant. A list's count is its items that are not NaN (`glints_count` went); "outside" is h or v more than 1° beyond the eye's `range_deg`; "beyond" for the slip is `moved` against `pipeline.head.slip.range`.
- **Gone with them:** `slip.what` (the rig says), `slip.range`, the slip's quality; `eyelids/opening.corners` (part of the eye model); `dpi/p4.why` (the status says it failed; the Eyes tab's zoom no longer prints a reason); the glints' `purkinje` (they are all P1) and `source` (slot k is light k, an unfound light leaves its slot NaN, slots are not packed; with no light known the slots are the bright spots by nearness to the pupil and carry no light number); vergence's quality (the conjugate's, the same number); `oi/eye/center`'s quality (NaN); the status words `skipped` and `held` (no step produced either), so the calibration record's `statuses` are 0 to 7 and `not_tracked` is 100.
- **A fallback** shows in the quality of both eyes together (`oi/gaze/conjugate_angles`: 1 with every input, below 1 with a reduced model; the lowest of the eyes'). Each eye's own quality stays in the sample and is no column: the PI wants no more columns (2026-11-28).
- **Label values** written into recorded columns are lowercase snake_case, like the status words (`pupil-glint` stays: it is in the calibration record, not in a sample column). No label is left in a sample, and none is fixed for a session, so the "fixed label goes to the sidecar" mechanism has no user and is not built; the README no longer promises it.

**Not taken.** A switch per field in the record list (data columns already have a selection by output). Metadata as outputs of their own. A glint slot only for the lights its rig says can reach the eye: tentative (the PI, "Maybe…"), waits for the rig work and the PI's answer. Keeping a status word nothing produces so the freeze lists it.
