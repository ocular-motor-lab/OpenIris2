# D489. Each frame waits up to 10 ms for its Varjo gaze sample

- **Date:** 2026-11-22
- **Who:** the PI, accepting a proposal of Claude's
- **Spec:** [VARJO-SPEC 8.1](../spec/VARJO-SPEC.md#81-run-on-a-headset), [VARJO-SPEC 3](../spec/VARJO-SPEC.md#3-in-openiris-2-one-source-which-also-gives-the-head-and-varjos-gaze), [PLUGINS-SPEC 9.1](../spec/PLUGINS-SPEC.md#91-a-sources-own-outputs)

On the XR-4 (see [D486](486-first-xr4-run-of-the-varjo-plugin.md)) Varjo's gaze sample for a frame has the frame's exact time but comes about 2.6 ms after it (median; at most 4). The source looked the sample up when the frame arrived, so it was never there: `varjo/gaze` and `varjo/pupil` were never measured live. The first note of 2026-11-20 said *not fixed: not needed for now* (the PI).

On 2026-11-22 (commit 7724ac7) the PI accepted the cost of waiting: the headset's `grab()` waits for the sample with its frame's time, **at most 10 ms**, woken by the gaze thread (which reads Varjo's queue every 1 ms instead of 2), and only with `source.varjo.gaze` on. Varjo's callback still copies the image and returns at once. Measured on the XR-4, 10 s: Varjo's gaze on every frame but three blinks (49 of 1995), no frame lost; the latency from a frame's arrival 3.1 ms median instead of 0.8 (4.4 ms at p99.9), the pipeline itself unchanged (0.5 ms).

This gives the one value per camera frame of [D465](465-varjos-gaze-stays-one-value-per-frame.md) without losing the samples that arrive late. Question 4 of VARJO-SPEC 9 (the gaze sample's frame number, its latency) was written before this and was not rewritten.
