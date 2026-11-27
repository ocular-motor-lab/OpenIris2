# D107. The sam plugin runs SAM 2.1 in image mode and fits the iris circle to the sclera's edge

- **Date:** 2026-11-12
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 16.6](../spec/PLUGINS-SPEC.md#166-a-segmentation-network-for-videos)

The `sam` plugin (commit 65a727e, 2026-11-12, for clinical and phone videos of eyes in visible light) runs Meta's SAM 2.1 small in **image mode, frame by frame**, not in SAM 2's video mode: each frame is prompted from the last frame where the iris was found (a box around its circle, clicks on the lids that are not the iris, that frame's mask), for the iris and again for the sclera. What the first version measured against the alternative, on a NOVEL clip: about 8 times faster than video mode, which keeps a memory of earlier frames (1.5 s a frame for two objects on an M2 Pro's GPU), and as good on color frames (both eyes found on every frame, within 0.7 px of video mode; the commit message says both eyes on 98 to 100% of frames, within 0.5 to 0.9 px).

The iris is fitted as **a circle on its edge next to the sclera**, not by the center of the iris mask: lids cut the iris's mask, so its center was 8 to 13 px off the iris's on that clip, and lids and lashes cut it with no sclera beyond. A circle fitted to the mask's edge where a second mask, the sclera's, lies just outside is not pulled by them. A circle on image edges alone (rays from a first guess) agreed with it to 0.3 to 0.4 px horizontally but found the iris on fewer frames (47 to 84%).

Gray frames needed the lids pointed out: on one eye of that clip (a dark iris, heavy lids, eyeshadow) the iris mask bled into the lash line without color, and image mode found the iris on 8% of frames in gray against 100% in color (video mode: 84% in gray). Negative clicks on the lids, above and below the iris, in both prompts brought gray to 100%, within 0.75 px of color's video mode. Whether the clicks are still needed in color frames is untried (open in 16.6).

The iris's size is held: its usual radius (the median of recent good frames) sizes the prompts and refuses circles more than 15% off it, and a frame whose circle fails gets the center alone at that radius. Without this, one bad fit made the next prompt bigger, its masks worse and the next fits worse: that eye was found on 62% of frames; with it, 98%.

Speed in the first version: about 1 s per eye and frame on the CPU, 0.4 s with CoreML (600 of the encoder's 678 operations; PyTorch on the same GPU took 0.2 s); the spec now says 0.2 s with CoreML on an M2 Pro. Slow, so for files, where offline processing computes every frame.
