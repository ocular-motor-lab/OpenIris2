# D575. The plugin interface is a list of headers: the SDK carries, and the fingerprint hashes, only those

- **Date:** 2026-12-01
- **Who:** the PI (#100), after asking which headers are the plugin interface and wanting to see it before deciding more
- **Spec:** [PLUGINS-SPEC 17.4](../spec/PLUGINS-SPEC.md#174-built-for-this-core-or-refused), [PLUGINS-SPEC 22.2](../spec/PLUGINS-SPEC.md#222-the-plugin-sdk)
- **Follows:** [D116](116-plugin-interface-favors-performance.md), [D569](569-the-plugin-sdk-is-an-installed-tree-and-an-archive-any-xcode-will-do.md)

Revised by [D576](576-the-plugin-interface-gets-header-folders-by-layer-in-one-library-not-separate-dlls.md): the list file became three folders of headers (`interface`, `engine`, `internal`) and the fingerprint hashes the interface folder alone.

## What was found

Before this, all 80 headers of `src/core/include/openiris` were installed in the SDK and hashed into the core fingerprint: none was marked as the plugin interface. Measured on 2026-12-01 (each plugin's sources, with what their headers include):

- a plugin with no calibration (events, smoothing, the example) includes 20 to 21 of the 83 headers (80 and the 3 generated); DPI, SAM, webcam, OMLab and Varjo 30 to 36; Spinnaker 44; the eight shipped plugins together 62 (59 of the source headers);
- 21 headers no shipped plugin includes (the rendered eyes among them, installed on purpose for a plugin's tests);
- since 2026-11-20, 116 of 259 commits touched a public header, and **only 7 touched only headers no shipped plugin uses**: the rebuilds plugins are forced into come from the shared headers, not from the ones left out.

## The decision

1. **The interface is a list:** `src/core/include/public_headers.txt`, a header a line with what it is, in groups. The SDK installs those headers, and the fingerprint hashes those and the generated output types. A header not on it is the core's own: a plugin cannot include it (the SDK does not carry it), and changing it does not break plugins.
2. **First contents:** the closure of what the shipped plugins include (each header and what it includes), plus the rendered eyes and their surfaces for plugins' tests: 61 headers; 19 stay the core's (`slip`, `monitor`, `latency`, `calibration_grid`, `eye_model_fit`, the `iris_*`…).
3. **The list is closed and used:** `scripts/check-public-headers.py` (a quick test) fails if a listed header includes an unlisted one, if the list names a header that is not there, or if a plugin of this repository (outside its tests, and the example) includes an unlisted one. The kit test's compile of every installed header covers the same from the SDK's side.
4. **Not decided, and not implied:** that any of the 61 is kept the same between versions (D116 stands: rebuild for each version); whether to make the interface smaller by splitting headers (the closure is what a plugin pulls in, so a small interface needs the headers cut apart, issue #11's kind of work); a rule that a patch release leaves the list's headers untouched, and a test of it against the tagged release. Those come at the 0.6 build-out, with the freeze.
