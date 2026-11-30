# makes: eye-tracking.gif
# depends: clients/python/openiris2.py, src/core/sources
"""The tracker at work: both synthetic eyes as the engine sees them, with what it measured drawn on them.

Recipe (docs/manual/README.md, Media): `python3 scripts/manual.py media eye-tracking` starts an engine and
runs this with its port and the file to write. Only what a script can do: the Python client asks for the
eye images and, with each, the sample of that frame; the pupil's center and area come from the
sample, drawn here. Needs Pillow. Synthetic eyes, so no one's face is in it.
"""
import math
import sys
import time

from PIL import Image, ImageDraw

sys.path.insert(0, __file__.rsplit("/docs/", 1)[0] + "/clients/python")
from openiris2 import OpenIris  # noqa: E402

port, out = int(sys.argv[1]), sys.argv[2]
SECONDS, RATE = 4, 10          # a few seconds, ten pictures a second: small, and enough to see a pupil move
TEAL = (76, 201, 176)

with OpenIris("127.0.0.1", port) as oi:
    oi.call("settings.set", path="source.cameras.synthetic.frame_rate", value=200)
    oi.call("settings.set", path="source.cameras.synthetic.noise", value=0)   # sensor noise would cost a GIF 3 MB
    oi.call("tracking.start")
    time.sleep(1)
    pictures = []
    with oi.images(rate=RATE, eyes=["left", "right"]) as stream:
        for _ in range(SECONDS * RATE):
            frame = stream.next(timeout=5)
            sample = frame.sample
            sides = []
            for eye in ("left", "right"):
                image = frame[eye]
                eye_picture = Image.frombytes("L", (image.columns, image.rows), bytes(image.pixels)).convert("RGB")
                draw = ImageDraw.Draw(eye_picture)
                x, y = sample[f"{eye}_pupil_center_x"], sample[f"{eye}_pupil_center_y"]
                if sample[f"{eye}_pupil_center_status"] == "good" and x is not None:
                    x, y = x - image.x, y - image.y             # the image is a region of the sensor
                    r = math.sqrt(sample[f"{eye}_pupil_size_area"] / math.pi)   # the radius of a circle of the pupil's area
                    draw.ellipse((x - r, y - r, x + r, y + r), outline=TEAL, width=2)
                    draw.line((x - 6, y, x + 6, y), fill=TEAL, width=2)
                    draw.line((x, y - 6, x, y + 6), fill=TEAL, width=2)
                draw.text((8, 6), f"{eye} eye: {sample[f'{eye}_pupil_center_status']}", fill=TEAL)
                sides.append(eye_picture)
            sheet = Image.new("RGB", (sides[0].width * 2, sides[0].height))
            sheet.paste(sides[0], (0, 0))
            sheet.paste(sides[1], (sides[0].width, 0))
            pictures.append(sheet)
    oi.call("tracking.stop")

palette = [p.convert("P", palette=Image.ADAPTIVE, colors=48) for p in pictures]
palette[0].save(out, save_all=True, append_images=palette[1:], duration=1000 // RATE, loop=0, optimize=True)
