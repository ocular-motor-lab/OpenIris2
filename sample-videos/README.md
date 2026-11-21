# Sample videos

`JorgeLeft.mp4` and `JorgeRight.mp4` are about 40 seconds of the left and right eye, recorded at
100 Hz with a mirrored camera: the *Demo video* profile plays them as two live cameras
(`source.samples`), and the tests use them. They're the same videos as the
[OpenIris](https://github.com/ocular-motor-lab/OpenIris) repository's `sample-videos`, made from its
full quality recordings (`JorgeLeft.avi` and `JorgeRight.avi`, about 335 MB each, too large for
git), compressed lightly enough to keep the fine texture of the iris that torsion is measured from
(about 14 MB each). Their first frame is repeated, so frame numbers match the OpenIris recordings:

```
ffmpeg -i JorgeLeft.avi -vf "format=gray,tpad=start=1:start_mode=clone" -frames:v 3962 -r 99 \
  -c:v libx264 -preset slow -crf 12 -bf 0 -pix_fmt yuv420p -color_range tv -movflags +faststart JorgeLeft.mp4
```

`JorgeCalibration.json` is their calibration, which *Demo video* loads: the torsion reference, the
best of frames 190 to 240, the steadiest look, as a calibration run's file (its model and the
frames it chose from, [PLUGINS-SPEC 8.7](../docs/spec/PLUGINS-SPEC.md#87-calibration-files)). When
the videos change, make it again with the tests: `openiris_tests "[.demo-calibration]"`.

OpenIris 2 finds this folder in its source tree (on the computer it was built on), in the folder it
runs from, or where `OPENIRIS_SAMPLE_VIDEOS` says.
