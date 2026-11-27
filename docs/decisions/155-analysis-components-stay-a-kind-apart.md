# D155. Analysis components stay a kind of their own, apart from steps with windows

- **Date:** 2026-11-16
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 23.1](../spec/PLUGINS-SPEC.md#231-whats-there), [PLUGINS-SPEC 23.8](../spec/PLUGINS-SPEC.md#238-built-in-this-order)
- **Was cited as:** PLUGINS-SPEC 23.7 decision 1 (before the log)

The draft asked whether analysis plugins should be steps with windows (one kind instead of two, "causal or needs the future" becoming the window) or stay a kind of their own. The PI decided on 2026-11-16: *"Keep them apart"*.

They were made apart so that a slow one never delays a frame (their own thread, after the sample is published), so that a slow one drops samples rather than stalling tracking (a bounded queue, with the pool sized for it full), and so that they can run again from a recording's samples alone, without its images. One kind could have kept all three, but only by building each into the steps; apart they have them already. They keep their own history and `causal()`; the windows are the steps'.

In the order of 23.8 the step "analysis plugins as steps with windows, if question 1 says so" became "not done: they stay a kind of their own". Part of [D134](134-one-pipeline-clock-streams-beside-it.md).
