# D399. Playing several cameras' files, they seek together

- **Date:** 2026-11-17
- **Who:** the PI
- **Spec:** [UI-SPEC 6.1](../spec/UI-SPEC.md#61-trace-panels), [SPEC 16.4](../spec/SPEC.md#164-playback)

**Playing several cameras' files, they seek together** (the PI: "the images of the two eyes are out of sync" when scrolling, in every view): a seek is applied by every camera at the same frame. The Monitor keeps 40 s of the file either side of the frame shown; its thumbnails say which eye.
