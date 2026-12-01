#!/usr/bin/env python3
"""Runs the MATLAB client's tests (clients/matlab/test_calibration.m, test_client.m) against an engine of their own.

    python3 scripts/matlab_tests.py [--serve PATH] [TEST ...]

MATLAB is found on the PATH, in the folder the environment variable MATLAB names, or where it installs itself
(manual.py, find_matlab). Where it is not, nothing runs and the exit status is 77, which ctest reports as skipped:
a test MATLAB did not run is never one it passed. Real Psychtoolbox is not needed, and not tried: test_calibration.m
runs the example against stand-ins (clients/matlab/test/fake_psychtoolbox).
"""
import argparse
import pathlib
import subprocess
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import manual  # noqa: E402

SKIPPED = 77
TESTS = ["test_calibration.m", "test_client.m"]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("tests", nargs="*", help=f"which of {TESTS} (default: all)")
    ap.add_argument("--serve", default=str(manual.DEFAULT_SERVE), help="the engine program (openiris2-serve)")
    a = ap.parse_args()
    matlab = manual.find_matlab()
    if not matlab:
        print("not run: MATLAB is not installed here")
        return SKIPPED
    chosen = a.tests or TESTS
    unknown = [t for t in chosen if t not in TESTS]
    if unknown:
        raise SystemExit(f"no such test: {unknown}; they are {TESTS}")
    failed = 0
    with manual.Engine(a.serve) as engine:
        for name in chosen:
            command = [matlab, "-batch", f"port={engine.port}; cd('{manual.ROOT / 'clients' / 'matlab'}'); run('{name}')"]
            done = subprocess.run(command, capture_output=True, text=True, timeout=600)
            print(f"{name}: {'ok' if not done.returncode else 'FAILED'}")
            if done.returncode:
                failed += 1
                print(done.stdout + done.stderr)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
