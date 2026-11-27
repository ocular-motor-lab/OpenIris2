# OpenIris 2 web client

A page that watches and controls an engine from a browser: status, start and stop tracking, the
Monitor's traces, the eyes' images with the measured pupil, every setting (live, with the same
begin/end edits as the app's sliders), the calibration state and the events.

**Not built:** recording, calibration control, profile saving, the other views of the app. The
engine speaks JSON-RPC over TCP only, so `bridge.py` carries it over WebSocket
([ENGINE-SPEC 9](../../docs/spec/ENGINE-SPEC.md), step 11, WebSocket in the engine, replaces it).

```bash
python3 clients/web/bridge.py --engine 127.0.0.1:9010   # then open http://127.0.0.1:8080/
```

The bridge serves the page, opens one TCP connection to the engine per browser connection, and
refuses a WebSocket from a page of another origin. It listens on `127.0.0.1`: anyone who can reach
it controls the tracker.

The page is plain ES modules, no build step: `rpc.js` (JSON-RPC over a WebSocket), `app.js`.
Eye images use the `raw` format (the `delta-zstd` one needs a zstd decoder in the browser).
