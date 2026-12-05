# D613. The pupil's size is the dark region's, its levels are read between pixels, and a speckle of noise is not an edge

- **Date:** 2026-12-04
- **Who:** the PI (#119, #120, #121; asked one at a time on 2026-12-01: state #121 in the definition, apply a rule for #119; on 2026-12-04, after main had cast the rays once (D596): "Yes, port them")
- **Spec:** [SPEC 10.2](../spec/SPEC.md#102-pupil)
- **Status:** built (#119, #120, #121)

An earlier version of this decision, written on 2026-12-01 for the code before D596 (a second pass that could be worse than the first, a fit that cost 46 µs), was committed on `claude/pupil-d572` and never merged. D596 and the one-loss fit (D534) took its speed work and its second-pass rule; what is left is below, measured again on main.

**What was measured** (rendered eyes, whose truth is exact; a 400 × 320 window, the pupil threshold 40, 32 rays, no smoothing; the code of main before and after, run in turn):

| | main | with this decision |
|---|---|---|
| a still eye, 4 mm, noise 2, 1000 realizations: the scatter of x / y / the size's radius | 0.0059 / 0.0058 / 0.0040 px | 0.0048 / 0.0050 / 0.0034 px |
| the same: the center's error against the truth | 0.0279 px | 0.0257 px |
| 400 random gazes, 6 mm, noise 5: the center's RMS error / the size's scatter | 0.210 / 0.582 px | 0.033 / 0.011 px |
| 3000 random gazes, 6 mm, noise 5: frames more than 1 px off | 16, up to 13.5 px | 0 (the worst 0.14 px) |
| the same: the least quality | 0.25 | 0.94 |
| the step, a pupil 25, 50, 74 and 97 px in radius, the least of 3 runs of 15 | 95, 158, 230, 310 µs | 96, 159, 233, 312 µs |

On the demo videos (3,962 frame sets, two eyes) the center changes by 0.005 px at the median, in 3 frames of the left eye and 1 of the right by more than 0.1 px (the most 0.78 px), in none by 1 px.

**The decision.**

1. **The pupil's and the iris's levels along the rays are read between pixels** (#120), not at the nearest pixel (bilinear, as the rays read them). The scatter of a still eye falls 14 to 19 %, the center's error against the truth 8 %; on 400 random gazes the size's scatter 1 to 8 %. It costs under 1 µs a frame.
2. **A crossing of the threshold is the edge only if the levels are still across it 1.5 px farther out** (#119, `kSpeckle`). With the pupil's level near the threshold (29.7 under 40) and noise of 5, a ray that stops on the first sample at or above the threshold stops on a speckle inside the pupil about one ray in three. The second look rescues them while at least half the rays saw the edge; when fewer did (12 of 32), the area was measured on the chord polygon of the rays that did, and the center landed up to 14 px off, the size up to 40 % low, one frame in 200 random gazes. Their quality read under 0.5 in most (the single cast is also the final one, since D596), but 0.78 and 0.91 in some. A speckle is a pixel's reach (bilinear reads spread it over a pixel each side) and the levels past it return to the pupil's; an edge rises through the threshold and on. Where the levels 1.5 px on can't be read (the image's edge), the crossing stands.
3. **The size is the dark region's, and its definition says so** (#121). The rendered iris has a pupillary ruff, a dark crenellated rim 1 to 3 px wide at the pupil's edge (as many real irises have): the picture's dark region reaches past the hole's rim, and the step, which finds its edge halfway between the pupil's level and the iris's just beyond it, measures that region. The size's radius reads 0.50, 0.44 and 0.33 px above the renderer's truth at 2, 4 and 6 mm; with a flat iris (`look.iris_contrast` 0) it is within 0.01 px at every size, whatever the noise and the pixel depth (the half-level edge itself is about 0.25 px outside the hole at every size; the weighted area reads 0.1 to 0.25 px more, falling as the pupil grows). No value changes, no meaning changes: `oi/pupil/size`'s definition and SPEC 10.2 say what the area is.
4. **Tests** (`tests/test_pupil_rendered.cpp`, on the rendered eyes): six frames of #119 that were 8 to 14 px off (they fail on main), a still eye's scatter (it fails on main: 0.0161 against a ceiling of 0.0150), the size's bias with a flat and with the rendered iris, and the step's cost per frame against a ceiling at the frame period at 500 Hz (the measured value is printed). The golden samples of the fixed recording moved a little and are rewritten (the size by at most 1.9 px² of 2705, 0.07 %; the ellipse's axes by 0.02 px; the gaze points by 0.025; the saccade's speeds by 0.4 %).

**Not taken.**

- Subtracting the ruff's share from the area, so rendered eyes read 0: a correction tuned to the renderer's iris, hidden, wrong on a real rim.
- A second truth in the renderer, the area of what is dark: the step's numbers are as they are; the definition says what they are.
- A fallback to the dark pixels' centroid where fewer than half the rays saw the edge (instead of the chord polygon): it would leave the rays stopped on noise as they are, and the cause is the rays.
- A longer look-ahead (2 px or more): an eyelash next to the pupil's edge would then count as a return below the threshold and the edge would be passed.

**Not verified.** Windows and a real camera; the 1.5 px has been looked at on the rendered eyes (noise 0, 2 and 5) and the demo videos only, not on a noisy recording of a real eye.
