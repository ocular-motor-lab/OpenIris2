# makes: samples-and-events.png
# depends: clients/python/openiris2.py, src/core/recording
"""A recording's samples and the marks in its log, on one timeline.

Recipe (docs/manual/README.md, Media): `python3 scripts/manual.py media samples-and-events` starts an
engine and runs this with its port and the file to write. It does what the recording page does (record
synthetic eyes, mark two moments from a script) and then reads the folder back with nothing but the
standard library, to plot it: the left pupil's horizontal place against the samples' `time`, with each mark
from `session_log.jsonl` where it was made (its `frame` is a sample's `frame_number`). Needs matplotlib.
"""
import csv
import glob
import json
import sys
import time

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

sys.path.insert(0, __file__.rsplit("/docs/", 1)[0] + "/clients/python")
from openiris2 import OpenIris  # noqa: E402

port, out = int(sys.argv[1]), sys.argv[2]

with OpenIris("127.0.0.1", port) as oi:
    oi.call("settings.set", path="source.cameras.synthetic.frame_rate", value=100)
    oi.call("tracking.start")
    time.sleep(1)
    folder = oi.call("recording.start", name="session")["folder"]
    time.sleep(1.5)
    oi.event("stimulus on")
    time.sleep(1.5)
    oi.event("response")
    time.sleep(1)
    oi.call("recording.stop")
    oi.call("tracking.stop")

rows = list(csv.DictReader(open(glob.glob(folder + "/*_samples.tsv")[0], newline=""), delimiter="\t"))
good = [r for r in rows if r["left_pupil_center_status"] == "good"]
t0 = float(rows[0]["time"])
marks = [e for e in map(json.loads, open(glob.glob(folder + "/*_log.jsonl")[0])) if e["category"] == "mark"]
for m in marks:   # a mark's frame is a sample's frame_number: its place on the samples' time
    m["at"] = float(next(r for r in rows if int(r["frame_number"]) >= m["frame"])["time"])

fig, ax = plt.subplots(figsize=(8, 3), dpi=100)
ax.plot([float(r["time"]) - t0 for r in good], [float(r["left_pupil_center_x"]) for r in good], color="#2a9d8f", lw=1.5)
for m in marks:
    ax.axvline(m["at"] - t0, color="#e76f51", lw=1.5)
    ax.text(m["at"] - t0 + 0.04, ax.get_ylim()[1], m["message"], color="#e76f51", va="top", fontsize=9)
ax.set_xlabel("time, seconds into the recording (the set's time)")
ax.set_ylabel("left_pupil_center_x (px)")
ax.set_title("session_samples.tsv, and the marks of session_log.jsonl", fontsize=10)
ax.spines[["top", "right"]].set_visible(False)
fig.tight_layout()
fig.savefig(out)
