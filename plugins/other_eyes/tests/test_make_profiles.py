#!/usr/bin/env python3
"""The other-eyes plugin's profiles are what make_profiles.py writes (#134).

    python3 plugins/other_eyes/tests/test_make_profiles.py

Runs the script into a scratch folder (--out; nothing is written into the source tree) and compares what it wrote with the committed profiles in
plugins/other_eyes/profiles: the same files, the same JSON. When the script's frame drifts (a rig written in an earlier frame, a mirrored camera) or a
profile is edited by hand, it says which value of which file differs, the committed one and the script's. Run from ctest.

The numbers are compared to a relative 1e-9 and everything else exactly: a sine or a cosine can differ in its last digit between platforms' math
libraries. (On the machine that made the committed files the two are equal byte for byte, which this does not ask.)
"""
import json
import math
import pathlib
import subprocess
import sys
import tempfile

PLUGIN = pathlib.Path(__file__).resolve().parent.parent


def is_number(v):
    return isinstance(v, (int, float)) and not isinstance(v, bool)


def differences(path, committed, made):
    """What differs between two parsed JSON values, one line each, `path` saying where."""
    if isinstance(committed, dict) and isinstance(made, dict):
        for key in sorted(set(committed) | set(made)):
            where = f"{path}.{key}" if path else key
            if key not in made:
                yield f"{where}: committed {committed[key]!r}, the script does not write it"
            elif key not in committed:
                yield f"{where}: not committed, the script writes {made[key]!r}"
            else:
                yield from differences(where, committed[key], made[key])
    elif is_number(committed) and is_number(made):
        if not math.isclose(committed, made, rel_tol=1e-9, abs_tol=1e-9):
            yield f"{path}: committed {committed!r}, the script writes {made!r}"
    elif type(committed) is not type(made) or committed != made:
        yield f"{path}: committed {committed!r}, the script writes {made!r}"


def main():
    problems = []
    with tempfile.TemporaryDirectory() as scratch:
        run = subprocess.run([sys.executable, "-I", str(PLUGIN / "make_profiles.py"), "--out", scratch], capture_output=True, text=True)
        if run.returncode != 0:
            print("make_profiles.py failed:", run.stdout, run.stderr, sep="\n")
            return 1
        made = {p.name: p for p in pathlib.Path(scratch).glob("*.json")}
        committed = {p.name: p for p in (PLUGIN / "profiles").glob("*.json")}
        for name in sorted(set(made) | set(committed)):
            if name not in made:
                problems.append(f"{name}: committed, the script does not write it")
            elif name not in committed:
                problems.append(f"{name}: not committed, the script writes it")
            else:
                problems += [f"{name}: {d}" for d in differences("", json.loads(committed[name].read_text()), json.loads(made[name].read_text()))]
    for problem in problems:
        print(problem)
    if problems:
        print(f"Differences: {len(problems)}, between plugins/other_eyes/profiles and what make_profiles.py writes. Fix the script, or run it again.")
        return 1
    print(f"make_profiles.py writes the {len(committed)} committed profiles")
    return 0


if __name__ == "__main__":
    sys.exit(main())
