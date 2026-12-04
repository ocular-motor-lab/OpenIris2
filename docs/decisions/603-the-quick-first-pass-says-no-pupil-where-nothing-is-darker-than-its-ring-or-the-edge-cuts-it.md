# D603: The quick first pass says no pupil where no blob is more than 1.3 times darker than its ring, or the region's edge cuts it off

- **Date:** 2026-12-03
- **Who:** the PI: "we need a better pupil finder in the first stage. Need to be more strict. 2 main problems, in varjo it was still getting stuck to the shadows around the eye from the frame of the headset. But also during blinks, it is way too chaotic and anything goes."
- **Spec:** `docs/plugins.md` (`oi.pupil_approx.blob`), `approximate_pupil` (pupil.hpp), `docs/spec/RENDERED-EYE-SPEC.md` (4, 11), `docs/spec/VARJO-SPEC.md` (8, open question 13), `plugins/varjo/profiles/README.md`
- **Revises:** [D594](594-the-quick-first-pass-takes-the-round-blob-darker-than-all-around-it.md): of the blobs a pupil's size and shape, the one darker than its ring still wins, but it is taken only if two more things hold, and when none is there is no pupil: the widest dark disc, D594's and [D457](457-first-pupil-pass-is-a-blob-detector.md)'s fallback, is gone.

**Found.** The numbers are from the Varjo XR-4 recording of 2026-11-20 (2,749 frames an eye, 640 × 480, the profile's smoothing 4), the sample videos of the old OpenIris (320 × 240, 100 Hz, one blink, its closed frames labeled by eye: 3823 to 3829 of the left, 3824 to 3828 of the right), and the rendered eyes of the tests. The truth was `find_pupil` on the same frame, and the blobs of the old first pass written out one by one.
- **The headset's shadows.** With the eye's region the profile gives, the old first pass never took the lens housing (the region leaves it out). With the whole frame it took it in every frame (2,492 of 2,492 and 2,513 of 2,513 frames that have a pupil): a black blob of about 218 px that touches the picture's edge, with a contrast of 70 against the pupil's 31 (the ring's mean level less the blob's). Whether that is what the PI saw on the headset I cannot tell: I do not know which region and threshold it ran with.
- **Blinks.** A closing lid leaves a dark blob in every picture: the lashes, the lid's shade, the eye's corner. In the sample videos' blink the old pass returned a blob in 7 of the 7 closed frames of the left eye and in 4 of the 5 of the right. Those blobs have a ring 1.05 to 1.4 times as bright as they are, mostly touch the edge of the picture, and a contrast of 8 to 17 where a real pupil's is 45 to 115. On the rendered eyes with the upper lid sweeping shut, in the iris's box, a blob came back in 10 of the 33 frames in which the pupil's edge is hidden; on the whole sensor, in all 33. With nothing to say "no pupil", the engine's blink detector (a run of frames without a good pupil) found no blink.

**Decided.** Three rules, all stateless (a frame is judged on its own picture), none with a setting:
- **The ring is more than 1.3 times as bright as the blob** (the ring's mean level over the mean of the blob's cells darker than the threshold). It is `find_pupil`'s own limit (D583: a pupil is more than 1.3 times darker than the iris); the constant is `kPassDarker`.
- **The region's edge does not cut the blob off** (it does not come within two cells of it): the pupil may go on outside the region, and a blob the picture cuts off is not measured. `find_pupil` already says so with `at_edge`.
- **No blob that counts: no pupil** (`NoPupil`, the frame's status, as a blink or a lost eye is). The widest dark disc is not taken in its place. A frame the first pass cannot answer says so, and is not filled in with the best of what is there.

**Tried on the same frames and not kept,** for the data did not support them: a tighter roundness limit, the blob's size in mm by the globe's scale (the scale may be twice off, D595), where a glint lies in the blob, the lid's opening, a floor on how much of the ring is bright (0.75, which cost pupils with a glint on their edge), and continuity with the last frame's pupil (simulated offline; it would also need the first pass to read the past, which it does not).

**Measured** (before is D594 as it was, after is this):

| | Before | After |
|---|---|---|
| Varjo, whole frame at 45: the lens housing taken, of frames with a pupil (left, right) | 2,492, 2,513 | 0, 0 |
| Varjo, whole frame at 45: the pupil, within half its diameter | 0, 0 | 2,492, 2,513 |
| Sample videos, left eye, closed frames with a blob (of 7) | 7 | 0 |
| Sample videos, right eye, closed frames with a blob (of 5) | 4 | 1 |
| Sample videos, blinks found (the detector's rule, simulated on the first pass's refined pupil) | none | the real one in both eyes (3823-3829 left, 3825-3828 right) |
| Rendered eyes, lid sweeping shut, iris box: blob with the pupil's edge hidden (test, 33 frames; before the 138 of the offline sweep: 56) | 10 | 0 |
| Rendered eyes, lid sweeping shut, whole sensor: blob with the pupil hidden (33; offline sweep 138) | 33 (138) | 21 (90) |
| Rendered eyes, pupil showing: found, within | all, 0.6 px | all, 0.6 px (test: 31 of 31 within 0.36 px) |
| Sample videos, open frames with no pupil (of 3,953 an eye) | 0 | 0 left, 40 right |
| Time, `approximate_pupil`, least of four alternating runs: sample video (320 × 240) | 21 µs | 21 µs |
| ... rendered eye, iris's box (260 × 259), whole sensor (640 × 480) | 37 µs, 142 µs | 35 µs, 116 µs |
| ... shut eye in the iris's box | 22 µs | 14 µs |

The time is no worse, and 18 % better on the whole sensor, which I did not trace (the fallback's second pass is gone, and `blob_from_seed` then has one caller; not verified).

**Cost,** with the numbers:
- **A threshold at the pupil's level costs the pupil.** The Varjo profile's 30 (the recording's iris is darker than the default 60) is near the pupil's own level, so only a piece of the pupil is under it. With the profile's regions, the first pass at 30 finds no pupil in 233 of the 2,492 left frames and 520 of the 2,513 right frames that have one (D594: 30 and 74); at 32, 1 and 24; at 34, 0 and 10; at 42 and above, 0 and 0. Raising the profile's threshold to 34 or more (Auto writes about 45) takes the cost away. The profile is not changed here; VARJO-SPEC open question 13.
- **A pupil the region's edge cuts off gives no pupil.** The old first pass measured the part that shows. In the sample videos' right eye there are 40 such frames in a row (frames 3033 to 3072), a false 0.4 s blink. The test `camera.center_roi falls back to the last sample` puts the pupil's center 6 px inside the window's edge and needs the pipeline to give a center for the fallback: it fails now (`tests/test_tracker.cpp:1060`), and **it is not changed here**: Center eyes falling back on the last sample when the eye has drifted to the window's edge is built on the old behaviour.
- **A blob wider than half the picture gives no pupil, and where the pupil is joined to other dark parts the blob is that wide.** In the marmoset's rendered profile (`other_eyes`, threshold 40, the eye filling the 320 × 300 window) 2 of about 31 frames of one camera have a single blob, 170 px across and touching the edge, though the pupil in them is a clear round disc of 110 px: it is not a blob of its own, so it is joined to something dark (I did not trace to what). With D594's first pass the test passes, which means the widest-disc fallback gave a pupil there. `other_eyes: every profile loads, draws its species, and the pupil is tracked` reads the last sample and fails when it is one of the two. Not changed here.

**Not solved, said here:**
- On the whole sensor, a rendered eye's shaded corner is still taken in 21 of the 33 frames with the pupil hidden (90 of 138): it is a dark blob with a bright ring, not cut by the edge. An eye region (a user's, or Center eyes') leaves it out; no rule of the three does.
- The first pass has no memory: the first frame of a blink is judged like any other. A rule on the last pupil's place (how far it can move in a frame) would need the first pass to read the past, and a rule on how fast the eye can close; neither is built.
- Not measured: real DPI or Spinnaker pictures; the FLIR wide-view recording of D594, so D594's 100 % and 99.6 % are not rerun against these rules; a Varjo recording with a blink (the one used has none, and its frames 600 to 626 of the right eye have a small pupil that `find_pupil` does not find, 10 % of the picture's width being its floor); anything on the headset. The blink detector is simulated on the pupil's status, not run on a recording.

**Tests.** `the first pass finds no pupil in a patch of shade…` and `…does not take a dark blob the picture's edge cuts off…` (hand-drawn pictures; both fail on the old first pass), `rendered eyes: the pupil's first pass finds no pupil under a closed lid…` (the lid sweeping shut at four gazes), and `sample videos: the first pass finds no pupil in the left eye while the blink has it shut…`. The full ctest, 754 tests: 10 fail. Seven fail with D594's first pass put back in the same tree as well (the two crash-log tests, `the eye model placed by hand: where placing starts`, `omlab: calibrated on the reference tracker`, the two `live cameras' clocks` tests, `manual: every example of every page runs`), one passes alone and failed under load (`rendered eyes, simple: every rig's profile tracks each view`), and two are this decision's: the Center eyes fallback and the marmoset profile above.
