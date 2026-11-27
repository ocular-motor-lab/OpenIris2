# D131. Torsion reworked after its first run on real irises

- **Date:** 2026-11-15
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.5.1](../spec/PLUGINS-SPEC.md#851-torsion-from-the-iris-pattern)

**Torsion reworked after its first run on real irises** ([8.5.1](../spec/PLUGINS-SPEC.md#851-torsion-from-the-iris-pattern)): each ring the mean of circles across its band; each ring's pattern in units of its spread, clipped; the torsion from 12 wedges' own shifts, fitted robustly with a distortion once and twice around the iris (the PI's idea: wedges, and something like a lasso to drop those that disagree; dropping them outright was tried and was worse off the camera's axis); a peak at the end of the range searched is `failed`; glints masked with their halos from `oi/glints`. The demo videos' left–right agreement and the ray-traced eyes with the lids over the iris are tests.

From 8.5.1: the clip at 1.5 of each ring's pattern (in units of its spread): without it a few strong edges (a lid, a lash, a reflection) outvote the faint texture; on the demo videos the frames failed went from 44 % to 12 %.
