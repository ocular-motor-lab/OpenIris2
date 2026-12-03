# Overnight tidying, 9 to 10 November 2026

Branch `claude/tidy-overnight-0986bc`, 18 commits on `main` (5d88b1d), not pushed and not merged.
Every commit builds with no warnings from our code and passes `ctest` (210 tests; 209 with the
plugins built in).

**In short:** OpenIris 2 is now a small core plus plugins that every program loads when it starts.
Three real plugins moved out of the core: webcam face tracking (`mediapipe`), webcam gaze
(`saccadejs`) and FLIR cameras (`spinnaker`). A computer without the Spinnaker SDK or ONNX Runtime
runs everything else, and the log and About OpenIris 2 say what's missing and why. The live path is as fast as before:
median latency 0.183 ms against 0.182 ms on `main`, a difference within run-to-run noise.

## Contents

1. [What changed](#what-changed)
2. [Decisions, with why and the alternative](#decisions-with-why-and-the-alternative)
3. [How to see it](#how-to-see-it)
4. [What's untested](#whats-untested)
5. [Merging the other branches](#merging-the-other-branches)
6. [Morning questions](#morning-questions)
7. [Left for later](#left-for-later)

## What changed

| Commit | What |
|---|---|
| `bda63e7` | No warnings: the "missing field 'corners'" and `-Wreorder-ctor` ones; the linker's "ignoring duplicate libraries" (two CMake policies). The broken UI-SPEC anchor. A `.pyc` file that was committed by mistake. |
| `d7720a6` | The design, written first: [PLUGINS-SPEC 17](spec/PLUGINS-SPEC.md#17-loading-plugins) "Loading plugins", and [SPEC 12.4](spec/SPEC.md#124-building-and-loading). |
| `3cdeb22` | The loader and the first plugin (Spinnaker). The core becomes a shared library. |
| `e9e50a3` | The `saccadejs` plugin: `eyes.saccadejs` and `gaze.ridge`. The core no longer links ONNX Runtime. |
| `b96ea28` | The `mediapipe` plugin: `face.mediapipe` and `iris.mediapipe`. The core links only OpenCV's basic modules. |
| `5739388` | Saccade and blink detection stay in the core (see the decisions). |
| `f777de6` | `openiris2 --describe`: every plugin and module as JSON, without opening a window. |
| `20f0d7c` | Docs: the README's project layout, building, `plugins/README.md`, a README per plugin, the seven plugins `docs/plugins.md` was missing, and `scripts/check-links.py`. |
| `813ea60` | Recordings list the plugin modules that were loaded (`plugins` in the sidecar). |
| `7e7d033`, `62e4dec` | The four timing tests that failed under load now measure what they mean. |
| `9f52a67` | The webcam gaze profile plots gaze on the screen (`oi/gaze/binocular_screen_point`). |
| `bc7b460` | "milestone 1/2", not "v1/v2", in the latency test's texts; one unused function removed. |
| `3c84a8c` | One line moved in CMake so the rendered-eye branch merges without a conflict. |
| `a8ee008` | The specs: `plugins.describe`'s modules and `engine.describe`'s plugins (ENGINE-SPEC 5.7); setting names as an open question. |
| `e19838f` | This summary (and its last update, the final commit). |
| `09416b4` | About OpenIris 2 lists the engine's plugins, and why any didn't load; Copy includes them. |

### Plugins as modules

- **The rule ([PLUGINS-SPEC 17.1](spec/PLUGINS-SPEC.md#171-what-stays-in-the-core)).** What
  every setup needs stays in the core:
  - the engine;
  - the basic sources: synthetic eyes, video files and sample videos, webcams, recordings;
  - the infrared pupil and glint stages;
  - `head.fixed`, `iris.manual` and `torsion.iris`;
  - the basic calibrations (`gaze.eye_model`, `gaze.poly`, `gaze.gain`, `head.reference`);
  - saccade and blink detection.

  Anything with a heavy or optional dependency is a plugin in `plugins/<name>/`, with its code,
  tests and README.
- **How a plugin registers.** It writes one block, `OI_PLUGIN(name, version, description) { … }`
  ([openiris/plugin.hpp](../src/core/include/interface/openiris/plugin.hpp)). The build turns it into a
  module, `build/bin/plugins/openiris-<name>.dylib` (`.dll`, `.so`). Or, with the CMake option
  `OPENIRIS_BUILTIN_PLUGINS=ON`, into part of the core, as before.
- **Where plugins are looked for**, in this order (the first copy of a plugin wins):
  1. the folders in `$OPENIRIS_PLUGINS`;
  2. next to the program (and next to `OpenIris2.app`, or inside it, in `Contents/PlugIns`);
  3. the user's plugins folder: `~/Library/Application Support/OpenIris2/plugins` on macOS.
- **The checks before any of a module's code runs.** It must have been built:
  - for the same plugin API (an integer);
  - for the same core headers (a fingerprint, so a plugin needn't be rebuilt for every commit,
    only when the headers change);
  - with the same compiler.

  Otherwise it's refused, with the reason in the log and in `plugins.describe`, for example:
  *"built for another version of the core (core fingerprint 0000…, this core e1e0…): rebuild it
  with this version of OpenIris 2"*.
- **Sources can be plugins now** (`SourceRegistry`). A plugin's source gets `source.<name>` and
  `<name>.list` as commands, so `source.spinnaker` and `spinnaker.list` work as before.
  `engine.describe` keeps `"spinnaker"` among the capabilities, so the app is unchanged.
- **Who registered what.** Every stage, calibration, analysis plugin and source records the plugin
  that registered it (`plugin_of()`). `plugins.describe` shows it, and so does the new "From"
  column in `docs/plugins.md`.
- **Errors name what's missing.** When a profile names something no loaded plugin provides, the
  error names the plugins that didn't load and why.
- **One lookup for models** (`model_folders()`, [PLUGINS-SPEC 17.6](spec/PLUGINS-SPEC.md#176-models-next-to-the-program-or-the-plugin)),
  in this order:
  1. `$OPENIRIS_MODELS`;
  2. installed with the program;
  3. next to each plugins folder;
  4. `./models`;
  5. the source tree's `models` folder.

  The source tree's folder is compiled into one file only. The function is the packaging branch's,
  plus step 3.
- **A plugin's own outputs** go in `plugins/<name>/outputs`. The build compiles them into the core
  with `docs/outputs`, so the core can read recordings of them without the plugin.
- **Tests.**
  - A test module is built three ways: as it should be, for another core, and for another plugin
    API. The tests check that the first loads (a stage, a source and an analysis plugin all work
    from it) and that the other two, and a file that isn't a library, are refused with the right
    reason.
  - A plugin's own tests live in its folder; its code is linked into `openiris_tests`, and the
    stages come from the loaded module.

### The four timing tests

Each was made to fail on purpose before being changed: up to six copies at once with the whole
suite running (load average over 300 from the other sessions). Failures logged in other checkouts
were used too.

- **Exposure change.** The real failures were `unpaired == 0` (6 to 99 frames). That count included
  frames lost from load before the exposure change. The test now checks:
  - every frame left unpaired since the change is one whose partner the other camera lost, allowing
    the 64 frames sync may hold per camera;
  - the largest gap is under a quarter of the bug's own jump (about 2 s), not a fixed 100 ms (gaps
    of 108 ms were seen under load).

  It also had a bug of its own: when it failed, the tracker's thread locked a mutex that had
  already been destroyed (the "mutex lock failed" errors).
- **Latency simulation.** It failed by 0.06 to 0.17 ms, comparing medians. Under load the true
  latency spreads over display frames (about 7 ms each), and its median jumps a whole frame. The
  measured median is now compared with the truth's middle half (25th to 75th percentiles). On an
  idle machine that's a single value, so the test is as strict as before. When the loop can't run
  at all (under 200 display updates, against about 400 normally), the test skips and says why, as
  it already did under sanitizers.
- **Slow analysis plugin.** The live path must process over twice what a 20 ms plugin run inline
  would allow. That bound holds however loaded the machine is.
- **Sample videos live.** That the cameras stay in step past the loop's end is already shown by
  frame sets continuing past frame 4500. A few frames dropped when a camera thread is starved are
  now allowed (under 5%).

## Decisions, with why and the alternative

| Decision | Why | Alternative |
|---|---|---|
| The core is a shared library, every function exported (default visibility; `WINDOWS_EXPORT_ALL_SYMBOLS`) | Plugins call the core's classes directly, and all programs and plugins must share one copy of the registries. No export macro on 40 headers, and nothing to forget. | Mark each class `OI_CORE_API`: cleaner exports, but a large edit on every header, conflicts with every branch, and easy to forget. Needed later on Windows if the core passes its 65,535-symbol limit. |
| The plugin is refused unless its core headers match (a hash), not the same commit | A class's layout changes only with the headers, so a plugin needn't be rebuilt for every commit. | The same git commit: simpler, but refuses plugins needlessly. |
| `CommandError` and `LayoutError` defined in the core (an out-of-line destructor) | Once the core was a shared library, a program couldn't catch the core's errors (each library had its own copy of the type; nine tests failed). | Build everything with default visibility: hides the problem instead of fixing it. |
| Saccade and blink detection stay in the core | The engine's default analysis names them. As a module, a missing module would either stop every profile from loading or drop saccade events quietly. They have no dependency. The test module proves analysis plugins work from a module. | `plugins/detection`, with the defaults filtered to what's loaded. |
| Models stay in `models/<plugin>/`, not in each plugin's folder | The same layout in the source and installed (one lookup, no mapping); large binaries with their own licenses, kept apart from code; the packaging branch already installs `models/` as it is. A plugin added to an installed copy brings its models next to it (step 3 of the lookup). | `plugins/<name>/models`, as the brief suggested: more self-contained, but the packaging branch's install rule would silently miss them. |
| The webcam source stays in the core | It uses the same OpenCV module as video files (`videoio`), in the same file; splitting gains nothing yet. | A `webcam` plugin. |
| `gaze.ridge` goes with `eyes.saccadejs` | It's fitted on that network's numbers (it looks up its model files by that name). | A calibration plugin of its own. |
| A plugin's tests compile into `openiris_tests`, with the plugin's code linked in | One test program and one `ctest`, as before. The stages under test still come from the loaded module. | One test program per plugin. |
| Only files named `openiris-*` are loaded from a plugins folder | A plugin's own dependencies (ONNX Runtime) can sit next to it without being loaded as plugins. | Load every library in the folder. |
| Modules are never unloaded | What they register lives as long as the program; unloading risks crashes for no gain. | Unload refused modules: no real gain. |
| `openiris2 --describe` in the app | PLUGINS-SPEC 11.3 promised it; it's how `docs/plugins.md` was checked against the code. | A separate tool. |
| `OPENIRIS_WITH_SPINNAKER` became `OPENIRIS_PLUGIN_SPINNAKER` | One switch per plugin, named the same way (`OPENIRIS_PLUGIN_<NAME>`). | Keep both names. |
| The latency test skips under 200 display updates | The measurement means nothing when the loop doesn't run (the runs that failed had 14 to 27 updates). | Widen its tolerances: that would hide real errors on an idle machine. |
| Setting names unchanged | Renaming changes saved profiles (morning question 2). | Rename now. |
| Data folder unchanged | Never move user data overnight (morning question 1). | |

## How to see it

```bash
cd ~/Documents/GitHub/OpenIris2/.claude/worktrees/tidy-overnight-0986bc
build/bin/OpenIris2.app/Contents/MacOS/OpenIris2 --describe | head -40   # the plugins, and where each came from
ls build/bin/plugins                                                      # the three modules
ctest --test-dir build -j4                                                # 210 tests
python3 scripts/check-links.py                                            # 499 links, none broken
```

The log's first lines list where plugins were looked for and what each module registered. Loading
the three takes about 40 ms (27 of them the Spinnaker SDK's). To see a plugin refused, set
`OPENIRIS_PLUGINS` to a folder holding `build/tests/plugins/modules/openiris-test_wrongcore.dylib`
and start the app: the log says why.

## What's untested

- **Windows.** Not built. Designed for:
  - the core exports all its functions (`WINDOWS_EXPORT_ALL_SYMBOLS`);
  - the modules go in `build\bin\Release\plugins`;
  - `LoadLibraryEx` searches a module's own folder for its DLLs.

  Two risks: the core may pass Windows' limit of 65,535 exported symbols (it instantiates many
  JSON templates), which would need explicit exports; and a debug build of a plugin can't load
  into a release core (the loader refuses it with the reason).
- **Linux.** Not built. Designed for: `dlopen` with `RTLD_NOW | RTLD_LOCAL`, `-Bsymbolic-functions`
  so calls inside the core stay direct, and `../lib/openiris2/plugins` when installed.
- **Packages.** An installed copy has no plugins yet ([packaging](#packaging-claudereverent-sutherland-bcfce7)).
- **Plugins built outside this repository.** Possible (same compiler, same core headers), but there
  is no CMake package for them to find the core with yet. They also can't bring new output types:
  the output types are compiled into the core.
- **The app** was checked by screenshots only: About OpenIris 2 with its plugins (and two test
  modules refused, each with its reason). The webcam gaze profile's new Monitor panel wasn't seen
  with data (that needs a webcam and a calibration).

## Merging the other branches

Each was checked with a trial merge in a throwaway worktree, which was then deleted. The DPI and
packaging merges were also built and tested there. No branch was changed.

### DPI: `claude/dpi-pipeline-1a4a10`

Four files conflict. Three conflict with `main` already: `src/core/config/profiles.cpp`,
`tests/CMakeLists.txt` and `tests/data/golden/samples.tsv`. One comes from this branch:
`docs/plugins.md`. After resolving them, the merge builds with no warnings and passes every test,
once these fixes are made:

1. **`docs/plugins.md`.** Keep this branch's table, which has a "From" column, and add DPI's three
   rows (`glints.p1`, `pupil.hull`, `dpi.p4`) with "core" in it, plus DPI's section.
2. **`profiles.cpp`.** Careful: keeping both sides compiles, but nests "DPI rig" inside "Webcam
   (SaccadeJS)", because the lines between two profiles (`},` `{` `{"openiris2_profile", 1},`)
   are outside the conflict markers. Add them back between the two blocks. The test "the DPI rig
   profile's stages fit together" catches it.
3. **`tests/test_dpi.cpp` and `tests/test_profiles.cpp`** merge without conflict but don't compile.
   They include `openiris/spinnaker.hpp` and call `spinnaker_available()`, which are now inside
   the plugin. Include `openiris/source.hpp` and test
   `SourceRegistry::instance().find("spinnaker") != nullptr` instead.
4. **The golden file.** Regenerate it with
   `OI_UPDATE_GOLDEN=1 build/bin/openiris_tests "processing a fixed recording gives the same samples and events as before"`.
   Only `frame_number` (from `main`) and `settings_version` (DPI's new setting) change.
5. **Later, optionally:** the DPI stages as a plugin, `plugins/dpi`, with `docs/outputs/dpi` as
   `plugins/dpi/outputs/dpi` (morning question 3).

### Packaging: `claude/reverent-sutherland-bcfce7`

Six files conflict, all from this branch. Each resolves by taking this branch's side:

| File | Conflict |
|---|---|
| `app_folders.hpp`, `app_folders.cpp` | Both branches add these files. This branch's is the packaging branch's, plus plugin folders and the models next to them. |
| `src/core/CMakeLists.txt` | The Spinnaker block moved to `plugins/spinnaker`. The weak link to the SDK isn't needed any more: on a computer without the SDK, the module fails to load and the log says so, which is what the weak link was for. |
| `plugins/spinnaker/spinnaker.hpp`, `openiris2-spinnaker.cpp` | Comments and one message. |
| `models/mediapipe/README.md` | One line, about where the models are looked for. |

`spinnaker_source.cpp` merges by itself, bringing the branch's `sdk_loaded()`. It's harmless, and
it can go (the module isn't weakly linked). The packaging branch's model-lookup test merges into
`plugins/mediapipe/tests/test_face.cpp` and passes.

**What doesn't merge by text.** `cmake/Package.cmake` and `cmake/BundleMacApp.cmake` don't know
about plugins. I ran `cmake --install` on the trial merge: the app gets `libopeniris_core.dylib` in
`Contents/Frameworks`, but no `Contents/PlugIns`, no ONNX Runtime and no OpenCV `dnn`. So a package
would run without webcam tracking or SaccadeJS. The packaging branch needs:

1. Install the modules, `openiris-*` from `build/bin/plugins`:
   - macOS: into `OpenIris2.app/Contents/PlugIns`;
   - Windows: into `plugins` next to the exe;
   - Linux: into `lib/openiris2/plugins`.
2. Have the bundler also follow the modules' dependencies (ONNX Runtime, OpenCV `dnn` and
   `calib3d`, Spinnaker when bundled) into `Frameworks`. Give each module the search path
   `@loader_path/../Frameworks`, and sign the modules before the bundle.
3. On Windows and Linux, add the modules to the runtime dependency set.

A stopgap is to build packages with `-DOPENIRIS_BUILTIN_PLUGINS=ON -DOPENIRIS_PLUGIN_SPINNAKER=OFF`:
everything is then in the app, and the bundler as it is finds it all (morning question 4).

### Rendered eyes: `claude/awesome-saha-134e39`

**Merged into `main` on 10 November by its own session** (`35e90df`), as the plugin `rendered` in
`plugins/rendered`; that session reports `main` builds with 224 tests passing. Two things came with it:

- **Tests can't `dynamic_cast` a plugin's source.** The class in the tests and the one in the
  loaded module are separate copies, so its tests recompute a frame's truth from the frame's time.
- **A new pupil first pass** (`pupil.centroid.approx`, a blob detector that ignores eyelashes),
  which changed the golden samples file. Its commit says it costs twice the old first pass.
  Measured with `openiris2-bench`, the median pipeline time went from 0.176-0.178 ms to
  0.180-0.181 ms, and the median latency rose by 2-6 µs (about 2-3%), at load 140-180.

After it, the DPI branch conflicts with `main` again: `plugins/CMakeLists.txt` (both add a plugin to
the list: keep both), `docs/plugins.md` (both add rows), and the golden file (regenerate it). The
tidy and packaging branches still merge without conflicts.

## Morning questions

1. **The data folder.** It's `~/Documents/OpenIris2`, which iCloud syncs on this Mac: large raw
   videos get uploaded, then evicted (replaced by placeholders), and a recording may be read back
   from the cloud. It holds two sessions, `profiles` and `logs` today.
   - **Recommendation:** make the default `~/OpenIris2` on macOS and Linux, and
     `%USERPROFILE%\OpenIris2` on Windows, where OneDrive often syncs Documents too.
   - Where `~/Documents/OpenIris2` already holds sessions, keep using it, so nothing moves. But say
     once, in the log and in Settings, that it's in a synced folder, with a button to choose
     another (`recording.folder`).
   - Never move data automatically.
   - Is `~/OpenIris2` the place you'd want, or somewhere else (an external disk, `/Users/Shared`
     for a lab machine with several accounts)?
2. **Setting names** ([PLUGINS-SPEC 15](spec/PLUGINS-SPEC.md#15-open-questions), question 10).
   - Today:
     - eye stages keep their settings under the slot (`pipeline.pupil.threshold`), which is by
       design (a threshold survives switching stages);
     - frame-set stages under their ID (`pipeline.face.mediapipe.min_score`);
     - calibrations and analysis plugins under short names they pick themselves:
       `calibration.eye.*` is `gaze.eye_model`, `calibration.gaze.*` is `gaze.poly`, and
       `analysis.saccades.*` is `saccades.velocity`.
   - With plugins written separately, two could pick the same name.
   - **Recommendation:** rename them to `calibration.<ID>.*` and `analysis.<ID>.*` once, before
     profiles are shared between labs, translating old names when a profile loads.
3. **DPI and rendered eyes as plugins?**
   - **Recommendation:** yes for DPI (`plugins/dpi`, with its `dpi/` outputs). It's specialized to
     one rig, and it's the first plugin with outputs of its own.
   - Rendered eyes too (`plugins/rendered`): 2,000 lines of ray tracing that only tests and
     validation use. They need no change to the core, since sources can be plugins now.
   - Either is best done by its own session, after merging.
4. **Packages:** should the packaging session carry the plugins in the app (`Contents/PlugIns`,
   recommended: it keeps "add a plugin to an installed copy"), or build packages with the plugins
   built in for now (the stopgap above)?
5. **Windows and Linux:** can someone build this branch on a Windows PC and a Linux machine before
   it's merged? Neither was built tonight.

### The answers (10 November)

1. **Yes: `~/OpenIris2`.** Done:
   - the default is `~/OpenIris2`, and a computer whose `~/Documents/OpenIris2` holds sessions or
     profiles keeps it (this Mac does);
   - a recordings folder that a cloud service syncs is reported once in the log, and in Settings ·
     Recording, with a "Record in ~/OpenIris2" button;
   - the app now remembers the folders chosen on its computer (before, `recording.folder` was
     forgotten at every start).

   [SPEC 19.1](spec/SPEC.md#191-log).
2. **Yes: settings named after their plugin.** Done:
   - `calibration.gaze.eye_model.*`, `calibration.gaze.poly.*`, `calibration.gaze.gain.*`,
     `calibration.gaze.ridge.*`, `calibration.head.reference.*`, `analysis.saccades.velocity.*`,
     `analysis.blinks.status.*`: each plugin declares under the prefix it's given;
   - the 31 old names still work, in profiles, recordings and commands;
   - Settings labels each of these sections with its plugin.

   [PLUGINS-SPEC 17.7](spec/PLUGINS-SPEC.md#177-when-a-plugin-is-missing).
3. **Yes: DPI and rendered eyes as plugins.** Sent to the DPI and rendered-eye sessions, with how.
4. **Plugins added at run time to installed copies.** Sent to the packaging session: the package
   carries the modules, and the user's plugins folder keeps working.
5. **Windows soon, Linux later**, by you.

## Left for later

- **Help** could say, for a plugin that isn't loaded, which module would provide it (today About
  lists the modules, and errors name the ones that didn't load).
- **Plugins built outside this repository** need an installed CMake package to build against, and
  a way to register output types at run time if they bring new ones.
- **Windows' symbol limit:** explicit exports if the core passes it.
- **`docs/plugins.md`** could be generated from `openiris2 --describe`. It was checked against it
  by hand tonight: the settings match, and seven plugins were missing.
- **The CI workflow** in `.github` still describes Windows, Linux and macOS builds. It's switched
  off, and doesn't know about `OPENIRIS_BUILTIN_PLUGINS`; a second job with it on would test both
  ways.
