# D481. P4's spot must lie inside the pupil, all of it

- **Date:** 2026-11-17
- **Who:** Claude, in the DPI work on the rendered goggles
- **Spec:** [DPI-SPEC 7](../spec/DPI-SPEC.md#7-differences-from-ryans-plugin)

On the rendered goggles `dpi.p4` took the real P1, half on the pupil's edge, for P4 when P1 had been found elsewhere (commit 9d4f951, 2026-11-17), and a spot of the iris at the pupil's edge could be taken over the iris. Ryan's edge margin alone doesn't prevent it: a reflection on the edge shows inside the margin.

The rule: P4's spot, the pixels of the smoothed image above the background (now its level, [D294](294-p4-has-its-own-level-relative.md)) connected to its brightest pixel, P1's disk left out, must not reach outside the pupil at all; one that does is set aside whole and the next brightest is tried (up to 8 tries then, 3 since 2026-11-26: [D295](295-p4-a-resampled-centroid-three-tries.md)). On the smoothed image a set-aside spot takes its halo with it: on the image as it was, the halo stayed and was measured as P4. The price: a P4 within about the smoothing of the edge joins it and is left out, where the edge margin would cut it anyway.

Tests: where P1 is on the pupil's edge (16 of the 20 goggle frames) with P1 found elsewhere (not excluded), P4 is still P4, never P1; P4 left out on one frame, 3.9 px inside the pupil's edge. The reason is given to the interface as *Spot reaches the pupil's edge* (`dpi/p4`'s `why`, [D294](294-p4-has-its-own-level-relative.md)).

Related: [D480](480-p1-size-range-whole-regions-largest.md) (the same commit).
