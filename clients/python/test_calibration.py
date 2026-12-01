"""Follows a calibration the way a program that draws its own targets does (used by ctest, against an engine tracking
synthetic eyes that calibrates its nine targets with short phases). The same protocol as clients/matlab/test_calibration.m
and the Psychtoolbox example: start with the targets shown by the program, draw each target the run gives, learn when it
ended."""
import math
import sys
import time

from openiris2 import OpenIris, OpenIrisError, fick_to_screen

# The conversion a program draws by: x = d tan h, y = d tan v / cos h (docs/remote.md). A target toward a corner sits higher than
# one straight above: 5.7 mm at (15, 15) and 600 mm, what d tan v alone would get wrong.
x, y = fick_to_screen(15, 15, 600)
assert abs(x - 600 * math.tan(math.radians(15))) < 1e-9, x
assert abs(y - 600 * math.tan(math.radians(15)) / math.cos(math.radians(15))) < 1e-9, y
assert abs((y - 600 * math.tan(math.radians(15))) - 5.7) < 0.05, y
assert fick_to_screen(0, 0, 600) == (0.0, 0.0)
try:
    fick_to_screen(95, 0, 600)
    raise SystemExit("a target behind the subject should be refused")
except ValueError:
    pass

port = int(sys.argv[1])
with OpenIris("127.0.0.1", port) as oi:
    grid = next(p for c in oi.call("calibration.list")["calibrations"] for p in c["procedures"] if p["id"] == "grid")
    wanted = grid["targets"] + [[0.0, 0.0]]  # the center is shown again last

    # Not a way it knows: refused, nothing started.
    try:
        oi.call("calibration.start", component="oi.gaze.regression", procedure="grid", shown_by="the engine")
        raise SystemExit("an unknown shown_by should be refused")
    except OpenIrisError as e:
        assert "shown_by" in str(e), e
    assert oi.call("calibration.status")["active"] is False

    # A whole run: every target once, in order, then the end.
    shown = []
    with oi.calibrate("oi.gaze.regression", "grid") as run:
        status = oi.call("calibration.status")
        assert status["active"] and status["shown_by"] == "program", status
        assert run.target is None or run.target.index == 0
        deadline = time.monotonic() + 40
        while not run.ended:
            assert time.monotonic() < deadline, "the run did not end"
            target = run.poll(0.01)  # a display loop calls it every frame, with no timeout
            if target:
                shown.append(target)
    assert run.result["ended"] == "done" and run.result["ok"] is True, run.result
    assert run.result["component"] == "oi.gaze.regression" and run.result["procedure"] == "grid", run.result
    assert run.result["models"], run.result
    assert [t.index for t in shown] == list(range(len(wanted))), shown
    assert all(t.count == len(wanted) for t in shown), shown
    assert [[t.h, t.v] for t in shown] == wanted, (shown, wanted)
    assert all(t.seen_by == "both" for t in shown), shown
    assert [t.time for t in shown] == sorted(t.time for t in shown), shown
    assert run.target is shown[-1]  # the last one stays until another comes
    status = oi.call("calibration.status")
    assert status["active"] is False and status["result"]["ok"] is True, status
    assert oi.call("models.list"), "the run's models are in effect"
    oi.call("models.reset")

    # Stopping it: no fit, no models, and the end event says who ended it.
    run = oi.calibrate("oi.gaze.regression", "grid")
    deadline = time.monotonic() + 10
    while run.poll(0.05) is None:
        assert time.monotonic() < deadline, "no first target"
    assert run.target.index == 0 and (run.target.h, run.target.v) == tuple(wanted[0])
    run.stop()
    assert run.ended and run.result["ended"] == "stopped" and run.result["ok"] is False, run.result
    assert oi.call("calibration.status")["active"] is False
    assert not oi.call("models.list"), "a stopped run fits nothing"

    # Leaving the block early stops it too (a script that fails while drawing leaves the subject no target running).
    try:
        with oi.calibrate("oi.gaze.regression", "grid") as run:
            deadline = time.monotonic() + 10
            while run.poll(0.05) is None:
                assert time.monotonic() < deadline, "no first target"
            raise KeyError("the drawing went wrong")
    except KeyError:
        pass
    assert run.ended and run.result["ended"] == "stopped", run.result
    assert oi.call("calibration.status")["active"] is False

    # Other events are not lost to the run's polling: a mark made meanwhile is still there for the script.
    with oi.calibrate("oi.gaze.regression", "grid") as run:
        oi.event("a mark between targets")
        while run.poll(0.05) is None:
            pass
    marks = []
    while (event := oi.next_event(0.2)) is not None:
        marks.append(event["message"])
    assert "a mark between targets" in marks, marks
print("python calibration OK")
