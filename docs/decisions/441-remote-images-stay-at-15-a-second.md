# D441. Images for remote interfaces stay at most 15 a second, base64 in the JSON messages

- **Date:** 2026-11-09
- **Who:** the PI
- **Spec:** [ENGINE-SPEC 5.8](../spec/ENGINE-SPEC.md#58-images-and-samples-for-display), [ENGINE-SPEC 1](../spec/ENGINE-SPEC.md#1-goals)

Question 3 of the engine design's first draft (f724c73) asked for the image rate and the transport for an interface: keep at most 15 images a second, or allow 30 on a local network? Base64 in JSON costs a third more; should binary messages (WebSocket, or a second stream) come when it matters? The PI's answer (c55727c, 2026-11-09): at most 15 images a second, base64 in the JSON messages, as the eye-image subscription already did: enough to see and adjust. The draft had written the rate as "at most 15 Hz for now" with an **[open]** mark; the answer removed the mark.

Binary messages remain for WebSocket, step 11 of [9](../spec/ENGINE-SPEC.md#9-steps), not built. Remote is for running a session from another computer, not for the data channel: stimulus programs keep shared memory and UDP ([1](../spec/ENGINE-SPEC.md#1-goals)).
