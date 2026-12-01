#!/usr/bin/env python3
"""The live channels' fixtures: what a release's engine sent, kept as it was, and replayed against the build under test.

    python3 scripts/channel_fixtures.py make  --serve PATH --tag v0.2.0 --out tests/fixtures/channels/0.2
    python3 scripts/channel_fixtures.py check [--serve PATH] [--folder tests/fixtures/channels] [--full]

`make` runs the scripts' API against the engine of a release (a clean build of the tag) and writes, for each channel, what that
engine sent: the requests of the scripts' API with the *shape* of each reply (every field and its JSON type, no values, no times,
no folders, no names of the computer), the notifications, one UDP datagram, and the bytes of the shared-memory channel
(`openiris2_samples`, version 2). `check` replays them against `openiris2-serve` of the build under test, on an engine of its own
(its own home folder, ports and shared-memory name), and fails, naming the command and the field, when a stable reply lost a field or
changed a type. A reply may only grow (docs/interfaces.md, rule 1): a new field passes.

Replies and datagrams are compared like this: every key the release sent must still be there, with the same JSON type (number,
string, boolean, object, array; integers and floats are both numbers); a recorded null matches anything and a scalar that comes back
null still passes (not measured), but an object or an array must stay one; an array is compared by its first element; values, times,
folders and counts are never compared; the errors by their code. What a shape leaves out is `ONLY` and `DROP` below, each with
the reason: the ledger (docs/interfaces.md) says those fields are not promised.

`--full` runs the transcript that needs a calibration run (about 12 s); the default runs the others (about 5 s).

**A release's folder is never made again** (tests/fixtures/README.md): `make` refuses a folder that exists, and a build that breaks
what a release sent gets a new folder for the release that brings the break, next to the old one, which must still pass.
"""
import argparse
import ast
import datetime
import hashlib
import json
import math
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import manual  # noqa: E402  (the engine of a test's own: manual.Engine)

REPO = manual.ROOT
CLIENTS = REPO / "clients"
PROFILE = "Basic synthetic eyes, 1000 Hz"
SCRIPTS_API_NOTIFICATIONS = ("event", "sample", "settings", "status")  # docs/interfaces.md: the stable ones

# ---------------------------------------------------------------------------------------------
# What a shape leaves out
# ---------------------------------------------------------------------------------------------

# Only these fields of a reply count. `status` (also the `status` notification) is mostly engine statistics (the pool, the threads,
# the cameras' gaps…): remote.md names the state, the rates, the latency, the recording, the playback, the clients and the clock, and
# the PI decided (#138) that the rest stays free to change. `settings.describe`: docs/interfaces.md promises seven fields of a setting
# (tests/test_interfaces.cpp checks them) and says the rest of an entry and the reply's `version`, `schema` and `editing` may change.
ONLY = {
    "status": ["state", "recording", "recording_folder", "recording_started", "recorder", "latency_ms", "frameset_rate_hz",
               "live_rate_hz", "camera_rate_hz", "camera_arrival_rate_hz", "playback", "seekable", "paused", "position",
               "frame_count", "clients", "now"],
    "settings.describe": {"settings": ["path", "type", "units", "default", "live"]},
}
# These fields are left out: the ledger marks them changing. A calibration whose targets a program draws (`shown_by`, #4) and the
# grid repeated with the error estimate (`pass`, `passes`, `result.estimate`, #5) are new in 0.6; `changes` and `images` of
# `remote.subscribe` are the app-to-engine notifications.
# Fields that are there but whose type depends on what they describe, so only that they are there counts: the first setting's `default` is
# a number, another's a string.
UNTYPED = {"settings.describe": ["settings.default"]}
# Arrays whose elements are not promised, only that the field is an array: `calibration.load` answers with the entries of `models.list`
# (the app-to-engine protocol, changing): who fitted a model, when, its quality.
FREE = {"calibration.load": ["models"]}
CALIBRATION_CHANGING = ["shown_by", "pass", "passes", "result.estimate"]
DROP = {
    "calibration.status": CALIBRATION_CHANGING,
    "calibration.start": CALIBRATION_CHANGING,
    "calibration.stop": CALIBRATION_CHANGING,
    "remote.subscribe": ["changes", "images"],
}


def restrict(value, spec):
    """`value` with only the fields `spec` names: a list of keys, or {key: spec of what is inside}. An array is cut to its first element."""
    if spec is None or not isinstance(value, (dict, list)):
        return value
    if isinstance(value, list):
        return [restrict(value[0], spec)] if value else []
    if isinstance(spec, list):
        return {k: value[k] for k in spec if k in value}
    return {k: restrict(value[k], s) for k, s in spec.items() if k in value}


def nodes_at(value, parents):
    """The objects inside `value` at a path of keys, going through arrays (an array holds its first element only)."""
    nodes = [value]
    for key in parents:
        inside = [n[key] for n in nodes if isinstance(n, dict) and key in n]
        nodes = [x for n in inside for x in (n if isinstance(n, list) else [n])]
    return [n for n in nodes if isinstance(n, dict)]


def edit(value, paths, change):
    """A copy of `value` with `change(object, key)` made at each path: `a.b.c` is key `c` of what `b` of `a` holds."""
    value = json.loads(json.dumps(value))
    for path in paths:
        *parents, last = path.split(".")
        for node in nodes_at(value, parents):
            change(node, last)
    return value


def promised(method, value):
    """What of a reply (or a notification of that method) counts."""
    if method in ONLY:
        value = restrict(value, ONLY[method])
    if method in DROP:
        value = edit(value, DROP[method], lambda node, key: node.pop(key, None))
    if method in UNTYPED:
        value = edit(value, UNTYPED[method], lambda node, key: node.__setitem__(key, None) if key in node else None)
    if method in FREE:
        value = edit(value, FREE[method], lambda node, key: node.__setitem__(key, []) if isinstance(node.get(key), list) else None)
    return value


# ---------------------------------------------------------------------------------------------
# Shapes
# ---------------------------------------------------------------------------------------------

def kind(v):
    if v is None:
        return "null"
    if isinstance(v, bool):
        return "boolean"
    if isinstance(v, (int, float)):
        return "number"
    if isinstance(v, str):
        return "string"
    return "object" if isinstance(v, dict) else "array"


PHRASE = {"null": "null", "boolean": "a boolean", "number": "a number", "string": "a string", "object": "an object", "array": "an array",
          "any": "a value"}


def shape_of(v):
    """A value as the types of what it holds: an object's keys, an array's first element, a scalar's type, null as `any`."""
    if isinstance(v, dict):
        return {k: shape_of(x) for k, x in v.items()}
    if isinstance(v, list):
        return [shape_of(v[0])] if v else []
    return "any" if v is None else kind(v)


def merge(a, b):
    """The shape that fits two (the same method's notifications): the keys both have, a type both have, else anything."""
    if a == "any" or b == "any":  # null in one: a scalar still fits (it may come back null), an object or an array must then be anything
        other = b if a == "any" else a
        return "any" if isinstance(other, (dict, list)) else other
    if isinstance(a, dict) and isinstance(b, dict):
        return {k: merge(a[k], b[k]) for k in a if k in b}
    if isinstance(a, list) and isinstance(b, list):
        return [merge(a[0], b[0])] if a and b else []
    return a if a == b else "any"


def describe(shape):
    return PHRASE["object" if isinstance(shape, dict) else "array" if isinstance(shape, list) else shape]


def conform(shape, v, path, problems):
    """What is wrong with `v`, against what the release sent (`shape`), appended to `problems`; nothing for a new field."""
    here = f'"{path}"' if path else "the reply"
    if shape == "any":
        return
    if isinstance(shape, dict):
        if not isinstance(v, dict):
            problems.append(f"{here} is {PHRASE[kind(v)]}; the release sent an object")
            return
        for key, sub in shape.items():
            where = f"{path}.{key}" if path else key
            if key not in v:
                problems.append(f'the field "{where}" is gone (the release sent {describe(sub)})')
            else:
                conform(sub, v[key], where, problems)
        return
    if isinstance(shape, list):
        if not isinstance(v, list):
            problems.append(f"{here} is {PHRASE[kind(v)]}; the release sent an array")
        elif shape and v:
            conform(shape[0], v[0], path + "[]", problems)
        return
    if v is not None and kind(v) != shape:  # a scalar that comes back null still passes: nothing measured
        problems.append(f'{here} is {PHRASE[kind(v)]}; the release sent {describe(shape)}')


# ---------------------------------------------------------------------------------------------
# The wire: JSON-RPC lines over TCP
# ---------------------------------------------------------------------------------------------

class Wire:
    def __init__(self, port):
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=10)
        self.buffer = bytearray()
        self.next_id = 1
        self.notes = []  # the notifications, in the order they came

    def close(self):
        self.sock.close()

    def send(self, text):
        self.sock.sendall(text.encode() + b"\n")

    def read(self, deadline):
        while True:
            end = self.buffer.find(b"\n")
            if end >= 0:
                line = bytes(self.buffer[:end])
                del self.buffer[:end + 1]
                return json.loads(line)
            left = deadline - time.monotonic()
            if left <= 0:
                raise TimeoutError("nothing from the engine in time")
            self.sock.settimeout(left)
            try:
                chunk = self.sock.recv(1 << 18)
            except socket.timeout:
                raise TimeoutError("nothing from the engine in time") from None
            if not chunk:
                raise ConnectionError("the engine closed the connection")
            self.buffer += chunk

    def reply(self, timeout=30):
        """The next message that is not a notification (the notifications met on the way are kept)."""
        deadline = time.monotonic() + timeout
        while True:
            message = self.read(deadline)
            if "method" in message:
                self.notes.append(message)
            else:
                return message

    def call(self, method, params=None, timeout=30):
        request = {"jsonrpc": "2.0", "id": self.next_id, "method": method}
        if params is not None:
            request["params"] = params
        self.next_id += 1
        self.send(json.dumps(request))
        return request["id"], self.reply(timeout)


def dig(value, path):
    for key in path.split("."):
        value = value.get(key) if isinstance(value, dict) else None
    return value


class Steps:
    """Runs a transcript's steps against an engine: to make the transcript (the steps say what to ask) or to check it."""

    def __init__(self, engine, tmp, make):
        self.engine, self.tmp, self.make = engine, tmp, make
        self.wire = Wire(engine.port)
        self.udp = None
        self.vars = {"tmp": str(tmp)}
        self.problems = []  # what the check found
        self.folders = []  # the recording folders `recording.start` answered with
        self.stored = []  # make: the steps as they are written

    def close(self):
        self.wire.close()
        if self.udp:
            self.udp.close()

    def bind_udp(self):
        self.udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.udp.bind(("127.0.0.1", 0))
        self.vars["udp_port"] = self.udp.getsockname()[1]

    def fill(self, value):
        """`${tmp}` and `${udp_port}` in a request's parameters: the transcript has no path or port of any computer."""
        if isinstance(value, str):
            whole = re.fullmatch(r"\$\{(\w+)\}", value)
            if whole:
                return self.vars[whole.group(1)]
            return re.sub(r"\$\{(\w+)\}", lambda m: str(self.vars[m.group(1)]), value)
        if isinstance(value, list):
            return [self.fill(x) for x in value]
        if isinstance(value, dict):
            return {k: self.fill(x) for k, x in value.items()}
        return value

    def until(self, wait):
        """Asks `wait["call"]` until `path` of its reply is `equals` or at least `at_least`."""
        end = time.monotonic() + wait.get("timeout", 30)
        while time.monotonic() < end:
            _, reply = self.wire.call(wait["call"], self.fill(wait.get("params")))
            value = dig(reply.get("result"), wait["path"])
            if "equals" in wait and value == wait["equals"]:
                return
            if "at_least" in wait and isinstance(value, (int, float)) and value >= wait["at_least"]:
                return
            time.sleep(0.05)
        raise TimeoutError(f"waited for {wait['path']} of {wait['call']} to be {wait.get('equals', wait.get('at_least'))!r} and it did not come")

    def run(self, i, step):
        """One step. Returns what the engine said: ("result", value), ("error", code, message) or ("datagram", object)."""
        w = self.wire
        if "sleep" in step:
            time.sleep(step["sleep"])
            return None
        if "until" in step:
            self.until(step["until"])
            return None
        if "datagram" in step:
            self.udp.settimeout(10)
            try:
                data, _ = self.udp.recvfrom(65536)
            except socket.timeout:
                return ("missing", "no datagram came in 10 s")
            return ("datagram", json.loads(data))
        if "notify" in step:  # a request without an id: it runs and nothing comes back (the next reply proves it)
            w.send(json.dumps({"jsonrpc": "2.0", "method": step["notify"], "params": self.fill(step.get("params", {}))}))
            return None
        if "raw" in step:
            w.send(step["raw"])
            message = w.reply()
            want = step.get("id")
        else:
            want, message = w.call(step["call"], self.fill(step.get("params", {})))
        if message.get("jsonrpc") != "2.0" or message.get("id") != want or ("result" in message) == ("error" in message):
            return ("broken", f"the reply is not a JSON-RPC 2.0 reply to id {want!r}: {json.dumps(message)[:200]}")
        if "error" in message:
            return ("error", message["error"]["code"], message["error"].get("message", ""))
        if step.get("call") == "recording.start" and isinstance(message["result"], dict):
            self.folders.append(message["result"].get("folder"))
        return ("result", message["result"])

    def what(self, step):
        return step.get("call") or step.get("raw") or step.get("notify") or next(iter(step))

    def play(self, steps):
        for i, step in enumerate(steps, 1):
            got = self.run(i, step)
            if self.make:
                self.stored.append(self.record(i, step, got))
            elif got:
                self.check(i, step, got)

    # -- making

    def record(self, i, step, got):
        out = {k: v for k, v in step.items() if k != "error"}
        label = f"step {i} ({self.what(step)})"
        if got is None:
            return out
        if got[0] in ("missing", "broken"):
            raise SystemExit(f"{label}: {got[1]}")
        if got[0] == "error":
            if not step.get("error"):
                raise SystemExit(f"{label}: the engine refused it: {got[2]}")
            out["error"] = got[1]
            if "raw" in step:
                out["id"] = step.get("id")
            return out
        if step.get("error"):
            raise SystemExit(f"{label}: it was meant to be refused and was not")
        method = step.get("call")
        out["result" if got[0] == "result" else "datagram"] = shape_of(promised(method, got[1]))
        return out

    # -- checking

    def fail(self, i, step, text):
        self.problems.append(f"step {i}, {self.what(step)}: {text}")

    def check(self, i, step, got):
        if got[0] in ("missing", "broken"):
            return self.fail(i, step, got[1])
        if "error" in step:
            if got[0] != "error":
                return self.fail(i, step, f"it was refused with code {step['error']} in the release and was not now")
            if got[1] != step["error"]:
                return self.fail(i, step, f"the error code is {got[1]}; the release's was {step['error']}")
            return
        if got[0] == "error":
            return self.fail(i, step, f"refused now ({got[1]}: {got[2]}); the release answered it")
        found = []
        if "datagram" in step:
            conform(step["datagram"], got[1], "", found)
            if any(isinstance(x, (dict, list)) for x in got[1].values()):
                found.append("a datagram is one flat object: a value is an object or an array")
        else:
            conform(step["result"], promised(step.get("call"), got[1]), "", found)
        for text in found:
            self.fail(i, step, text)

    # -- the notifications

    def notification_shapes(self):
        shapes = {}
        for note in self.wire.notes:
            method = note["method"]
            if method in SCRIPTS_API_NOTIFICATIONS:
                shape = shape_of(promised(method, note["params"]))
                shapes[method] = merge(shapes[method], shape) if method in shapes else shape
        return shapes

    def check_notifications(self, recorded):
        seen = set()
        for note in self.wire.notes:
            method = note["method"]
            if method in recorded:
                seen.add(method)
                found = []
                conform(recorded[method], promised(method, note["params"]), "", found)
                for text in found:
                    text = f'a "{method}" notification: {text}'
                    if text not in self.problems:
                        self.problems.append(text)
        for method in recorded:
            if method not in seen:
                self.problems.append(f'no "{method}" notification came (the release sent them to a connection that subscribed)')


def call(method, error=False, **params):
    step = {"call": method, "params": params}
    if error:
        step["error"] = True
    return step


def until(method, path, timeout=30, **test):
    return {"until": {"call": method, "path": path, "timeout": timeout, **test}}


TRACKING = until("status", "state", equals="tracking")
SETTLED = until("status", "framesets", at_least=40)  # about half a second of frame sets at 100 Hz

# ---------------------------------------------------------------------------------------------
# The transcripts: what is asked. The replies are what the release's engine says to it.
# ---------------------------------------------------------------------------------------------

JSONRPC = [
    # The framing and the error codes.
    {"raw": "this is not JSON", "error": True, "id": None},
    {"raw": "[1, 2, 3]", "error": True, "id": None},
    {"raw": '{"jsonrpc": "2.0", "id": 7}', "error": True, "id": 7},
    call("no.such.command", error=True),
    call("remote.hello", client="channel fixture"),
    call("remote.commands"),
    call("version"),
    call("status"),
    call("remote.subscribe", events=True, settings=True, samples=True, status=2, decimate=20),
    # Profiles and settings.
    call("profile.list"),
    call("profile.load", name=PROFILE),
    call("profile.status"),
    call("settings.set", path="recording.folder", value="${tmp}/data"),
    call("settings.set", path="profiles.folder", value="${tmp}/profiles"),
    call("settings.set", path="recording.participant", value="P01"),
    call("settings.set", path="source.cameras.synthetic.frame_rate", value=100),
    call("settings.get", path="recording.participant"),
    call("settings.get", path="no.such.setting", error=True),
    call("settings.describe"),
    call("settings.save", file="${tmp}/settings.json"),
    call("settings.load", file="${tmp}/settings.json"),
    call("recording.outputs"),
    call("recording.columns"),
    call("recording.check"),
    call("log.recent", lines=3),
    call("calibration.status"),
    call("calibration.stop"),
    call("recording.start", error=True, name="too early"),
    # Tracking, a recording, a mark.
    call("tracking.start"),
    TRACKING,
    SETTLED,
    call("status"),
    call("event.add", message="stimulus on", source="channel fixture"),
    {"notify": "event.add", "params": {"message": "a mark with no reply", "source": "channel fixture"}},
    call("settings.set", path="pipeline.pupil.threshold", value=70),
    call("settings.get", path="pipeline.pupil.threshold.left"),
    call("settings.reset", path="pipeline.pupil.threshold"),
    call("recording.start", name="channel fixture"),
    {"sleep": 0.5},
    call("status"),
    call("recording.check"),
    call("recording.stop"),
    call("profile.save", name="Channel fixture", description="Made by the channel fixture's transcript."),
    call("profile.list"),
    call("profile.rename", name="Channel fixture", new_name="Channel fixture 2"),
    call("profile.delete", name="Channel fixture 2"),
    {"sleep": 0.6},  # the status notifications come twice a second
    call("tracking.stop"),
]

UDP = [
    call("profile.load", name=PROFILE),
    call("settings.set", path="source.cameras.synthetic.frame_rate", value=100),
    call("remote.udp", host="127.0.0.1", port="${udp_port}"),
    call("tracking.start"),
    {"datagram": None},
    call("remote.udp", enabled=False),
    call("tracking.stop"),
]

CALIBRATION = [
    call("remote.subscribe", events=True),
    call("profile.load", name=PROFILE),
    call("settings.set", path="source.cameras.synthetic.frame_rate", value=100),
    call("settings.set", path="calibration.gaze.eye_model.settle", value=0.4),
    call("settings.set", path="calibration.gaze.eye_model.collect", value=0.3),
    call("tracking.start"),
    TRACKING,
    SETTLED,
    call("calibration.start", component="oi.gaze.eye_model", procedure="grid"),
    {"sleep": 1.0},
    call("calibration.status"),
    until("calibration.status", "active", timeout=90, equals=False),
    call("calibration.status"),
    call("calibration.save", file="${tmp}/calibration.json"),
    call("calibration.stop"),
    call("calibration.load", file="${tmp}/calibration.json"),
    call("calibration.start", component="oi.gaze.eye_model", procedure="grid"),
    {"sleep": 0.5},
    call("calibration.stop"),
    until("calibration.status", "active", timeout=30, equals=False),
    call("calibration.status"),
    call("tracking.stop"),
]

TRANSCRIPTS = {"jsonrpc": JSONRPC, "udp": UDP, "calibration": CALIBRATION}
QUICK = ("jsonrpc", "udp")

# ---------------------------------------------------------------------------------------------
# Shared memory: the bytes of `openiris2_samples`
# ---------------------------------------------------------------------------------------------

HEADER = struct.Struct("<8sIIIIQQdQQ")  # 64 bytes, openiris/shm.hpp and clients/c/openiris2_shm.h
NAME_SIZE = 64
HEADER_FIELDS = ("magic", "version", "field_count", "capacity", "max_fields", "write_count", "writer_pid", "clock_origin", "generation",
                 "generation_start")

C_READER = r"""
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "openiris2_shm.h"
/* Prints what the header's C reader sees of a channel: one line per field name, then for each record index asked, its values. */
int main(int argc, char** argv) {
  oi2_shm shm;
  int opened = oi2_shm_open(&shm, argv[1]);
  printf("open %d\n", opened);
  if (opened != 0) return 0;
  printf("version %u count %llu\n", shm.header->version, (unsigned long long)oi2_shm_count(&shm));
  char name[OI2_NAME_SIZE];
  for (uint32_t i = 0; oi2_shm_field_name(&shm, i, name); ++i) printf("field %u %s\n", i, name);
  double values[OI2_MAX_FIELDS];
  for (int a = 2; a < argc; ++a) {
    long i = atol(argv[a]);
    if (i < 0) { if (!oi2_shm_latest(&shm, values)) { printf("record latest missing\n"); continue; } }
    else if (!oi2_shm_get(&shm, (uint64_t)i, values)) { printf("record %ld missing\n", i); continue; }
    for (uint32_t f = 0; oi2_shm_field_name(&shm, f, name); ++f) {
      if (isnan(values[f])) printf("value %ld %s nan\n", i, name); else printf("value %ld %s %.17g\n", i, name, values[f]);
    }
  }
  oi2_shm_close(&shm);
  return 0;
}
"""

PY_READER = r"""
import json, sys
sys.path.insert(0, sys.argv[1])
from openiris2 import SharedMemorySamples
with SharedMemorySamples(sys.argv[2]) as shm:  # it refuses anything but version 2
    latest = shm.latest(timeout=10) if shm.count() else None
    out = {"count": shm.count(), "fields": list(shm.fields), "records": {}, "latest": latest}
    for i in json.loads(sys.argv[3]):
        out["records"][str(i)] = shm.get(i)
    print(json.dumps(out))
"""


_engines = 0


def engine_of(serve):
    """An engine of the build under test with a shared-memory name of its own (never the app's or another test's), and its name."""
    global _engines
    _engines += 1
    name = f"oi2fx{os.getpid() % 100000}x{_engines}"
    engine = manual.Engine(serve, ["--shm", name])
    engine.shm_name = name
    return engine


def attach(name):
    """An existing shared-memory segment, one this process does not own (an older Python would delete it when it exits)."""
    from multiprocessing import shared_memory
    try:
        return shared_memory.SharedMemory(name=name, track=False)  # Python 3.13+
    except TypeError:
        shm = shared_memory.SharedMemory(name=name)
        try:
            from multiprocessing import resource_tracker
            resource_tracker.unregister(shm._name, "shared_memory")
        except Exception:
            pass
        return shm


def read_header(buf):
    return dict(zip(HEADER_FIELDS, HEADER.unpack_from(buf, 0)))


def record_values(data, header, i, names):
    """Record i of a channel's bytes, read with plain `struct`: {field: number or None}."""
    at = 64 + header["max_fields"] * NAME_SIZE + (i % header["capacity"]) * header["max_fields"] * 8
    values = struct.unpack_from(f"<{len(names)}d", data, at)
    return {n: (None if math.isnan(v) else v) for n, v in zip(names, values)}


def field_names(data, header):
    names = []
    for f in range(header["field_count"]):
        raw = bytes(data[64 + f * NAME_SIZE:64 + (f + 1) * NAME_SIZE])
        names.append(raw.split(b"\0", 1)[0].decode())
    return names


def shm_snapshot(name):
    """The written part of a channel (header, names and the records so far; the rest of the 16.8 MB is zeros) and what is in it."""
    seg = attach(name)
    try:
        header = read_header(seg.buf)
        assert header["write_count"] < header["capacity"], "the ring has wrapped: take it sooner"
        size = 64 + header["max_fields"] * NAME_SIZE + header["write_count"] * header["max_fields"] * 8
        data = bytes(seg.buf[:size])
    finally:
        seg.close()
    header = read_header(data)
    total = 64 + header["max_fields"] * NAME_SIZE + header["capacity"] * header["max_fields"] * 8  # the segment's size, from its header
    names = field_names(data, header)
    last = header["write_count"] - 1
    first = header["generation_start"]  # the records before it were written with other fields: a reader does not read them
    chosen = sorted({first, (first + last) // 2, last})
    doc = {
        "header": {k: (v.decode() if isinstance(v, bytes) else v) for k, v in header.items() if k not in ("writer_pid", "clock_origin")},
        "segment_bytes": total,
        "fields": names,
        "records": {str(i): record_values(data, header, i, names) for i in chosen},
    }
    return data, doc


def c_compiler():
    return os.environ.get("CC") or shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")


def c_reader(tmp):
    """The header's C reader compiled to a program that prints what it sees, or None where there is no C compiler."""
    compiler = c_compiler()
    if not compiler:
        return None
    source = tmp / "c_reader.c"
    source.write_text(C_READER)
    exe = tmp / "c_reader"
    built = subprocess.run([compiler, "-std=c99", "-Wall", "-Werror", "-I", str(CLIENTS / "c"), "-o", str(exe), str(source), "-lm"],
                           capture_output=True, text=True)
    if built.returncode:
        raise SystemExit("the C header does not compile as C99 with -Wall -Werror:\n" + built.stderr)
    return exe


def run_c_reader(exe, name, indexes):
    out = subprocess.run([str(exe), name, *map(str, indexes)], capture_output=True, text=True, timeout=60).stdout
    got = {"fields": [], "values": {}}
    for line in out.splitlines():
        parts = line.split()
        if parts[0] == "open":
            got["open"] = int(parts[1])
        elif parts[0] == "version":
            got["version"], got["count"] = int(parts[1]), int(parts[3])
        elif parts[0] == "field":
            got["fields"].append(parts[2])
        elif parts[0] == "value":
            got["values"].setdefault(int(parts[1]), {})[parts[2]] = None if parts[3] == "nan" else float(parts[3])
    return got


def run_py_reader(name, indexes):
    done = subprocess.run([sys.executable, "-I", "-c", PY_READER, str(CLIENTS / "python"), name, json.dumps(indexes)],
                          capture_output=True, text=True, timeout=60)
    if done.returncode:
        raise RuntimeError("the Python client could not read the channel:\n" + done.stderr.strip())
    return json.loads(done.stdout)


def status_codes_of(tag):
    """The status codes the release's Python client decodes, `{code: name}`: read from its source at the tag, as it was."""
    source = subprocess.run(["git", "-C", str(REPO), "show", f"{tag}:clients/python/openiris2.py"], capture_output=True, text=True,
                            check=True).stdout
    for node in ast.walk(ast.parse(source)):
        if isinstance(node, ast.Assign) and any(getattr(t, "id", "") == "_STATUS" for t in node.targets):
            return {str(k): v for k, v in ast.literal_eval(node.value).items()}
    raise SystemExit("no _STATUS in the Python client at the tag")


def names_differ(have, want):
    """Why two lists of field names differ, or None."""
    if have == want:
        return None
    gone = [n for n in want if n not in have]
    if gone:
        return f"the release's field {gone[0]!r} is not there" + (f" (and {len(gone) - 1} more)" if len(gone) > 1 else "")
    return "the fields are not in the release's order" if [n for n in have if n in want] != want else None


def check_frozen_buffer(folder, doc, tmp, problems):
    """The release's bytes, read by this build's Python client and C header: they must give what the release's readers gave."""
    from multiprocessing import shared_memory
    data = (folder / "shm.bin").read_bytes()
    name = f"oi2fz{os.getpid() % 100000}"
    seg = shared_memory.SharedMemory(name=name, create=True, size=doc["segment_bytes"])
    try:
        seg.buf[:len(data)] = data
        indexes = [int(i) for i in doc["records"]]
        py = run_py_reader(name, indexes)
        if py["count"] != doc["header"]["write_count"]:
            problems.append(f"shared memory, frozen bytes: the Python client counts {py['count']} records; "
                            f"the release's header says {doc['header']['write_count']}")
        why = names_differ(py["fields"], doc["fields"])
        if why:
            problems.append(f"shared memory, frozen bytes: the Python client reads other field names than the release's: {why}")
        defined = {m.group(1).lower(): m.group(2) for m in re.finditer(r"#define OI2_STATUS_(\w+)\s+(\d+)", (CLIENTS / "c" / "openiris2_shm.h").read_text())}
        for code, label in doc["status_codes"].items():
            if defined.get(label) != code:
                problems.append(f"shared memory: the C header defines status {label} as {defined.get(label)}; the release's Python client decoded {code} as {label}")
        for i, want in doc["records"].items():
            have = py["records"][i]
            if have is None:
                problems.append(f"shared memory, frozen bytes: the Python client reads no record {i}")
                continue
            for field, value in want.items():
                expected = doc["status_codes"].get(str(int(value)), "failed") if field.endswith("_status") and value is not None else value
                if have.get(field) != expected:
                    problems.append(f"shared memory, frozen bytes: record {i}, {field}: the Python client reads {have.get(field)!r}; "
                                    f"the release's bytes hold {expected!r}")
        exe = c_reader(tmp)
        if exe is None:
            print("shared memory: the C header was not run: no C compiler here")
        else:
            c = run_c_reader(exe, name, indexes)
            if c.get("open") != 0 or c.get("version") != doc["header"]["version"]:
                problems.append(f"shared memory, frozen bytes: the C header opens it with {c.get('open')} (version {c.get('version')}); "
                                f"the release's is version {doc['header']['version']}")
            why = names_differ(c["fields"], doc["fields"])
            if why:
                problems.append(f"shared memory, frozen bytes: the C header reads other field names than the release's: {why}")
            for i, want in doc["records"].items():
                have = c["values"].get(int(i), {})
                for field, value in want.items():
                    if have.get(field, "missing") != value:
                        problems.append(f"shared memory, frozen bytes: record {i}, {field}: the C header reads {have.get(field)!r}; "
                                        f"the release's bytes hold {value!r}")
    finally:
        seg.close()
        seg.unlink()


def check_live_channel(engine, shm_name, doc, tmp, problems):
    """The engine under test writes what the release's readers expect: version 2, and every field the release's sample had."""
    steps = Steps(engine, tmp, make=False)
    try:
        w = steps.wire
        w.call("profile.load", {"name": PROFILE})
        w.call("settings.set", {"path": "source.cameras.synthetic.frame_rate", "value": 100})
        w.call("tracking.start")
        steps.until({"call": "status", "path": "framesets", "at_least": 20})
        py = run_py_reader(shm_name, [])
        want = doc["fields"]
        for field in (f for f in want if f not in py["fields"]):
            problems.append(f"shared memory, live: the field {field!r} is gone (the release wrote it)")
        exe = c_reader(tmp)
        if exe is not None:
            c = run_c_reader(exe, shm_name, [-1])
            if c.get("open") != 0:
                problems.append(f"shared memory, live: the C header opens the engine's channel with {c.get('open')} (0 is success)")
            for field in (f for f in want if f not in c["fields"]):
                problems.append(f"shared memory, live: the C header does not find the field {field!r} the release wrote")
        w.call("tracking.stop")
    finally:
        steps.close()


# ---------------------------------------------------------------------------------------------
# Making a release's folder
# ---------------------------------------------------------------------------------------------

def sha256(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def git(*args):
    return subprocess.run(["git", "-C", str(REPO), *args], capture_output=True, text=True, check=True).stdout.strip()


def stable_facts(commit):
    """The release's `promised.txt`: its stable commands and outputs."""
    lines = git("show", f"{commit}:docs/interfaces/promised.txt").splitlines()
    return ({l.split("  ")[1] for l in lines if l.startswith("command  ")}, {l.split("  ")[1] for l in lines if l.startswith("output  ")})


def check_keys_are_stable(keys, sidecar, stable_outputs, what):
    """Every key of a sample is a column of the recording that belongs to a stable output (or is a timing column): else it would be promised."""
    outputs = {c["name"]: c.get("output") for c in sidecar["columns"]}
    for key in keys:
        if key not in outputs:
            raise SystemExit(f"{what}: {key!r} is not a column of the recording: its output is not known to be stable")
        if outputs[key] is not None and outputs[key] not in stable_outputs:
            raise SystemExit(f"{what}: {key!r} belongs to {outputs[key]!r}, which is not stable: the fixture would promise it")


def make(serve, tag, out):
    out = out.resolve()
    if out.exists():
        sys.exit(f"{out} exists: a release's fixtures are never made again. For a new release make a new folder.")
    commit = git("rev-parse", f"{tag}^{{commit}}")
    commands, stable_outputs = stable_facts(commit)
    docs, version, sidecar = {}, None, None
    with tempfile.TemporaryDirectory(prefix="oi-channels-") as tmp:
        tmp = Path(tmp)
        for name, steps in TRANSCRIPTS.items():
            with engine_of(serve) as engine:
                shm_name = engine.shm_name
                if "Shared memory" not in engine.line or "unavailable" in engine.line:
                    sys.exit("this engine has no shared memory: stop the other OpenIris 2 and make them again")
                run = Steps(engine, tmp / name, make=True)
                (tmp / name).mkdir()
                if name == "udp":
                    run.bind_udp()
                try:
                    if version is None:
                        _, reply = run.wire.call("version")
                        version = reply["result"]
                        if version.get("dirty") or not commit.startswith(version.get("commit", "-")):
                            sys.exit(f"the engine is {version['build']}, not a clean build of {tag} ({commit[:7]}): build the tag first")
                    run.play(steps)
                    doc = {"channel": name, "steps": run.stored}
                    notes = run.notification_shapes()
                    if name == "jsonrpc":
                        doc["notifications"] = notes
                        missing = [m for m in SCRIPTS_API_NOTIFICATIONS if m not in notes]
                        if missing:
                            sys.exit(f"no {missing} notification came while making the transcript")
                        folder = Path(run.folders[-1])
                        sidecar = json.loads(next(folder.glob("*_samples.json")).read_text())
                    if name == "udp":
                        shape = next(s["datagram"] for s in run.stored if "datagram" in s)
                        check_keys_are_stable(shape, sidecar, stable_outputs, "the UDP datagram")
                    if name == "udp":  # the channel's bytes: the same engine, tracking just stopped, its writer idle
                        run.wire.call("profile.load", {"name": PROFILE})
                        run.wire.call("settings.set", {"path": "source.cameras.synthetic.frame_rate", "value": 100})
                        run.wire.call("tracking.start")
                        run.until({"call": "status", "path": "framesets", "at_least": 50})
                        run.wire.call("tracking.stop")
                        time.sleep(0.3)
                        data, shm_doc = shm_snapshot(shm_name)
                        check_keys_are_stable(shm_doc["fields"], sidecar, stable_outputs, "the shared-memory fields")
                        shm_doc["status_codes"] = status_codes_of(tag)
                        shm_doc["file"] = "shm.bin"
                        docs["shm"] = (data, shm_doc)
                    docs[name] = doc
                finally:
                    run.close()
        used = {s.get("call") for d in (docs["jsonrpc"], docs["calibration"]) for s in d["steps"]}
        absent = sorted(commands - used)
        if absent:
            sys.exit(f"no step uses the stable commands {absent}: the transcripts must cover all of them")
    out.mkdir(parents=True)
    for name, doc in docs.items():
        if name == "shm":
            data, shm_doc = doc
            (out / "shm.bin").write_bytes(data)
            (out / "shm.json").write_text(json.dumps(shm_doc, indent=1) + "\n")
        else:
            (out / f"{name}.json").write_text(json.dumps(doc, indent=1) + "\n")
    files = {str(f.relative_to(out)): sha256(f) for f in sorted(out.rglob("*")) if f.is_file()}
    manifest = {
        "tag": tag,
        "made": datetime.date.today().isoformat(),
        "commit": commit,
        "engine": version,
        "command": f"python3 scripts/channel_fixtures.py make --serve build/bin/openiris2-serve --tag {tag} --out tests/fixtures/channels/{out.name}",
        "expect": {
            "stable_commands": sorted(commands),
            "steps": {n: len(d["steps"]) for n, d in docs.items() if n != "shm"},
            "notifications": sorted(docs["jsonrpc"]["notifications"]),
            "udp_keys": len(next(s["datagram"] for s in docs["udp"]["steps"] if "datagram" in s)),
            "shm_fields": len(docs["shm"][1]["fields"]),
            "shm_records": docs["shm"][1]["header"]["write_count"],
        },
        "files": files,
    }
    (out / "manifest.json").write_text(json.dumps(manifest, indent=1) + "\n")
    total = sum(f.stat().st_size for f in out.rglob("*") if f.is_file())
    print(f"made {out} ({len(files) + 1} files, {total / 1e3:.0f} kB) with {version['build']}")
    # A transcript must pass on the engine that made it: if not, the comparison or the scenario is wrong.
    bad = [p for full in (False, True) for part in check_release(out, serve, full) for p in part]
    if bad:
        shutil.rmtree(out)
        sys.exit("the transcripts do not pass on the engine that made them; nothing was kept:\n" + "\n".join(bad))
    print("and they pass on it")


# ---------------------------------------------------------------------------------------------
# Checking a release's folder against the build under test
# ---------------------------------------------------------------------------------------------

def check_hashes(folder, manifest):
    """The files are the ones the release made: not changed, none added."""
    problems = []
    for rel_name, digest in manifest["files"].items():
        path = folder / rel_name
        if not path.exists():
            problems.append(f"{folder.name}/{rel_name} is missing: a fixture is never removed")
        elif sha256(path) != digest:
            problems.append(f"{folder.name}/{rel_name} differs from its hash in manifest.json: a fixture is never edited or made again; "
                            f"a break gets a new folder (tests/fixtures/README.md, rule 2)")
    for f in sorted(folder.rglob("*")):
        rel_name = str(f.relative_to(folder))
        if f.is_file() and rel_name != "manifest.json" and rel_name not in manifest["files"]:
            problems.append(f"{folder.name}/{rel_name} is not in manifest.json: a release's folder is never added to")
    return problems


def check_release(folder, serve, full):
    """`(changed, broken)` for the release in `folder`: plain sentences about its files not being what the release made, and about what
    this build no longer sends of what the release sent. Both empty when this build breaks nothing."""
    manifest = json.loads((folder / "manifest.json").read_text())
    changed = check_hashes(folder, manifest)
    if changed:
        return changed, []
    problems = []
    names = ("calibration",) if full else QUICK
    for name in names:
        doc = json.loads((folder / f"{name}.json").read_text())
        with tempfile.TemporaryDirectory(prefix="oi-channels-") as tmp, engine_of(serve) as engine:
            run = Steps(engine, Path(tmp), make=False)
            if name == "udp":
                run.bind_udp()
            try:
                run.play(doc["steps"])
                if "notifications" in doc:
                    run.check_notifications(doc["notifications"])
            except (TimeoutError, ConnectionError) as e:
                run.problems.append(f"the engine stopped answering: {e}")
            finally:
                run.close()
        problems += [f"{folder.name}/{name}.json, {p}" for p in run.problems]
    if not full:
        shm_doc = json.loads((folder / "shm.json").read_text())
        with tempfile.TemporaryDirectory(prefix="oi-channels-") as tmp:
            tmp = Path(tmp)
            check_frozen_buffer(folder, shm_doc, tmp, problems)
            with engine_of(serve) as engine:
                if "Shared memory" in engine.line and "unavailable" not in engine.line:
                    check_live_channel(engine, engine.shm_name, shm_doc, tmp, problems)
                else:
                    problems.append("shared memory: this engine has no shared-memory channel to read")
    return [], problems


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="what", required=True)
    m = sub.add_parser("make", help="make a release's folder from the engine of its tag")
    m.add_argument("--serve", required=True, help="the openiris2-serve of the release (a clean build of its tag)")
    m.add_argument("--tag", required=True, help="the release's tag: v0.2.0")
    m.add_argument("--out", required=True, help="the folder to make: tests/fixtures/channels/0.2")
    c = sub.add_parser("check", help="replay every release's folder against the build under test")
    c.add_argument("--serve", default=str(manual.DEFAULT_SERVE), help="the openiris2-serve under test")
    c.add_argument("--folder", default=str(REPO / "tests" / "fixtures" / "channels"), help="the folder of the releases' folders")
    c.add_argument("--full", action="store_true", help="the transcript with a calibration run (about 12 s), not the others")
    a = ap.parse_args()
    if a.what == "make":
        make(Path(a.serve), a.tag, Path(a.out))
        return 0
    releases = sorted(p for p in Path(a.folder).iterdir() if (p / "manifest.json").exists())
    if not releases:
        print(f"no release's folder with a manifest.json in {a.folder}")
        return 1
    changed, broken = [], []
    for folder in releases:
        c, b = check_release(folder, a.serve, a.full)
        changed += c
        broken += b
    if changed:
        print("The files of a release's channel fixtures are not what the release made.")
        print("\n".join(f"- {p}" for p in changed))
        return 1
    if broken:
        print("A stable channel lost what an earlier release sent: the release's engine sent these and this build does not.")
        print("A stable surface only grows (docs/interfaces.md, rule 1): restore it, or give the change a new `api` number and a new folder")
        print("for the release that brings it (tests/fixtures/README.md, rule 2). The fixture itself is never edited.\n")
        print("\n".join(f"- {p}" for p in broken))
        return 1
    print(f"{len(releases)} release(s): every reply, notification, datagram and the shared-memory channel still has what it sent")
    return 0


if __name__ == "__main__":
    sys.exit(main())
