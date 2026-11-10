# Building OpenIris 2

You need a C++20 compiler (Visual Studio 2022, Clang 15+, GCC 12+) and CMake 3.24 or later. The
small dependencies (Dear ImGui, ImPlot, GLFW, zstd, nlohmann/json, Asio, Catch2, liblsl) are
downloaded by CMake the first time you configure; they're listed with their hashes in
`cmake/deps.txt`.

To build without internet (or when GitHub's downloads are failing), fetch the archives once with
`scripts/fetch-deps.sh`: it saves them to `.deps-cache`, which CMake then uses.

OpenCV is optional: with it, OpenIris 2 can play video files and use webcams; with its `dnn` and
`calib3d` modules too, the `mediapipe` plugin tracks faces (the Webcam profile). Without it,
everything else works. ONNX Runtime (for the `saccadejs` plugin) downloads itself, prebuilt; the
Spinnaker SDK (for the `spinnaker` plugin, FLIR cameras) is used when it's installed.

## macOS

```bash
brew install cmake ninja opencv   # opencv optional
cmake -S . -B build -G Ninja
cmake --build build
```

Without Homebrew, CMake and Ninja can be installed with `pip install --user cmake ninja`, and a
minimal OpenCV built from source (see below).

## Linux

```bash
sudo apt install cmake ninja-build libgl1-mesa-dev libx11-dev libxrandr-dev libxinerama-dev \
  libxcursor-dev libxi-dev libopencv-dev   # libopencv-dev optional
cmake -S . -B build -G Ninja
cmake --build build
```

## Windows

With Visual Studio 2022 (Desktop development with C++), from a developer prompt:

```bat
cmake -S . -B build -A x64
cmake --build build --config Release
```

For video files, install OpenCV (for example with vcpkg) and pass `-DOpenCV_DIR=...`.

## Plugins

Everything beyond the core is a plugin in `plugins/`, built as a module that every program loads
when it starts ([PLUGINS-SPEC 17](spec/PLUGINS-SPEC.md#17-loading-plugins)): `build/bin/plugins/`
holds `openiris-mediapipe`, `openiris-saccadejs` and `openiris-spinnaker` (`.dylib`, `.dll` or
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

## Running

```bash
open build/bin/OpenIris2.app                # the user interface (macOS; Windows: build\bin\Release\openiris2.exe, Linux: build/bin/openiris2)
open build/bin/OpenIris2.app --args --connect 192.168.1.20:9010   # the interface for an engine on another computer
build/bin/openiris2-bench --seconds 10    # performance targets with synthetic eyes
build/bin/openiris2-process SESSION_DIR   # track a recording again, as fast as possible
build/bin/openiris2-process left.mp4 right.mp4 --output DIR
build/bin/openiris2-convert SESSION_DIR   # camera videos as standard .mkv (FFV1) and .mp4 (H.264)
build/bin/openiris2-render --out DIR --overlay   # frames of the rendered eyes, with their ground truth
ctest --test-dir build --output-on-failure      # the tests
python3 scripts/check-links.py                  # the links in the documentation
```

`openiris2-bench --record DIR` also records, to check that recording keeps up at full rate
(`--video-format mkv` or `mp4` to check recording straight to a standard video).
`openiris2-process` accepts `--settings FILE.json` (from `settings.save` or a profile's values).

Standard video files (`.mkv`, `.mp4`; [file-formats.md](file-formats.md#standard-videos-mkv-and-mp4))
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

On macOS, OpenCV reads videos through AVFoundation; on Linux and Windows it needs FFmpeg
(`-DWITH_FFMPEG=ON` with FFmpeg installed, or a packaged OpenCV that includes it).
