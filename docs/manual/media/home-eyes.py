# makes: home-eyes.mp4
# runs: app
# depends: src/app, src/core/profiles/torsion_video.json, src/core/stages, sample-videos
# people: the demo video, a person's eyes (sample-videos, CC BY 4.0, D554); shown on the home page at the PI's request, 2026-11-30
"""The home page's movie: the two eyes side by side, with the eyelids, the iris pattern and the pupil the tracker drew
on each, over a stretch of the demo video where the head rolls (the iris turns about the line of sight, the torsion
oscillates like a sine wave) and the eyes make saccades. Nothing else: no window, no traces.

Recipe (docs/manual/README.md, Media): `python3 scripts/manual.py media home-eyes` runs this with the app's program
and the file to write. It starts the app on the "Torsion video" profile on its *Eyes* tab (`--smoke`, `--view 0`), which
saves a picture of its window fifteen times a second (`--frames`); ffmpeg cuts out the two eye pictures (a crop at
fixed fractions of the window: the app's layout puts them there, so a change of layout shows up as a wrong crop) and
makes the movie. The app runs in a home folder of its own, so it reads nothing of the person's: no profile, no plugin
switches. Needs ffmpeg. The eyes are a real person's: the demo video, the same as the old OpenIris's.
"""
import json
import pathlib
import shutil
import subprocess
import sys
import tempfile

app, out = sys.argv[1], sys.argv[2]
START, SECONDS, RATE = 8.5, 8, 15  # the movie starts this many seconds after tracking did: the demo video, a loop of 40 s,
                                   # is then at about 8 s, where the head begins to roll
TRIES = 8                          # a run that lost frames or ran slow is made again
WIDTH = 1080                       # of the movie: the two pictures are about that wide in a window drawn at 1280
# The two eye pictures as fractions of the window (left, top, width, height): x 96 to 1175 and y 123 to 460 of a
# window 1280 wide and 800 high.
CROP = (96 / 1280, 123 / 800, 1079 / 1280, 337 / 800)

if not shutil.which("ffmpeg"):
    raise SystemExit("ffmpeg is needed to make the movie from the app's pictures")


def clean(status_text):
    """True when the app's final status (printed with --smoke) says no frame was lost and the 99.9th percentile of the
    latency stayed under 5 ms: the movie is then as smooth as the program."""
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
        run = subprocess.run([app, "--smoke", str(START + SECONDS + 3), "--profile", "Torsion video", "--view", "0",
                              "--frames", str(frames), "--frame-rate", str(RATE), "--frames-from", str(START)],
                             env={"HOME": str(home), "PATH": "/usr/bin:/bin"}, stdout=subprocess.PIPE,
                             stderr=subprocess.DEVNULL, text=True, check=True)
        count = len(list(frames.glob("frame_*.ppm")))
        if clean(run.stdout) and count >= SECONDS * RATE * 0.9:
            break
    else:
        raise SystemExit(f"{TRIES} runs lost frames or ran slow (the computer is busy): try again when it is quiet")
    left, top, width, height = CROP
    crop = f"crop=iw*{width:.6f}:ih*{height:.6f}:iw*{left:.6f}:ih*{top:.6f}"
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-framerate", str(RATE), "-i", str(frames / "frame_%05d.ppm"),
                    "-frames:v", str(SECONDS * RATE), "-vf", f"{crop},scale={WIDTH}:-2:flags=lanczos", "-c:v", "libx264",
                    "-preset", "slow", "-crf", "26", "-pix_fmt", "yuv420p", "-movflags", "+faststart", "-an", out], check=True)
