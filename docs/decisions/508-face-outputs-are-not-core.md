# D508. The face's outputs are not core: `oi/face/*` becomes `face/*`, a library of its own compiled into the core

- **Date:** 2026-11-27
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 3.6](../spec/PLUGINS-SPEC.md#36-core-outputs), [PLUGINS-SPEC 3.10](../spec/PLUGINS-SPEC.md#310-at-run-time-the-sample), [SPEC 10.1](../spec/SPEC.md#101-core-measures)

**The question** ([#53](https://github.com/ocular-motor-lab/OpenIris2/issues/53), asked while planning the milestone *0.2: Interfaces frozen*): `oi/face/detection` (the detector's score, the face's outline, the square it searched) and `oi/face/landmarks` (up to 478 points, in MediaPipe's numbering) were drafts, with "whether the face's outputs become core" left open. From 0.2 the `oi/` IDs are promised: standard columns, built-in support in every build ([D6](006-core-outputs-defined-by-openiris-2.md)). Moving them out of `oi/` later renames IDs, which is a break after the freeze ([#80](https://github.com/ocular-motor-lab/OpenIris2/issues/80): a stable surface only grows), so the choice is made before it.

**The decision** (the PI, 2026-11-27: *"Face outputs are not core."*):

- The face's outputs are MediaPipe's: the outline and the 478 points mean what MediaPipe's networks say they mean, and their numbering is MediaPipe's. They are not among the `oi/` IDs. They are `face/detection` and `face/landmarks`, a library of their own, marked `draft` (so changing). Nothing in `src/core` reads them. Done in [#93](https://github.com/ocular-motor-lab/OpenIris2/issues/93).
- **Where the library lives:** `docs/outputs/face/`, compiled into the core like `frame/` and `views`, and not in the `webcam` plugin's `outputs/` folder. Two plugins read them: `webcam` makes them and reads them (its eye stages), and `sam` reads them (its iris stage's "was a face found", its iris calibration's eye corners). `docs/outputs/README.md` says a plugin's own library is one that no other plugin shares; a plugin's folder would make `sam` depend on `webcam` for its types.
- **No alias.** `oi/face/*` is gone: not in the catalog, no second name accepted by a step's declaration or an overlay mark, nothing converted ([D63](063-no-backward-compatibility.md)).

**What it changed.**

- The IDs, in the steps' declarations and overlay marks (`plugins/webcam/stages_face.cpp`, `stages_saccadejs.cpp`; `plugins/sam/stages_sam.cpp`, `calibration_iris.cpp`), `src/tools/webcam.cpp`, the tests, `docs/outputs/README.md` (a section of its own, *Face (`face/`)*), `docs/plugins.md`, SPEC 10.1 (no `oi/face` row) and PLUGINS-SPEC 3.6 (the face leaves the core's list), 3.10 and the example table of 6.2.
- The generated C++ types: a library other than `oi/` is generated into `oi::out::<library>`, so `out::FaceDetection` and `out::FaceLandmarks` are `out::face::Detection` and `out::face::Landmarks`, as `sam`'s are `out::sam::…`. The generator needed no change.
- The columns: a column name drops only a leading `oi`, so `face_detection_score`… are the same names as before; `face_landmarks` is a polygon, which has no columns.
- The open questions that carried the face as undecided (SPEC 10.1, SPEC 23.1 question 10, PLUGINS-SPEC 15 question 5, the roadmap's decisions waiting on the PI) no longer do.

**Not taken.** Keeping them under `oi/` as drafts, to be promoted or moved later: moving later renames the IDs, the break the freeze forbids. Putting them in the `webcam` plugin's folder: `sam` reads them too.
