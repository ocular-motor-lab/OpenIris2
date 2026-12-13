# makes: app-monitor.mp4
# runs: app
# depends: src/app, src/core/profiles/torsion_video.json, src/core/stages, sample-videos
# people: the demo video, a person's eyes (sample-videos, CC BY 4.0, D554); shown on the home page at the PI's request, 2026-11-30
"""The app at work: its Monitor on the demo video, with the eyelids and the iris pattern drawn on each eye and the
horizontal, vertical and torsion traces, over a stretch of the video where the head rolls (the torsion oscillates
like a sine wave) and the eyes make saccades.

Recipe (docs/manual/README.md, Media): `python3 scripts/manual.py media app-monitor` runs this with the app's
program and the file to write. It starts the app on the "Torsion video" profile (`--smoke`, `--view 2`), which
saves a picture of its window twelve times a second (`--frames`), and ffmpeg makes the movie from them.
The app runs in a home folder of its own, so it reads nothing of the person's: no profile, no plugin switches.
Needs ffmpeg. The eyes are a real person's: the demo video, the same as the old OpenIris's.
"""
import json
import pathlib
import shutil
import subprocess
import sys
import tempfile

app, out = sys.argv[1], sys.argv[2]
START, SECONDS, RATE = 8.5, 6, 12  # the movie starts this many seconds after tracking did: the demo video, a loop of 40 s,
                                   # is then at about 8 s, where the head begins to roll (the traces show the five seconds before)
TRIES = 8                          # a run that lost frames or ran slow shows it in the status bar: it is made again
WIDTH = 1280                     # the window is drawn at twice that on a Retina screen; a movie this wide stays small

if not shutil.which("ffmpeg"):
    raise SystemExit("ffmpeg is needed to make the movie from the app's pictures")

def clean(status_text):
    """True when the app's final status (printed with --smoke) says no frame was lost and the 99.9th percentile of the
    latency stayed under 5 ms (the status bar's green and amber), so the picture shows no warning in red."""
    try:
        status = json.loads(status_text[status_text.index("{"):])
    except ValueError:
        return False
    lost = sum(v for v in status.get("frames_lost", {}).values() if isinstance(v, (int, float)))
    p999 = status.get("latency_ms", {}).get("p999")
    return lost == 0 and (p999 is None or p999 < 5.0)


with tempfile.TemporaryDirectory(prefix="oi-media-") as folder:
    home, frames = pathlib.Path(folder, "home"), pathlib.Path(folder, "frames")
    home.mkdir()
    for attempt in range(TRIES):
        shutil.rmtree(frames, ignore_errors=True)
        frames.mkdir()
        run = subprocess.run([app, "--smoke", str(START + SECONDS + 3), "--profile", "Torsion video", "--view", "2",
                              "--frames", str(frames), "--frame-rate", str(RATE), "--frames-from", str(START)],
                             env={"HOME": str(home), "PATH": "/usr/bin:/bin"}, stdout=subprocess.PIPE,
                             stderr=subprocess.DEVNULL, text=True, check=True)
        count = len(list(frames.glob("frame_*.ppm")))
        if clean(run.stdout) and count >= SECONDS * RATE * 0.9:
            break
    else:
        raise SystemExit(f"{TRIES} runs lost frames or ran slow (the computer is busy): try again when it is quiet")
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-framerate", str(RATE), "-i", str(frames / "frame_%05d.ppm"),
                    "-frames:v", str(SECONDS * RATE), "-vf", f"scale={WIDTH}:-2:flags=lanczos", "-c:v", "libx264",
                    "-preset", "slow", "-crf", "27", "-pix_fmt", "yuv420p", "-movflags", "+faststart", "-an", out], check=True)
