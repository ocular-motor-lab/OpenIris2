"""Exercises the Python client against a running OpenIris 2 (used by ctest via openiris2-serve)."""
import json
import math
import os
import sys
import tempfile
from openiris2 import RECORDING_FORMAT, OpenIris, OpenIrisError, Previews, RecordingFormatError, read_sidecar

# A recording's text files have one version, in the sidecar, checked first (no engine needed).
with tempfile.TemporaryDirectory() as folder:
    def write(sidecar):
        with open(os.path.join(folder, "r_samples.json"), "w") as f:
            json.dump(sidecar, f)

    def refused(sidecar, *parts):
        write(sidecar)
        try:
            read_sidecar(folder)
        except RecordingFormatError as e:
            assert all(p in str(e) for p in parts), (str(e), parts)
            return
        raise SystemExit(f"read_sidecar should have refused {sidecar}")

    assert RECORDING_FORMAT == 1
    try:
        read_sidecar(folder)
        raise SystemExit("no recording here")
    except FileNotFoundError:
        pass
    write({"openiris2_recording": 1, "session": "r", "a_key_of_a_later_build": 1})
    assert read_sidecar(folder)["session"] == "r"      # a key it does not know is no problem: it only grows
    refused({"openiris2_recording": 2}, "format version 2", "newer than the version 1", "newer openiris2.py")
    refused({"session": "r"}, '"openiris2_recording"', "version 1")
    refused({"openiris2_recording": "1"}, '"1"', "not a version number")
    refused({"openiris2_recording": 0}, "0", "not a version number")
    refused({"openiris2_recording": True}, "true", "not a version number")
    refused([1], '"openiris2_recording"')

port = int(sys.argv[1])
with OpenIris("127.0.0.1", port) as oi:
    assert oi.status()["state"] == "idle"
    try:
        oi.call("recording.start")
        raise SystemExit("recording.start should be refused while idle")
    except OpenIrisError as e:
        assert e.code == -32000
    oi.call("settings.set", path="source.cameras.synthetic.frame_rate", value=500)
    oi.call("tracking.start")
    with oi.samples() as stream:
        frames = [s["frame_number"] for s in stream.take(100, timeout=5)]
        assert frames == sorted(frames), "samples out of order"
        latest = stream.latest(timeout=5)
        assert latest["left_pupil_center_status"] == "good", latest
        assert "left_glints_1_position_x" not in latest, "not a default output"
    with oi.samples(outputs=["oi/glints/*"]) as stream:
        s = stream.latest(timeout=5)
        assert "left_glints_1_position_x" in s and "left_pupil_center_x" not in s, s
    with oi.samples() as stream:  # the default outputs again, not the last ones asked for
        s = stream.latest(timeout=5)
        assert s["left_pupil_center_status"] == "good" and "left_glints_1_position_x" not in s, s
    # Eye images, with the sample of their frame.
    with oi.images(rate=10, eyes=["right"]) as stream:
        frame = stream.next(timeout=5)
        assert "right" in frame and "left" not in frame, frame.eyes
        right = frame["right"]
        assert (right.camera, right.x, right.y, right.width, right.height) == (1, 0, 0, 320, 240), vars(right)
        assert len(right.pixels) == right.columns * right.rows == 320 * 240
        assert right.frame_number == frame.frame_number == frame.sample["frame_number"]
        center = (frame.sample["right_pupil_center_x"], frame.sample["right_pupil_center_y"])
        assert right.at(*center) < 60, right.at(*center)  # dark: the pupil is where the sample says
        # What the previews draw, from the declarations and the values.
        previews = Previews(oi)
        assert "pipeline.pupil.threshold" in previews.paths()
        oi.call("settings.set", path="pipeline.pupil.threshold.right", value=55)
        tint = previews.shape("pipeline.pupil.threshold", right, frame.sample)
        assert tint == {"tint": "below", "level": 55.0, "width": 0.0, "blur": 0.0, "color": "#4C8DFF82"}, tint
        oi.call("settings.set", path="pipeline.pupil.blur.right", value=2)
        smoothed = previews.shape("pipeline.pupil.blur.right", right, frame.sample)
        assert smoothed == {"tint": "below", "level": 55.0, "width": 0.0, "blur": 2.0, "color": "#4C8DFF82"}, smoothed
        assert previews.shape("pipeline.pupil.threshold", right, frame.sample)["blur"] == 2.0
        oi.call("settings.set", path="pipeline.pupil.blur.right", value=0)  # as it was: the test runs twice
        # A circle: the glint search's radius, 3 mm at the eye by default, drawn in pixels at the rig's scale, round the place the interface works out (not an output
        # of the sample: the image's center here, as a program without the eye model draws it).
        size = previews.shape("pipeline.glints.blob.search_radius", right, frame.sample)
        assert size["center"] == right.center(), size
        (radius, bold), = size["circles"]
        assert bold and abs(radius * previews.mm_per_px(right) - 3.0) < 1e-9, size
        assert previews.shape("pipeline.glints.blob.search_radius", right, {})["center"] == right.center()
        assert previews.shape("source.cameras.synthetic.noise", right) is None
    oi.event("python client was here")
    oi.call("tracking.stop")
print("python client OK")
