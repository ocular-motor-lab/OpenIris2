"""OpenIris 2 client: control the tracker and receive samples (spec 14.2).

Standard library only. Copy this file next to your experiment script.

    from openiris2 import OpenIris

    with OpenIris("127.0.0.1", 9010) as oi:
        oi.call("tracking.start")
        oi.call("recording.start", name="subject01")
        oi.event("stimulus on")
        with oi.samples() as stream:          # UDP, one datagram per sample
            for s in stream.take(100):
                print(s["frame"], s["left"]["x"], s["left"]["y"])
        oi.call("recording.stop")
        oi.call("tracking.stop")

Commands are the same as in the user interface: oi.commands() lists them.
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

    def samples(self, port=0, host=None):
        """Starts a UDP sample stream to this computer and returns it (use with `with`)."""
        return SampleStream(self, port, host)


class SampleStream:
    """Samples pushed over UDP, one datagram per sample, straight from the tracker's live path."""

    def __init__(self, client, port=0, host=None):
        self._client = client
        self._sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self._sock.bind(("0.0.0.0" if host else "127.0.0.1", port))
        self.port = self._sock.getsockname()[1]
        local = host or "127.0.0.1"
        client.call("remote.udp", host=local, port=self.port)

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
    each sample into a ring buffer; latest() returns the newest one.

        with SharedMemorySamples() as shm:
            s = shm.latest()
            print(s["frame"], s["left"]["x"])
    """

    _HEADER = struct.Struct("<8sIIIIQQd16x")            # 64 bytes, see openiris/shm.hpp
    _RECORD = struct.Struct("<QqdddBBxxffffBBxxffff")   # 80 bytes
    _STATUS = ["not_measured", "good", "no_pupil", "blink", "out_of_roi", "skipped", "failed"]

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
        magic, version, record_size, capacity, _, _, _, self.clock_origin = self._HEADER.unpack_from(self._shm.buf, 0)
        if magic != b"OISHM001" or record_size != self._RECORD.size:
            raise RuntimeError(f"{name} isn't an OpenIris 2 sample channel")
        self.capacity = capacity

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def close(self):
        self._shm.close()

    def count(self):
        return struct.unpack_from("<Q", self._shm.buf, 24)[0]  # write_count, see ShmHeader

    def get(self, i):
        """Record i (counting from the first ever written), or None if overwritten or not yet written."""
        for _ in range(8):
            before = self.count()
            if i >= before or before - i >= self.capacity:
                return None
            raw = bytes(self._shm.buf[64 + (i % self.capacity) * 80: 64 + (i % self.capacity + 1) * 80])
            if self.count() - i < self.capacity:
                return self._decode(raw)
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

    def _decode(self, raw):
        v = self._RECORD.unpack(raw)
        def eye(o):
            tracked, status, x, y, d, q = v[o], v[o + 1], v[o + 2], v[o + 3], v[o + 4], v[o + 5]
            if not tracked:
                return None
            nan_none = lambda f: None if math.isnan(f) else f
            return {"status": self._STATUS[status] if status < len(self._STATUS) else "failed",
                    "x": nan_none(x), "y": nan_none(y), "d": nan_none(d), "q": nan_none(q)}
        return {"frame": v[0], "pos": v[1], "t": v[2], "host_t": v[3], "latency_ms": v[4] * 1000.0,
                "left": eye(5), "right": eye(11)}
