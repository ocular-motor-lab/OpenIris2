# D372. A webcam's iris, eyelids and face are declared marks too

- **Date:** 2026-11-14
- **Who:** the PI
- **Spec:** [UI-SPEC 8.2](../spec/UI-SPEC.md#82-subject-parameters), [UI-SPEC 5.2](../spec/UI-SPEC.md#52-cameras-view), [PLUGINS-SPEC 10](../spec/PLUGINS-SPEC.md#10-what-every-component-can-declare)

**A webcam's iris, eyelids and face are declared marks too** (the PI: "Yes, do it"): marks follow a resampled view's tilted square; two new kinds, an outline and a square; a mark can name the camera its frame output is on, a number written after its label (the face's score) and the words when it's not found. The interface's own drawing of them, and of "not found", is gone. The Cameras view draws every step's marks on the whole sensor.

Related: [D11](011-each-plugin-provides-an-overlay-as.md).

Revised by [D398](398-the-cameras-view-has-no-step.md) (the Cameras view draws no step's marks).
