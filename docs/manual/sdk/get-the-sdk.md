# Get the SDK

The SDK is what you need to build a plugin without OpenIris 2's source: its headers, the core library to link against,
ONNX Runtime for models, and the CMake package that ties them together. This page says what is in it, which compiler
to use, and how your project finds it.

## Which one

**The SDK of the OpenIris 2 you run.** A plugin is built for one version ([the version policy](README.md#the-version-policy)),
and the SDK is made by the same build as the program, so take both from the same release:

| System | Archive |
|---|---|
| macOS (Apple silicon) | `OpenIris2-sdk-<version>-macOS-arm64.zip` |
| Windows (64-bit) | `OpenIris2-sdk-<version>-windows-x64.zip` |
| Linux | `OpenIris2-sdk-<version>-linux-<architecture>.tar.gz` |

There is no release yet, so no download: OpenIris 2 is at version 0.1, in development. To make the SDK of a build you have
made yourself ([building.md](../../building.md)):

```bash
cmake --install build --component OpenIris2_sdk --prefix ~/openiris2-sdk
```

`cmake --build build --target sdk_package` makes the archive itself, next to the build's folder with its SHA-256.

## What is in it

Unpack it anywhere: nothing in it refers to where it is.

| Folder | Holds |
|---|---|
| `include/openiris` | The core's interface headers, the ones a plugin may include, and the three the build generates: `outputs.hpp` (the types of the core's outputs), `core_abi.h` (the headers' fingerprint) and `build_id.h` (the version and commit) |
| `include/engine/openiris` | The engine's headers (`tracker.hpp`…), for a program of your own that runs the engine, such as a check of your plugin: `OpenIris2::engine`. A plugin's module does not use them |
| `include/nlohmann`, `include/onnxruntime` | The JSON library the headers use, and ONNX Runtime's headers |
| `lib` | The core (`libopeniris_core`, or `openiris_core.lib` on Windows) and ONNX Runtime, to link against |
| `bin` | `openiris_outputs_gen`, which makes the C++ types of your plugin's outputs |
| `lib/cmake/OpenIris2` | The CMake package: `OpenIris2Config.cmake` and the recipe `OpenIris2Plugin.cmake` |
| `share/openiris2/example` | The [example plugin](first-plugin.md): copy this folder to start yours |
| `share/openiris2/licenses` | The license of OpenIris 2 and the notices of what the SDK carries |

The core and ONNX Runtime in it are for linking. A plugin does not carry them: the program that loads it already has
both, and the plugin uses those, so there is one copy of each in the process. This is also why the SDK has to be the
program's own.

## The compiler

A module is refused unless it was built with the compiler of the SDK ([the version policy](README.md#the-version-policy)):
the standard library's classes are in the headers, and C++ has no stable binary interface between compilers. CMake says so
when you configure with another, naming the compiler the SDK was made with:

| System | Use |
|---|---|
| macOS | Xcode's compiler, any version |
| Windows | Visual Studio 2022 (2015 and later share one interface), **Release** or RelWithDebInfo: a debug runtime is refused |
| Linux | GCC or Clang, the same one and the same major version as the SDK |

You need CMake 3.24 or later and a C++20 compiler.

## Use it

In your plugin's `CMakeLists.txt`:

```cmake from=tests/kit/example/CMakeLists.txt
find_package(OpenIris2 REQUIRED)
if(NOT TARGET OpenIris2::onnxruntime)
  message(FATAL_ERROR "this example runs a network: it needs an OpenIris 2 SDK with ONNX Runtime")
endif()
```

and tell CMake where the SDK is, with `CMAKE_PREFIX_PATH` (or `OpenIris2_DIR`, the folder `lib/cmake/OpenIris2`):

```bash
cmake -S . -B build -DCMAKE_PREFIX_PATH="$HOME/openiris2-sdk"
cmake --build build
```

`find_package(OpenIris2)` gives:

| Name | What it is |
|---|---|
| `OpenIris2::core` | The core library with its headers, the JSON library's and C++20: link it |
| `OpenIris2::onnxruntime` | ONNX Runtime, the copy the program runs models with, with its headers. Absent from an SDK of a build without it |
| `OpenIris2::outputs_gen` | The generator of your outputs' types, which the recipe runs for you |
| `openiris2_add_plugin()` | The module `openiris-<name>`, as the plugins that come with the program are built, with its `outputs` and `profiles` folders. [The first plugin](first-plugin.md) uses it |
| `OpenIris2_VERSION`, `OpenIris2_BUILD` | The version and the build (`0.1.0+b427aaf`) the headers are of |

The SDK carries no OpenCV: the core's headers do not use it, and a step reads the frame's pixels through the image it is
given ([write a step](write-a-step.md)). A plugin that needs OpenCV brings its own, which has not been tried.

## Windows and Linux

The SDK is made by the same rules on every system: on Windows the core's DLL is in `bin` and its import library in
`lib`. Only macOS has been built and run: nobody has built a plugin against the SDK on Windows or Linux yet.
