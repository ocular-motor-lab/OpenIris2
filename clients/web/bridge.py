#!/usr/bin/env python3
"""Development bridge for the web client: serves the page and carries the engine's JSON-RPC over
WebSocket until the engine speaks WebSocket itself (ENGINE-SPEC 9, step 11).

    python3 bridge.py [--engine HOST:PORT] [--listen HOST:PORT]

Each browser connection gets its own TCP connection to the engine; a text message is one JSON-RPC
message, as one line on the engine's side. Standard library only.

It listens on 127.0.0.1 and refuses a WebSocket from a page of another origin: anyone who can
connect controls the tracker, and a page open in the same browser mustn't be able to.
"""
import argparse, asyncio, base64, hashlib, mimetypes, os, struct, urllib.parse

HERE = os.path.dirname(os.path.abspath(__file__))
GUID = b"258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
LIMIT = 1 << 24          # a larger message is refused (images are base64 lines, up to a few MB)


async def read_frame(reader):
    """One WebSocket message (frames joined): (opcode, payload), or None at the end."""
    payload, opcode = b"", None
    while True:
        head = await reader.readexactly(2)
        fin, op = head[0] & 0x80, head[0] & 0x0F
        masked, n = head[1] & 0x80, head[1] & 0x7F
        if n == 126:
            n, = struct.unpack(">H", await reader.readexactly(2))
        elif n == 127:
            n, = struct.unpack(">Q", await reader.readexactly(8))
        if n > LIMIT:
            return None
        mask = await reader.readexactly(4) if masked else b""
        data = await reader.readexactly(n)
        if masked:
            data = bytes(b ^ mask[i & 3] for i, b in enumerate(data))
        if op >= 8:                      # control frames are never split
            return op, data
        if opcode is None:
            opcode = op
        payload += data
        if fin:
            return opcode, payload


def frame(opcode, data=b""):
    n = len(data)
    head = bytes([0x80 | opcode])
    if n < 126:
        head += bytes([n])
    elif n < 65536:
        head += bytes([126]) + struct.pack(">H", n)
    else:
        head += bytes([127]) + struct.pack(">Q", n)
    return head + data


async def websocket(reader, writer, headers, engine):
    key = headers.get("sec-websocket-key")
    if not key:
        return await reply(writer, 400, b"not a WebSocket request")
    origin, host = headers.get("origin", ""), headers.get("host", "")
    if urllib.parse.urlparse(origin).netloc != host:
        return await reply(writer, 403, b"another origin")
    accept = base64.b64encode(hashlib.sha1(key.encode() + GUID).digest()).decode()
    writer.write(("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                  f"Sec-WebSocket-Accept: {accept}\r\n\r\n").encode())
    await writer.drain()
    try:
        er, ew = await asyncio.open_connection(*engine, limit=LIMIT)
    except OSError as e:
        writer.write(frame(8, struct.pack(">H", 1011) + f"no engine at {engine[0]}:{engine[1]}: {e}".encode()))
        return

    async def engine_to_browser():
        while line := await er.readline():
            writer.write(frame(1, line.rstrip(b"\n")))
            await writer.drain()

    async def browser_to_engine():
        while msg := await read_frame(reader):
            op, data = msg
            if op == 1:
                ew.write(data.replace(b"\n", b" ") + b"\n")
                await ew.drain()
            elif op == 9:
                writer.write(frame(10, data))
            elif op == 8:
                break

    tasks = [asyncio.ensure_future(engine_to_browser()), asyncio.ensure_future(browser_to_engine())]
    try:
        await asyncio.wait(tasks, return_when=asyncio.FIRST_COMPLETED)
    finally:
        for t in tasks:
            t.cancel()
        ew.close()
        try:
            writer.write(frame(8))
        except Exception:
            pass


async def reply(writer, code, body, ctype="text/plain"):
    reason = {200: "OK", 400: "Bad Request", 403: "Forbidden", 404: "Not Found"}[code]
    writer.write(f"HTTP/1.1 {code} {reason}\r\nContent-Type: {ctype}\r\nContent-Length: {len(body)}\r\n"
                 "Cache-Control: no-store\r\nConnection: close\r\n\r\n".encode() + body)


async def handle(reader, writer, engine):
    try:
        request = await reader.readuntil(b"\r\n\r\n")
        lines = request.decode("latin-1").split("\r\n")
        method, target, _ = lines[0].split(" ", 2)
        headers = {k.lower(): v.strip() for k, v in (l.split(":", 1) for l in lines[1:] if ":" in l)}
        path = urllib.parse.urlparse(target).path
        if headers.get("upgrade", "").lower() == "websocket" and path == "/rpc":
            await websocket(reader, writer, headers, engine)
        elif method != "GET":
            await reply(writer, 400, b"GET only")
        else:
            name = "index.html" if path == "/" else path.lstrip("/")
            full = os.path.realpath(os.path.join(HERE, name))
            if not full.startswith(HERE + os.sep) or not os.path.isfile(full) or full.endswith(".py"):
                await reply(writer, 404, b"not found")
            else:
                with open(full, "rb") as f:
                    await reply(writer, 200, f.read(), mimetypes.guess_type(full)[0] or "application/octet-stream")
        await writer.drain()
    except (asyncio.IncompleteReadError, ConnectionError, asyncio.LimitOverrunError, ValueError):
        pass
    finally:
        writer.close()


async def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--engine", default="127.0.0.1:9010", help="the engine's JSON-RPC address")
    ap.add_argument("--listen", default="127.0.0.1:8080", help="where the page is served")
    a = ap.parse_args()
    eh, ep = a.engine.rsplit(":", 1)
    lh, lp = a.listen.rsplit(":", 1)
    server = await asyncio.start_server(lambda r, w: handle(r, w, (eh, int(ep))), lh, int(lp), limit=LIMIT)
    print(f"web client at http://{lh}:{lp}/  (engine {eh}:{ep})", flush=True)
    async with server:
        await server.serve_forever()


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        pass
