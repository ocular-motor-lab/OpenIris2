# Building OpenIris 2

You need a C++20 compiler (Visual Studio 2022, Clang 15+, GCC 12+) and CMake 3.24 or later. The
small dependencies (Dear ImGui, ImPlot, GLFW, nativefiledialog-extended, zstd, nlohmann/json, Asio,
Catch2, liblsl) are downloaded by CMake the first time you configure; they're listed with their
hashes in `cmake/deps.txt`.

To build without internet (or when GitHub's downloads are failing), fetch the archives once with
`scripts/fetch-deps.sh`: it saves them to `.deps-cache`, which CMake then uses.

OpenCV is optional: with it, OpenIris 2 can play video files and use webcams; with its `dnn` and
`calib3d` modules too, the `webcam` plugin tracks faces (the "Webcam (MediaPipe)" profile). Without it,
everything else works. ONNX Runtime (for the `webcam` plugin's SaccadeJS) downloads itself, prebuilt; the
Spinnaker SDK (for the `spinnaker` plugin, Teledyne cameras) is used when it's installed, and so is
Varjo's Native SDK on Windows (for the `varjo` plugin to drive a headset: `OPENIRIS_VARJO_SDK_DIR`;
without it the plugin has its simulated headset only).

## macOS

```bash
brew install cmake ninja opencv   # opencv optional
cmake -S . -B build -G Ninja
cmake --build build
```

Without Homebrew, CMake and Ninja can be installed with `pip install --user cmake ninja`, and a
minimal OpenCV built from source (see below).

**In a folder iCloud Drive syncs** (Desktop and Documents, when "Desktop & Documents Folders" is
on): build in `build.nosync`, which iCloud doesn't upload, with `build` as a link to it so every
command here stays the same. Otherwise iCloud uploads every build's hundreds of megabytes and
leaves conflict copies (`build 2.ninja`, `libopeniris_imgui 2.a`). Better still, keep the whole
repository out of iCloud: it syncs `.git` too, and leaves copies there (`.git/index 2`).

**The first launch after a build can take minutes:** macOS checks every new program and library
the first time it opens (measured 2026-11-11 on this machine: 2 to 5 minutes, inside iCloud or
not); later launches take seconds. Giving the program that starts it Developer Tools access
(System Settings, Privacy & Security, Developer Tools) may avoid it; not tried yet.

```bash
cmake -S . -B build.nosync -G Ninja
ln -s build.nosync build
cmake --build build
```

## Linux

```bash
sudo apt install cmake ninja-build libgl1-mesa-dev libx11-dev libxrandr-dev libxinerama-dev \
  libxcursor-dev libxi-dev libopencv-dev libgtk-3-dev   # libopencv-dev and libgtk-3-dev optional
cmake -S . -B build -G Ninja
cmake --build build
```

Without GTK 3 the app has no dialogs to choose a folder or a file: paths are typed or dropped.

## Windows

With Visual Studio 2022 (Desktop development with C++), from a developer prompt:

```bat
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
```

A target's files compile in parallel (`/MP`, set in `CMakeLists.txt`), and `--parallel` builds
several targets at once. Without `/MP`, Visual Studio compiles a target's files one at a time: on a
16-thread Xeon the core took 487 s to rebuild, 125 s with it. Building only what you need is faster
still: `--target openiris2` is the app with its plugins, without the tests.

For video files, install OpenCV (for example with vcpkg) and pass `-DOpenCV_DIR=...`.

## Plugins

Everything beyond the core is a plugin in `plugins/`, built as a module that every program loads
when it starts ([PLUGINS-SPEC 17](spec/PLUGINS-SPEC.md#17-loading-plugins)): `build/bin/plugins/`
holds `openiris-webcam`, `openiris-spinnaker`, `openiris-varjo` and the others (`.dylib`, `.dll` or
`.so`), and the core is a shared library the programs and the plugins share. The log says which
plugins were found, which loaded, and why one didn't; so does `openiris2 --describe` (on macOS,
`build/bin/OpenIris2.app/Contents/MacOS/OpenIris2 --describe`).

| CMake option | |
|---|---|
| `OPENIRIS_PLUGIN_<NAME>=OFF` | Leaves a plugin out (`OPENIRIS_PLUGIN_SPINNAKER=OFF`). A plugin also leaves itself out when its dependency isn't found, and CMake says so. |
| `OPENIRIS_BUILTIN_PLUGINS=ON` | Builds the plugins into the core (a static library, as before) instead: each program is then one file, and loads no modules. |
| `OPENIRIS_WITH_OPENCV`, `OPENIRIS_WITH_ONNXRUNTIME`, `OPENIRIS_WITH_LSL` | Whether to use OpenCV, download ONNX Runtime, build the LSL bridge. |

A module runs only with the core it was built with: same plugin API, same core headers, same
compiler. Building plugins in this repository always gives that; a module left from an older build
is refused, with the reason in the log. Plugins are looked for in `OPENIRIS_PLUGINS` (folders
separated by `:`, `;` on Windows), next to the program (and next to `OpenIris2.app`), then in the
user's plugins folder (`~/Library/Application Support/OpenIris2/plugins` on macOS,
`%LOCALAPPDATA%\OpenIris2\plugins` on Windows, `~/.local/share/openiris2/plugins` on Linux).

On Windows (not built yet), the modules go to `build\bin\Release\plugins`, next to the programs
and `openiris_core.dll`; a module's own folder is searched for the libraries it needs.

Configuring removes from the build's plugins folder any module this build doesn't make (a plugin
left out, or one that left this repository), so it can't load in place of the one you mean.

### A plugin built outside OpenIris 2

A build makes the **plugin SDK** ([PLUGINS-SPEC 22](spec/PLUGINS-SPEC.md#22-plugins-built-outside-openiris-2)):
the headers, the core to link against, ONNX Runtime, the output generator and the CMake package, in a
tree that can be moved. It is the install component `OpenIris2_sdk`, and the target `sdk_package`
zips it (`build/OpenIris2-sdk-<version>-<platform>.zip`, with its SHA-256, to attach to the release
beside the app's package):

```bash
cmake --install build --component OpenIris2_sdk --prefix ~/openiris2-sdk
cmake --build build --target sdk_package
```

A project in another repository builds a plugin for that OpenIris 2 with

```cmake
find_package(OpenIris2 REQUIRED)    # -DCMAKE_PREFIX_PATH=~/openiris2-sdk
openiris2_add_plugin(myplugin ENTRY plugin.cpp SOURCES stages.cpp DESCRIPTION "One line")
```

the same recipe as the plugins here ([cmake/OpenIris2Plugin.cmake](../cmake/OpenIris2Plugin.cmake)):
its `outputs/` and `profiles/` folders, if it has them, go in its module. It must use the same
compiler as the build (CMake stops otherwise; Apple's, any Xcode). `cmake --install` puts the module in the user's
plugins folder, where the app finds it, under *Added on this computer* in Settings · Plugins.
Rebuild it whenever OpenIris 2's headers change: until then it's refused, and the log says why.
The example plugin, [tests/kit/example](../tests/kit/example/CMakeLists.txt), is also in the SDK
(`share/openiris2/example`) and is built against an installed, moved SDK and loaded by a test. The
author's guide is the [SDK manual](manual/sdk/README.md).

## Running

```bash
open build/bin/OpenIris2.app                # the user interface (macOS; Windows: build\bin\Release\openiris2.exe, Linux: build/bin/openiris2)
open build/bin/OpenIris2.app --args --connect 192.168.1.20:9010   # the interface for an engine on another computer
build/bin/openiris2-bench --seconds 10    # performance targets with synthetic eyes
build/bin/openiris2-bench --profile "Simple synthetic eyes, five cameras, 500 Hz"   # a profile, live
build/bin/openiris2-process SESSION_DIR   # track a recording again, as fast as possible
build/bin/openiris2-process left.mp4 right.mp4 --output DIR
build/bin/openiris2-convert SESSION_DIR   # camera videos as standard .mkv (FFV1) and .mp4 (H.264)
build/bin/openiris2-render --out DIR --overlay   # frames of the rendered eyes, with their ground truth (--model simple)
build/bin/openiris2-render --eye-model-figure docs/images/eye-model.svg   # the eye model's figure, from the code's numbers
build/bin/openiris2-render --portrait eyes.pgm --population mouse   # a kind of eye, both eyes from the front, as the Eye model tab draws it
ctest --test-dir build --output-on-failure      # the tests
python3 scripts/check-links.py                  # the links in the documentation
```

`openiris2-bench --record DIR` also records, to check that recording keeps up at full rate
(`--video-format mkv` or `mp4` to check recording straight to a standard video).
`openiris2-process` accepts `--settings FILE.json` (from `settings.save` or a profile's values).

Standard video files (`.mkv`, `.mp4`; [file-formats.md](file-formats.md#standard-videos-avi-mkv-and-mp4))
are written by the **ffmpeg** program, 5.1 or later, which OpenIris runs but doesn't include:
`brew install ffmpeg` (macOS), `winget install ffmpeg` (Windows), the `ffmpeg` package (Linux). It's
looked for in `OPENIRIS_FFMPEG`, next to the OpenIris programs, on the `PATH`, then where those
installers put it. Without it everything else works, and the tests that need it are skipped.

Each run writes a log to `~/OpenIris2/logs/` (spec 19.1; `~/Documents/OpenIris2/logs/` on a
computer that used that folder before): errors, commands, state
changes and, after a crash, a crash report with a backtrace. Send the newest file along with any
bug report.

The app opens without a terminal window: on macOS it's an app bundle with the OpenIris icon,
which asks for camera access in its own name; on Windows it's a GUI program. Its messages go to the
log. To pass it options, run the program inside the bundle on macOS,
`build/bin/OpenIris2.app/Contents/MacOS/OpenIris2 --smoke 5`; on Windows its printed output isn't
shown, so read the log.

`openiris2 --smoke 5 --screenshot out.ppm` starts tracking synthetic eyes, quits after 5 s, prints
the engine's statistics and saves a screenshot: a quick check that the whole application works.

`--frames DIR` saves a picture of the window every 1/12 s instead (`--frame-rate`; `--frames-from` skips the first seconds of tracking); the manual's movies are made from them
([docs/manual/README.md](manual/README.md#media-movies-and-gifs)).

## Packages: running on another computer

A build only runs on the computer that built it: the app finds OpenCV, ONNX Runtime and the models
where they are on that computer. To run OpenIris 2 elsewhere without building it there, make a copy
that carries what it needs:

```bash
cmake --install build --component OpenIris2 --prefix ~/Desktop/OpenIris2-copy   # a folder
cmake --build build --target package    # the same, zipped: build/OpenIris2-<version>-<platform>.zip
```

(`--component OpenIris2` leaves out the headers and static libraries that the downloaded
dependencies would install too. The rules are in `cmake/Package.cmake`.)

The copy has the app, its plugin modules (`openiris-webcam`, `openiris-spinnaker` and the others:
[Plugins](#plugins)), the libraries they use (the core, OpenCV, ONNX Runtime,
and the libraries those use), the learned models (`models/`) and the licenses (OpenIris 2's own and the
third parties'). It runs
from any folder: the app looks for its plugins and models next to itself before anywhere else
(`$OPENIRIS_PLUGINS` and `$OPENIRIS_MODELS` still come first). The command-line tools
(`openiris2-process` and the others) aren't included.

### macOS

`OpenIris2.app`, with the plugins in `Contents/PlugIns`, the libraries in `Contents/Frameworks`,
and the models and licenses in `Contents/Resources`. The install step (`cmake/BundleMacApp.cmake`)
copies the libraries that the app and the plugins load, points them all at those copies
(`@executable_path/../Frameworks` for the app, `@loader_path/../Frameworks` for the plugins:
nothing on this computer), and signs it all again, ad hoc. It prints each library it copies and the
oldest macOS the copy runs on.

- **The oldest macOS.** Every program and library records the oldest macOS it runs on, which by
  default is the macOS of the computer that built it. The install sets the app's minimum to the
  newest of these, so a copy built on macOS 27.2 opens only on 27.2 or later. For older Macs, use a
  build folder configured with `-DCMAKE_OSX_DEPLOYMENT_TARGET=14.0`, and an OpenCV built the same
  way (add that option to its `cmake` command, below). ONNX Runtime and the Spinnaker SDK need
  macOS 14. If a library still needs a newer macOS, the install says which.
- **Opening it on the other Mac.** The copy is signed ad hoc, not with an Apple developer ID, so
  when it arrives by download, AirDrop or email macOS refuses to open it the first time. Allow it
  once in System Settings → Privacy & Security ("Open Anyway"), or clear the quarantine:
  `xattr -dr com.apple.quarantine /Applications/OpenIris2.app`. A copy made with a USB drive
  usually isn't quarantined. macOS asks again for camera access, as for every new build.
- **FLIR cameras (Spinnaker).** Teledyne's SDK is proprietary. Its
  [license agreement](https://www.teledynevisionsolutions.com/globalassets/support/iis/knowledge-base/flir-spinnaker-sdk-eula-2018.pdf)
  (the 2018 text; FLIR may change it, and the installer shows the one that applies) allows using
  the SDK only with FLIR cameras you own, and copying it only for backups. It doesn't allow giving
  it to anyone else (sections 1 and 3). Its libraries may be passed on only under "Additional OEM
  Rights" (section 4):
  - by an original equipment manufacturer, inside its own product;
  - only the `.dll` and `.so` files (Windows and Linux; macOS libraries aren't listed);
  - for use with FLIR cameras only, with FLIR's notices;
  - forbidding anyone who receives them to pass them on.

  So packages leave the SDK out, and each computer with FLIR cameras installs it, accepting the
  agreement there (`docs/hardware.md`). The spinnaker plugin is in the copy all the same: on a
  computer without the SDK it doesn't load, the rest works, and About OpenIris 2 and the log say
  why.
  `-DOPENIRIS_BUNDLE_SPINNAKER=ON` copies the SDK's libraries into the app anyway, with their
  licenses and FLIR's notices; libusb and libomp come along from Homebrew. Use it only if the
  agreement allows it for you, and don't give such a copy to anyone else. It has been tested
  without a camera only.

### Windows (not tested yet)

A folder with `openiris2.exe`, `plugins\` with the plugin modules, `models\`, `licenses\` and, next
to the program:

- `openiris_core.dll`, and the DLLs that the program and the plugins load (looked for next to the
  libraries they link, such as OpenCV's and ONNX Runtime's), which the plugin loader finds there
  too;
- OpenCV's FFmpeg plugin (`opencv_videoio_ffmpeg*.dll`, which OpenCV loads by name to read videos);
- the Visual C++ runtime.

Spinnaker: as on macOS, the SDK stays out, and without it the spinnaker plugin doesn't load
(`-DOPENIRIS_BUNDLE_SPINNAKER=ON` copies its DLLs in, only if its license agreement allows it for
you).

Varjo: built with Varjo's Native SDK (`-DOPENIRIS_VARJO_SDK_DIR=...`), the varjo plugin drives a
headset, and needs Varjo's `VarjoLib.dll` to load. The SDK is Varjo's and its terms weren't checked
here, so the package leaves the DLL out: put the one from the SDK (its `bin` folder) next to
`openiris2.exe`. `-DOPENIRIS_BUNDLE_VARJO=ON` copies it in, only if Varjo's terms allow passing it
on.

**The SDK** (above) is made on Windows by the same rules, `cmake --build build --config Release --target
sdk_package`: `OpenIris2-sdk-<version>-windows-x64.zip`, with the core's DLL in `bin` and its import library
`openiris_core.lib` in `lib`, and a plugin is built against it in Release. Nothing of it has been run on
Windows, and the workflow below does not build it.

**Built on GitHub, by hand.** The workflow *Windows package* (`.github/workflows/windows-package.yml`)
runs only when started (Actions → Windows package → Run workflow, or `gh workflow run
windows-package.yml`), never on a push: it builds on Windows with Varjo's SDK, runs the tests, and
leaves `OpenIris2-<version>-windows-x64.zip` as the run's artifact (`gh run download`), kept 14
days. Varjo's SDK comes from a release of the repository (private), a `.zip` asset: `gh release
create varjo-sdk --prerelease --title "Varjo SDK (Windows build)" --notes "For the Windows package"
<the SDK's zip>`. Its inputs: the release's tag (empty: no SDK, simulated headset only), whether to
bundle `VarjoLib.dll`, and whether to run the tests. Without OpenCV on the build machine, the
package has no video files or webcams (none are needed for the headset).

### Linux (not tested yet)

`bin/openiris2`, `lib/` with the core and the libraries that don't come from the distribution (an
OpenCV built in `~/.local`, ONNX Runtime), `lib/openiris2/plugins`, `share/openiris2/models` and
`share/openiris2/licenses`. The program finds `lib/` through its run path (`$ORIGIN/../lib`), and
the plugins through theirs (`$ORIGIN/../..`). Libraries from the distribution (`/usr/lib`:
OpenCV from apt, OpenGL, X11, the C++ runtime) aren't copied: install the same packages on the
other computer, which should run the same distribution and version (or newer). Spinnaker: as on
Windows.

### Adding a plugin to an installed copy

Put the module (`openiris-<name>.dylib`, `.dll` or `.so`) in the user's plugins folder
([Plugins](#plugins)), and its models, if it has any, in `models/<name>/` there. It's loaded the
next time the app starts, after the app's own plugins: a module with the name of one the app
already has isn't loaded. It must be built for the same OpenIris 2 (the same core and compiler):
otherwise it's refused, and About OpenIris 2 and the log say why. On macOS, a module changed after
it was built (with `install_name_tool`, say) must be signed again (`codesign --force --sign - FILE`),
and one that arrived by download or AirDrop must have its quarantine cleared, like the app
(`xattr -d com.apple.quarantine FILE`).

A module from another copy's `Contents/PlugIns` (or `plugins`), or from a build folder of the same
version (`build/bin/plugins`), works as it is: it uses the core the app has already loaded.

### Checking a copy

```bash
cd ~/Desktop/OpenIris2-copy
otool -L OpenIris2.app/Contents/MacOS/OpenIris2 OpenIris2.app/Contents/PlugIns/* OpenIris2.app/Contents/Frameworks/*
OpenIris2.app/Contents/MacOS/OpenIris2 --describe | head -40
OpenIris2.app/Contents/MacOS/OpenIris2 --smoke 5
DYLD_PRINT_LIBRARIES=1 OpenIris2.app/Contents/MacOS/OpenIris2 --smoke 1 2>&1 >/dev/null | grep -v /System/
```

`otool -L` should list only `@rpath/…` libraries, macOS's own (`/usr/lib`, `/System`) and, unless
it's bundled, the Spinnaker SDK's `/usr/local/lib/libSpinnaker.4.dylib` (for the spinnaker
plugin). `--describe` lists the plugins and where each was loaded from: `Contents/PlugIns`.
`DYLD_PRINT_LIBRARIES` lists every library as it loads: the core, OpenCV and ONNX Runtime should
come from inside the app. (On Linux, `ldd bin/openiris2 lib/openiris2/plugins/*`; on Windows,
`dumpbin /dependents openiris2.exe plugins\*.dll`.)

## Real-time tips

For the lowest, steadiest latency on a lab machine:

- Exclude the data folder from indexing (Spotlight on macOS, Windows Search): indexers wake up on
  every recorded file and compete for the CPU. While measuring on the reference machine, background
  indexing at about 180% CPU raised the 99.9th-percentile latency from about 0.25 ms to 1–3 ms.
- Keep the machine on power, with sleep and screen savers off.
- Close other heavy applications. The live threads spin briefly while waiting for frames
  (`engine.live_spin`), which needs a few free cores; with fewer than 6 cores OpenIris 2 doesn't
  spin.

## Sanitizers

The tests also run under ThreadSanitizer (data races) and AddressSanitizer + UBSan (memory errors,
undefined behavior); the CI workflow ran them on Linux (it's switched off for now). Locally:

```bash
cmake -S . -B build-tsan -G Ninja -DOPENIRIS_BUILD_APP=OFF -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_CXX_FLAGS=-fsanitize=thread -DCMAKE_C_FLAGS=-fsanitize=thread -DCMAKE_EXE_LINKER_FLAGS=-fsanitize=thread
cmake --build build-tsan
OI_TEST_TIME_SCALE=15 ctest --test-dir build-tsan --output-on-failure
```

`OI_TEST_TIME_SCALE` stretches the tests' time limits for slow builds and slow machines.

## Running the tests

Two sets (`tests/CMakeLists.txt`). The **quick** set is for before every commit; the **full** set,
which is every test, for before a merge.

```bash
ctest --test-dir build -L quick -j8     # the quick set
ctest --test-dir build -j8              # every test
```

The quick set is every test that is none of: tagged `[rendered]`, tagged `[realtime]`, tagged
`[slow]`, the manual's examples, the plugin SDK's test. Those make the rest, labeled `full`:

- `[rendered]` ray trace on every core, and `[realtime]` check something in real time (frames per
  second, a calibration's settling and collecting) and would otherwise measure how busy the machine
  is rather than the code: each of these runs alone, with the machine to itself.
- `[slow]` takes over about 3 s on its own (a calibration in real time, the demo videos tracked
  through): it runs beside the others, and is only not in the quick set.

A new test that traces rendered eyes or checks real time gets its tag; one that takes over 3 s gets
`[slow]`. Elsewhere, a test's time limit only bounds a failure: make it generous, so a busy moment
doesn't look like one.

## A minimal OpenCV from source

Only the modules OpenIris 2 uses. `dnn` and `calib3d` (and the modules they need) are for face
tracking with a webcam; leave them out of `BUILD_LIST` for video files only.

```bash
git clone --depth 1 --branch 4.10.0 https://github.com/opencv/opencv.git
cmake -S opencv -B opencv-build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=$HOME/.local/opencv \
  -DBUILD_LIST=core,imgproc,imgcodecs,videoio,dnn,calib3d,features2d,flann \
  -DBUILD_TESTS=OFF -DBUILD_PERF_TESTS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_opencv_apps=OFF \
  -DWITH_IPP=OFF -DWITH_ITT=OFF -DWITH_PROTOBUF=ON -DBUILD_PROTOBUF=ON -DOPENCV_DNN_OPENCL=OFF
cmake --build opencv-build && cmake --install opencv-build
cmake -S . -B build -DOpenCV_DIR=$HOME/.local/opencv/lib/cmake/opencv4
```

For a copy of OpenIris 2 that runs on older Macs (Packages, above), add
`-DCMAKE_OSX_DEPLOYMENT_TARGET=14.0` to the first `cmake` command (and use another install prefix,
so the two builds don't mix).

On macOS, OpenCV reads videos through AVFoundation; on Linux and Windows it needs FFmpeg
(`-DWITH_FFMPEG=ON` with FFmpeg installed, or a packaged OpenCV that includes it).
