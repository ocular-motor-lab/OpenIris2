# SDK manual

For someone who writes a plugin for OpenIris 2: a camera or another source, a tracking step, a calibration, an
analysis. Plugins are written in C++ against the SDK, an archive that comes with each OpenIris 2. Read the version
policy below first: it decides how you keep a plugin working.

## The version policy

- **Rebuild your plugin for each version of OpenIris 2.** The C++ interface is not kept the same between versions:
  it favors speed over staying the same, so it changes when a faster way is found. A plugin uses the core's classes
  directly, and a plugin built for another version may not work with this one.
- **The program checks, and refuses.** When it starts, it compares what the plugin was built with: the plugin
  interface's number, a fingerprint of the core's interface headers, and the compiler. A plugin built for another is not
  loaded, and the log and *Settings, Plugins* say why (*rebuild it*). The fingerprint is of the interface headers, so a new
  version whose interface headers did not change loads an old plugin; do not rely on it.
- **The compiler must be the SDK's.** On macOS any version of Xcode does (not tried across versions yet); on Windows Visual Studio 2015 to 2022 are one;
  elsewhere it is the same compiler with the same major version. [Get the SDK](get-the-sdk.md) says how to see which.
- **What a plugin declares as data is kept compatible once the reference lists it.** Its outputs, settings, components
  and profiles are part of what scripts and recordings use: a new one starts out unlisted (it may change in any
  version), and a listed one only grows.

## What a plugin is

A module the program loads when it starts. It gives *components*: **sources** (cameras, video files, a headset),
**steps** that track the eyes, **calibrations** and **analyses**. It also gives what those need to be used: the
outputs a step produces, the settings it has, and ready-made profiles. Each computer turns plugins on and off
([the data pipeline](../user/data-pipeline.md#plugins)), and a lab's own plugin, built with the SDK, is added the same
way as the ones that come with the program (Teledyne cameras, webcams, the saccade and blink analysis, DPI, Varjo
headsets, and others).

A plugin is C++. A model trained in Python, or anything else, is exported to ONNX and run by a C++ step: there
are no Python plugins.

## The pages

| Page | What it does |
|---|---|
| [Get the SDK](get-the-sdk.md) | What is in the archive, which compiler, and how a project finds it |
| [The first plugin](first-plugin.md) | The example plugin, file by file, built, installed and seen in the program |
| [Write a step](write-a-step.md) | What a tracking step declares and does, its settings, and running a model through ONNX |
| [Test, package and install](test-package-install.md) | Loading a plugin into the program, checking it, and giving it to another lab |

Every piece of code on these pages is copied from the example plugin, which OpenIris 2's own tests build against the
SDK, load and run, so a page cannot show code that no longer compiles.

## The license

The program is licensed under the GNU AGPL, version 3 or later, with no exception for plugins: a plugin that links the
core is covered by it. The SDK carries the license's text. The [clients](../user/clients.md) are under the MIT license, and
this documentation under CC BY 4.0. That is the project's license, not legal advice.

## What is here now, and what is coming

Here now: the pages above, the [commands](../reference/commands.md) and [settings](../reference/settings.md) of the
reference, and [the data pipeline](../user/data-pipeline.md), which shows how a profile uses steps, from the user's side.

Coming: writing a source, a calibration and an analysis; outputs and profiles as data, in full; the components'
reference, made from the program; and the SDK on Windows and Linux, which nobody has run yet.
