# Sample videos

`JorgeLeft.mp4` and `JorgeRight.mp4` are about 40 seconds of the left and right eye, recorded at
100 Hz with a mirrored camera: the *Torsion video* profile plays them as two live cameras
(`source.samples`), and the tests use them. They're the same videos as the
[OpenIris](https://github.com/ocular-motor-lab/OpenIris) repository's `sample-videos`, made from its
full quality recordings (`JorgeLeft.avi` and `JorgeRight.avi`, about 335 MB each, too large for
git), compressed lightly enough to keep the fine texture of the iris that torsion is measured from
(about 14 MB each). Checked 2026-11-21 against the full-quality recordings made lossless with the
same frames: about 2 gray levels apart (RMS; PSNR 42 dB). Torsion: both eyes measured in 97 % of
the frames on either, 0.25 to 0.29° apart (robust SD), as much a matter of the eye models and the
reference frame as of the compression; the eye models' iris fit
as good, the globes 2 to 3 px apart (PLUGINS-SPEC 8.8.4). Their first frame is repeated, so frame numbers match the OpenIris recordings:

```
ffmpeg -i JorgeLeft.avi -vf "format=gray,tpad=start=1:start_mode=clone" -frames:v 3962 -r 99 \
  -c:v libx264 -preset slow -crf 12 -bf 0 -pix_fmt yuv420p -color_range tv -movflags +faststart JorgeLeft.mp4
```

`Jorge-iPhone.MOV` is 20 seconds of the whole face, filmed with an iPhone (1920×1080, 30 fps, about
39 MB), the same file as in the [OpenIris](https://github.com/ocular-motor-lab/OpenIris) repository.
It is the sample for the webcam plugin (`webcam.face.mediapipe` and the eye regions cut from its mesh).

Their cameras are calibrated by the iris ([PLUGINS-SPEC 8.14](../docs/spec/PLUGINS-SPEC.md#814-the-cameras-models-and-the-head-model-in-place-of-the-rig-draft)
(d)), once, 2026-11-22, and the demo's source gives that as their rig (the files say nothing of their
cameras): the iris found 172.5 px wide on the left eye's video and 169.0 px on the right's (frames 190
to 240), the front of the eye taken 36.5 mm from the camera (the 50 mm to the eye's center the old
rig assumed), the typical iris (11.7 mm): focal lengths of about 577 and 565 px, each lens's axis at
its image's center. Recalibrating them (Calibrate, Cameras) keeps that on the computer instead.

Their calibration, which *Torsion video* loads in this order, each a calibration record (its models,
the runs behind them with the frames they were fitted on, [PLUGINS-SPEC 8.7](../docs/spec/PLUGINS-SPEC.md#87-the-calibration-record)):
`JorgeEyeModels.json`, the eye models, each globe fitted by the iris from the eyes' own movements and
placed by hand there (PLUGINS-SPEC 8.8.4), and `JorgeOneTarget.json`, 1 target over frames 190 to
240, the steadiest look: gaze's zero, and the torsion reference read on the iris there through the eye
models and their cornea (its best frame: both pupils steady and roundest). When the videos change, make them again with the tests, in this order:
`openiris_tests "[.sample-eye-models]"`, then `openiris_tests "[.demo-calibration]"`.

OpenIris 2 finds this folder in its source tree (on the computer it was built on), in the folder it
runs from, or where `OPENIRIS_SAMPLE_VIDEOS` says.
