# D531. The lights that reach an eye are the rig's, worked out when the rig changes, and fixed for a recording

- **Date:** 2026-11-28
- **Who:** the PI (#103: accepted Claude's recommendation); the reach rule itself is D528
- **Spec:** [SPEC 10.3](../spec/SPEC.md#103-glints), [PLUGINS-SPEC 8.9.1](../spec/PLUGINS-SPEC.md#891-the-lights), [D250](250-nothing-changes-while-a-recording-records.md), [D528](528-the-glints-are-one-per-light-that-reaches-the-eye-and-their-size-is-an-area.md)
- **Status:** built (#103). The fit's and the calibrations' lights are `reaching_lights`; the head-following step takes the reaching lights and says once when their number differs from the calibration's. The sample table and the recording's columns already followed the rig (tested); the shared-memory field list follows the layout, which any setting change rebuilds (read in the code, not tested on its own).

#103 asked what the pipeline does when the set of lights that reach an eye changes. One rule answers it: **the set belongs to the rig, not to a frame.**

1. **When the set is worked out.** At profile load and on every `rig.*` change, from the typical head's eye centers (`usual_eye_places`), as D528 defines it. It does not follow the head's
   pose, the slip or the calibrated head model. A head that leaves a beam shows as a glint that is not found (a status, a measurement); it does not change which lights are searched for or which
   columns exist.
2. **What a change does.** A new set rebuilds the sample's layout, as adding a step does. The layout does not keep a slot for every light up to `kMaxLights` with NaN in the ones that never reach
   the eye: that records columns that can never hold a value, which is what D528 removed.
3. **While recording.** The set is fixed at the start of the recording. D250 already keeps `rig.*` from changing while recording; a rig edited while tracking, not recording, takes effect from the
   next recording and never in the middle of a file. A recording has one set, and its sidecar says it.
4. **The consumers that still take every light** (the eye model's fit and the calibrations: `nearest_glint`, `GlobeInView::lights`) take the same set, so a calibration never predicts the glint of a
   light the glint step does not look for. The calibration record stores the set it was fitted with. Applied under another set, the engine says so visibly (a status and a log line); it does not
   correct silently.
5. **The streams** (shared memory, remote): the record's field list is fixed when a stream starts, so a changed set restarts the stream with the new list. It does not change in place.
6. **Tests:** a rig edit that adds, moves or aims a light changes the glint columns; the layout rebuilds; a recording refuses the edit; a calibration fitted under one set and applied under another
   reports it; a stream's field list follows the set at its start.

**Why:** the definition of `oi/glints` is promised once promoted ([D528](528-the-glints-are-one-per-light-that-reaches-the-eye-and-their-size-is-an-area.md)), so it needs one answer to
"when does the set change", and the simplest is the one the glint step already follows: it recomputes only when the rig changes.

**Not decided here:** a reach rule that follows the head's pose (an eye that really leaves a beam). If a lab needs it, it is a new decision, and its columns would still be fixed by the rig.
