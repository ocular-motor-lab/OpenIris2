# D476. The rendered rig's cameras lose the same frames: the rig keeps one list of frames

- **Date:** 2026-11-16
- **Who:** Claude
- **Spec:** [RENDERED-EYE-SPEC 10.1](../spec/RENDERED-EYE-SPEC.md#101-real-time-the-rigs-cameras-together), [RENDERED-EYE-SPEC 11](../spec/RENDERED-EYE-SPEC.md#11-tests-and-what-they-measured)

On 2026-11-10 (commit 2787d41, "rendered cameras skip together") a camera that fell behind and skipped frames made the rig's other cameras skip the same ones, as cameras triggered together do, so the frame sets stay complete on a busy machine. That was not enough: on 2026-11-16 (commit 4a06465, "Rendered rig's cameras lose the same frames in real time") each rendered camera still checked its own lateness and skipped to its own frame number; with every render late (they share all the cores) the cameras leapfrogged and almost no frame sets formed. With 12 busy loops on the 10 cores, six cameras made 1 frame set in 30 s and about 75 frames a second were left without a partner.

The rig now keeps one list of the frames it takes. The first camera to need a frame after the rig's newest decides the next (the next number or, more than the 50 ms buffer late, the frame now due); the others take the rig's frames after their last, in order. Before deciding, a camera waits for those still on the frame before the newest: while one renders it (it comes soon), or up to 0.25 s after it went back to the tracker (a camera that has stopped holds the rig once). One that comes back after its next frame left its buffer takes the rig's newest. A frame's time stays its number over the rate (one clock for the rig, also after a rate change), and the first camera to render a frame computes the eyes in it for all. Offline every camera still renders every frame.

Measured, live on a busy computer (12 busy loops on the 10 cores, with other sessions' work), frame sets a second and frames a second left without a partner, before and with the rig's frames:

| Profile | Before | The rig's frames |
|---|---|---|
| "...three cameras per eye", 30 Hz, 30 s | 1 frame set in 30 s; 75 without a partner | 12, steady; none without a partner |
| "Synthetic DPI rig (realistic)", 2 cameras at 100 Hz, 20 s | 7.5, uneven (3 to 12); 43 without a partner | 24, steady; none without a partner |

The cameras lost as many frames either way (the six, 18 of their 30 a second); now they lose the same ones. Unloaded, the profiles run at their full rates. A new test, six cameras at 100 Hz each taken every 60 to 85 ms, keeps 21 of 21 frames shared by all six (1 of 106 before); the spec states it as at least 90 % of the frames any camera keeps, every camera keeps.
