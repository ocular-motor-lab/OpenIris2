"""OpenIris 2 client: control the tracker and receive samples (spec 14.2).

Standard library only. Copy this file next to your experiment script.

    from openiris2 import OpenIris

    with OpenIris("127.0.0.1", 9010) as oi:
        oi.call("tracking.start")
        oi.call("recording.start", name="subject01")
        oi.event("stimulus on")
        with oi.samples() as stream:          # UDP, one datagram per sample
            for s in stream.take(100):
                print(s["frame_number"], s["left_pupil_center_x"], s["left_eye_angles_h"])
        oi.call("recording.stop")
        oi.call("tracking.stop")

Commands are the same as in the user interface: oi.commands() lists them.

A sample is a dict keyed like the recording's samples file (frame_number, time, latency,
left_pupil_center_status, left_pupil_center_x, left_eye_angles_h…), None when not measured; `time`
is the sample's time in seconds from the first frame set (the mean of the cameras' own times). Streams carry the pupil's center and size, the eye's angles and the head's angles
unless you ask for other outputs by ID: oi.samples(outputs=["oi/pupil/*", "oi/glints"]).

Eye images, a few per second, each with the sample of the same frame (docs/remote.md):

    with oi.images(rate=5, eyes=["right"]) as stream:
        frame = stream.next()
        right = frame["right"]               # an EyeImage: pixels, and where they are on the camera
        print(right.x, right.y, right.width, right.height, right.at(frame.sample["right_pupil_center_x"],
                                                                     frame.sample["right_pupil_center_y"]))

and what a setting's preview draws on them (UI-SPEC 8.2), with matplotlib:

    previews = Previews(oi)
    ax.imshow(right.array(), cmap="gray", extent=right.extent())
    draw_preview(ax, right, previews.shape("pipeline.pupil.threshold", right, frame.sample))

Images come compressed with zstd when Python can read it (Python 3.14, or `pip install zstandard`),
uncompressed otherwise. show_preview.py shows them.

A calibration whose targets your program draws (PsychoPy, a game engine, anything with a screen): OpenIris 2 leads, your
program draws each target where it is told, and learns when the run ended (docs/remote.md):

    with oi.calibrate("oi.gaze.eye_model", "grid") as run:       # starts it; leaving the block early stops it
        while not run.ended:
            run.poll()                                           # takes what has come; never waits
            if run.target:                                       # draw this one until the next comes
                x, y = fick_to_screen(run.target.h, run.target.v, distance_mm)   # mm from the screen's center
                draw_dot(x, y)
    print(run.result["ok"], run.result["message"])

A recording folder's text files (samples, sidecar, events, frames, log) have one version number, in the
sidecar. read_sidecar(folder) reads the sidecar and checks it first, and refuses a recording of a newer
format than this file reads (docs/file-formats.md):

    sidecar = read_sidecar("P01_session_20261128-101500")
"""

import base64
import glob
import json
import math
import os
import socket
import struct
import sys
import threading
import time


def _zstd_decompressor():
    """A function that decompresses a zstd frame, or None if this Python can't."""
    try:
        from compression import zstd  # Python 3.14+
        return zstd.decompress
    except ImportError:
        pass
    try:
        import zstandard
        return zstandard.ZstdDecompressor().decompress
    except ImportError:
        return None


RECORDING_FORMAT = 1
"""The version of a recording folder's text files this client reads: `openiris2_recording` in the sidecar."""


class RecordingFormatError(Exception):
    """A recording this client does not read: it has no format version, or a newer one than RECORDING_FORMAT."""


def read_sidecar(folder):
    """The sidecar (`<name>_samples.json`) of a recording folder, as a dict, with its version checked first.

    Read the folder's other files only after this. A recording of a newer format than RECORDING_FORMAT, or
    one with no version, raises RecordingFormatError naming both numbers: use a newer openiris2.py. Inside
    one version a recording only grows (a new column, key or file), so read what you need by name."""
    found = sorted(glob.glob(os.path.join(os.fspath(folder), "*_samples.json")))
    if not found:
        raise FileNotFoundError(f"no OpenIris 2 recording in {folder}")
    path = found[0]
    with open(path, encoding="utf-8") as f:
        sidecar = json.load(f)
    reads = f"this client reads recording format version {RECORDING_FORMAT}"
    version = sidecar.get("openiris2_recording") if isinstance(sidecar, dict) else None
    if version is None:
        raise RecordingFormatError(
            f'{path}: no "openiris2_recording", the version of the recording format; {reads}. '
            "It was made before recordings had one (or is not an OpenIris 2 recording).")
    if not isinstance(version, int) or isinstance(version, bool) or version < 1:
        raise RecordingFormatError(f'{path}: "openiris2_recording" is {json.dumps(version)}, not a version number (a whole number from 1); {reads}.')
    if version > RECORDING_FORMAT:
        raise RecordingFormatError(f"{path}: this recording is format version {version}, newer than the version {RECORDING_FORMAT} this client reads. Use a newer openiris2.py.")
    return sidecar


class OpenIrisError(Exception):
    """A command was refused or failed. .code is the JSON-RPC error code."""

    def __init__(self, code, message):
        super().__init__(f"{message} (code {code})")
        self.code = code


class OpenIris:
    def __init__(self, host="127.0.0.1", port=9010, timeout=10.0):
        self._sock = socket.create_connection((host, port), timeout=timeout)
        self._sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self._host = host
        self._timeout = timeout
        self._buffer = bytearray()
        self._lock = threading.RLock()
        self._next_id = 1
        self._images = None  # the newest images notification not taken yet (older ones are dropped)
        self.notifications = []  # events and samples received while waiting for replies

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def close(self):
        try:
            self._sock.close()
        except OSError:
            pass

    def _read(self, deadline):
        """The next message from OpenIris. TimeoutError at `deadline` (time.monotonic())."""
        while True:
            end = self._buffer.find(b"\n")
            if end >= 0:
                line = bytes(self._buffer[:end])
                del self._buffer[:end + 1]
                return json.loads(line)
            left = deadline - time.monotonic()
            # At the deadline, what the system already holds is still taken (a timeout of 0 polls); never waited for.
            self._sock.settimeout(left if left > 0 else 0.0)
            try:
                chunk = self._sock.recv(1 << 18)
            except (socket.timeout, BlockingIOError):
                raise TimeoutError("nothing from OpenIris in time") from None
            if not chunk:
                raise ConnectionError("OpenIris closed the connection")
            self._buffer += chunk

    def _keep(self, message):
        """A notification that arrived while waiting for something else."""
        if message.get("method") == "images":
            self._images = message["params"]  # only the newest is worth keeping
        else:
            self.notifications.append(message)

    def call(self, method, **params):
        """Runs a command and returns its result. Raises OpenIrisError if refused."""
        with self._lock:
            request_id = self._next_id
            self._next_id += 1
            message = {"jsonrpc": "2.0", "id": request_id, "method": method, "params": params}
            self._sock.sendall((json.dumps(message) + "\n").encode())
            deadline = time.monotonic() + self._timeout
            while True:
                reply = self._read(deadline)
                if reply.get("id") == request_id and "method" not in reply:
                    if "error" in reply:
                        raise OpenIrisError(reply["error"]["code"], reply["error"]["message"])
                    return reply.get("result")
                self._keep(reply)

    def event(self, message):
        """Adds an event to the recording, stamped with the current frame number."""
        return self.call("event.add", message=message, source="client")

    def status(self):
        return self.call("status")

    def commands(self):
        return self.call("remote.commands")

    def samples(self, port=0, host=None, outputs=None):
        """Starts a UDP sample stream to this computer and returns it (use with `with`).

        outputs: the output IDs to send ("oi/eye/angles", "oi/pupil/*"); None: the default set."""
        return SampleStream(self, port, host, outputs)

    def images(self, rate=5.0, eyes=("left", "right"), step=1, outputs=None):
        """Starts sending eye images on this connection and returns the stream (use with `with`).

        rate: images per second (at most 15). eyes: which. step: every step-th pixel (2 sends a
        quarter of the pixels). outputs: the output IDs of the sample that comes with each image
        (None: the default set, which has the pupil's center for the previews)."""
        return ImageStream(self, rate, eyes, step, outputs)

    def next_event(self, timeout=0.0, source=None):
        """The next event the engine sent (an `event` notification's params: `source`, `message`, `time`, `data`…), of the
        `source` given when there is one (the others wait for their own call), or None when none comes within `timeout` s (0:
        only what has come). Needs remote.subscribe with events=True."""
        with self._lock:
            deadline = time.monotonic() + timeout
            while True:
                for i, message in enumerate(self.notifications):
                    if message.get("method") == "event" and source in (None, message["params"].get("source")):
                        del self.notifications[i]
                        return message["params"]
                try:
                    self._keep(self._read(deadline))
                except TimeoutError:
                    return None

    def calibrate(self, component, procedure, **options):
        """Starts a calibration whose targets your program shows, and returns its CalibrationRun (use with `with`).

        OpenIris 2 leads: your program draws each target where the run says and learns when it ended. `options` are
        calibration.start's (`window`…)."""
        return CalibrationRun(self, component, procedure, **options)

    def next_images(self, timeout=5.0):
        """The newest images notification (an Images), waiting up to `timeout` s for one."""
        with self._lock:
            deadline = time.monotonic() + timeout
            while self._images is None:
                self._keep(self._read(deadline))
            params, self._images = self._images, None
        return Images(params)


def fick_to_screen(h, v, distance):
    """Where a target at Fick angles (h right, v up, degrees) is drawn on a flat screen square to straight ahead at `distance`:
    where the line of sight from the point between the eyes meets it, x right and y up from the screen's center, in the unit
    of `distance` (mm: `rig.screen.distance`). x = d tan h, y = d tan v / cos h: a target toward a corner sits a little higher or
    lower than one straight above or below (5.7 mm at (15, 15) and 600 mm). Raises ValueError for a target behind the subject."""
    h, v = math.radians(h), math.radians(v)
    forward = math.cos(v) * math.cos(h)
    if not forward > 1e-9 or not distance > 0:
        raise ValueError(f"a target at ({math.degrees(h):g}, {math.degrees(v):g}) degrees is not in front of the subject")
    return distance * math.cos(v) * math.sin(h) / forward, distance * math.sin(v) / forward


class Target:
    """A calibration target as the run shows it now. `index` counts from 0 and `count` is how many the run shows (the center
    comes again last, and with `calibration.target_eyes` monocular each place twice); `h` and `v`: the Fick angles of the line of
    sight to it from the point between the eyes, degrees (h right, v up; `fick_to_screen` makes them mm on a flat screen);
    `seen_by`: "both", "left" or "right", the eye(s) that see it (draw it for those only; the other is still measured);
    `time`: when the engine showed it, in its set time (`status`: the clock)."""

    def __init__(self, data, time):
        self.index = data["target"]
        self.count = data["targets"]
        self.h, self.v = data["at"]
        self.seen_by = data["seen_by"]
        self.time = time

    def __repr__(self):
        return f"Target({self.index + 1} of {self.count}: {self.h:g}, {self.v:g} deg, {self.seen_by})"


class CalibrationRun:
    """A calibration whose targets this program shows (OpenIris.calibrate). Call `poll()` as often as your display loop
    runs: it takes what the engine has sent, never waits (`poll(timeout)` does), and sets

    - `target`: the Target to draw now, until the next comes (None before the first),
    - `ended`: whether the run is over, and `result` then: {"ended": "done", "failed", "stopped" or "disconnected", "ok",
      "message", "component", "procedure", "models"}.

    `stop()` ends it without fitting. Leaving a `with` block before it ended stops it, and so does closing the connection:
    the run is over then and the models stay as they were."""

    def __init__(self, client, component, procedure, **options):
        self._client = client
        self.target = None
        self.ended = False
        self.result = None
        client.call("remote.subscribe", events=True)  # before it starts: the first target may come before the reply
        client.call("calibration.start", component=component, procedure=procedure, shown_by="program", **options)

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        if not self.ended:
            self.stop()

    def poll(self, timeout=0.0):
        """Takes the run's events that have come, waiting up to `timeout` s for the first when none has. Returns the newest
        Target that came, or None."""
        newest = None
        while not self.ended:
            event = self._client.next_event(timeout, "calibration")
            if event is None:
                break
            timeout = 0.0  # after the first: only what is there
            data = event.get("data")
            if not isinstance(data, dict):
                continue
            if data.get("event") == "target":
                self.target = newest = Target(data, event["time"])
            elif data.get("event") == "end":
                self.ended = True
                self.result = data
        return newest

    def stop(self):
        """Ends the run without fitting, and waits for the end event."""
        self._client.call("calibration.stop")
        deadline = time.monotonic() + 5.0
        while not self.ended and time.monotonic() < deadline:
            self.poll(0.1)


class SampleStream:
    """Samples pushed over UDP, one datagram per sample, straight from the tracker's live path."""

    def __init__(self, client, port=0, host=None, outputs=None):
        self._client = client
        self._sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self._sock.bind(("0.0.0.0" if host else "127.0.0.1", port))
        self.port = self._sock.getsockname()[1]
        local = host or "127.0.0.1"
        params = {"host": local, "port": self.port}
        if outputs is not None:
            params["outputs"] = list(outputs)
        client.call("remote.udp", **params)

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def close(self):
        try:
            self._client.call("remote.udp", enabled=False)
        except (OSError, OpenIrisError):
            pass
        self._sock.close()

    def latest(self, timeout=1.0):
        """The newest sample: drains what's queued and returns the last one (for gaze-contingent use)."""
        self._sock.settimeout(timeout)
        data, _ = self._sock.recvfrom(65536)
        self._sock.setblocking(False)
        try:
            while True:
                data, _ = self._sock.recvfrom(65536)
        except BlockingIOError:
            pass
        return json.loads(data)

    def take(self, n, timeout=1.0):
        """The next n samples, in order."""
        self._sock.settimeout(timeout)
        for _ in range(n):
            data, _ = self._sock.recvfrom(65536)
            yield json.loads(data)


class ImageStream:
    """Eye images on the JSON-RPC connection, a few per second (remote.subscribe "images")."""

    def __init__(self, client, rate=5.0, eyes=("left", "right"), step=1, outputs=None):
        self._client = client
        self.format = "delta-zstd" if _zstd_decompressor() else "raw"
        params = {"images": {"rate": rate, "eyes": list(eyes), "step": step, "format": self.format}}
        if outputs is not None:
            params["outputs"] = list(outputs)
        self.options = client.call("remote.subscribe", **params)["images"]

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def close(self):
        try:
            self._client.call("remote.subscribe", images=False)
        except (OSError, OpenIrisError):
            pass
        self._client._images = None

    def next(self, timeout=5.0):
        """The newest images (an Images): one frame's eyes, with its sample."""
        return self._client.next_images(timeout)

    def take(self, n, timeout=5.0):
        """The next n."""
        for _ in range(n):
            yield self.next(timeout)


def _undo_deltas(data, columns):
    """Rows of differences from the pixel on the left (mod 256) back to pixels."""
    try:
        import numpy
    except ImportError:
        import itertools
        out = bytearray()
        for start in range(0, len(data), columns):
            out += bytes(itertools.accumulate(data[start:start + columns], lambda a, b: (a + b) & 255))
        return bytes(out)
    rows = numpy.frombuffer(data, dtype=numpy.uint8).reshape(-1, columns)
    return numpy.cumsum(rows, axis=1, dtype=numpy.uint8).tobytes()


class Images:
    """One frame's eye images: images["right"] is an EyeImage; .sample is the sample of that frame
    (a dict like the samples file's rows), so what it measured lines up with the pixels."""

    def __init__(self, params):
        self.frame_number = params["frame_number"]
        self.sample = params.get("sample") or {}
        self.eyes = {e["eye"]: EyeImage(e) for e in params["eyes"]}

    def __getitem__(self, eye):
        return self.eyes[eye]

    def __contains__(self, eye):
        return eye in self.eyes


class EyeImage:
    """An eye's image: 8-bit gray, `columns` × `rows`, row by row in `pixels` (bytes).

    It is the region (x, y, width, height) of camera `camera`'s image, in camera pixels, the same
    coordinates as the samples' (pupil centers…): pixel (i, j) is camera pixel (x + i·step,
    y + j·step), and a coordinate names a pixel's center. A resampled view (a webcam's eye, which
    follows the head) gives its four corners in camera pixels; the image is their bounding box."""

    def __init__(self, params):
        self.eye = params["eye"]
        self.camera = params["camera"]
        self.frame_number = params["frame_number"]
        self.hw_timestamp = params.get("hw_timestamp")
        self.x, self.y = params["x"], params["y"]
        self.width, self.height = params["width"], params["height"]
        self.step = params["step"]
        self.columns, self.rows = params["columns"], params["rows"]
        self.resampled = params["resampled"]
        corners = params.get("corners")
        self.corners = [(corners[2 * k], corners[2 * k + 1]) for k in range(4)] if corners else None
        data = base64.b64decode(params["data"])
        if params["format"] == "delta-zstd":
            decompress = _zstd_decompressor()
            if decompress is None:
                raise RuntimeError("these images are compressed with zstd: use Python 3.14 or pip install zstandard")
            data = _undo_deltas(decompress(data), self.columns)
        if len(data) != self.columns * self.rows:
            raise ValueError(f"{self.eye} image: {len(data)} bytes for {self.columns} × {self.rows} pixels")
        self.pixels = data

    def to_image(self, x, y):
        """Camera coordinates to this image's (column, row), fractional."""
        return (x - self.x) / self.step, (y - self.y) / self.step

    def at(self, x, y):
        """The gray level at camera coordinates (x, y), or None outside the image."""
        i, j = (round(v) for v in self.to_image(x, y))
        if 0 <= i < self.columns and 0 <= j < self.rows:
            return self.pixels[j * self.columns + i]
        return None

    def array(self):
        """The pixels as a numpy array (rows × columns, uint8)."""
        import numpy
        return numpy.frombuffer(self.pixels, dtype=numpy.uint8).reshape(self.rows, self.columns)

    def extent(self):
        """For matplotlib's imshow(extent=…): the image placed in camera coordinates, so samples
        and previews are drawn with their own numbers."""
        return (self.x - 0.5, self.x - 0.5 + self.columns * self.step,
                self.y - 0.5 + self.rows * self.step, self.y - 0.5)

    def center(self):
        """The middle of the image, in camera coordinates."""
        return self.x + self.width / 2 - 0.5, self.y + self.height / 2 - 0.5


def point_of(sample, output, eye):
    """A point output's position in a sample, by ID ("oi/pupil/center"): (x, y), or None when the
    sample doesn't have it or it wasn't measured. Its columns are named like the samples file's
    (right_pupil_center_x; an ellipse's center: right_iris_ellipse_center_x)."""
    parts = output.split("/")
    if parts and parts[0] == "oi":
        parts = parts[1:]
    for base in ("_".join([eye] + parts), "_".join(parts)):
        status = sample.get(base + "_status")
        if status is not None and status != "good":
            return None
        for x, y in ((base + "_x", base + "_y"), (base + "_center_x", base + "_center_y")):
            if sample.get(x) is not None and sample.get(y) is not None:
                return sample[x], sample[y]
    return None


class Previews:
    """What the interface draws on an eye's image while a setting changes (UI-SPEC 8.2), as the
    settings declare it (components.describe), with the values they have now (settings.get).

        previews = Previews(oi)
        shape = previews.shape("pipeline.pupil.threshold", image, sample)
        draw_preview(ax, image, shape)

    The rules are the app's: a value with no setting is the setting itself; a per-eye setting is
    read for the image's eye; a range's end that is the setting itself is drawn bold; circles are
    centered on the point output the preview names (the pupil), else on the image's center."""

    def __init__(self, client):
        self._client = client
        self.settings = {}  # path → the setting as components.describe gives it
        for component in client.call("components.describe")["components"]:
            for setting in component.get("settings", []):
                self.settings.setdefault(setting["path"], setting)

    def paths(self):
        """The settings that have a preview."""
        return [p for p, s in self.settings.items() if s.get("preview")]

    def preview(self, path):
        """A setting's preview as declared: {"tint": "below"}, {"circle": …}, {"range": …}; None if
        it has none. `path` may end in .left or .right."""
        setting = self.settings.get(self._base(path))
        return setting.get("preview") if setting else None

    def _base(self, path):
        for suffix in (".left", ".right"):
            if path.endswith(suffix) and path[: -len(suffix)] in self.settings:
                return path[: -len(suffix)]
        return path

    def value(self, path, eye):
        """A setting's value now, for an eye if the setting is per eye."""
        setting = self.settings.get(path)
        if setting is not None:
            return self._client.call("settings.get", path=path + "." + eye if setting.get("per_eye") else path)
        try:  # not in the catalog: per eye if it can be
            return self._client.call("settings.get", path=path + "." + eye)
        except OpenIrisError:
            return self._client.call("settings.get", path=path)

    def mm_per_px(self, image):
        """How many millimeters a pixel of `image` is at the eye, as the rig says (what the interface draws a size in mm by): the
        distance from the camera to where the rig expects the eye's pupil, over the lens's focal length in pixels. The engine's own
        scale is the globe's, which follows the head and the calibration: this is the rig's, as the interface's previews use."""
        def rig(name):
            return float(self._client.call("settings.get", path=f"rig.camera{image.camera}.{name}"))
        side = -31.5 if image.eye == "left" else 31.5  # a typical head's eyes, 63 mm apart, the left one to -y
        reach = math.sqrt((rig("x") - 10.4) ** 2 + (rig("y") - side) ** 2 + rig("z") ** 2)  # the pupil 10.4 mm in front of the eye's center
        return reach / rig("focal_px")

    def shape(self, path, image, sample=None):
        """What `path`'s preview draws on `image` (an EyeImage), with numbers, for draw_preview:
        {"tint": "below" | "above" | "band", "level", "width", "blur", "color"} or
        {"circles": [(radius, bold), …], "center": (x, y), "color"}; None without a preview.
        `sample`: the sample of the image's frame, for the center (Images.sample)."""
        base = self._base(path)
        preview = self.preview(base)
        if not preview:
            return None
        eye = image.eye

        def value(setting):
            return float(self.value(setting or base, eye))

        color = preview.get("color", "#34D3EBFF")
        if "tint" in preview:
            band = preview["tint"] == "band"
            return {"tint": preview["tint"], "level": value(preview.get("level")),
                    "width": value(preview.get("width")) if band else 0.0,
                    "blur": value(preview["blur"]) if preview.get("blur") else 0.0, "color": color}
        ends = [preview["circle"]] if "circle" in preview else [preview["range"]["min"], preview["range"]["max"]]
        # A size in mm at the eye (the setting's units) is drawn in pixels at the rig's scale; the ends of a range share the unit.
        scale = self.mm_per_px(image) if (self.settings.get(base) or {}).get("units") == "mm" else 1.0
        circles = []
        for end in ends:
            v = value(end.get("setting"))
            size = end.get("size", "radius")
            radius = math.sqrt(v / math.pi) if size == "area" else v / 2 if size == "diameter" else v
            circles.append((radius / scale, "setting" not in end or "circle" in preview))
        center = point_of(sample or {}, preview["center"], eye) if preview.get("center") else None
        return {"circles": circles, "center": center or image.center(), "color": color}


def smoothed(gray, radius):
    """`gray` smoothed as the steps smooth it before a threshold: a binomial kernel of `radius`
    (2 radius + 1 taps, about a Gaussian of σ = √(radius / 2)), its edge repeated beyond it."""
    import numpy
    radius = max(0, min(int(radius), 10))
    if radius == 0:
        return gray
    kernel = numpy.array([math.comb(2 * radius, i) for i in range(2 * radius + 1)], float) / 4.0 ** radius
    for axis in (0, 1):
        pad = [(0, 0), (0, 0)]
        pad[axis] = (radius, radius)
        padded = numpy.pad(gray, pad, mode="edge")
        n = gray.shape[axis]
        gray = sum(k * numpy.take(padded, range(i, i + n), axis=axis) for i, k in enumerate(kernel))
    return gray


def draw_preview(ax, image, shape):
    """Draws a preview's shape (Previews.shape) on matplotlib axes that show `image` with
    imshow(…, extent=image.extent()): camera coordinates."""
    if not shape:
        return
    import matplotlib.colors
    import matplotlib.patches
    rgba = matplotlib.colors.to_rgba(shape["color"])
    if "tint" in shape:
        import numpy
        gray = smoothed(image.array().astype(float), int(shape.get("blur", 0)))
        if shape["tint"] == "below":
            on = gray < shape["level"]
        elif shape["tint"] == "above":
            on = gray >= shape["level"]
        else:
            on = abs(gray - shape["level"]) <= shape["width"]
        overlay = numpy.zeros((image.rows, image.columns, 4))
        overlay[on] = rgba
        ax.imshow(overlay, extent=image.extent(), interpolation="nearest")
        return
    for radius, bold in shape["circles"]:
        if radius <= 0:
            continue
        # As the app: a circle 2 px; a range's end in use bold, the other faint.
        color = rgba if bold else (*rgba[:3], rgba[3] * 110 / 255)
        width = 2.0 if len(shape["circles"]) == 1 else 2.5 if bold else 1.2
        ax.add_patch(matplotlib.patches.Circle(shape["center"], radius, fill=False, edgecolor=color, linewidth=width))


class SharedMemorySamples:
    """Samples from shared memory: for stimulus programs on the same computer as OpenIris 2.

    Microseconds from the tracker's live thread to you, without the network. The tracker writes
    each sample into a ring buffer; latest() returns the newest one, as a dict keyed like the
    samples file's columns (version 2 of the channel, see openiris/shm.hpp):

        with SharedMemorySamples() as shm:
            s = shm.latest()
            print(s["frame_number"], s["left_pupil_center_x"], s["left_pupil_center_status"])

    Statuses come back as names ("good", "no_pupil", "not_tracked"…); values not measured as None.
    """

    _HEADER = struct.Struct("<8sIIIIQQdQQ")  # 64 bytes, see openiris/shm.hpp
    _NAME_SIZE = 64
    _STATUS = {0: "not_measured", 1: "good", 2: "no_pupil", 3: "blink", 4: "out_of_roi", 5: "failed",
               6: "no_face", 7: "cut_short", 100: "not_tracked"}

    def __init__(self, name="openiris2_samples"):
        from multiprocessing import shared_memory
        try:
            self._shm = shared_memory.SharedMemory(name=name, track=False)  # Python 3.13+
        except TypeError:
            self._shm = shared_memory.SharedMemory(name=name)
            # Older Pythons would delete the tracker's shared memory when this process exits.
            try:
                from multiprocessing import resource_tracker
                resource_tracker.unregister(self._shm._name, "shared_memory")
            except Exception:
                pass
        magic, version, _, capacity, max_fields, _, _, self.clock_origin, _, _ = self._HEADER.unpack_from(self._shm.buf, 0)
        if magic != b"OISHM002" or version != 2:
            raise RuntimeError(f"{name} isn't an OpenIris 2 sample channel (version 2)")
        self.capacity = capacity
        self._max_fields = max_fields
        self._records = 64 + max_fields * self._NAME_SIZE
        self._generation = None
        self.fields = []

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def close(self):
        self._shm.close()

    def count(self):
        return struct.unpack_from("<Q", self._shm.buf, 24)[0]  # write_count, see ShmHeader

    def _header(self):
        """(field_count, generation, generation_start)"""
        n = struct.unpack_from("<I", self._shm.buf, 12)[0]
        g, start = struct.unpack_from("<QQ", self._shm.buf, 48)
        return min(n, self._max_fields), g, start

    def _read_fields(self):
        for _ in range(1000):
            n, g, _ = self._header()
            if g & 1:
                continue
            names = []
            for f in range(n):
                raw = bytes(self._shm.buf[64 + f * self._NAME_SIZE: 64 + (f + 1) * self._NAME_SIZE])
                names.append(raw.split(b"\0", 1)[0].decode())
            if self._header()[1] == g:
                self.fields, self._generation = names, g
                return
        raise RuntimeError("the shared memory's fields keep changing")

    def get(self, i):
        """Record i (counting from the first ever written), or None if overwritten, not yet written,
        or written with other fields than now."""
        for _ in range(8):
            n, g, start = self._header()
            if g & 1:
                continue
            if g != self._generation:
                self._read_fields()
                continue
            before = self.count()
            if i >= before or before - i >= self.capacity or i < start:
                return None
            at = self._records + (i % self.capacity) * self._max_fields * 8
            values = struct.unpack_from(f"<{n}d", self._shm.buf, at)
            if self.count() - i < self.capacity and self._header()[1] == g:
                return self._decode(values)
        return None

    def latest(self, timeout=1.0):
        """The newest sample. Waits up to timeout for the first one."""
        end = time.monotonic() + timeout
        while True:
            n = self.count()
            if n > 0:
                s = self.get(n - 1)
                if s is not None:
                    return s
            if time.monotonic() > end:
                raise TimeoutError("no samples in shared memory")
            time.sleep(0.0002)

    def _decode(self, values):
        out = {}
        for name, v in zip(self.fields, values):
            if math.isnan(v):
                out[name] = None
            elif name.endswith("_status"):
                out[name] = self._STATUS.get(int(v), "failed")
            elif name == "frame_number" or name.endswith("_count"):
                out[name] = int(v)
            else:
                out[name] = v
        return out
