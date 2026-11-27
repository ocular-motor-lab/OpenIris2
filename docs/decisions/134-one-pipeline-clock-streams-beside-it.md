# D134. One pipeline clock, streams beside it, and steps that declare their window

- **Date:** 2026-11-15
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 23.3](../spec/PLUGINS-SPEC.md#233-the-direction), [PLUGINS-SPEC 23.6](../spec/PLUGINS-SPEC.md#236-other-ways-considered)

Section 23 was drafted on 2026-11-15, asked by the PI, to take up streams at a sensor's own rate (the question 5 of [9.2](../spec/PLUGINS-SPEC.md#92-sensors-are-sources-draft)), which the PI had called *"a big decision I have been postponing"*, tied to others, and the PI's note with [D128](128-reprocessing-reads-a-sensor-as-live.md): *"Right now most is thought of as a per frame independent calculation but there is value in implementing things that depend over time. then they may depend on past and future depending on the circumstances. Interpolating sensors with different rates is a mini version of that."* Reprocessing a sensor as live does was the decision that note gave rise to; the same numbers live and reprocessed was its reason, and the reason the lookahead is a delay, not a mode.

The direction was agreed with the PI to draft the same day: **one pipeline clock, streams beside it, and steps that say how much time they read.**

- **The frame sets stay the pipeline's clock.** One sample per frame set, the steps of one frame as they were, with the latency they had.
- **Streams:** a stream is a timeline of its own, values each with its time on the engine's clock. A sensor source (9.2) gives one; later a camera that runs free (its measures); a step that gives several values per frame set (retinal strips) writes to a stream, not to the sample. Events are already one, sparse; the samples are the stream the frame sets pace. A stream's outputs are declared and defined as any outputs (with their scope: a headset's gaze is per eye) and its values are small records of them, laid out at Start. It is recorded in a file of its own (`<session>_<stream>.tsv`: its time, then its outputs' columns, named as the samples file's), and consumers subscribe by name: the recording, remote clients, LSL (an outlet per stream), shared memory (a block per stream), the Monitor (plotted at the stream's own rate).
- **Steps declare a window:** how far back they read (the past) and how far ahead (a lookahead), in ms, of the samples and of any stream they are connected to; a step of one frame has both at zero. The core keeps the history a window asks for, in rings sized at Start, and gives it to the step; a lookahead is a delay: the step runs that far behind the newest frame set, its outputs join the sample that much later, and what does not read them is not delayed.

**Other ways considered (the draft's 23.6), not taken:**

- **Everything brought to the frame sets:** sensors read at frame times and nothing else kept. The simplest, but rates are lost (a 1 kHz gyroscope with 250 Hz cameras, Varjo's gaze), and retinal strips can't be held.
- **Every stream equal, with no clock that paces** (as LSL or ROS: nodes on streams): general, but the frame sets' latency and the sample's one row per frame set would go, for much more machinery.
- **The future only when reprocessing:** simpler (nothing late live), but live and reprocessed would differ, and live gets no smoothing or interpolation at all.

The six questions the direction left open were decided on 2026-11-15 and 2026-11-16: [D155](155-analysis-components-stay-a-kind-apart.md), [D156](156-lookaheads-live-as-a-declared-delay.md), [D157](157-a-longer-lookahead-only-when-reprocessing.md), [D135](135-the-step-declares-its-own-window.md), [D158](158-streams-in-their-own-file-and-the-samples.md), [D159](159-streams-reach-remote-clients-at-their-rate.md).
