# D618: The quick first pass takes a round blob smaller than the smallest pupil, not an elongated one

- **Date:** 2026-12-06
- **Who:** the PI, on the EyeLink 3 example (D612): the pupil often dropped after the eye model was set; setting the eye model's smallest pupil to 1 mm made it much more stable. Then: *"we need to handle better small pupils"*, and on the first pass's rule: *"I think it would be good to combine size and shape. So a small pupil that is still very round is more likely to be kept than a small pupil that is not round. But that can get messy quick"*. Chosen ("Size and shape") over a smallest pupil that follows the subject's own recent pupil.
- **Spec:** `docs/plugins.md` (`oi.pupil_approx.blob`), `approximate_pupil` and `PupilParams` (pupil.hpp)
- **Revises:** [D606](606-the-quick-first-pass-uses-the-pupils-sizes-in-mm-where-the-scale-is-known-and-the-globe-where-it-is-calibrated.md) and [D595](595-the-pupils-sizes-are-the-eye-models-with-room-for-a-scale-twice-off.md) (the smallest pupil of each tier is what a blob that is not round needs; a round one needs less), and [D594](594-the-quick-first-pass-takes-the-round-blob-darker-than-all-around-it.md) (the picture's 3 % floor likewise)

**Found.**
- With a scale measured at the eye (the camera known by the iris, or an eye model calibrated on the eye) the first pass's smallest pupil is the population's, as the cornea shows it, over a margin of 1 + 3 σ, about 1.12 where the rig's head tolerance is small against the camera's distance (D606). For the human, `pupil_min` is 2.0 mm (the textbook range; no source read, `docs/eye-population.md`): a radius of 10.9 px at the example's assumed scale. With the lens typed the margin is 2 and the limit about 6 px, under the picture's 3 % floor (7.7 px as a radius there).
- The example's pupil is 18 to 22 px across. The first pass measures the pixels under the threshold, and its blob is about 12 % narrower than the final pupil (19.7 px at the median against 22.4): under the limit in 99 % of the left eye's frames and all of the right's. Reprocessed with `rig.camera0.calibration` set to `iris` (the same limit a calibrated eye model gives), the right eye was found in 0 % of the frames and the left in 0.7 %.
- With the lens typed, the right eye's 750 misses were 375 blobs under the picture's 3 % floor (13.5 to 15.3 px across; the floor is 15.4 px for an eye half 512 px wide) and 374 with no contrast measured, which the code does only for a blob too thin to survive the erosion at step 4.
- Size alone does not tell a small pupil from a closing eye: on the sample videos the two closed-eye blobs the limit turns away are 18.6 and 19.1 px across (elongation 1.50 and 1.37); the example's small pupil is 18 to 22 px across with an elongation of 1.14 at the median (1.36 at the 95th percentile). Shape does lean the right way.

**Decided.**
- **The smallest pupil depends on the blob's shape.** A blob whose moments' major axis is `e` times its minor may be as small, as a radius, as `smallest × (s + (1 − s) × t)`, `t` = (`e` − 1) / (`e_full` − 1) between 0 and 1, `s` = `kPassRoundShare` = 0.5 and `e_full` = `kPassRoundEnough` = 1.4. A disc may be half as wide as the smallest pupil; a blob 1.4 times as long as wide or more needs all of it; between, by its elongation, in a line. The same `e` is the one the limit of 3 reads (ElSe's, D594), which stays.
- **It is the first pass's whole smallest pupil:** the mm one (D595, D606) and the picture's 3 % floor, which are one number, `min_radius`, there (`approximate_pupil`).
- **One field:** `PupilParams::round_share` (1: the smallest for every blob, the default; `approximate_pupil` sets 0.5 on its own copy). `find_pupil`'s and the pupil step's (centroid) smallest are unchanged; no setting.

**Measured.** The EyeLink 3 example (8,034 frame sets), the share of frames a pupil was found in, left and right eye:

| | Before | After |
|---|---|---|
| The profile as it is (lens typed) | 99.3 %, 90.7 % | 99.9 %, 94.4 % |
| Camera known by the iris (the limit a calibrated eye model gives) | 0.7 %, 0.0 % | 90.8 %, 69.2 % |
| ... with the first-pass step 2 and the threshold 66 | 63.7 %, 24.5 % | 100 %, 96.0 % |

The sample videos (*Torsion video*, 3,962 frame sets, a calibrated eye model): the first pass and the final pupil are the same in every frame of both eyes, the blink's frames included (their blobs of 18.6 and 19.1 px stay out).

**Not done, said here.**
- **The two numbers are mine, not measured on a population.** The 0.5 and the 1.4 come from the examples at hand: three small closing-eye blobs of one video and one subject's pupil. Where the limit falls on those two sets is what they were set on; another subject's or lens's may fall elsewhere. Some of the example's frames (elongation above about 1.3, a blob under 20 px) are still out under the tight limit, which is why the right eye is at 69 % there.
- **A smallest pupil that follows the subject's own recent pupil** separated the two better on the same data (the closing-eye blobs are 0.31 to 0.39 of the recent median first-pass size; every frame of the example is 0.72 or more, 0.82 at the 1st percentile), and needs the first pass to read the frames before (`reads_past`). Not built, the PI chose shape; it stays an option, and would also give the 3 % floor up once a pupil is known.
- **The thin-blob rule** (a blob that cannot survive the erosion at step 4: half of the right eye's typed-lens misses) is not changed; the first-pass step 2 and a threshold at the pupil's level (the pupil's gray is 50 to 58 against the iris's 77, at 60) help, as before.
- The human `pupil_min` (2.0 mm) is unchanged; a lower default would trade the closing eye the same way.
- Not timed on its own (reprocessing the example ran at 451 to 483 samples a second, as before); not run in the app's window.

**Tests.** `the first pass takes a round blob smaller than the smallest pupil, not an elongated one of the same area (D618)` (hand-drawn: a disc under the smallest pupil is taken, the same area at an elongation of 1.6 is not, the same shape larger is, a speck under half is not, and the line between). The blink tests of the sample videos and the first pass's others are unchanged. `a size at the eye is in millimeters: the smallest pupil is more pixels on a camera with finer pixels` found its 20 px disk taken by a camera twice as fine, a disk being round: it now reads half the smallest pupil for it. **The whole ctest on the branch** (789 tests, on D616's merge, the one before D617's commit, which does not compile): 12 not passing. One was this change's (that test, updated). Eight fail the same with the share set to 1, the old rule (the two crash-log tests, the Center eyes fall-back, the two live-clock tests, the omlab calibration, the other_eyes pupil and the manual's examples). Two failed only under load and pass alone (the rendered eyes' every-rig test and the event-time test). One is the LSL tests, not built.
