# sam: the iris in videos (SAM 2.1)

Eye movements from videos of eyes in visible light (phones, clinical videos such as NOVEL's), where
MediaPipe's iris network sees each eye at 64 × 64 pixels and a close-up of the eyes has no whole
face for it to find. Three pieces:

- **`sam.iris.segment`** (eye stage): the iris in each eye's region with Meta's
  [Segment Anything 2.1](https://github.com/facebookresearch/sam2) (small), run by ONNX Runtime at
  the network's 1024 × 1024 input. Each frame it segments the iris and the sclera, prompted from the
  last frame, and fits a circle to the iris's edge where the sclera lies beyond it: lids and lashes
  cut the iris, but never with sclera beyond, so they don't pull the circle. Gives `oi/iris/center`,
  `oi/iris/ellipse`, `oi/iris/size` and (by default) the pupil's center and size as the iris's.
- **`sam.head.skin`** (eye stage): how the head moved in the image, from the skin around each eye,
  for close-ups with no face. Each eye's region without its middle (the eye's opening) is followed
  from the first frame on: the similarity (shift, roll, scale) that carries that skin onto each
  frame, by Lucas-Kanade alignment, coarse to fine, with robust weights. Gives `sam/head/skin`. No
  network: about 20–40 ms per eye and frame on the CPU, next to SAM's 200 ms or more.
- **`sam.gaze.model_fit`** (calibration): rough eye angles from the iris alone. The iris's width in the
  image gives the scale at the eye (the subject's iris width, set in Calibrate), and a reference
  gives straight ahead: a moment of looking at the center, or the median over a whole file. The
  head's place, when a step gives it, keeps the head's movement out (the angles are the eye's in
  the head): the skin around the eye (`sam.head.skin`), or the eye's corners on the face (a face
  stage). With neither, they're relative to the camera: a moving head or phone moves them too.

**Slow.** About 0.2 s per eye and frame with CoreML on an M2 Pro, about 1 s on the CPU: for
processing files (`openiris2-process`, or a file played in the app), not live tracking.

## Model files

`models/sam2/sam2.1_hiera_small.encoder.onnx` and `.decoder.onnx` (about 155 MB together) aren't in
the repository. Make them once with [`export_onnx.py`](export_onnx.py) (its header has the commands:
Python with torch, onnx and Meta's sam2 package, and Meta's checkpoint), into `models/sam2` or a
`sam2` folder of `$OPENIRIS_MODELS`. [models/sam2/README.md](../../models/sam2/README.md) has the
SHA-256 of the files used so far.

## Processing a video

Two profiles: **Video of the face (SAM)**, when the whole face shows (`webcam.face.mediapipe` and
`webcam.eyes.mediapipe` find each eye's region, `sam.iris.segment` the iris in it, the eye's corners on the face
the head), and **Video close-up (SAM)**, when the eyes are close up and there's no whole face: then
a rectangle per eye on the camera (`eyes.left.*`, `eyes.right.*`, with `rig.camera0.sees` = `both
eyes`; the subject's right eye is on the image's left), and `sam.head.skin` follows the skin around
each eye for the head. Set each rectangle around the eye, the eye in its middle with some skin
around it (lids, brow, cheek), and inside the picture: the middle 80% × 56% is left out as the
eye's opening (`pipeline.sam.head.skin.opening_width`, `opening_height`), and black bands or captions
in a clip don't move with the head. The rig: a phone films the eyes directly (`rig.camera0.mirror` false) from about
30–40 cm in front of the point between the eyes (`rig.camera0.x`, facing the subject: `rig.camera0.yaw` 180);
the rig belongs to the computer, not the profile, so set it in
Settings or in the file passed with `--settings`.

```bash
openiris2-process clip.mp4 --profile "Video close-up (SAM)" --settings regions.json --reference --output out
```

with `regions.json` such as

```json
{
  "rig.camera0.sees": "both eyes",
  "eyes.right.x": 100, "eyes.right.y": 250, "eyes.right.width": 440, "eyes.right.height": 270,
  "eyes.left.x": 790, "eyes.left.y": 250, "eyes.left.width": 460, "eyes.left.height": 270,
  "rig.camera0.mirror": false,
  "rig.camera0.x": 350
}
```

`--reference` first runs `sam.gaze.model_fit`'s whole-file procedure (straight ahead = the median iris
position), then processes the file with it: `left_eye_angles_h`, `_v` and the others in the
samples file.

## What to expect

First trials, 2026-11-12, on three clinical videos from NOVEL (the Neuro-Ophthalmology Virtual
Education Library), each section processed with `--reference` on an M2 Pro with CoreML:

| Video | Section | Iris found (right / left eye) |
| --- | --- | --- |
| Acquired pendular nystagmus, 1280 × 720, eyes close up | steady gaze | 100% / 99% |
| | blinks | 85% / 83% |
| | saccades to every side | 60% / 56% |
| Congenital nystagmus, 852 × 480, whole face | head turned, pendular nystagmus | 99% / 92% |
| | facing, looking hard to each side | about 55% / 40% |
| | albinism, occluder over one eye (no face found: no iris) | about 30% / 45% |
| Latent nystagmus, 480 × 272, whole face | both parts | under 15% (one eye 47%) |

Where it finds the iris, the circle sits on its edge: within 0.5–0.8 px horizontally (1–1.7 px
vertically) of SAM's video mode on color frames, in the steady section. It doesn't find it:

- when the eye turns hard into a corner, most of all with a light iris: the masks catch the pupil
  or a sliver of iris, and the stage says failed rather than measure;
- in videos too small for it: at 480 × 272 an iris is about 20 px across, under heavy lids;
- with no face found (with a face stage), or an occluder over the eye.

**The head, from the skin** (`sam.head.skin`, in the close-up profile), on the same clip. In the
pendular section (7.1–13 s, 177 frames) the skin was found on every frame of both eyes (match
0.94–0.99). The slow drift both eyes shared, the head's and the hand-held camera's (the range of a
half-second mean: 15–19° horizontally and 22–32° vertically in the camera's frame), came down to
about 3° horizontally and 1–4° vertically in the head, and the two eyes' traces now lie on each
other. The oscillation near 6 Hz kept 65–75% of its size; what went with it, and the shake at 1–2.5
Hz, moved the bridge of the nose just as much (r 0.8–1.0), so it was the head's or the camera's,
not the eye's. In the blinks section the skin was found on every frame (match 0.72 or more). In the
saccades section the left eye's was found on all but one frame, the right eye's lost on 170 of 728
(66 of them with the iris found) while the patient looks down with the head low in the picture:
the lid covers the skin above the eye and the cheek below it goes behind the clip's caption band.
A rectangle with more skin that stays in the picture (the brow) would keep it.

Those trials had gray frames. The stage now uses color when the camera gives it (video files,
webcams: SPEC 8.1), and the network sees the eye's colors; the gray still finds the first disc.
In gray, SAM needs the clicks on the lids to keep a dark iris apart from the lash line (one eye of
the pendular clip: 8% of frames without them, 98% with them); in color it separates them on its
own. With the clicks still on, color found the iris on a few more frames of the pendular clip
(2026-11-12, the same build, gray frames against color, no `--reference`): blinks 85% / 83% to
85% / 85%, saccades 58% / 52% to 62% / 58%; where both found it, the centers were 1–2 px apart
(median). Whether the clicks are still worth having in color is untried.

## Tests

`tests/test_sam.cpp`: the geometry, without the network (a mask's edge from its logits, the robust
circle, a lid-cut iris, the first look for the iris, the head's movement taken out), and the skin
found again: made-up skin moved 23.4 px, turned 3° and brought 4% nearer, with the eye turning on
its own in the middle (found to 0.05 px, 0.02° and 0.05%), after a 55 px jump, and not in a flat
image.
