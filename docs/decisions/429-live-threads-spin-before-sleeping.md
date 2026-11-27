# D429. The live threads spin briefly before sleeping, not on small machines and not offline

- **Date:** 2026-11-08
- **Who:** Claude, in the first build (milestone 1)
- **Spec:** [SPEC 7.3](../spec/SPEC.md#73-paths-and-threads)

While waiting for a frame, the live threads spin for a short time (setting `engine.live_spin`, 2 ms
by default) before they sleep, because waking a sleeping thread can take milliseconds when its core
has gone idle. The measurement behind it, in the first build ("v1", milestone 1): the
99.9th-percentile latency dropped from 8.8 ms to under 0.5 ms with spinning. The spin was added in
the commit that fixed a lost wake-up between the live thread and its helper (libc++'s
`std::atomic::wait` lost wake-ups; a mutex-based signal with a short spin replaced it, and the live
mailbox spins briefly: commit 8f6af17, 2026-11-08).

Spinning has limits, each from a failure. On Windows CI (4 cores) the watchdog showed stopping hung
with no error: the camera and live threads at the highest priority, spinning while they waited for
frames, starved the normal-priority threads (the main thread, recording), which Windows runs
strictly after higher priorities (commit b82dd21, 2026-11-08). So: no spinning on machines with
fewer than 6 cores; on Windows, above-normal in place of the highest priority (high stays normal)
and spin loops that yield every 100 us. Yielding on macOS raised the 99.9th-percentile latency
several-fold, so the yield is Windows only (quality-of-service classes on macOS don't starve threads
anyway). Offline processing doesn't spin. CI steps got time limits so that a hang can't hold a
runner for hours.

In the spec before the decision log, the paragraph said this in one sentence: *"on Windows CI (4
cores), spinning high-priority threads starved the others and stopping hung"*, and the
8.8 ms to 0.5 ms comparison.
