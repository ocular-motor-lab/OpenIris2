# Test, package and install

A plugin is a file that the program loads, so the test that matters is to load it into the program and look. This page
says how to do that while you write it, how to check it with a program of your own, and what to give another lab so that
it can use the plugin.

## Load it into the program

While you develop, do not install. Point `OPENIRIS_PLUGINS` at the folder your build puts the module in (`plugins`, in the
build folder, with the module's `models` folder beside it): the program looks there first, before anywhere else.

```bash
export OPENIRIS_PLUGINS=~/my-plugin/build/plugins
OpenIris2.app/Contents/MacOS/OpenIris2 --describe | jq '.modules[] | select(.name == "kit_example") | {status, reason}'
```

On macOS the program is the one inside the app; on Windows it is `openiris2.exe`, and on Linux `openiris2`. On Windows it is a
program with no terminal, so what it prints is not shown: read the log, or *Settings, Plugins*. `--describe` prints what the
program is made of: its components and the plugins it found. `status` is `loaded`, or says why it was not, in
`reason`: built for another version (*rebuild it*), another compiler, a library it needs that is missing. The log has the same
line, and *Settings, Plugins* shows it.

Then track with the plugin's profile for a few seconds:

```bash
OpenIris2.app/Contents/MacOS/OpenIris2 --profile "Kit example" --smoke 5 | jq '{state, error}'
```

`--smoke 5` runs the program for five seconds and prints its statistics. `state` is `tracking` when it ran,
and `error` is empty; a step that threw (a missing model file, say) leaves its message there and in the log.

What the plugin writes is in the recording like any output: record with the profile, then read the columns with the
Python client or from the files ([read the data](../user/recording-folder.md)). A recording carries the definitions of the
outputs it holds, so it reads without the plugin.

## A program that checks it

A plugin can also be tested by a program of your own that links the core and the engine (`OpenIris2::engine` in CMake), loads the module, runs the tracker and reads the
sample. The example has one, the one OpenIris 2's own tests run, which sets up what it needs and checks the outputs:

```cpp from=tests/kit/kit_check.cpp
  set_env("OPENIRIS_PLUGINS", KIT_PLUGINS_DIR);
  set_env("OPENIRIS_NO_USER_PLUGINS", "1");
  oi::set_plugins_all_on();
  oi::load_plugins();
```

`OPENIRIS_NO_USER_PLUGINS` leaves out the plugins installed on the computer, and `set_plugins_all_on()` ignores which plugins
are turned off there, so the result does not depend on the computer. The program then makes a `oi::Tracker`, loads the profile,
sets a setting, starts tracking and reads the latest sample:

```cpp from=tests/kit/kit_check.cpp
    KIT_CHECK(t.load_profile("Kit example").empty());
    // …
    t.commands().invoke("settings.set", {{"path", setting}, {"value", 7.0}});
    t.commands().invoke("tracking.start");
    for (int i = 0; i < 200 && !ran; ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      if (const auto sample = t.latest_sample()) {
        const auto value = sample->read<oi::out::kit_example::Value>(oi::Eye::Left);
```

The core in the SDK is for linking: the libraries it needs (OpenCV, for one) are the program's, not the SDK's. So a check
program that links it runs where those libraries are found, which is the computer that built OpenIris 2. On another computer,
test by loading the plugin into the program, as above.

## Install it

```bash
cmake --install build
```

copies the module, and the plugin's `models` folder, into the plugins folder of the user who runs the install:

| System | Folder |
|---|---|
| macOS | `~/Library/Application Support/OpenIris2/plugins` |
| Windows | `%LOCALAPPDATA%\OpenIris2\plugins` |
| Linux | `~/.local/share/openiris2/plugins` |

The file is copied as it is, so its search path is the one it was built with, and nothing is changed in it. The program
loads every file there named `openiris-<name>` with the system's library extension, so a library the plugin needs can sit
next to it. The plugin is listed under *Added on this computer* in *Settings, Plugins*, on, and its profiles are listed with
the others. `-DOPENIRIS2_INSTALL_PLUGINS_DIR=<folder>` at configuration installs somewhere else.

The program also looks next to itself (the `plugins` folder of the package, `Contents/PlugIns` in the app), but that is where
the plugins that come with it are. A plugin of your own belongs in the plugins folder.

## Give it to another lab

What another lab needs is the module, the `models` folder if the plugin has one, and nothing built at its place:

- **One module for each version of OpenIris 2, each compiler and each system.** A plugin built with this SDK works with this
  OpenIris 2 ([the version policy](README.md#the-version-policy)). Say in the plugin's README which version it is for:
  `OpenIris2_BUILD` in CMake is the build the headers are of, and the program lists it for each plugin it loads.
- **The files:** `openiris-<name>.<extension>` and `models/<your files>`, to be put in the plugins folder above. A lab that
  builds your plugin itself needs only your source and the SDK of its own OpenIris 2.
- **The license:** a plugin that links the core is covered by the program's license, the GNU AGPL, version 3 or later;
  there is no exception for plugins ([the license](README.md#the-license)).

A lab that updates OpenIris 2 gets a message in *Settings, Plugins* for each plugin built for the old version, and rebuilds
it, or asks you to.

## Windows and Linux

The steps are the same, and nobody has run them there yet. On Windows build the plugin in the **Release** configuration with
Visual Studio, the way the SDK was made.
