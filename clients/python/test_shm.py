"""Reads samples from a running OpenIris 2's shared memory (used by ctest)."""
import sys
import time
from openiris2 import SharedMemorySamples

with SharedMemorySamples(sys.argv[1]) as shm:
    first = shm.latest(timeout=5)
    time.sleep(0.2)
    later = shm.latest()
    assert later["frame"] > first["frame"], "samples don't advance"
    assert later["left"]["status"] == "good", later
    n = shm.count()
    a, b = shm.get(n - 3), shm.get(n - 2)
    assert a is not None and b is not None and b["frame"] > a["frame"]
print("python shared memory OK")
