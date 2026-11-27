# D129. Varjo's head pose is a source of its own

- **Date:** 2026-11-15
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 9.2](../spec/PLUGINS-SPEC.md#92-sensors-are-sources-draft), [PLUGINS-SPEC 9.1](../spec/PLUGINS-SPEC.md#91-a-sources-own-outputs)
- **Was cited as:** PLUGINS-SPEC 9.2 decision 2 (before the log)

Question 4 of the sensors-as-sources draft ([D113](113-sensors-are-sources-of-their-own.md)): the Varjo headset's head pose, with each eye-camera frame (as 9.1 gives it) or as a source of its own, to be checked on the headset. The draft laid out the two. With each eye-camera frame: exact, matched by frame number, if the SDK's pose is that frame's ([VARJO-SPEC 9](../spec/VARJO-SPEC.md#9-open-questions), question 2); but only at the cameras' rate, and lost with a frame the live path skipped. A source of its own (*Varjo head*): the headset's pose at its own rate, matched by time and recorded whole; only as exact as the two clocks agree.

The PI decided 2026-11-15: a source of its own, *"even if rather artificially"*. The device takes the pose that came with each eye-camera frame and gives it as the head source's value at that frame's time, so the frame set's read finds exactly it; if the SDK gives the pose at a rate of its own, the same source gives that instead. Varjo's gaze likewise (*Varjo gaze*), at its own rate, in place of one value per frame (VARJO-SPEC 10.8, decision 3, which cut it to one value per frame). 9.1 stays for what truly comes with a frame and has no rate of its own (a smart camera's measures).

Not built: the Varjo device with three sources (eye cameras, head, gaze) comes first on the simulated headset, then on the headset ([D130](130-the-first-real-sensor-is-varjo.md)); `head.sensor` then reads *Varjo head*.
