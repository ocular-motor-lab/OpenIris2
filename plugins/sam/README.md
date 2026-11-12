# sam: the iris in videos (SAM 2.1)

Eye movements from videos of eyes in visible light (phones, clinical videos such as NOVEL's), where
MediaPipe's iris network sees each eye at 64 × 64 pixels and a close-up of the eyes has no whole
face for it to find. Two pieces:

- **`iris.sam`** (eye stage): the iris in each eye's region with Meta's
  [Segment Anything 2.1](https://github.com/facebookresearch/sam2) (small), run by ONNX Runtime at
  the network's 1024 × 1024 input. Each frame it segments the iris and the sclera, prompted from the
  last frame, and fits a circle to the iris's edge where the sclera lies beyond it: lids and lashes
  cut the iris, but never with sclera beyond, so they don't pull the circle. Gives `oi/iris/center`,
  `oi/iris/ellipse`, `oi/iris/size` and (by default) the pupil's center and size as the iris's.
- **`gaze.iris`** (calibration): rough eye angles from the iris alone. The iris's width in the
  image gives the scale at the eye (the subject's iris width, 11.7 mm unless set), and a reference
  gives straight ahead: a moment of looking at the center, or the median over a whole file. With a
  face stage, the eye's corners on the face are the head's place: the angles are the eye's in the
  head. With no face (a close-up), they're relative to the camera: a moving head moves them too.

**Slow.** About 0.2 s per eye and frame with CoreML on an M2 Pro, about 1 s on the CPU: for
processing files (`openiris2-process`, or a file played in the app), not live tracking.

## Model files

`models/sam2/sam2.1_hiera_small.encoder.onnx` and `.decoder.onnx` (about 155 MB together) aren't in
the repository. Make them once with [`export_onnx.py`](export_onnx.py) (its header has the commands:
Python with torch, onnx and Meta's sam2 package, and Meta's checkpoint), into `models/sam2` or a
`sam2` folder of `$OPENIRIS_MODELS`. [models/sam2/README.md](../../models/sam2/README.md) has the
SHA-256 of the files used so far.

## Processing a video

Two profiles: **Video of the face (SAM)**, when the whole face shows (`face.mediapipe` and
`eyes.mediapipe` find each eye's region, `iris.sam` the iris in it), and **Video close-up (SAM)**,
when the eyes are close up and there's no whole face: then a rectangle per eye on the camera
(`eyes.left.*`, `eyes.right.*`, with `cameras.0.sees` = `both eyes`; the subject's right eye is on
the image's left). The rig: a phone films the eyes directly (`rig.camera0.mirror` false) from about
30–40 cm (`rig.camera0.distance`); the rig belongs to the computer, not the profile, so set it in
Settings or in the file passed with `--settings`.

```bash
openiris2-process clip.mp4 --profile "Video close-up (SAM)" --settings regions.json --reference --output out
```

with `regions.json` such as

```json
{
  "cameras.0.sees": "both eyes",
  "eyes.right.x": 100, "eyes.right.y": 250, "eyes.right.width": 440, "eyes.right.height": 270,
  "eyes.left.x": 790, "eyes.left.y": 250, "eyes.left.width": 460, "eyes.left.height": 270,
  "rig.camera0.mirror": false,
  "rig.camera0.distance": 350
}
```

`--reference` first runs `gaze.iris`'s whole-file procedure (straight ahead = the median iris
position), then processes the file with it: `left_gaze_angles_h`, `_v` and the others in the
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
circle, a lid-cut iris, the first look for the iris).
