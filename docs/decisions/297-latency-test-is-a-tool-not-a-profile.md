# D297. The latency test is a tool in the main menu, not a profile; plugins can add tools

- **Date:** 2026-11-26
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 21.1](../spec/PLUGINS-SPEC.md#211-what-a-plugin-is), [PLUGINS-SPEC 22.4](../spec/PLUGINS-SPEC.md#224-profiles-from-plugins), [PLUGINS-SPEC 22.8](../spec/PLUGINS-SPEC.md#228-open-questions), [PLUGINS-SPEC 7](../spec/PLUGINS-SPEC.md#7-analysis-components)

Answers question 5 of 22.8 ("The latency test, and tools as plugins"), which [D133](133-latency-test-and-tools-as-plugins.md) left open on 2026-11-15 after the PI's *"latency test should move to a plugin that is disabled by default"* and *"I don't think we need both, maybe tools are types of plugins too. not sure"*. There were two latency tests: the *Latency test* profile and the *Latency test* window (a simulated loop with known delays, `latency.cpp` in the core, and `openiris2-latency`).

The PI, 2026-11-26 (issue #55): the latency test is not a profile; it is a tool that opens from the main menu. There could be other tools there: file conversions, other hardware tests, and so on. So the profile went (`src/core/profiles/latency_test.json`, with its lines in the profiles README, `docs/plugins.md`, SPEC 17.2 and the roadmap, commit 041b8ed) and the window stays. In the same decision: plugins can add tools to the main menu, a window or a command of its own, off at first, the way the latency test is a tool in the core today. Implementing plugin tools is not needed for the first public version (backlog issue #76).

Open when plugin tools are picked up: how a plugin declares a tool (a window, a command, or both), where it appears in the main menu, and whether the latency test moves out of the core into a plugin (D133's question; `latency.cpp` and `openiris2-latency` are in the core now).

In PLUGINS-SPEC the answer changed three places: question 5 of 22.8 is gone, 22.4's list of the core's profiles no longer names the *Latency test*, and 7's saccade paragraph no longer says the latency test names no analysis.

Revises [D133](133-latency-test-and-tools-as-plugins.md).
