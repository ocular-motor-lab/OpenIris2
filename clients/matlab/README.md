# MATLAB client

`OpenIris.m` controls OpenIris 2 and receives samples over JSON-RPC (TCP) and UDP. MATLAB R2020b
or later; no toolboxes.

```matlab
oi = OpenIris();                                 % 127.0.0.1:9010
oi.call("tracking.start");
oi.call("recording.start", struct("name", "subject01"));
oi.event("stimulus on");
oi.startSamples();                               % UDP, one datagram per sample
s = oi.latestSample();                           % the newest sample, for gaze-contingent use
fprintf("%.2f %.2f\n", s.left_eye_angles_h, s.left_eye_angles_v);
oi.stopSamples();
oi.call("recording.stop");
oi.call("tracking.stop");
```

A sample is a struct named like the recording's samples file: `s.frame_number`,
`s.left_pupil_center_status`, `s.left_pupil_center_x`, `s.left_eye_angles_h`… (`[]` when not
measured). By default a stream carries the pupil's center and size, the eye's angles and the head's
angles; name other outputs by ID: `oi.startSamples(0, ["oi/pupil/*", "oi/glints"])`.

## A calibration your program draws

With Psychtoolbox (or anything that draws on the screen the subject looks at), OpenIris 2 leads and your program draws each target it
is told: `oi.startCalibration("oi.gaze.eye_model", "grid")` starts the run with `shown_by` `program`,
`oi.nextCalibrationEvent(0)` takes what has come (`[]`: nothing, it never waits), a `target` event says where (`ev.at`, Fick
degrees `[h v]`) and for which eye (`ev.seen_by`), an `end` event says it is over, and `OpenIris.fickToScreen(h, v, distance)` turns
the angles into mm on a flat screen. `psychtoolbox_calibration.m` is the whole example; `test_calibration.m` runs it, and the
client's calls, against a running engine with stand-ins for Psychtoolbox (`test/fake_psychtoolbox`: they draw nothing, so the protocol is
tested and the drawing is not):

```bash
matlab -batch "port=19010; cd('clients/matlab'); run('test_calibration.m')"
```

`python3 scripts/matlab_tests.py` starts an engine and runs both tests, where MATLAB is installed (ctest does it, and reports it
skipped where it is not).

## Arume

`arume/+ArumeHardware/@VOG/VOG.m` replaces Arume's `VOG` class (the one that called OpenIris's .NET
client): the same methods (`Connect`, `StartRecording`, `RecordEvent`, `GetCurrentData`,
`DownloadFile`…), so Arume's experiment designs run on OpenIris 2 unchanged. Put this folder
(`clients/matlab`, for `OpenIris.m`) on the path and use `arume/+ArumeHardware/@VOG` in place of Arume's;
start OpenIris 2 and tracking first. `DownloadFile` gives the paths of the recording's samples,
calibration and log files; `GetCurrentData` the newest sample as a struct. Test: `arume/test_vog.m`.

Testing against a running server:

```bash
build/bin/openiris2-serve --port 19010 &
matlab -batch "port=19010; cd('clients/matlab'); run('test_client.m')"
matlab -batch "port=19010; cd('clients/matlab/arume'); run('test_vog.m')"
```
