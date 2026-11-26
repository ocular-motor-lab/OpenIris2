# Roadmap

What's left to build, in the order we plan to build it, and how a feature goes from an idea to
code. Written 2026-11-10 from the open items in the specifications, the parts built this week that
aren't finished, and what testing turned up. The specifications say *how* each thing works; this
file says *what's next* and *why*.

## How a feature gets built

So nothing is built on a whim, and nothing is left half done:

1. **Ideas go in the [backlog](#backlog) first,** with a line on why. Not straight into code, even
   a good one that comes up while building something else.
2. **We work from [Next](#next), one feature at a time,** in order. The PI reorders it.
3. **Design before code** for anything bigger than a fix: a short section in the right spec,
   marked *draft*, with its open questions; the PI answers them; it becomes *decided*.
4. **Built means finished:** tests (including the ones that check against ground truth), the docs
   and spec updated, checked in the app, all tests passing. Then committed; pushed when the PI
   says so.
5. **Fixes** (a bug, a wording) can go straight in, noted in the commit.
6. **This file is updated** when a feature is done (it moves to [Done](#done)), and when the order
   changes.

Sizes are rough: **S** an afternoon, **M** a day or two, **L** a week or more.

## Next

In order. Each says why now, what done looks like, and what it needs.

| # | Feature | Why now | Done when | Size |
|---|---|---|---|---|
| 1 | **Targets from another program, and for one eye** ([ENGINE-SPEC 5.11](spec/ENGINE-SPEC.md#511-calibration-targets-three-places), [PLUGINS-SPEC 20.4](spec/PLUGINS-SPEC.md#204-which-eye-saw-the-target)) | Targets can be shown in three places: the tracking computer's screen, a remote app's, or a separate program over the API. Only the separate program (PsychoPy, Psychtoolbox, a VR application) can show a target to one eye: an occluder, a headset, a haploscope. Eye misalignment needs each eye fitted only on the targets it saw. Today the API can start a calibration and follow it, but a program can't show its own targets, say when each appeared, or say which eyes see it. | First a design (the presenter messages, ENGINE-SPEC 13 question 3), reviewed. Then: a program registers as a presenter, shows OpenIris's targets or leads with its own, says when each appeared (engine time) and which eyes see it, the targets as points (a place on the screen, or a direction and a distance) so each eye is fitted on its own direction ([PLUGINS-SPEC 8.12](spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head)); each eye's fit uses only its targets; the covered eye is recorded; a Python example leads a 9-point calibration; tested on rendered eyes with one eye turned. | L |
| 2 | **Validation** ([UI-SPEC 11, question 2](spec/UI-SPEC.md#11-open-questions)) | Experiments need the error on fresh targets, without changing the fit, and to accept a fit after seeing it. | A *Validate* procedure for every gaze calibration: error per target and overall, per eye and both; the Calibrate tab shows it; accept or redo. | M |
| 3 | **Real cameras, end to end** | 1.0 is "when the lab runs real experiments" ([SPEC 5.1](spec/SPEC.md#51-version-numbers)). Two Teledyne cameras have run at 500 Hz, but no real session yet: calibration, recording and analysis on real eyes; the latency test and DPI have only run on simulated eyes. | A session on real eyes with two Teledyne cameras: calibrated, recorded, analyzed; the latency test on a real camera; DPI on real images (needs images). | M, needs the hardware |
| 4 | **Steps, the rest of PLUGINS-SPEC 19** ([19.6](spec/PLUGINS-SPEC.md#196-what-changes)) | The profile still has separate lists (frame set, eye, calibration, analysis) where a step's plugin should say what it runs on; the Data pipeline should show rows for the whole frame, each eye and both eyes. | One list of steps; plugins declare what they're about; the Data pipeline in rows by kind, with the counts it shows today. | L |
| 5 | **Images as step outputs and the Debug tab** ([PLUGINS-SPEC 3.2](spec/PLUGINS-SPEC.md#32-images)) | A step can't hand an image to the next (a mask, a cut-out); there's nowhere to see a step's intermediate images. Needed before steps that read two views' images. | Image outputs that live one frame; recordable as a video; a Debug tab showing them live. | L |
| 6 | **Varjo headsets, on the headset** ([VARJO-SPEC](spec/VARJO-SPEC.md)) | Built and tested on a simulated headset (2026-11-11); the real headset needs Windows, Varjo Base and the SDK, and none were at hand. | The `varjo` plugin tracks the headset's eye cameras on Windows, head pose per frame and Varjo's own gaze beside it; the spec's open questions answered on the headset (which eye is which, the pose's timing, the images' orientation, who draws the targets in the headset). | M, needs the headset and Windows |
| 7 | **The rig is the profile's: no offers, no sync; per-frame exposure and gain first** ([PLUGINS-SPEC 8.15](spec/PLUGINS-SPEC.md#815-the-rig-is-settings-sources-deliver-frames-draft)) | A camera's facts are kept in the source and in the rig, and `sync_rig` picks between them by two rules and a comparison; the source's rig offers are the duplication that has been hard to follow. | Step 0 **built** (2026-11-26, a branch to merge: each frame's actual exposure and gain, in `_frames.tsv` too, and a camera report in `source.describe`, shown in the Cameras tab beside the request; the ROI was per frame already; the Teledyne cameras' side is unrun on a camera); then templates and the camera count as the rig's, the sync cut, the rendered eyes drawing the rig's cameras and lights, the offers deleted (the source-layout move has landed). | L for the rest |

## Backlog

Not ordered within a group. When one moves to Next it gets a row above.

### Calibration and gaze

- **The eye model's own both-eyes gaze,** from where the two lines of sight cross, instead of the
  mean ([PLUGINS-SPEC 20.6](spec/PLUGINS-SPEC.md#206-decisions-2026-11-10), question 3: which is
  the better default for near targets).
- **Phoria:** where the covered eye points while the other fixates, as a measure of its own (after
  Next 1).
- **One eye at a time in the app's own target window,** if a setup there can cover an eye (an
  occluder the app controls): for now only a separate program can.
- **Free head:** pupil and glints with the head moving, the fixate-and-move block
  ([PLUGINS-SPEC 8.6](spec/PLUGINS-SPEC.md#86-one-regression-for-gaze)).
- **Fitting again from a recording** of a calibration ([SPEC 23, question 6](spec/SPEC.md#23-open-questions)).
- **An eye model backtracked from a regression's fit** ([PLUGINS-SPEC 15, question 9](spec/PLUGINS-SPEC.md#15-open-questions)).
- **The iris's outline from the eye model** ([PLUGINS-SPEC 8.13.1](spec/PLUGINS-SPEC.md#8131-the-iriss-outline-from-the-eye-model-draft),
  draft 2026-11-16): a basic iris step that puts the iris where the eye model shows it, which
  torsion and the eyelids read instead of working out the limbus themselves, around the pupil.
- **Raw torsion in the image, torsion in 3D from the eye model** ([PLUGINS-SPEC 8.5.2](spec/PLUGINS-SPEC.md#852-raw-torsion-in-the-image-torsion-in-3d-from-the-eye-model-draft),
  decided 2026-11-16): the torsion step measures the iris's rotation about its center, on its own
  plane from its outline, with no eye model; the eye model turns it into the torsion about the line
  of sight, with kappa and the camera's direction; a torsion reference outlives the eye model.
- **The eye model's scale frame by frame, from a tracked iris** ([PLUGINS-SPEC 8.13](spec/PLUGINS-SPEC.md#813-the-iris-as-it-looks-found-at-calibration-set-by-hand),
  not in that draft): the pixel size is taken once at calibration, but a webcam's or a phone's
  distance changes; the iris's width on each frame would give it.

### Pupil and glints

- **Which glint is which** (the PI, 2026-11-17: tricky, and worth more work). Gaze from the
  pupil-to-glint vector and the slip (`head.slip`) both need the first glint to be the cornea's
  reflection (P1). `glints.blob` takes it to be the spot nearest the pupil with at least a quarter
  of the brightest's light, a fixed rule tuned on rendered eyes only
  ([PLUGINS-SPEC 8.12](spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head),
  part 2a, with the two rules tried and set aside). What can still fool it: the lens's reflections
  (P4 inside the pupil, which a desk's far camera sees more), a bigger bright spot on the lid, the
  sclera or the tear film, glasses, a glint crossing the pupil's edge or lost in it, and, with
  several lights, which spot is which light. Ideas: match the spots to the pattern the rig's
  lights should make, follow each glint from frame to frame (a step can now read the past), the
  spot's size and shape (P1 small and saturated); first, look at real eyes before tuning the
  quarter or making it a setting.

### Time and streams

- **Steps that read over time, and streams at their own rates**
  ([PLUGINS-SPEC 23](spec/PLUGINS-SPEC.md#23-time-streams-and-steps-that-read-over-time-draft),
  every question decided 2026-11-16): the window of the past (23.8, step 2) and lookaheads (step 3)
  are built; still to build, in order: streams from sensor sources (Varjo's head and gaze first),
  recorded in their own file and in the samples, and to remote clients by name at their own rates,
  then sensors interpolated at the frame set's time (a lookahead of one sensor period); steps that
  write streams (retinal strips). Analysis plugins stay a kind of their own. Also torsion's kept
  patterns moved to the window; shared memory, remote streams and LSL waiting for the outputs of
  steps that read ahead (they get them as not measured now).

### Cameras and views

- **Combining an eye's cameras:** a 3D pupil from two or three cameras, with the rig's geometry as
  a model and a procedure that fits it ([PLUGINS-SPEC 19.7](spec/PLUGINS-SPEC.md#197-not-in-this-draft-open), items 2 and 3).
- **More than two processing threads,** for many cameras at high rates; **batching** a network
  over all views at once (19.7, items 2 and 6).
- **The eye regions step's settings:** the size around the eye and the image size (19.7, item 5).
- **A scene camera:** where the subject looks in the scene (markers).
- **Sensors are sources** ([PLUGINS-SPEC 9.2](spec/PLUGINS-SPEC.md#92-sensors-are-sources-draft),
  draft 2026-11-14): an IMU, a head tracker, a headset's pose and gaze, a DAQ, triggers, each a
  source of the profile at its own rate, read by steps at each frame set's time and recorded whole.
  The Varjo headset first (its head and gaze as sources), an IMU for goggles' head (VOR, head
  impulses) later. **L**.
- **More pixel formats** (16-bit, Bayer) ([SPEC 8.1](spec/SPEC.md#81-pixels-and-color)).
- **The ROI following the eye:** a small ROI for high frame rates while the head moves a little;
  the ROI follows the eye's center on the sensor (a new measure, from the pupil and glints, or DPI's
  P1 and P4), or the pupil's slow average without glints, with a dead zone from how tightly the
  pupil is framed, and pauses when the eye is lost (the PI, 2026-11-14; decided, in
  [UI-SPEC 5.6](spec/UI-SPEC.md#56-the-roi-following-the-eye-draft)). About **M**, plus a test on
  the FLIR cameras.
- **Asking for the camera nicely:** the app waits silently on macOS's camera permission; it should
  say so.
- **Saccades and blinks from the conjugate gaze,** for profiles with no pupil per eye (SaccadeJS).

### Files and offline

- **Steps over time, past and future** (the PI, 2026-11-15): most of the pipeline computes each frame
  on its own, but filters, smoothing, fitting over a window and interpolating sensors at other
  rates depend on the past and, depending on the circumstances, the future (non-causal). How a
  step says so, live and when reprocessing; with streams at their own rates. Drafted in
  [PLUGINS-SPEC 23](spec/PLUGINS-SPEC.md#23-time-streams-and-steps-that-read-over-time-draft):
  one pipeline clock, streams beside it, steps that declare a window of past and lookahead.
- **Analysis again on recorded samples,** without tracking again ([SPEC 16](spec/SPEC.md#16-offline-processing)).
- **Settings edits applied when replaying *As recorded*** (SPEC 23, question 6).
- **The shapes file's format** ([SPEC 23, question 3](spec/SPEC.md#23-open-questions)).

### App

- **A menu of the webcam's own sizes and rates,** listed on demand (*Look for sizes*), in place of
  typing a size to ask for ([UI-SPEC 13.3](spec/UI-SPEC.md#133-setting-controls)).
- **A sensor check for camera ROIs** declared by each source (`GroupDesc::check`), so a script's
  ROI off the sensor is refused rather than cut ([UI-SPEC 13.3](spec/UI-SPEC.md#133-setting-controls)).
- **Adding and removing sinks** in the Data pipeline ([UI-SPEC 4](spec/UI-SPEC.md)).
- **Camera calibration** (lens and intrinsics) as a tool.
- **A lighter app for remote use only** ([ENGINE-SPEC 13, question 2](spec/ENGINE-SPEC.md#13-open-questions)).
- **Interface choices per computer** rather than in profiles (ENGINE-SPEC 13, question 1).

### Platforms

- **Windows and Linux builds** of the app and the plugins as modules (designed, not built:
  [PLUGINS-SPEC 17](spec/PLUGINS-SPEC.md#17-loading-plugins)), on a reference machine
  ([SPEC 6.1](spec/SPEC.md#61-reference-machine)).
- **The tests on every platform** again (the GitHub workflow is switched off).
- **Deploying and installing:** packages for each platform, and an installer that asks what the
  computer is mostly for (infrared cameras, webcams, a headset, testing) and turns on the plugins
  that needs ([PLUGINS-SPEC 21.10](spec/PLUGINS-SPEC.md#2110-decisions-2026-11-11), decision 4).
- **A headless tracker on a small board** (Raspberry Pi 5, NVIDIA Jetson Orin Nano;
  [SPEC 22.2](spec/SPEC.md#222-embedded-linux-boards)): `openiris2-serve` with only the core's
  infrared path, run from the app on another computer. Nothing in the code is x86-only, and ONNX
  Runtime's ARM Linux build is wired in; what's missing is a Linux build that has ever run (the
  Linux build is untested), real-time priority for the live threads on Linux (`SCHED_FIFO`, left
  to do in `thread_util.cpp`), and measuring the rate a board holds (`openiris2-bench`). Cameras:
  USB webcams through OpenCV; Spinnaker's ARM Linux version for Teledyne cameras (to check); the
  Pi's own camera modules would need a source plugin. No camera videos recorded on the board (the
  PI, 2026-11-11): the samples are, and the app on the other computer sees the eyes through the
  images it already streams at a low rate (up to 15 Hz, [remote.md](remote.md#eye-images)). Rates
  measured on an M2 Pro: 0.24 to 0.32 ms per frame for both eyes (160 × 120 to 640 × 480); a board
  is perhaps three times slower per core, so 500 Hz likely and 1000 Hz to measure. Comes after the
  Linux build above.

## Decisions waiting on the PI

Not code: answers that unblock code.

- **License,** with IPIRA ([SPEC 19](spec/SPEC.md#19-technology)).
- **The eyelids' optional representation:** profile, landmarks, or neither ([SPEC 10.5](spec/SPEC.md#105-eyelids));
  for the infrared eyelids, decided: the eye's corners and each lid's highest or lowest point ([PLUGINS-SPEC 24](spec/PLUGINS-SPEC.md#24-infrared-eyelids-the-first-step-that-reads-over-time), decision 1).
- **The core outputs:** review the proposed definitions in [docs/outputs](outputs/README.md); whether the
  face's outputs become core.
- **Lists in samples:** whether numbered columns up to a maximum are enough for every list (an ML
  detector's blobs) ([PLUGINS-SPEC 15, question 6](spec/PLUGINS-SPEC.md#15-open-questions)).
- **The latency test, and tools as plugins:** whether the profile or the window goes, and whether
  a plugin can be a tool, off at first ([PLUGINS-SPEC 22.8](spec/PLUGINS-SPEC.md#228-open-questions), question 5).
- **The Windows and Linux reference machine.**
- **The head's roll and the head's frame:** whether gaze relative to the head takes out a roll
  found from the eyes' places ([PLUGINS-SPEC 8.12](spec/PLUGINS-SPEC.md#812-the-eyes-places-parallax-and-the-head), question 5).
- **Sensors as sources:** devices and sources as proposed, and the samples file
  ([PLUGINS-SPEC 9.2](spec/PLUGINS-SPEC.md#92-sensors-are-sources-draft), questions 1 and 3).
- **The iris's outline from the eye model:** the step's name
  ([PLUGINS-SPEC 8.13.1](spec/PLUGINS-SPEC.md#8131-the-iriss-outline-from-the-eye-model-draft), question 1).

## Done

Recent, newest first (the specs have the details).

| Date | Feature |
|---|---|
| 2026-11-22 | Calibration runs (PLUGINS-SPEC 8.1.1): a procedure that starts makes a run, a temporary pipeline fed the frames beside the live one, in place of the core's seven ways of running one; the torsion reference fitted by the 3D eye model's procedures, with the model, its raw crop kept (8.5.1), *Set torsion reference* gone, 1 target's *Also set the torsion reference* |
| 2026-11-21 | Several cameras' files play together (SPEC 16.4), finishing 2026-11-17's fix: a pause, a resume and tracking starting again are taken by every camera at the same frame too, not by each as it reads, and the n-th frame is due at the same time for all (`PlayTogether`, replacing `SeekTogether`). A pause between the two cameras' reads of a frame left one reading on and the other holding, so the eyes' frames were paired a step apart until the next seek; a stop with one camera a frame ahead did the same; and a camera held up for more than half a second (a slow read after a seek) fell behind for good, so no frame set was made again and the picture froze. |
| 2026-11-18 | Head calibration, parts 4 and 5, and the head model (PLUGINS-SPEC 8.12, 8.14 a). The head is fixed or measured, never calibrated: one head step per setup, before the eyes, `head.fixed` (a chin rest: the head where the eye model's calibration found it) or `head.sensor` (a tracker's pose through its rest, or the face's through the rig's camera), in place of `head.pose`; `head.reference` only sets a tracker's rest (`oi/model/head_reference`), joining a gaze calibration's one target. Only the slip is predicted: `head.slip`, a step before the eyes, gives `oi/head/slip` from the frames before (in place of `oi/head/moved`), and steps can read inputs from earlier frames. The globes in 3D, rigid with the head; the eye model in one chain of poses (`camera_from_globe`, fits in the head's frame), and every reader (the gaze model, torsion, the eyelids, `eye.center`, DPI) takes the model where the globe is now (`GlobeOf::geometry`). Each eye's place and the head found are the head model (`oi/model/head`), apart from the eye model; before a calibration, a typical head's (63 mm), and `rig.eye_distance` is gone. Tested: slipped 2 mm left, 1.5 mm down and rolled 2° after a grid, gaze followed within 0.25° (goggles, pupil), 0.29° (pupil-to-glint vector) and 0.14° (desk); torsion on slipping goggles within 0.10° of the truth with `head.slip`, 2.0° without. Open: `eye.center` and `head.slip` in the built-in profiles; a regression's angles following the slip; the cameras' models in place of the rig (8.14 b) |
| 2026-11-17 | The iris's true width, set by hand (PLUGINS-SPEC 8.13; the PI: "I thought we had agreed to have it there to edit it by hand"). One setting, the core's: `subject.iris_mm`, per eye, 11.7 mm, set in Calibrate (the first row of *Models in effect*, and under each eye's numbers in *Calibrate by hand*, where the drawn iris and globe follow it), the subject's, not a change to the profile. Every model made with it records it (`iris_mm`: the eye model, `gaze.iris`'s, an average eye's scaled by the iris), a calibration reads a model in effect's width over the setting, and while one is in effect the width is locked, its padlock saying why; *Clear the calibration* unlocks it, and loading a calibration brings its width back, locked. A saved run keeps it, so fitting it again uses its width. `view.iris_mm`, torsion's two iris radii and `iris.manual` (the Eyes tab's *Iris diameter*) are gone. On the rendered eyes: the true width gives the true pupil distance (10.44, 10.50 mm for 10.4), 10 % wider gives it 10 % larger with the same gaze (within 0.22° and 0.11°) |
| 2026-11-17 | Head calibration, part 3: the head pose, simple (PLUGINS-SPEC 8.12; the PI: "even if simple, we need something to work around"). `head.pose` replaces `head.reference`: every frame the head in the world (`oi/head/orientation`, `oi/head/position`), from a head tracker (the Varjo source's own pose, now `oi/head/tracker_pose`) with its heading zeroed at rest and gravity's pitch and roll kept, from a webcam's view of the face (`oi/head/camera_pose`) through the camera's place in the rig, or in a chin rest from the eye models (where the calibration found the head, plus `oi/head/moved`). The head's calibration is the gaze calibration's one target: a calibration plugin can now join another's procedure, and `head.pose` takes its zero (`oi/model/head`) from any one-target run. Gaze in the world (`oi/gaze/world`, per eye) with cameras on the head and a tracker. Tested: the simulated headset's head in the world within 10⁻⁶° of the truth after the one target, gaze in the world within 0.2°; the rendered desk's head, moved 2 mm and rolled 2°, within 0.04 mm and 0.11°. Open: typing in the head's yaw, pitch and distance; undoing the head from gaze on a desk or a webcam (8.12, question 5); an IMU as a source |
| 2026-11-17 | Head calibration, part 2b: following the head (PLUGINS-SPEC 8.12; the PI: "the thing that moves is the head"). Each eye model fit keeps where `eye.center` saw each eye's center (`center_seen_px`); each frame the two eyes' steady centers (`eye.center`'s median over 2 s) give one move of the head against the cameras, left, up and roll, `oi/head/moved`, flagged beyond `moved_range` (3 mm), and what moved from the cameras' `fixed_to` (the head in front of a desk's cameras, or goggles slipping: only the first moves the eyes against the screen); each eye's model moves with it (`follow_head`, on). The moves of a typical eye's pupil, glint and center per mm come from the rig's pinhole and the law of reflection, for the following and for `eye.center`'s map (a single factor left 0.5° with the vector on the goggles). The status bar says *Head moved N mm*; the gaze dots start from where the eyes are now. On rendered eyes, the head moved 2 mm left, 1.5 mm down and rolled 2° after a grid: measured within 0.03 mm and 0.06°; gaze, followed, within about 0.25° of how good it was before the move (11° off not followed, with the pupil). Open: the regressions, the Rig tab's eyes now, `eye.center` in the built-in profiles, the ROI following |
| 2026-11-17 | Head calibration, part 2a: tracking the slip (PLUGINS-SPEC 8.12). `eye.center` gives `oi/eye/center` every frame, where the eye's center of rotation is in the image: still while the eye turns, moving when the head moves against the camera or goggles slip. Its k and scale from the rig's geometry (a near light's reflection moves less than the eye; the center's image moves less than the pupil's), the eye model's grid fitting each eye's k (0.916 and 0.920 against the rig's 0.919 on rendered goggles). `glints.blob`'s first glint is the nearest of the spots with a quarter of the brightest's light (was simply the nearest): the rendered P4 inside the pupil was taken for the glint on the desk, as pupil-to-glint gaze would have. On rendered eyes moving ±12°, the center within 0.95 px, a 2 mm head move (47.6 px) followed within 1.7 px (goggles) and 0.4 px (desk). Open: the ROI following (left out for now, the PI) |
| 2026-11-17 | Head calibration, part 1b: where each eye is, from the eye models (PLUGINS-SPEC 8.12, decisions 10 to 12). The rig is known; the head's distance, yaw and pitch typed in or assumed (0); each eye's place in the rig from where its eye model finds it in the image (the rig now has each camera's sensor size, so where it points), so the head's sideways and vertical place, its roll and the eyes' distance, kept in `oi/model/eye` and said by the calibration; every fit's targets aimed from there, the regressions' screen points and the app's gaze dots too; the Rig tab draws this subject's eyes. The eye model no longer fits the camera's direction: the rig's, seen from where the eye is (a rig that's off now costs accuracy). The rendered eyes' subject can sit off and rolled. On rendered eyes with the head 2 mm left, 1.5 mm low, rolled 3°, eyes 3 mm closer: each eye within 0.15 mm, the roll within 0.12°, gaze within 0.18°. Open: typed-in yaw and pitch; sensor sizes from the webcam, Teledyne and the real Varjo |
| 2026-11-17 | Head calibration, part 1: parallax (PLUGINS-SPEC 8.12). Each eye is fitted on its own direction to each target, from where the rig says it is (half of `rig.eye_distance` to each side), live and when fitting again; the calibration file keeps each eye's targets; each eye's range of targets as its lowest and highest (`basis` says `outside` on the right side); a regression's point on the screen from the eye's place; Calibrate's gaze dots and the dots on the calibration screen from each eye's place; simulated eyes (synthetic, rendered, the simulated Varjo headset) converge on a target; `head.fixed` gone; the Rig tab draws the eyes dashed, as approximate. On rendered eyes the eye model gives each eye within 0.27° of its truth at 40 and 60 cm, the vergence within 0.02° (it read about 0° for 6° before). Open: the eyes' places from a calibration (a typed-in rig can't tell an eye aside from a camera aimed aside) |
| 2026-11-17 | Lookaheads (PLUGINS-SPEC 23.8, step 3): an eye step may read the samples after the one it works on (`reads_ahead`, its ms or one of its settings), and a lookahead is a delay: such a step runs that far behind the newest frame, on a thread of its own after the calibrations, never on the live path, and its outputs join the same sample later. The delay goes along connections; a step of the live path can't read a delayed output (refused). The sample ready in stages: the recording, the analysis, the Monitor's plots and listeners that read those outputs get it once they're there, everything else when it's published. The delay in the Data pipeline (+ms on the outputs) and in the sidecar (`lookaheads`), with which window each output was made with: a step may declare a longer lookahead used only when reprocessing. At a recording's end and across a seek the window is cut short, and the outputs say `cut_short` (a new status). The first step that reads ahead, `gaze.smooth` (the `smoothing` plugin): gaze averaged over ±20 ms, zero phase. Live and reprocessed give the same numbers, but for a recording's first and last window. Open: shared memory, remote streams and LSL don't wait for late outputs yet; interpolating sensors waits for streams |
| 2026-11-16 | The rendered eyes' simple model (RENDERED-EYE-SPEC 12), the PI's "sphere that rotates": `source.rendered.model` = simple draws the same eyes, rigs, lights and truth as flat shapes (the lids' opening, the globe, iris and pupil projected straight as conics, P1 to P4 as spots), 0.25 to 0.56 ms a frame on one core, so five cameras at 500 Hz take about one core; every rig's views within 0.17 px of the truth. A profile, "Simple synthetic eyes, five cameras, 500 Hz", and `openiris2-bench --profile`. Live it draws 495 frame sets a second; tracking its six views keeps 193 (4.1 ms a frame set): next, the close-ups' tracking. Open: the core's basic synthetic eyes and their tests moved to it; the profiles split into core and advanced |
| 2026-11-16 | The rendered eyes in the core again (PLUGINS-SPEC 21.2), beside the basic synthetic eyes, the first step to one source with a simple and a ray-traced model; the PI: "have all the rendered sources code in the core", profiles to be split into core and advanced. The core's profiles are files now (`src/core/profiles`), its four and the five realistic rigs; `openiris2-render` in `src/tools`; the plugin `rendered` gone, so it can't be turned off |
| 2026-11-16 | Calibrate by hand as the 3D eye model's third procedure (PLUGINS-SPEC 8.8.1, decision 7 changed): beside *Calibrate, 1 target* and *Calibrate, N targets* of `gaze.eye_model`, which makes the eye model and applies it, so nothing else goes in a profile; the plugin of its own, `eye_model.manual`, gone. The PI: "The calibrate by hand should just be an option of the npoint calibration" |
| 2026-11-16 | Five rendered cameras on a bar 50 cm away and 15° below the eyes (RENDERED-EYE-SPEC 6.1), the PI's design: one in the middle on both eyes, a close-up of each pupil for DPI (53 px/mm), each eye from 10° temporal, one LED above the middle; six views, a profile ("Realistic synthetic eyes, five cameras", 20 Hz), every view within 0.24 px of the truth. A profile now keeps each view's own settings (`.left_2`…), loaded once its rig has made the views. Open: P4 lost in P1 where the eye looks toward the LED (10° nasal, 10° down, just past the movements); DPI's steps on the close-ups only (steps per camera) |
| 2026-11-16 | The OpenIris logo's look (UI-SPEC 9): its lime as the accent instead of blue, warm dark grays, the logo in the top bar |
| 2026-11-16 | A key on each Monitor panel (UI-SPEC 6.1): its lines by name from the engine (Left eye, Right eye, Both eyes; Yaw, Pitch, Roll; an output's fields), each hidden or shown on every panel; lines that aren't an eye's in teal, pink and violet, never an eye's blue or orange. The cameras on the left of the traces |
| 2026-11-17 | A profile with a step whose plugin isn't here loads (PLUGINS-SPEC 21.4): the step kept in place with its settings, marked *Not available* in the Data pipeline to replace or remove; Start off with the reason until then. Torsion draws only its spoke, without the number; a contour's unseen dots smaller. The pupil's edge lime, its center red |
| 2026-11-17 | The Monitor follows a file playing (UI-SPEC 6.1, ENGINE-SPEC 5.10): the file's time is its axis, a pause holds it still (a frame processed again replaces its row), a seek moves it, gaps where nothing was processed. The Cameras view without step marks |
| 2026-11-17 | Several cameras' files seek together (SPEC 16.4): a seek applied by every camera at the same frame, so scrolling never pairs the eyes' frames a step apart. The Monitor keeps 40 s of the file either side of the frame shown; its thumbnails say which eye |
| 2026-11-17 | The head in the Monitor (UI-SPEC 6.2): under the eye images, the head in 3D and its pitch and roll in a bullseye, when a step gives its pose. The Monitor, scrolling a file: gaps between frames not processed, a lone frame a dot |
| 2026-11-17 | Each Monitor panel's y axis (UI-SPEC 6.1): Range (a fixed span, its middle following the data's median, − and + to zoom) and Zero (a fixed middle), saved with the profile |
| 2026-11-16 | Open recordings folder: in the ☰ menu (now with room at its top and bottom), and under the recording settings, where the synced-folder warning is |
| 2026-11-16 | Settings as Profile · Plugins · System (UI-SPEC 13.1): the profile in use on top with New, Save, Save as, Rename, Delete, and its views Settings (was Tracking), Rig and Data pipeline. Built-in profiles stay read-only; closing Settings with changes asks Save (as a new profile for a built-in one) or Keep unsaved |
| 2026-11-16 | The start screen's profiles as one dropdown (UI-SPEC 4): closed, the profile in use; open, the ones used most with their counts, then All profiles (bold) opening in place, grouped by plugin; New and Edit beside it, in place of the Settings button |
| 2026-11-16 | The eyelids on the eye model (PLUGINS-SPEC 24.10): with an eye model a calibration fitted or a person placed, each lid lies on a sphere around the eye and goes through the eye's corners, one number a frame, its middle's elevation in degrees (`oi/eyelids/opening`'s `upper_deg`, `lower_deg`, `opening_deg`). Drafted as a circle on the sphere; built, a circle couldn't follow real lids from their corners, so a fuller arch, its fullness found over the first seconds (the PI's decision 8). The corners placed in *Calibrate by hand* (squares to drag, beyond the image too; decision 7), else found by the step, roughly. On the sample videos (their eye models placed by Claude, `tests/data/sample-videos-eye-models.json`): lids found 99 to 100 %, jitter 0.2 to 0.3 px; on the rendered eyes the corners fixed, the lids 2 to 3 px and 2° from the truth with the corners placed; 0.10 ms a frame and eye. Open: a close camera's perspective, the left sample video's lower lid looking toward the nose |
| 2026-11-15 | The window of the past (PLUGINS-SPEC 23.8, step 2): an eye step declares how far back it reads (its ms, or one of its settings), and the core keeps those samples in a ring sized at Start and hands them over (`ViewContext::past`); a jump empties it. Then the infrared eyelids on it, `eyelids.edges` (PLUGINS-SPEC 24): lashes closed away, the arch most of 16 columns agree on, the innermost; the opening, the corners and the lids' extremes, the outline through them; 0.17 ms a frame and eye; on the sample videos the upper lid found in 98 to 100 % of frames, on the rendered eyes 1 to 4 px from the truth. The rendered eyes got `mascara` and the eye's corners in their truth. Open: torsion's patterns not yet moved to the window; with an eye model, each lid a circle on the globe |
| 2026-11-15 | The eye model placed by hand (PLUGINS-SPEC 8.8.1): a calibration plugin of its own, `eye_model.manual`, an alternative to the 9 targets with no targets at all. *Calibrate by hand* holds the frame shown; the app draws the eye model on each eye (globe, cornea, the iris's ellipse, the pupil's axis) to drag into place, with the numbers typed in too, kappa typed, *Follow the video*; the frame can be the zero, which sets the camera's direction and keeps the frame's images with the calibration. Starts from the glints with the rig's lights (0.35 mm from the globe's true center on the realistic synthetic eyes). On those eyes, placed where the truth puts the globe, with the zero: gaze within 0.22° over ±15°. Gaze labelled `by hand`; one target afterwards records how far off it was. Open: the pupil-to-glint vector by hand, drawing with the camera's perspective |
| 2026-11-15 | Torsion on real irises for the first time (the OpenIris demo videos), and reworked from what they showed (PLUGINS-SPEC 8.5.1): each ring's pattern clipped in units of its spread, rings averaged across their bands, the torsion fitted from 12 wedges with the distortion around the iris (once and twice around) taken out, robustly. On the ray-traced eyes the median error fell from 0.05° to 0.02° (0.13° to 0.07° with the lids over the iris); on the demo videos the two eyes' disagreement from 1.4° to 0.7°, and the frames failed from 44 % to 12 % (the left eye). Open: the wedges' jitter on soft irises, the reference in calibration files |
| 2026-11-15 | The start screen's profiles (UI-SPEC 4): the loaded one and the most started on top with their counts, the rest under All profiles grouped by the plugin that brings them, New profile. The profiles that use a plugin moved into it (PLUGINS-SPEC 22.4); the core keeps the basic synthetic eyes, the demo video (torsion on) and the latency test. MediaPipe and SaccadeJS are one plugin, `webcam`; the rendered eyes are the *realistic synthetic eyes*; DPI's rigs renamed; three profiles for Teledyne (FLIR) cameras. Torsion draws its ring of iris and a spoke turned by the angle (a new mark, `line`). Play and Process open pinned to their buttons. While tracking, four tabs in the order a session goes: Cameras · Eyes · Calibrate · Monitor (UI-SPEC 3); Show all settings a small switch at the bottom of Eyes |
| 2026-11-14 | Each step declares its overlay (PLUGINS-SPEC 10): marks from its outputs (spot, cross, contour, ellipse), drawn in run order; the app names no output. DPI back in OpenIris 2 (merged from `claude/dpi-back`), its P1 and P4 drawn and labelled. Settings round two: the Tracking tab (was All settings), Rig as one group, Show all settings in Adjust, subject parameters by preview (the role and the profiles' adjust lists gone), rig numbers reset to the source's, lights as a list. Then a webcam's iris, eyelids and face as declared marks too (outline and square marks, marks through a resampled view's square, "not found" declared): the app's own drawing of them is gone |
| 2026-11-14 | Settings for anyone (UI-SPEC 13): tabs Profiles · Plugins · System · Tracking · Rig · Data pipeline, opening at Profiles; *Tracking* (first called All settings), every setting of what's in use by what people change, with a search and Changed only; settings that are one thing declared as groups (rectangles, sizes, points, places, angles, ranges), one row and one change (`settings.set {values}`); sliders with − and +; typed numbers and named values; the pupil's size as two radii; the webcam asks for 1280 × 720 at 30 Hz (no 0); the Add card one kind at a time, with a search and a short line per plugin. Takes in *one add button per kind* (2026-11-11) |
| 2026-11-11 | The camera calibration, as typed in (PLUGINS-SPEC 8.9): the rig, each camera's lens, mirror, place relative to where an eye usually is, lights and what it's fixed to, in a Settings · Rig tab drawn in 3D; kept for each camera on this computer (Teledyne cameras by serial), given by sources that know their geometry, copied into recordings and calibration files; the eye model and regressions start from it; the per-eye camera settings gone. Open: the calibration tool, the device's calibration, the mirror check |
| 2026-11-11 | Data pipeline: two boxes per calibration, what gives calibrated data and, dashed, what fits its model (1 target and a grid together) |
| 2026-11-11 | A plugin manager (PLUGINS-SPEC 21): plugins turned on and off per computer, in Settings, Plugins and by command (`plugins.set`, `plugins.list`); an off plugin isn't loaded; at first only the core, MediaPipe, Teledyne cameras and Saccades and blinks are on; built-in profiles needing an off plugin are hidden, yours marked and offered to turn it on; the app names no plugin (Teledyne cameras listed like any plugin source, *Fit to the screen* from the procedure); saccades and blinks moved into the `events` plugin, the webcam network's calibration into `saccadejs`; the core alone tracks and calibrates. Open: the head (question 8) |
| 2026-11-11 | How each sample's gaze was made, in the data (PLUGINS-SPEC 8.8): `basis` next to h and v (`fitted`, `fitted, outside`, `fallback`, `fallback, outside`, `average`) from every gaze calibration |
| 2026-11-11 | One target and a model from the start (PLUGINS-SPEC 8.8): every gaze calibration has *Calibrate, 1 target* and *Calibrate, N targets*; before a grid, one target places an average eye (the 3D eye model's typical values; the pupil regression's map, within 0.3° on synthetic eyes; DPI's, from Le Grand's eye, within 0.25° on rendered eyes); after one, it records the drift; Fixed gain removed; the camera's place and pixel size are the view's, per eye. Open: the webcam network still needs a grid first |
| 2026-11-11 | Calibration names: 3D eye model, Regression (pupil, DPI, webcam network) |
| 2026-11-11 | No backward compatibility: old setting names, a webcam's number in a profile's source, old command names removed |
| 2026-11-11 | Calibrate shows the eyes, small, as Monitor's camera thumbnails (both in two or three columns when one doesn't fit) |
| 2026-11-11 | Varjo headsets on a simulated headset (VARJO-SPEC): the `varjo` source (both eye cameras), the head's pose with each frame, Varjo's own gaze and pupil beside OpenIris's, `head.reference`, two profiles. Open: the real headset and Windows (Next 7), the spec's 12 questions; the head reference is exact only for a rest posture turned, not tilted |
| 2026-11-10 | Torsion from the iris (`torsion.iris`, `torsion.reference`): within 0.2° of the ray-traced eyes' exact torsion; torsional vergence from it (PLUGINS-SPEC 8.5.1). Open: the reference in calibration files, the filter on real irises |
| 2026-11-10 | Housekeeping: the README's status; the rendered cameras skip frames together; real-time tests (`[realtime]`) run alone, generous limits elsewhere, the stress test's frame limit fixed (two batches of ten full runs: 7 and 7 clean in a row while the machine was quiet; the other runs failed only while something else used every core, the app tracking rendered eyes or a full build, and took 2 to 7 times as long) |
| 2026-11-10 | Gaze for each eye, both eyes together (conjugate) and vergence, from every calibration (PLUGINS-SPEC 20) |
| 2026-11-10 | Webcams: face, eye regions and SaccadeJS's one image of both eyes as separate steps (PLUGINS-SPEC 19.4) |
| 2026-11-10 | Each camera on an eye has its own subject settings |
| 2026-11-10 | Any number of cameras per eye; rendered eyes in four rigs, a profile each |
| 2026-11-10 | The Data pipeline: calibration in a band of its own; boxes say what they run on |
| 2026-11-10 | Steps and connections instead of slots (PLUGINS-SPEC 18) |
