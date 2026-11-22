# Sample videos

`JorgeLeft.mp4` and `JorgeRight.mp4` are about 40 seconds of the left and right eye, recorded at
100 Hz with a mirrored camera: the *Demo video* profile plays them as two live cameras
(`source.samples`), and the tests use them. They're the same videos as the
[OpenIris](https://github.com/ocular-motor-lab/OpenIris) repository's `sample-videos`, made from its
full quality recordings (`JorgeLeft.avi` and `JorgeRight.avi`, about 335 MB each, too large for
git), compressed lightly enough to keep the fine texture of the iris that torsion is measured from
(about 14 MB each). Checked 2026-11-21 against the full-quality recordings made lossless with the
same frames: about 2 gray levels apart (RMS; PSNR 42 dB). Torsion: both eyes measured in 97 % of
the frames on either, 0.25° apart (robust SD) on the recordings against 0.29° on these, as much a
matter of the eye models and the reference frame as of the compression; the eye models' iris fit
as good, the globes 2 to 3 px apart (PLUGINS-SPEC 8.8.4). Their first frame is repeated, so frame numbers match the OpenIris recordings:

```
ffmpeg -i JorgeLeft.avi -vf "format=gray,tpad=start=1:start_mode=clone" -frames:v 3962 -r 99 \
  -c:v libx264 -preset slow -crf 12 -bf 0 -pix_fmt yuv420p -color_range tv -movflags +faststart JorgeLeft.mp4
```

Their calibration, which *Demo video* loads in this order, each a calibration run's file (its models
and the frames they were fitted on, [PLUGINS-SPEC 8.7](../docs/spec/PLUGINS-SPEC.md#87-calibration-files)):
`JorgeEyeModels.json`, the eye models, each globe fitted by the iris from the eyes' own movements and
placed by hand there (PLUGINS-SPEC 8.8.4), and `JorgeTorsionReference.json`, the torsion reference
read on the iris through them and their cornea, the best of frames 190 to 240, the steadiest look. When the videos change, make them again with the tests, in this order:
`openiris_tests "[.sample-eye-models]"`, then `openiris_tests "[.demo-calibration]"`.

OpenIris 2 finds this folder in its source tree (on the computer it was built on), in the folder it
runs from, or where `OPENIRIS_SAMPLE_VIDEOS` says.
