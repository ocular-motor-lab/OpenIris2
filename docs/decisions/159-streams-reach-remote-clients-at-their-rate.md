# D159. Streams reach remote clients at their own rate, subscribed by name

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 23.3](../spec/PLUGINS-SPEC.md#233-the-direction)
- **Was cited as:** PLUGINS-SPEC 23.7 decision 6 (before the log)

The draft asked how streams reach remote clients: subscribed by name, each at its own rate, and the protocol's messages. The PI decided on 2026-11-16: *"Yes, own rate"*.

A client subscribes to a stream by name and gets it at its own rate (a 1 kHz IMU, Varjo's gaze), in messages of their own ([ENGINE-SPEC 5](../spec/ENGINE-SPEC.md#5-the-interface-protocol): their form when it is built); LSL gets an outlet per stream. The samples keep each frame set's value ([D158](158-streams-in-their-own-file-and-the-samples.md)), so a client that wants only the samples sees no change. It answers the question 5 of [9.2](../spec/PLUGINS-SPEC.md#92-sensors-are-sources-draft) (streams at a sensor's own rate, for analysis components and remote clients), which section 23 took up. With this every question of 23 was decided.
