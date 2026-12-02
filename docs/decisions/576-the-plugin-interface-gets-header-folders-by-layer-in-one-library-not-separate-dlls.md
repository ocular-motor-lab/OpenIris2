# D576. The plugin interface gets header folders by layer, in one library; no separate DLLs

- **Date:** 2026-12-01
- **Who:** the PI (#100)
- **Spec:** [PLUGINS-SPEC 22.2](../spec/PLUGINS-SPEC.md#222-the-plugin-sdk), [PLUGINS-SPEC 22.10](../spec/PLUGINS-SPEC.md#2210-whats-left-to-build)
- **Revises:** [D575](575-the-plugin-interface-is-a-list-of-headers-the-sdk-carries-and-the-fingerprint-hashes-only-those.md) (the list file becomes the folders)

## The question

After D575 made the plugin interface a list of 61 headers, the PI found it large and asked how the headers map to libraries (one DLL, or a set of headers for each).

## What was measured (2026-12-01)

- **One library today:** `openiris_core` holds the code of all 80 headers; the folders of `src/core` organize source only; the headers are in one flat folder. A plugin module needs 16 functions of the core (the example's two steps) and exports two C functions.
- **The interface by layer:** a plugin with no calibration needs 22 headers (46 for the modules of all shipped plugins; 15 more, `tracker.hpp` and what it pulls in with the rendered eyes, are public only for test and tool programs). The 22 headers' code is in six folders of `src/core` (`engine`, `config`, `plugins`, `base`, `eye_model`, `output`), seven have no `.cpp`, so no folder is a layer yet. No single include can be cut to shrink the set (the best saves one header), and `pipeline.hpp` and `settings.hpp` pull in `eye_model.hpp`, `rig.hpp`, `geometry.hpp` and `frameset.hpp`.
- **Churn:** six headers carry the changes among the 46 (`source`, `eye_model`, `output_store`, `calibration`, `settings`, `rig`: 21 to 27 commits each since 2026-11-20); `tracker.hpp`, the most edited (37), is engine-side.

## The decision

**Organize the headers into folders by layer, in the one library** (the PI first said at the 0.6 build-out, then "we can start now") (for example an interface folder and an engine folder under `openiris/`); the list file of D575 becomes the folder, the fingerprint hashes the interface folder, and the engine-side headers (the 15) are installed for test programs and left out of the fingerprint. **No separate DLLs:** nothing needs them yet (one copy of the registries, the log and the settings in the process is why the core is one shared library, [PLUGINS-SPEC 17.2](../spec/PLUGINS-SPEC.md#172-built-as-modules-or-built-in)); the first thing that could is Windows's limit of 65,535 exported symbols (17.9), not yet measured. *Not taken:* a layered set of libraries (an interface library, one for the eye model and calibration, one for the engine): the same cleanup of includes comes first (#11) and it buys nothing until a plugin has to run without the engine or the limit is reached.

## Built (2026-12-01, "we can start now")

The folders: `src/core/include/{interface,engine,internal}/openiris` (46, 15 and 19 headers), each an include root that keeps the `openiris/` prefix, so no `#include` in the code changed. A plugin's own code (`openiris_core_api`) sees the interface alone. The fingerprint hashes the interface folder; the SDK installs it in `include/openiris` and the engine in `include/engine/openiris` (the target `OpenIris2::engine`, for a program that runs the engine or a check of a plugin); `scripts/check-public-headers.py` and the SDK's test keep the layers. **Not built:** `pipeline.hpp` and `settings.hpp` pulling in less, the patch-release rule and its test, the freeze of the six headers.
