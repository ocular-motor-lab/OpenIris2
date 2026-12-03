# D595: The pupil's rays are cast once and its area measured once; the radial shape keeps its rays' origin

- **Date:** 2026-12-02
- **Who:** the PI, asking *"why 3 passes of rays and two passes of weighted area?"*, then, shown that a version with one of each was as good on every measure and faster, *"Yes, do it"*
- **Spec:** SPEC 10.2 (the radial shape's origin), `docs/plugins.md` (`oi.pupil.centroid`), `pupil.hpp` (`refine_pupil`), `measures.hpp` (`PupilMeasure::ox`, `oy`)
- **Revises:** SPEC 10.2, whose radial shape had the area centroid for its origin

**Found.** `refine_pupil` cast the rays from the dark pixels' centroid and measured the weighted area. It did both again from the centroid that gave, then cast the rays a third time from the final centroid, so the radial shape's origin would be the reported center. Each cast took about 73 µs and each area about 88 µs (a pupil 50 px in radius, 640 × 480). Four versions were measured on the same frames: now, without the third cast, one area with two casts, and one of each.

- **Against the truth (rendered eyes, each frame once, every version on it):**
  - Open eye, still or moving, small, middle and large pupils: centers within 0.004 px of each other, 0.025 to 0.065 px from the truth.
  - Frame-to-frame noise of a still eye: 0.009 px for all.
  - The lid over a third of the pupil, the lids not read: all about 8.5 px off (the lid hides the pupil), within 0.05 px of each other.
- **The demo videos' gaze, frame-to-frame RMS:**
  - The steadiest look: 1.12′ and 1.67′ now against 1.11′ and 1.61′.
  - The whole video's slow movements, the left eye: 2.64′ against 2.67′.
  - Every difference has a 95 % range that includes zero.
- **A recording with no chinrest, shadows and lashes:**
  - Found as often.
  - The fit succeeds as often (93.5 % against 93.8 %).
  - The harder eye's jitter is 1.01 px against 0.93.
- **Where they differ most, neither is right:**
  - A pupil running off the edge of the picture (the demo's right eye, frames 3033 to 3073): the versions are up to 4.4° apart. Both measure the visible part, about 3.5° off the line through the frames either side (RMS 211′ now, 221′ with one area). Now is the jumpier there (108′ frame to frame against 67′).
  - A still eye with the lid over a third of the pupil and the lids read: one cast's fitted center is the closer in 52 of 60 frames (2.4 px against 2.6). In the other 8 it is 3.7 to 5 px off: two rays end at the edge of the 2 px band in which an end counts as on the lid, and with the noise one falls just outside it. Its start is 0.5 px lower and steady (both starts move under 0.12 px). That is a borderline ray in that geometry, not a property of one cast. With the eye moving, the two are the same (−0.04 px a frame, 95 % range −0.12 to +0.03).
- **Time in `refine_pupil`:**
  - 279, 423 and 701 µs now against 117, 189 and 339 µs with one of each, for pupils 31, 50 and 87 px in radius: 55 % less.
  - The recording, two cameras, 2,439 frame sets: 3.15 s against 2.6 s for the whole pipeline.

**Decided.**
- **One cast and one area.** The rays from the dark pixels' centroid (D457's first pass, then the pixels darker than the threshold near it), then the weighted area inside them: the center, the area, the moments. With too little of the edge seen, the dark pixels' centroid, as before.
- **The radial shape keeps its rays' origin.** `PupilMeasure` has `ox`, `oy`, and the contour stores them as its `origin` (`oi/pupil/contour`), as it always could. The fitted shape (D534) and the rays hidden at the lids are reckoned about that origin. The center (`oi/pupil/center`) is the area centroid, as before. The two are near each other, not the same point: a reader that took the contour's origin for the pupil's center reads the center instead.

**Not changed.** The first pass (D594), the pupil's sizes (D590), the edge's placement, the second look, the band's weights, the fit (D534).

**Measured with** a harness that switched the passes off by environment variables on a scratch branch (not merged), and `openiris2-process` on the sample videos and the recording.
