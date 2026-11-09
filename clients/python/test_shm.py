"""Reads samples from a running OpenIris 2's shared memory (used by ctest)."""
import sys
import time
from openiris2 import SharedMemorySamples

with SharedMemorySamples(sys.argv[1]) as shm:
    first = shm.latest(timeout=5)
    time.sleep(0.2)
    later = shm.latest()
    assert later["frame_number"] > first["frame_number"], "samples don't advance"
    assert later["left_pupil_center_status"] == "good", later
    assert isinstance(later["right_pupil_center_x"], float), later
    assert "left_gaze_angles_h" in shm.fields, shm.fields
    n = shm.count()
    a, b = shm.get(n - 3), shm.get(n - 2)
    assert a is not None and b is not None and b["frame_number"] > a["frame_number"]
print("python shared memory OK")
