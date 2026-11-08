"""Exercises the Python client against a running OpenIris 2 (used by ctest via openiris2-serve)."""
import sys
from openiris2 import OpenIris, OpenIrisError

port = int(sys.argv[1])
with OpenIris("127.0.0.1", port) as oi:
    assert oi.status()["state"] == "idle"
    try:
        oi.call("recording.start")
        raise SystemExit("recording.start should be refused while idle")
    except OpenIrisError as e:
        assert e.code == -32000
    oi.call("settings.set", path="source.synthetic.frame_rate", value=500)
    oi.call("tracking.start")
    with oi.samples() as stream:
        frames = [s["frame"] for s in stream.take(100, timeout=5)]
        assert frames == sorted(frames), "samples out of order"
        latest = stream.latest(timeout=5)
        assert latest["left"]["status"] == "good"
    oi.event("python client was here")
    oi.call("tracking.stop")
print("python client OK")
