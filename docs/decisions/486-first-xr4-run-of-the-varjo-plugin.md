# D486. First run of the varjo plugin on an XR-4: what it showed

- **Date:** 2026-11-20
- **Who:** Claude, on the PI's XR-4
- **Spec:** [VARJO-SPEC 8.1](../spec/VARJO-SPEC.md#81-run-on-a-headset), [VARJO-SPEC 6](../spec/VARJO-SPEC.md#6-the-built-in-profiles), [VARJO-SPEC 9](../spec/VARJO-SPEC.md#9-open-questions)

The record of the first run on a real headset (commits dffbc26 and 7724ac7, 2026-11-22), until then the plugin had run only on the simulated headset. The setup: an XR-4, Varjo Base 4.16, Varjo's SDK 4.14, Windows 11, Visual Studio 2022. VARJO-SPEC 8.1 ("Run on a headset (2026-11-20)") held it, and states what it gave as the headset's current facts.

**The stream** (question 3 of VARJO-SPEC 9): both eye cameras, 640 × 480, 8-bit, 200 Hz, both eyes in each frame; no frame lost in 15 s, live or recorded. Upright (the brow at the top). It runs **only while the headset is worn**: without anyone in it the stream starts and no frame comes.

**The pose with the frames** (question 2): none; every `hmdPose` is the identity. The head comes from Varjo's frame loop, interpolated: [D485](485-varjos-head-from-its-frame-loop.md). Head turns of ±60° followed.

**Varjo's gaze and the frames** (question 4): a gaze sample has its frame's exact time and comes 2.6 ms (median; at most 4) after the frame; looked up when the frame arrives, it was missing. The commit of the day said it was not fixed, "not needed for now" (the PI); on 2026-11-22 each frame was made to wait for its sample: [D489](489-each-frame-waits-for-varjos-gaze-sample.md).

**The profile** (the profile's README, "set on an XR-4, 2026-11-20, one subject, a 5 s recording"): the headset's lens housing is black in both lower corners of each eye camera's image, fixed there whoever wears it, and the widest dark blob, so searched whole the pupil's first pass took it; each eye's region (`eyes.left.*`, `eyes.right.*`) now leaves it out. A dark iris is under the default pupil threshold (60), and the whole iris was then taken for the pupil (170 to 220 px across; the pupil is about 65), so the profile sets 30; at 25 the pupil breaks up around its glints; a lighter iris leaves more room, a darker one may need it lower. Pipeline: 0.7 ms per frame set.

The open questions of VARJO-SPEC 9 that the run did not answer stay open (1 and 5 to 8). VARJO-SPEC 7 ("it has never run") and the "Not tested" list of 8 were not rewritten after the run.
