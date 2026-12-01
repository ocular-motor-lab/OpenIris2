# OpenIris 2 web client

The app's shape, in a browser: **Setup** while idle (the profile dropdown with search, the most
used and all profiles grouped by who brings them, the source, a big Start; a remote interface only loads a profile), and
while tracking the tabs **Cameras**, **Eyes**, **Calibrate** and **Monitor**, with the app's dark
theme and lime accent (UI-SPEC 3, 4, 9). The ☰ menu opens every setting (live) and the events.

**Built:** Setup, Cameras (whole frames), Eyes (each eye's image with the steps' declared overlays (contour, center, glints, outlines, squares) drawn from the engine's full samples: the pupil's contour and center, the glints; under it the eye's subject parameters with a reset arrow, a preview drawn on the image while one is hovered or dragged, *Copy to the other eye*, *Overlays* (which steps' overlays and which previews stay drawn) and *Show all settings*), Monitor (the eyes small, the trace panels with their keys, Range and Zero, up, down, remove, *+ Add panel*, a time window of 2, 5 or 10 s, saccades and blinks shaded, other programs' events as ticks), **Calibrate** (the procedures of the calibrations in use, run and stopped through the engine, with progress and the result; the targets shown in a window of this page, which the engine times, with Esc to stop; *Models in effect* with a reset each, *Save*, *Load* (asking about other steps) and *Clear the calibration*, by a path on the engine's computer; the estimated error of the calibration, on frames it was not fitted on (the result line, a table of every target under the model, and the number beside each target on the gaze field), and *Passes of the grid* among the options; the gaze field with the targets, where the eyes look and the points the fit gave; the eyes small; the top bar's *Calibrate* button), **Record / Stop recording** (R) with the participant and session boxes, the elapsed time, the disk check (a chip with the problems on hover, *Record anyway?* when it is red) and the recording's folder, samples and disk in the status bar, settings, events. **Not built:** playing files (local only, SPEC 16.6); everything that needs a pixel's size in mm or the rig's geometry, which the engine doesn't send (the scale bar, the nose side N, the glint search's circle and lights, the 3D eye, the DPI zoom preview); Calibrate's placing the eye model by hand, fitting it from eye movements, the fixations of a file, the cameras' calibration, the background luminance options and the head model's lines.

The engine speaks JSON-RPC over TCP only, so `bridge.py` carries it over WebSocket until the engine
does ([ENGINE-SPEC 9](../../docs/spec/ENGINE-SPEC.md), step 11).

```bash
python3 clients/web/bridge.py --engine 127.0.0.1:9010   # then open http://127.0.0.1:8080/
```

The bridge serves the page, opens one TCP connection to the engine per browser connection, and
refuses a WebSocket from a page of another origin. It listens on `127.0.0.1`: anyone who can reach
it controls the tracker.

The page is plain ES modules, no build step: `rpc.js` (JSON-RPC over a WebSocket), `state.js`
(what the pages share), `app.js` (top bar, tabs), `setup.js`, `cameras.js`, `eyes.js`,
`calibrate.js`, `monitor.js`, `drawer.js` (settings, events), `images.js`. Eye images use the `raw`
format; `vendor/fzstd.mjs` (MIT) decodes the full samples (`sample.js` reads them with `samples.layout`: per instance three common numbers, then the fields in order; an output it can't count is skipped), and `eyeimage.js` draws an eye with its marks and previews.
