# D594: The quick first pass takes, of the blobs a pupil's size and shape, the one darker than all around it

- **Date:** 2026-12-02
- **Who:** the PI, from a recording of two Teledyne FLIR cameras with wide views: "The fast pupil pass is not so good when there are other dark areas like shadows and eyelashes. it does a very poor job at actually picking the pupil … keep it simple and principled but hope it works better. See what is done in the literature. Before I had done some blob detector where the blobs with about the right size and shape get priority."
- **Spec:** `docs/plugins.md` (`oi.pupil_approx.blob`), `approximate_pupil` (pupil.hpp)
- **Revises:** [D457](457-first-pupil-pass-is-a-blob-detector.md): the blob with the widest dark disc stays, as what the pass takes when no blob is like a pupil.

Revised by [D605](605-the-quick-first-pass-says-no-pupil-where-nothing-is-darker-than-its-ring-or-the-edge-cuts-it.md) (2026-12-03): the blob must also have a ring more than 1.3 times as bright and not be cut off by the region's edge, and when none does there is no pupil: the widest dark disc, which this kept as the last resort, is no longer taken.

**Found.** The recording (2,439 frames an eye at 100 Hz, 720 × 450, threshold 45 to 70 on the left, 34 on the right) sees the brow, the cheek, the nose's shadow, hair at the picture's side and, from the right camera, the other eye. The pupil is 5.5 to 12 % of the picture's width. The first pass took the widest dark disc, and that was in the hair, a brow or a shadow in 53 % of the left eye's frames and 18 % of the right's. (The truth: the pupil where `find_pupil`, with the sizes it had before D583's, found a blob over 15 px in radius and one of the rules below agreed: 2,303 and 2,045 frames; the frames where they disagree were looked at by eye.)

**What the literature does.** Świrski, Bulling and Dodgson (2012): the pupil is a dark blob on a lighter surround, found by a centre-surround filter over the pupil's radii. ElSe (Fuhl et al. 2016): blobs kept by size and by the ratio of their axes (at most 3), the inside darker than the box around it. PuRe (Santini, Fuhl and Kasneci 2018): a candidate's confidence is its roundness times how much of its outline is darker inside than out. All three judge a blob by being darker than what is around it, among blobs of a pupil's size and shape.

**Decided.**
- **The candidates** are the first pass's blob of every dark region (`blobs_in_grid`, the code `find_pupil` uses), not only the widest; regions narrower than the narrowest pupil are not walked.
- **Like a pupil:** a diameter from 3 % to half of the picture's width, and the blob's second moments' major axis at most three times the minor (ElSe's limit; a disc is 1, half a disc under a lid 1.9, a band of hair or a lid's crease far more). The sizes are shares of the picture's width, as D583 made `find_pupil`'s: the pass runs from the first frame, before a scale or an iris. 3 % is a 2 mm pupil in a picture of the whole eye, brow to cheek (about 65 mm). And thick enough to survive the erosion: a region that the erosion leaves nothing of (a speck of mascara, a lash's tip) is grown back whole as a blob, and on the rendered eyes of the tests such specks, five or six pixels across, were round, dark and on the skin all around, and won.
- **The score:** the mean level of the blob's ring (the cells within two of it, outside it) less the mean of its cells darker than the threshold (not the reflections filled in), times the share of the ring that is not dark. A pupil is darker than the iris all around it; a clump of lashes or the tip of a brow is darker than the skin it ends on, not than the lashes or the brow beside it (PuRe's test, as one number).
- **The highest score wins; none like a pupil: the widest dark disc**, as before.
- `PupilApproxStage` reads nothing new.

**Measured** on the recording, against the truth above (left, right):

| Rule | Left | Right |
|---|---|---|
| The widest dark disc (D457) | 47.3 % | 82.0 % |
| **This** | **100.0 %** | **99.6 %** |
| Contrast, no size or shape test | 99.0 % | 88.6 % |
| Shape by compactness (area at most 2.5 times the widest disc's, `find_pupil`'s), not the axes | 99.9 % | 99.3 %, 94.5 % without the fallback |
| Sizes from the iris (a tenth to three quarters of its radius), the rig's scale as it was | 21–58 % | 67–83 % |
| Sizes from the picture, the floor at 10 % of its width (`find_pupil`'s) | 45.5 % | 80.7 % |
| Contrast times the blob's reach, radius or area | 80–96 % | 94–99.6 % |
| A box around the blob for its surround, not a ring | 98.1 % | 94.3 % |

What each lost to:
- No size or shape test: lashes, the lower lid, a tuft of hair.
- Compactness: a glint on the pupil's edge, not enclosed and so not filled, cuts the widest disc; so does the picture's edge.
- Sizes from the iris: on this recording, made with no chinrest and the head moving freely, the scale is about 1.8 times off what the cameras gave (the eye model's iris 35 to 44 px, the picture's about 70), and the pupil went over three quarters of it.
- Weighting by size: bigger shadows and clumps of hair win.
- A box: its corners take in bright skin around a long or slanted blob.

On the hand-drawn eye of the tests, the contrast alone took a clump of the lash fringe (lashes at 15 on skin at 170: 108 against the pupil's 88); with the share of the ring, 76 against 85.

**Cost:** it walks every dark region. On this recording, 0.26 and 0.21 ms a frame (median, 720 × 450, step 4, the Windows machine) against 0.17 and 0.14 for the widest disc in the same build: about 1.5 times.

**Not solved, said here:**
- A pupil inside a shadow as dark as the threshold (frames 901 to 953 of the left eye, under the nose's shadow) is one blob with it. No pick at one threshold splits them; `find_pupil` does, at a lower level.
- In a picture that shows both eyes, the other eye's pupil is a pupil. When this eye's pupil is cut by the picture's edge, the other may be taken.
- A nostril is round, dark and on the skin all around, and is taken if it is more contrasted than the pupil.

**Seen, not changed:** `find_pupil`'s floor, 10 % of the picture's width (D583: "until a real picture says otherwise"), is over this recording's pupil (5.5 to 12 %). On every fifth frame, Center eyes' finder was on the pupil in 55 % of the left eye's frames with a truth and 22 % of the right's.
