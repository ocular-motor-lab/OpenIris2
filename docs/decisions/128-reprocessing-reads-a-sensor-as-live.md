# D128. Reprocessing reads a sensor as live does, for now

- **Date:** 2026-11-15
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 9.2](../spec/PLUGINS-SPEC.md#92-sensors-are-sources-draft), [PLUGINS-SPEC 23](../spec/PLUGINS-SPEC.md#23-time-streams-and-steps-that-read-over-time-draft)
- **Was cited as:** PLUGINS-SPEC 9.2 decision 1 (before the log)

Question 2 of the sensors-as-sources draft ([D113](113-sensors-are-sources-of-their-own.md)) was how a step reads a sensor when a recording is reprocessed: by the same rule as live (the newest value at or before the frame set's time, so the same numbers as live), or interpolated between the values on either side (closer to the truth, but not what ran live). The PI answered 2026-11-15: the same rule, for now.

The reasoning, the PI's: most of the pipeline is thought of as a calculation per frame, on its own, but there is value in steps that depend on time, on the past and, depending on the circumstances, on the future (non-causal filtering); interpolating sensors at different rates is a small version of that. His note, as section 23's draft quoted it: *"Right now most is thought of as a per frame independent calculation but there is value in implementing things that depend over time. then they may depend on past and future depending on the circumstances. Interpolating sensors with different rates is a mini version of that."* So interpolation is not a mode of the sensor read; it waits for the steps that read over time, drafted the same day as [23](../spec/PLUGINS-SPEC.md#23-time-streams-and-steps-that-read-over-time-draft), and until then live and reprocessed runs give the same numbers.

In the spec: 9.2's "Read at the frame set's time" says reprocessing uses the same rule and that interpolating waits for 23. Related: [D155](155-analysis-components-stay-a-kind-apart.md) (analysis components a kind of their own, for a step that needs a sensor's whole stream).
