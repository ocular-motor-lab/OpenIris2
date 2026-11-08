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
fprintf("%.2f %.2f\n", s.left.x, s.left.y);
oi.stopSamples();
oi.call("recording.stop");
oi.call("tracking.stop");
```

**Existing OpenIris scripts** using `OpenIris.OpenIrisClient` (the client in the OpenIris
repository) keep working with OpenIris 2 through its compatibility layer for OpenIris's text
protocol (TCP 9002, UDP 9003): starting and stopping recordings, events, current data and waiting
for new data were tested with that client, unchanged.

Testing against a running server:

```bash
build/src/tools/openiris2-serve --port 19010 &
matlab -batch "port=19010; cd('clients/matlab'); run('test_client.m')"
```
