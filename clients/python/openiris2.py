"""OpenIris 2 client: control the tracker and receive samples (spec 14.2).

Standard library only. Copy this file next to your experiment script.

    from openiris2 import OpenIris

    with OpenIris("127.0.0.1", 9010) as oi:
        oi.call("tracking.start")
        oi.call("recording.start", name="subject01")
        oi.event("stimulus on")
        with oi.samples() as stream:          # UDP, one datagram per sample
            for s in stream.take(100):
                print(s["frame_number"], s["left_pupil_center_x"], s["left_gaze_angles_h"])
        oi.call("recording.stop")
        oi.call("tracking.stop")

Commands are the same as in the user interface: oi.commands() lists them.

A sample is a dict keyed like the recording's samples file (frame_number, hw_timestamp,
host_time, left_pupil_center_status, left_pupil_center_x, left_gaze_angles_h…), None when not
measured. Streams carry the pupil's center and size, the gaze angles and the head's orientation
unless you ask for other outputs by ID: oi.samples(outputs=["oi/pupil/*", "oi/glints/points"]).
"""

import json
import math
import socket
import struct
import sys
import threading
import time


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
        self._file = self._sock.makefile("rb")
        self._lock = threading.Lock()
        self._next_id = 1
        self.notifications = []  # events and samples received while waiting for replies

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def close(self):
        try:
            self._file.close()
            self._sock.close()
        except OSError:
            pass

    def call(self, method, **params):
        """Runs a command and returns its result. Raises OpenIrisError if refused."""
        with self._lock:
            request_id = self._next_id
            self._next_id += 1
            message = {"jsonrpc": "2.0", "id": request_id, "method": method, "params": params}
            self._sock.sendall((json.dumps(message) + "\n").encode())
            while True:
                line = self._file.readline()
                if not line:
                    raise ConnectionError("OpenIris closed the connection")
                reply = json.loads(line)
                if reply.get("id") == request_id:
                    if "error" in reply:
                        raise OpenIrisError(reply["error"]["code"], reply["error"]["message"])
                    return reply.get("result")
                self.notifications.append(reply)

    def event(self, message):
        """Adds an event to the recording, stamped with the current frame number."""
        return self.call("event.add", message=message, source="client")

    def status(self):
        return self.call("status")

    def commands(self):
        return self.call("remote.commands")

    def samples(self, port=0, host=None, outputs=None):
        """Starts a UDP sample stream to this computer and returns it (use with `with`).

        outputs: the output IDs to send ("oi/gaze/angles", "oi/pupil/*"); None: the default set."""
        return SampleStream(self, port, host, outputs)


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


class SharedMemorySamples:
    """Samples from shared memory: for stimulus programs on the same computer as OpenIris 2.

    Microseconds from the tracker's live thread to you, without the network. The tracker writes
    each sample into a ring buffer; latest() returns the newest one, as a dict keyed like the
    samples file's columns (version 2 of the channel, see openiris/shm.hpp):

        with SharedMemorySamples() as shm:
            s = shm.latest()
            print(s["frame_number"], s["left_pupil_center_x"], s["left_pupil_center_status"])

    Statuses come back as names ("good", "held", "not_tracked"…); values not measured as None.
    """

    _HEADER = struct.Struct("<8sIIIIQQdQQ")  # 64 bytes, see openiris/shm.hpp
    _NAME_SIZE = 64
    _STATUS = {0: "not_measured", 1: "good", 2: "no_pupil", 3: "blink", 4: "out_of_roi", 5: "skipped",
               6: "failed", 7: "no_face", 100: "held", 101: "not_tracked"}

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
            elif name in ("frame_number", "source_position", "settings_version") or name.endswith("_count"):
                out[name] = int(v)
            else:
                out[name] = v
        return out
