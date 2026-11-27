# D133. The latency test, and tools as plugins: left open

- **Date:** 2026-11-15
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 22.8](../spec/PLUGINS-SPEC.md#228-open-questions)

Question 5 of 22.8, raised by the PI on 2026-11-15 (commit 85a95c0, "The latency test's place is an open question"): first *"latency test should move to a plugin that is disabled by default"*, then *"I don't think we need both, maybe tools are types of plugins too. not sure"*. There are two latency tests: the *Latency test* profile and the *Latency test* window (Tools: a simulated loop with known delays, `latency.cpp` in the core, and `openiris2-latency`). Left open: whether one goes; whether a plugin can be a tool (a window or command of its own, off at first), the latency test the first, its code out of the core. Until then both stay. The question stayed open in 22.8 until 2026-11-26.

Revised by [D297](297-latency-test-is-a-tool-not-a-profile.md).
