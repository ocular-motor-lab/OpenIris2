# D136. An eyelid step for infrared cameras, under a millisecond, and the first test of the window of the past

- **Date:** 2026-11-15
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 24](../spec/PLUGINS-SPEC.md#24-infrared-eyelids-the-first-step-that-reads-over-time), [PLUGINS-SPEC 24.1](../spec/PLUGINS-SPEC.md#241-why)

Infrared cameras had no eyelid step ([SPEC 10.5](../spec/SPEC.md#105-eyelids)): the webcam's (`iris.mediapipe`) takes milliseconds on color faces, and SAM (`iris.sam`) about 0.2 s a frame, offline. The PI asked for one: *"any way to do eyelids tracking in sub-ms timing?"*; *"but eyelashes complicate that a lot"*; *"it is also a test of the [steps] that use a window of time. Something we haven't done yet."*

So `eyelids.edges` was drafted on 2026-11-15 (section 24 with questions for the PI) for two reasons. Blink kinematics and the eye's opening at 500 to 1000 Hz need a step well under 1 ms a frame and view, which stays on the lid through lashes and mascara. And it is the first step to read its past through the core's window (23.3) instead of keeping it inside itself: the test that the second step of 23.8 needs, on a step that depends on time by nature. What it tests in 23: the core's rings of the past, sized at Start; a step reading its own last outputs; data kept for the window and not recorded; a seek refilling the window; the same numbers live and reprocessed.

The same day a prototype on the sample videos changed its method, and the PI answered the questions about the output's shape, the order and mascara: [D138](138-lids-found-every-frame-not-matched.md), [D137](137-the-lids-shape-as-three-points.md), [D139](139-memory-first-then-the-eyelid-step.md), [D140](140-no-eyelid-lookahead-for-now.md), [D141](141-mascara-an-option-of-rendered-eyes.md).
