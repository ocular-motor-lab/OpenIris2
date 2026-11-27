# D485. The headset's head pose comes from Varjo's frame loop, not from the eye camera frames

- **Date:** 2026-11-20
- **Who:** Claude, on the PI's XR-4
- **Spec:** [VARJO-SPEC 8.1](../spec/VARJO-SPEC.md#81-run-on-a-headset), [VARJO-SPEC 3](../spec/VARJO-SPEC.md#3-in-openiris-2-one-source-which-also-gives-the-head-and-varjos-gaze), [VARJO-SPEC 9](../spec/VARJO-SPEC.md#9-open-questions), [PLUGINS-SPEC 9.1](../spec/PLUGINS-SPEC.md#91-a-sources-own-outputs)

Question 2 of VARJO-SPEC 9 asked whether `hmdPose` is filled in for the eye camera stream, and whether it is the head at that frame's exposure (the check: shake the head; the pose should lead or lag nothing); if not, the fallback was OpenVR's pose at a given time. The design of section 10 (2026-11-11) and of VARJO-SPEC 3 took the pose that came **with each frame**, found by the frame's number, so the head and the eyes were the same moment with no interpolation.

The first run on an XR-4 (Varjo Base 4.16, SDK 4.14; commit dffbc26, 2026-11-22, run 2026-11-20) answered it: the XR-4's eye camera frames come with **no pose**: every frame's `hmdPose` is the identity, with or without Varjo's frame loop running. So the head's pose is now Varjo's pose from its frame loop (`varjo_WaitSync`, `varjo_FrameGetPose`, 75 Hz, worn or not), on a session of its own, interpolated to each frame's time (`varjo_headset.cpp`). Head turns of ±60° followed in the run. This is the alternative that [D129](129-varjo-head-pose-is-its-own-source.md) weighed on 2026-11-15 (the pose at its own rate, matched by time, only as exact as the two clocks agree), reached through the source: it still gives the head with every frame ([D463](463-source-gives-the-head-and-varjos-gaze.md)).

VARJO-SPEC 2, 3 and question 2 of 9 still describe the pose that comes with each frame (by the frame's number, no interpolation); they were not rewritten when this was found.
