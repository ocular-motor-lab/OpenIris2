# makes: app-setup.png, app-rig.png, app-eye-model.png, app-pipeline.png, home-start.png, home-profiles.png, home-plugins.png
# runs: app
# depends: src/app, src/core/profiles/realistic_one_camera_per_eye.json, src/core/profiles/realistic_five_cameras.json
"""The app's screens when it is not tracking, one still each, for the home page and the guides, on rendered eyes (no
one's face is in them): the start screen, and the settings' views of the rig, the eye model and the data pipeline.
home-start.png, home-profiles.png and home-plugins.png are parts of the start screen, of the start screen with its list
of profiles open, and of the settings' Plugins view, for the home page's tiles.

Recipe (docs/manual/README.md, Media): `python3 scripts/manual.py media app-not-tracking` runs this with the app's
program and the media folder. Each still is a run of the app with the flags that open the screen (`--idle`,
`--profile-list`, `--settings`), which writes the last frame drawn (`--screenshot`); ffmpeg makes it a PNG 1280 pixels
wide. Nothing is tracked, so the machine being busy does not change them (app-screens.py, which shows the app
tracking, needs a quiet one). The three views of a profile are of the five-camera rig: the rig drawn with its
cameras on a bar, the pipeline with the 3D eye model. The app runs in a home folder of its own, so it reads nothing of
the person's: no profile, no plugin switches. Needs ffmpeg.

The settings' views are cut to the Settings window, and the three home-page pictures to parts of the window: crops
at fixed fractions of the app's window (the window is 1440 by 900 points; the Settings window, 1320 points wide,
starts 100 points from the left and 70 from the top and ends at 774 points high), so a change of the app's layout
shows up as a wrong crop.
"""
import pathlib
import shutil
import subprocess
import sys
import tempfile

app, out = sys.argv[1], pathlib.Path(sys.argv[2])
START = "Realistic synthetic eyes, one camera per eye"   # what the start screen has chosen
RIG = "Realistic synthetic eyes, five cameras"           # what the settings' views show
WIDTH = 1280  # the window is drawn at twice that on a Retina screen; this wide, a PNG stays a few hundred kB

# The Settings window as fractions of the app's window (left, top, width, height): x 88 to 1264 and y 61 to 752 of a
# window 1280 wide and 800 high.
SETTINGS = (88 / 1280, 61 / 800, 1176 / 1280, 691 / 800)

# The start screen's card, and its list of profiles (the same window, 1280 by 800), each 16 to 10.
START_CARD = (280 / 1280, 111 / 800, 720 / 1280, 450 / 800)
PROFILE_LIST = (270 / 1280, 280 / 800, 740 / 1280, 462 / 800)
PLUGIN_LIST = (100 / 1280, 195 / 800, 560 / 1280, 350 / 800)  # the Plugins view's list, from its first row

# name: (flags that open the screen, the profile, the part of the window to keep: None is all of it)
SCREENS = {
    "app-setup": (["--idle"], START, None),
    "home-start": (["--idle"], START, START_CARD),
    "home-profiles": (["--idle", "--profile-list"], START, PROFILE_LIST),
    "app-rig": (["--idle", "--settings", "6"], RIG, SETTINGS),
    "app-eye-model": (["--idle", "--settings", "7"], RIG, SETTINGS),
    "app-pipeline": (["--idle", "--settings", "2"], RIG, SETTINGS),
    "home-plugins": (["--idle", "--settings", "3"], RIG, PLUGIN_LIST),
}

if not shutil.which("ffmpeg"):
    raise SystemExit("ffmpeg is needed to make the pictures from the app's screenshots")

with tempfile.TemporaryDirectory(prefix="oi-media-") as folder:
    home = pathlib.Path(folder, "home")
    home.mkdir()
    for name, (flags, profile, part) in SCREENS.items():
        ppm = pathlib.Path(folder, name + ".ppm")
        subprocess.run([app, "--smoke", "4", "--profile", profile, *flags, "--screenshot", str(ppm)],
                       env={"HOME": str(home), "PATH": "/usr/bin:/bin"}, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL, check=True)
        crop = f"crop=iw*{part[2]:.6f}:ih*{part[3]:.6f}:iw*{part[0]:.6f}:ih*{part[1]:.6f}," if part else ""
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", str(ppm), "-vf", f"{crop}scale={WIDTH}:-2:flags=lanczos",
                        str(out / (name + ".png"))], check=True)
