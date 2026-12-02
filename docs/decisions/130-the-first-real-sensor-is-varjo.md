# D130. The first real sensor is the Varjo headset

- **Date:** 2026-11-15
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 9.2](../spec/PLUGINS-SPEC.md#92-sensors-are-sources-draft)
- **Revised by:** [D571](571-sensors-as-sources-wait-until-after-the-first-public-release.md) (Varjo does not need it: which sensor comes first is open, and nothing is built before the first public release)
- **Was cited as:** PLUGINS-SPEC 9.2 decision 3 (before the log)

Question 6 of the sensors-as-sources draft ([D113](113-sensors-are-sources-of-their-own.md)) was which IMU, on which goggles, would be the first real sensor. The PI answered 2026-11-15: the Varjo headset, whose head pose and gaze are already the cases the draft started from ([D129](129-varjo-head-pose-is-its-own-source.md)).

The order to build in changed with it. The first draft ended with a simulated IMU on the rendered goggles' head, moving, with its truth, the head pose box reading it (8.12), Varjo's gaze as a source of its own, and a real sensor. The order in 9.2 now: devices and several sources in a profile; a sensor's buffer and the read at the frame set's time; recording and replay; the Varjo device's three sources, first on the simulated headset (its truth tests the rest), then on the headset, the first real sensor; `head.sensor` reading *Varjo head*; an IMU for goggles, later.
