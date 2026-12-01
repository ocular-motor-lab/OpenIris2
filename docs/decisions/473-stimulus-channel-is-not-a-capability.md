# D473. The capabilities list has no stimulus channel: calibration targets go through presenters

- **Date:** 2026-11-15
- **Who:** Claude, in the review of SPEC against the code
- **Spec:** [SPEC 12.2](../spec/SPEC.md#122-capabilities), [PLUGINS-SPEC 8.3](../spec/PLUGINS-SPEC.md#83-targets-and-who-shows-them)

The first draft of SPEC's capabilities list ([12.2](../spec/SPEC.md#122-capabilities)) had a **stimulus channel** connected ("needed by remote-driven calibration"): a source would say whether a stimulus program was connected, so a calibration driven by another program could be offered. Calibration targets went through presenters instead, decided on 2026-11-08 and 2026-11-09 ([D23](023-calibration-targets-go-through-a-presenter.md), [D41](041-calibration-targets-are-shown-in-one.md)): the program that shows the targets (the engine's own screen, a remote interface, or a separate program over the remote API) connects to the calibration as a presenter, not as a property of the camera source ([PLUGINS-SPEC 8.3](../spec/PLUGINS-SPEC.md#83-targets-and-who-shows-them)).

The review of SPEC against the code on 2026-11-15 (commit 37d6ea8) took the item out of the list and said so in one sentence under it ("A *stimulus channel* was once on this list, for calibrations driven by another program; those targets go through presenters instead"). The code's `Capabilities` has five flags: seekable, movable ROI, exposure control, hardware timestamps, illuminator geometry. SPEC 12.2 now says only that such targets go through presenters.

The list had lost another item earlier: *provides measures* ("the source computes some measures itself", 2026-11-07 draft) went on 2026-11-11 (commit 0e49567, with PLUGINS-SPEC 9.1's draft), because a source that measures something itself declares those outputs as a step does, and is the step `source` that other steps' inputs connect to; a capability is not needed to say it ([PLUGINS-SPEC 9.1](../spec/PLUGINS-SPEC.md#91-a-sources-own-outputs)).
