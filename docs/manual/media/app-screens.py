# makes: app-setup.png, app-cameras.png, app-eyes.png, app-monitor-synthetic.png, app-calibrate.png, app-recording.png, app-rig.png, app-eye-model.png, app-pipeline.png
# runs: app
# depends: src/app, src/core/profiles/realistic_one_camera_per_eye.json
"""The app's screens, one still each, for the user's guides, on the rendered eyes (no one's face is in them).

Recipe (docs/manual/README.md, Media): `python3 scripts/manual.py media app-screens` runs this with the app's
program and the media folder. Each still is a run of the app on the profile "Realistic synthetic eyes, one camera per
eye" with the flags that open the screen (`--view`, `--settings`, `--idle`), which writes the last frame drawn
(`--screenshot`); ffmpeg makes it a PNG 1280 pixels wide. The app runs in a home folder of its own, so it reads
nothing of the person's: no profile, no plugin switches. Needs ffmpeg.
"""
import json
import pathlib
import shutil
import subprocess
import sys
import tempfile

app, out = sys.argv[1], pathlib.Path(sys.argv[2])
PROFILE = "Realistic synthetic eyes, one camera per eye"
WIDTH = 1280  # the window is drawn at twice that on a Retina screen; this wide, a PNG stays a few hundred kB

# name: (seconds the app runs before the picture, flags that open the screen)
SCREENS = {
    "app-setup": (3, ["--idle"]),
    "app-cameras": (6, ["--view", "1"]),
    "app-eyes": (6, ["--view", "0"]),
    "app-monitor-synthetic": (8, ["--view", "2"]),
    "app-calibrate": (6, ["--view", "3"]),
    "app-recording": (8, ["--view", "2", "--then", "recording.start", "{}"]),
    "app-rig": (4, ["--idle", "--settings", "6"]),
    "app-eye-model": (4, ["--idle", "--settings", "7"]),
    "app-pipeline": (4, ["--idle", "--settings", "2"]),
}

TRIES = 12     # a picture of a run that lost frames or ran slow shows warnings: the run is made again


def clean(status_text):
    """True when the run the app printed (its status at the end) lost no frame and kept the 99.9th percentile of
    its latency under 2 ms (the status bar's green), so no warning is in the picture."""
    try:
        status = json.loads(status_text[status_text.index("{"):])
    except ValueError:
        return True  # a screen with no engine status
    lost = sum(v for v in status.get("frames_lost", {}).values() if isinstance(v, (int, float)))
    p999 = status.get("latency_ms", {}).get("p999")
    return lost == 0 and (p999 is None or p999 < 2.0)


if not shutil.which("ffmpeg"):
    raise SystemExit("ffmpeg is needed to make the pictures from the app's screenshots")

with tempfile.TemporaryDirectory(prefix="oi-media-") as folder:
    home = pathlib.Path(folder, "home")
    home.mkdir()
    for name, (seconds, flags) in SCREENS.items():
        ppm = pathlib.Path(folder, name + ".ppm")
        for attempt in range(TRIES):
            run = subprocess.run([app, "--smoke", str(seconds), "--profile", PROFILE, *flags, "--screenshot", str(ppm)],
                                 env={"HOME": str(home), "PATH": "/usr/bin:/bin"}, stdout=subprocess.PIPE,
                                 stderr=subprocess.DEVNULL, text=True, check=True)
            if clean(run.stdout):
                break
        else:
            raise SystemExit(f"{name}: {TRIES} runs lost frames or ran slow (the computer is busy): "
                             "try again when it is quiet")
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", str(ppm), "-vf", f"scale={WIDTH}:-2:flags=lanczos",
                        str(out / (name + ".png"))], check=True)
