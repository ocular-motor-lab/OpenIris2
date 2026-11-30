% Exercises the MATLAB client against a running openiris2-serve. Port as first argument:
%   matlab -batch "port=19010; run('test_client.m')"
oi = OpenIris("127.0.0.1", port);
s = oi.status();
assert(s.state == "idle", "expected idle");
try
    oi.call("recording.start");
    error("recording.start should be refused while idle");
catch e
    assert(e.identifier == "OpenIris:refused", e.message);
end
oi.call("settings.set", struct("path", "source.cameras.synthetic.frame_rate", "value", 500));
oi.call("tracking.start");
oi.startSamples();
samples = oi.nextSamples(100, 5);
frames = [samples.frame_number];
assert(issorted(frames), "samples out of order");
latest = oi.latestSample(5);
assert(latest.left_pupil_center_status == "good", "left pupil not good");
oi.event("matlab client was here");
oi.stopSamples();
oi.call("tracking.stop");
clear oi
disp("matlab client OK");
