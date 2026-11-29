# D534. The pupil's shape is a fit: a few harmonics of the radius around a fitted center, in a new output `oi/pupil/shape`

- **Date:** 2026-11-29
- **Who:** the PI (#99: "I really want to move to the harmonic or Fourier fit. I think it is much cleaner and general", 2026-11-28; the fields agreed in conversation, 2026-11-29)
- **Spec:** [SPEC 10.2](../spec/SPEC.md#102-pupil), [PLUGINS-SPEC 3.5](../spec/PLUGINS-SPEC.md#35-small-outputs-facets)
- **Status:** decided, not built (#99). The specs are edited when it is built.

Nothing is fitted to the pupil's edge today: `oi/pupil/center` and `oi/pupil/size` are the area centroid and the area of the measured region (the seen radii with the unseen ones filled by interpolating the radius, the edge band weighted by gray level), `oi/pupil/contour` is the raw radii, `oi/pupil/ellipse` the moment ellipse. The pupil is not an ellipse (the cornea, the viewing angle, the person: an egg shape, an irregular pupil), and a lid-cut edge is taken as the pupil's.

**The decision.**

1. **A new output `oi/pupil/shape`**, from `pupil.centroid`: the pupil's edge as r(θ) = r0 + Σ (a_k cos kθ + b_k sin kθ) about a fitted center. Its fields:
   - `center` (px): the point the final radii are measured from; order 1 is zero about it, so it is not stored.
   - `radius` r0 (px).
   - `harmonics`: the (a_k, b_k) of orders 2 to K, in px, cos/sin (linear, no wrap, no undefined phase at zero amplitude); K is a setting, the field's capacity is 8, with a count in use. Amplitude, phase, the ellipse's axes and angle, and the fitted area (π(r0² + ½Σ(a_k²+b_k²))) are arithmetic for readers.
   - `gap` (deg): the longest stretch of the edge with no evidence. The share seen is the header's `quality`, as for every output.
   - It is drawn as the fitted closed curve. The rays kept and not kept stay `oi/pupil/contour`'s overlay; nothing is duplicated.
2. **The fit:** least squares of the seen radii, the center free (order 1 is never penalized, it is the center), a penalty on orders 2 and up that grows with k² (a round pupil where the data say nothing, never a shape the data do not ask for), robust weights (Huber; a hand-made version is today's outlier and dent rules). The center is the point where order 1 vanishes: the final coefficients are re-expressed about the fitted center from the curve, with no new ray casting. Rays start from a point inside the pupil, as today's.
3. **Visible, not absorbed:** a fitted curve that is not convex or not positive is flagged live; so is how many rays the robust weights rejected. They are not recorded columns. Where the edge was not seen, the fit's curve is a prior, not a measure, and `gap` and `quality` say how much of it there is.
4. **What stays:** `oi/pupil/center` is the area centroid and `oi/pupil/size` the area, as measured and stable. The shape's center and the area centroid are two centers; their difference is what the lid and the glints did. Which one a gaze step reads is its own setting, decided when it is built. `oi/pupil/ellipse` and `oi/pupil/contour` stay proposed; the ellipse, which torsion, the eye model's fit and DPI read, becomes arithmetic on `shape` (the best ellipse, or the longest and shortest radius) with its error stated, and the consumers move to it before `ellipse` goes.
5. **Always on, and cheap:** the fit is part of `pupil.centroid` (the PI, 2026-11-29: "the harmonics are not optional I want them"). `pipeline.pupil.harmonics` sets K (default 4), not whether there is a fit. A few microseconds against the ray marching and the band pixels.
6. **Recorded** as columns like any output (about 9 numbers for K = 4); which outputs the default record list names stays the PI's call ([D512](512-no-shapes-file-geometry-is-columns.md)).

**What the prototype showed** (scratch scripts, not in the repo; the Varjo recording's 16-ray contours and a synthetic lid with 32 rays and 1 px noise):

- Real contours see all 16 rays in 1.4 % of frames (9 to 12 is typical); per-ray noise is about 1 to 1.5 px at a radius of 34. Order 2 is about 2.5 px (7 %), orders 3 to 7 are 0.5 to 0.9 px, the noise floor: K about 4 is the ceiling.
- On that recording the fitted center differs from the area centroid by 0.3 px (median), and hidden rays are not predicted better than today's fill: the gain is for lids and strongly non-circular pupils, not for glint gaps.
- A synthetic lid over 15, 30 and 45 % of the diameter: taking the lid edge as the pupil's puts the center out by 2.9, 7.5 and 12.7 px; with the lid's rays unseen, today's fill 1.0, 3.4 and 7.6, the harmonics 0.9, 1.6 and 3.0. A circle with a free center does almost as well; penalizing order 1 ruins it.

**Why harmonics, not a spline:** the numbers mean something (0 size, 1 center, 2 ellipticity and axis, 3 and up an egg or irregular shape), the fill in a gap follows from the global shape, and a prior in the same numbers is possible. A periodic spline has local coefficients and fills a gap by its smoothness penalty alone; it was worse in gaps of 90° or more. The model is Daugman's (2007) Fourier boundary.

**Not decided here, the direction only:**

- The eyelid outline (`oi/eyelids/outline`) as an optional input, so the rays behind a lid are unseen and not the pupil's edge. Without it the fit reads a lid-cut pupil as an elongated one and the status says so. The lid is the hard case; a touching lid costs little, a lid over a third of the pupil costs several px.
- A calibrated shape of the person's pupil, in the pupil's own plane and as a function of size (Wyatt 1995: shapes stable within a session and often longer, changing with size), through the eye model, as the penalty's target instead of a circle.
- A forward model of the oblique view (Aguirre 2019's entrance pupil through the cornea, computed per frame for a few rim points or as a table over gaze and size) that predicts the viewing angle's share of orders 2 and up, so what remains is the pupil's.
- A polar warp of the edge band with a smooth path through it, replacing the per-ray first crossing and its four repair rules; a machine-learned segmenter that predicts the whole pupil under a lid (EllSeg's idea) can produce the same `shape`.
- The rendered eyes, which know the true pupil under a lid, are the way to test any of these.
