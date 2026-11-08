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
import socket
import threading
import queue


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
