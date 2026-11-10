# Building OpenIris 2

You need a C++20 compiler (Visual Studio 2022, Clang 15+, GCC 12+) and CMake 3.24 or later. The
small dependencies (Dear ImGui, ImPlot, GLFW, zstd, nlohmann/json, Asio, Catch2, liblsl) are
downloaded by CMake the first time you configure; they're listed with their hashes in
`cmake/deps.txt`.

To build without internet (or when GitHub's downloads are failing), fetch the archives once with
`scripts/fetch-deps.sh`: it saves them to `.deps-cache`, which CMake then uses.

OpenCV is optional: with it, OpenIris 2 can play video files and use webcams; with its `dnn` and
`calib3d` modules too, it tracks faces (the Webcam profile). Without it, everything else works.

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

## Running

```bash
open build/bin/OpenIris2.app                # the user interface (macOS; Windows: build\bin\Release\openiris2.exe, Linux: build/bin/openiris2)
open build/bin/OpenIris2.app --args --connect 192.168.1.20:9010   # the interface for an engine on another computer
build/bin/openiris2-bench --seconds 10    # performance targets with synthetic eyes
build/bin/openiris2-process SESSION_DIR   # track a recording again, as fast as possible
build/bin/openiris2-process left.mp4 right.mp4 --output DIR
ctest --test-dir build --output-on-failure      # the tests
```

`openiris2-bench --record DIR` also records, to check that recording keeps up at full rate.
`openiris2-process` accepts `--settings FILE.json` (from `settings.save` or a profile's values).

Each run writes a log to `~/Documents/OpenIris2/logs/` (spec 19.1): errors, commands, state
changes and, after a crash, a crash report with a backtrace. Send the newest file along with any
bug report.

The app opens without a terminal window: on macOS it's an app bundle with the OpenIris icon,
which asks for camera access in its own name; on Windows it's a GUI program. Its messages go to the
log. To pass it options, run the program inside the bundle on macOS,
`build/bin/OpenIris2.app/Contents/MacOS/OpenIris2 --smoke 5`; on Windows its printed output isn't
shown, so read the log.

`openiris2 --smoke 5 --screenshot out.ppm` starts tracking synthetic eyes, quits after 5 s, prints
the engine's statistics and saves a screenshot: a quick check that the whole application works.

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

The copy has the app, the libraries it uses (OpenCV, ONNX Runtime, and the libraries those use),
the learned models (`models/`) and the third-party licenses. It runs from any folder: the app looks
for the models next to itself before anywhere else (`$OPENIRIS_MODELS` still comes first). The
command-line tools (`openiris2-process` and the others) aren't included.

### macOS

`OpenIris2.app`, with the libraries in `Contents/Frameworks` and the models and licenses in
`Contents/Resources`. The install step (`cmake/BundleMacApp.cmake`) copies the libraries, points
the app and the libraries at those copies (`@executable_path/../Frameworks`, nothing on this
computer), and signs it all again, ad hoc. It prints each library it copies and the oldest macOS
the copy runs on.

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
  agreement there (`docs/hardware.md`). OpenIris 2 links it weakly on macOS: the copy runs
  without it, and choosing the FLIR source says the SDK is missing.
  `-DOPENIRIS_BUNDLE_SPINNAKER=ON` copies the SDK's libraries into the app anyway, with their
  licenses and FLIR's notices; libusb and libomp come along from Homebrew. Use it only if the
  agreement allows it for you, and don't give such a copy to anyone else. It has been tested
  without a camera only.

### Windows (not tested yet)

A folder with `openiris2.exe` and next to it: the DLLs it loads (looked for next to the libraries
it links, such as OpenCV's and ONNX Runtime's), OpenCV's FFmpeg plugin
(`opencv_videoio_ffmpeg*.dll`, which OpenCV loads by name to read videos), the Visual C++ runtime,
`models\` and `licenses\`. `Spinnaker_v140.dll` is linked normally, so a build with Spinnaker
doesn't start on a computer without the SDK: install the SDK there (or copy it in with
`-DOPENIRIS_BUNDLE_SPINNAKER=ON`, only if its license agreement allows it for you: see macOS,
above), or build with `-DOPENIRIS_WITH_SPINNAKER=OFF`.

### Linux (not tested yet)

`bin/openiris2`, `lib/` with the libraries that don't come from the distribution (an OpenCV built
in `~/.local`, ONNX Runtime), `share/openiris2/models` and `share/openiris2/licenses`. The program
finds `lib/` through its run path (`$ORIGIN/../lib`). Libraries from the distribution (`/usr/lib`:
OpenCV from apt, OpenGL, X11, the C++ runtime) aren't copied: install the same packages on the
other computer, which should run the same distribution and version (or newer). Spinnaker: as on
Windows.

### Checking a copy

```bash
cd ~/Desktop/OpenIris2-copy
otool -L OpenIris2.app/Contents/MacOS/OpenIris2 OpenIris2.app/Contents/Frameworks/*.dylib
OpenIris2.app/Contents/MacOS/OpenIris2 --smoke 5
DYLD_PRINT_LIBRARIES=1 OpenIris2.app/Contents/MacOS/OpenIris2 --smoke 1 2>&1 >/dev/null | grep -v /System/
```

`otool -L` should list only `@rpath/…` libraries, macOS's own (`/usr/lib`, `/System`) and, unless
it's bundled, the Spinnaker SDK's `/usr/local/lib/libSpinnaker.4.dylib`. `DYLD_PRINT_LIBRARIES`
lists every library as it loads: OpenCV and ONNX Runtime should come from inside the app. (On
Linux, `ldd bin/openiris2`; on Windows, `dumpbin /dependents openiris2.exe`.)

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
undefined behavior), in CI on Linux. Locally:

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

For a copy of OpenIris 2 that runs on older Macs (Packages, above), add
`-DCMAKE_OSX_DEPLOYMENT_TARGET=14.0` to the first `cmake` command (and use another install prefix,
so the two builds don't mix).

On macOS, OpenCV reads videos through AVFoundation; on Linux and Windows it needs FFmpeg
(`-DWITH_FFMPEG=ON` with FFmpeg installed, or a packaged OpenCV that includes it).
