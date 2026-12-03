#!/usr/bin/env python3
"""Makes the fixtures of a release: a file of each format, written by the engine, that later builds must still open.

    python3 scripts/make-fixtures.py --serve build/bin/openiris2-serve --out tests/fixtures/0.2 [--repo .]

The engine (`openiris2-serve`, the synthetic eyes, no camera) writes a recording, two calibration records, a profile and a
settings file in a neutral working folder, so no name or path of the computer that made them is in them. The eye-model
database and the output definitions are copies of the repository's own files, trimmed. `manifest.json` says which commit
and command made them, the sha-256 of every file, and what each file must still say (read here with plain Python, not
with the engine's readers, which are what `tests/test_fixtures.cpp` checks against it).

**A fixture is never made again.** This script is the record of how 0.2's were made. When a format's version goes up, run it
for the new tag into a new folder (`tests/fixtures/0.3`) and keep the old folder: it is the proof that the old file still opens
(docs/interfaces.md, rule 2). It refuses to write into a folder that exists.
"""
import argparse
import csv
import datetime
import hashlib
import json
import os
import shutil
import socket
import subprocess
import sys
import time
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "clients" / "python"))
from openiris2 import OpenIris  # noqa: E402

WORK = Path("/tmp/openiris2-fixture")  # a neutral place, with no name in it: its path is written into the log and the settings
PROFILE = "Basic synthetic eyes, 1000 Hz"
FRAME_RATE = 100  # Hz: 0.3 s is about 30 frame sets
PARTICIPANT = "P01"
SESSION = "session"


def sha256(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def tsv(path):
    with open(path, newline="") as f:
        return list(csv.reader(f, delimiter="\t"))


def run_engine(serve, port):
    """Starts the engine on an empty home folder and returns it once it answers."""
    shutil.rmtree(WORK, ignore_errors=True)
    (WORK / "home").mkdir(parents=True)
    env = dict(os.environ, HOME=str(WORK / "home"), USERPROFILE=str(WORK / "home"))
    engine = subprocess.Popen([str(serve), "--port", str(port), "--profile", PROFILE], env=env, stdout=subprocess.DEVNULL,
                              stderr=subprocess.DEVNULL)
    end = time.time() + 30
    while time.time() < end:
        try:
            socket.create_connection(("127.0.0.1", port), timeout=0.5).close()
            return engine
        except OSError:
            time.sleep(0.2)
    engine.kill()
    sys.exit("the engine did not start")


def calibrate(oi, component):
    """The grid on the synthetic eyes, shortened; its models are in effect when it ends."""
    oi.call("calibration.set", steps=[component])
    short = component.replace("oi.", "", 1)  # the calibration's settings follow its ID: calibration.gaze.eye_model.
    oi.call("settings.set", path=f"calibration.{short}.settle", value=0.4)
    oi.call("settings.set", path=f"calibration.{short}.collect", value=0.2)
    oi.call("tracking.start")
    time.sleep(1.0)
    oi.call("calibration.start", component=component, procedure="grid")
    while oi.call("calibration.status")["active"]:
        time.sleep(0.5)
    result = oi.call("calibration.status")["result"]
    assert result["ok"], result


def setup(oi):
    """The settings of the machine and of this setup, as a person would set them."""
    oi.call("settings.set", path="recording.folder", value=str(WORK / "data"))
    oi.call("settings.set", path="profiles.folder", value=str(WORK / "profiles"))
    oi.call("settings.set", path="recording.participant", value=PARTICIPANT)
    oi.call("settings.set", path="source.cameras.synthetic.frame_rate", value=FRAME_RATE)


def make(serve, out):
    port = free_port()
    engine = run_engine(serve, port)
    profiles = WORK / "profiles"
    keep = WORK / "kept"
    keep.mkdir()
    try:
        with OpenIris(port=port) as oi:
            version = oi.call("version")
            setup(oi)

            # The profile's own calibration, the eye model's, which the recording keeps; the profile and the settings are saved here, while
            # nothing but the profile's own steps has been used (a profile saved after another calibration keeps that one's settings too).
            calibrate(oi, "oi.gaze.eye_model")
            folder = Path(oi.call("recording.start", name=SESSION)["folder"])
            time.sleep(0.15)
            oi.event("stimulus on")
            time.sleep(0.15)
            oi.call("recording.stop")
            oi.call("tracking.stop")
            oi.call("profile.save", name="Synthetic eyes 100 Hz", description="The synthetic eyes at 100 Hz, as the 0.2 fixture.")
            oi.call("settings.save", file=str(keep / "settings.json"))

            # A regression calibration, saved on its own (`calibration.save`) from a clean start: the same writer saves the eye model's, and
            # a copy of it would be the recording's own file again.
            oi.call("profile.load", name=PROFILE)
            setup(oi)
            calibrate(oi, "oi.gaze.regression")
            oi.call("calibration.save", file=str(keep / "regression_calibration.json"))
            oi.call("tracking.stop")
    finally:
        engine.terminate()
        engine.wait()

    out.mkdir(parents=True)
    shutil.copytree(folder, out / "recording" / folder.name)
    shutil.copy(keep / "regression_calibration.json", out / "regression_calibration.json")
    (out / "profiles").mkdir()
    for p in profiles.glob("*.json"):
        shutil.copy(p, out / "profiles" / p.name)
    shutil.copy(keep / "settings.json", out / "settings.json")

    # The eye-model database and the output definitions: the repository's own files, as they are at this commit.
    (out / "populations").mkdir()
    db = json.loads((REPO / "populations" / "eye-models.json").read_text())
    kept = {"openiris2_eye_models": db["openiris2_eye_models"], "populations": db["populations"]}
    (out / "populations" / "eye-models.json").write_text(json.dumps(kept, indent=2) + "\n")
    for kind, ids in {"core": ["oi/pupil/center", "oi/glints", "oi/eye/angles"], "plugin": ["smoothing/gaze"]}.items():
        for i in ids:
            src = (REPO / "docs" / "outputs" if kind == "core" else REPO / "plugins" / "smoothing" / "outputs") / f"{i}.json"
            dst = out / "outputs" / kind / f"{i}.json"
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(src, dst)
    return version, folder.name


def facts(out, recording_name):
    """What each file must still say, read with plain Python."""
    rec = out / "recording" / recording_name
    name = SESSION
    side = json.loads((rec / f"{name}_samples.json").read_text())
    samples, events, frames = tsv(rec / f"{name}_samples.tsv"), tsv(rec / f"{name}_events.tsv"), tsv(rec / f"{name}_frames.tsv")
    log = [json.loads(line) for line in (rec / f"{name}_log.jsonl").read_text().splitlines() if line]
    cams = sorted({r[0] for r in frames[1:]})
    # The columns of the outputs this release promises (docs/interfaces/promised.txt: `output  <id>  ...`): what a later build's
    # recording of the same steps must still have (rule 1).
    stable = {line.split("  ")[1] for line in (REPO / "docs" / "interfaces" / "promised.txt").read_text().splitlines()
              if line.startswith("output  ")}
    stable_columns = [c["name"] for c in side["columns"] if c.get("output") in stable]

    def calibration(path):
        c = json.loads(path.read_text())
        return {"format": c["format"], "version": c["version"],
                "models": [m["id"] for m in c["models"]],
                "runs": [{"component": r["component"], "procedure": r["procedure"], "targets": len(r["targets"]),
                          "rows": len(r["frames"]["rows"]), "ok": r["ok"]} for r in c["runs"]]}

    profile = next((out / "profiles").glob("*.json"))
    p = json.loads(profile.read_text())
    s = json.loads((out / "settings.json").read_text())
    pops = json.loads((out / "populations" / "eye-models.json").read_text())
    defs = {str(f.relative_to(out / "outputs")): json.loads(f.read_text())["id"] for f in sorted((out / "outputs").rglob("*.json"))}
    return {
        "recording": {
            "folder": f"recording/{recording_name}", "name": name, "version": side["openiris2_recording"],
            "frame_sets": len([r for r in frames[1:] if r[0] == cams[0]]), "samples": len(samples) - 1, "column_count": len(samples[0]), "stable_columns": stable_columns, "events": len(events) - 1, "frame_rows": len(frames) - 1,
            "cameras": len(cams), "log_lines": len(log), "marks": [m["message"] for m in log if m["category"] == "mark"],
            "calibration_sha256": side["calibration_record"]["sha256"],
            "calibration": calibration(rec / f"{name}_calibration.json"),
            "videos": sorted(f.name for f in rec.glob("*.avi")),
            "software_version": side["software"]["version"],
        },
        "calibration": {"file": "regression_calibration.json", **calibration(out / "regression_calibration.json")},
        "profile": {"file": f"profiles/{profile.name}", "version": p["openiris2_profile"], "name": p["name"],
                    "source": p["source"]["type"],
                    "settings": {"source.cameras.synthetic.frame_rate": p["settings"]["source.cameras.synthetic.frame_rate"],
                                 "recording.participant": p["settings"]["recording.participant"]}},
        "settings": {"version": s["openiris2_settings"], "values": {k: s["values"][k] for k in
                     ("recording.participant", "source.cameras.synthetic.frame_rate") if k in s["values"]},
                     "count": len(s["values"])},
        "populations": {"version": pops["openiris2_eye_models"], "names": [x["name"] for x in pops["populations"]]},
        "outputs": defs,
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--serve", required=True, help="the openiris2-serve to make them with")
    ap.add_argument("--out", required=True, help="the folder to make, named for the tag: tests/fixtures/0.2")
    args = ap.parse_args()
    out = Path(args.out).resolve()
    if out.exists():
        sys.exit(f"{out} exists: fixtures are never made again. For a new tag make a new folder.")
    git = lambda *a: subprocess.run(["git", "-C", str(REPO), *a], capture_output=True, text=True).stdout.strip()
    head = git("rev-parse", "HEAD")
    version, recording_name = make(Path(args.serve), out)
    if version.get("dirty") or not version.get("commit") or not head.startswith(version["commit"]):
        shutil.rmtree(out)
        sys.exit(f"the engine is {version['build']}, not a clean build of this checkout's commit {head[:8]}: build it first, then make the fixtures")
    manifest = {
        "tag": out.name,
        "made": datetime.date.today().isoformat(),
        "commit": head,  # the engine's own build id is in `engine`: the same commit, built without changes
        "engine": version,
        "command": f"python3 scripts/make-fixtures.py --serve build/bin/openiris2-serve --out tests/fixtures/{out.name}",
        "expect": facts(out, recording_name),
    }
    files = {str(f.relative_to(out)): sha256(f) for f in sorted(out.rglob("*")) if f.is_file()}
    manifest["files"] = files
    (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    shutil.rmtree(WORK, ignore_errors=True)
    total = sum(f.stat().st_size for f in out.rglob("*") if f.is_file())
    print(f"made {out} ({len(files)} files, {total / 1e6:.1f} MB) with {version['build']}")


if __name__ == "__main__":
    main()
