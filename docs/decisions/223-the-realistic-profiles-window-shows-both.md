# D223. The realistic profile's window shows both lids; the skin's level from skin

- **Date:** 2026-11-21
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 24.3](../spec/PLUGINS-SPEC.md#243-how-per-frame-and-view)

**The realistic profile's window shows both lids; the skin's level from skin** ([24.3](../spec/PLUGINS-SPEC.md#243-how-per-frame-and-view)): 320 × 300 from y 90 (was 240 tall from y 150, which left the upper lid out: the step put it on the iris in 110 to 120 of 120 frames); the skin's level learned only from a band that shows skin; both lids found in 100 % of open eyes, 2 to 5 px off. A lid out of the picture can still be put on what's there (24.10's Open).

From PLUGINS-SPEC 24.3: a band with little skin (a lid near the window's edge) lowered the skin's level toward the iris's texture; on the realistic profile's window the upper lid was found in 87.5 % of open eyes, 8 px off, against 100 % and 2.3 px once the level was learned only from a band that shows skin (2026-11-21). At 240 tall from y 150 the window left the upper lid out, and the step reported one in 110 to 120 of 120 frames.

From PLUGINS-SPEC 24.10 (Open): telling a band that shows no skin from one that does, frame by frame, was not robust: on 2026-11-21 three tries each lost real lids or let a reflection through. So until skin has shown it a lid out of the picture is not looked for, but once it has (the lid seen before, or a reflection passing for skin), its level stands.
