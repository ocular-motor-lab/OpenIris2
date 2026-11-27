# D425. Steps and a camera's rotation change while tracking

- **Date:** 2026-11-25
- **Who:** the PI
- **Spec:** [UI-SPEC 4](../spec/UI-SPEC.md#4-setup), [SPEC 7.3](../spec/SPEC.md#73-paths-and-threads)

**Steps and a camera's rotation change while tracking** (the PI: *"I wonder if this could be implemented and maybe also other changes to the data pipeline that now cannot be done"*): adding, removing, replacing or connecting a step, and a camera's rotation, apply while tracking by making the live side's data again (SPEC 7.3); not while recording or calibrating. A rotation or mirror a person changes forgets the models (*"it would never ever happen that you would change the rotation or the mirroring and expect to carry over a calibration"*) and turns the eyes' regions with the image.

Revises [D325](325-while-tracking-the-data-pipeline-says.md).

Revises [D325](325-while-tracking-the-data-pipeline-says.md) in what it says of the steps, which changed only while stopped. Related: [D250](250-nothing-changes-while-a-recording-records.md) (not while recording or calibrating).
