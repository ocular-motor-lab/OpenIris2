# D565. The core outputs at 0.2: the head's three are promoted, nothing else is, and the pupil's size stays in px²

- **Date:** 2026-11-30
- **Who:** the PI (#53, one group of outputs at a time)
- **Spec:** [docs/interfaces.md](../interfaces.md), [docs/outputs/README.md](../outputs/README.md)
- **Follows:** [D529](529-the-eye-position-outputs-simplified-before-the-first-batch-is-promoted.md), [D530](530-the-head-outputs-follow-the-eyes-quaternion-and-angles-apart.md), [D533](533-the-iris-center-is-promoted-alone-the-iris-size-is-the-models.md), [D546](546-a-stable-component-promises-its-stable-outputs-and-no-new-need.md)
- **Status:** built (#53)

**What was asked.** #53 asked the PI to review the proposed definitions in `docs/outputs` and say which outputs the freeze promises, and whether the face's outputs become core. Twelve outputs were stable (the two batches of 2026-11-29 and 2026-11-30); fifteen were `proposed` and twenty-one `draft`. The face's outputs are not core: they left the core with #93 (`mediapipe/face/*`), and the question is closed by that.

**The decision.**
- **The head's three are stable:** `oi/head/orientation` (the quaternion), `oi/head/angles` and `oi/head/position`, as the PI agreed on 2026-11-29 (the head's outputs follow the eye's, D530). `promised.txt` gained 24 lines (671 to 695). The signs it now promises: yaw `h` is + right, pitch `v` is + up (the chin up), roll `t` is + clockwise (the right ear down); `position` is mm, x forward, y right, z down; the quaternion's x, y, z are + clockwise, + up, + right with w > 0. Their components, `oi.head.fixed` and `oi.head.sensor`, are not marked stable here.
- **Nothing else is promoted.** The pupil's promise stays what it was: `oi/pupil/center` and `oi/pupil/size` ("none of them for now. Just the center and the size", the PI). The eyelids' three, the iris's two, `oi/eyes/regions`, the images and `oi/pupil_approx/*` stay as they were, changing.
- **The pupil's size stays the area in px².** The PI asked for mm²; the stable output is promised in px² and mm² needs the pixel size at the eye, so it has no value for a video with no rig. Of three ways (a second field in mm², the unit changed to mm² before the tag, px² only) the PI chose px² only.

**Not taken, and why.**
- **`oi/pupil/ellipse`, `shape`, `contour`:** the ellipse is the plainest and would have been promoted on the recommendation; the PI held all three while the pupil's shape is still tuned (#118, #123).
- **The eyelids' `opening`, `outline`, `landmarks`:** `opening` mixes px and degrees and the degrees depend on the eye model's scale; the step has no settings of its own yet.
- **`oi/iris/ellipse` and `oi/iris/size`:** the ellipse is the webcam plugin's only and no core component gives the size (it is the model's, D533).
- **`oi/image/face`, `color`, `retina`, `scene` and `oi/eyes/regions`:** given by plugins or by no component yet; a promise a core component does not keep is not one to make.
- **`oi/pupil_approx/*`:** internal first estimates.
- **The pupil's size in mm² as a second field of `oi/pupil/size`,** or as its own output: later, when it is wanted; a new field or output only adds.

**What it checks.** The marks are in the output definitions, so the build compiles them in; `tests/test_interfaces.cpp` compares `promised.txt` with the engine (the 24 lines are new, nothing is gone) and `tests/test_names.cpp` checks the IDs.
