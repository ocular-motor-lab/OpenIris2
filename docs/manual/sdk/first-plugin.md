# The first plugin

The SDK has an example plugin in `share/openiris2/example`, and it is the plugin to start from: copy the folder and
change it. This page goes through it file by file. It has two steps: one writes a number, and one runs a small network
on the pupil's position. It is built against the SDK and run by OpenIris 2's own tests, so everything below works.

```text
example/
  CMakeLists.txt                      builds the module
  plugin.cpp                          registers the plugin's pieces when the program loads it
  example.hpp, example_stage.cpp      the first step: writes a number
  model_stage.cpp                     the second step: runs a network
  outputs/kit_example/value.json      the output the first step writes
  outputs/kit_example/value/doubled.json   the output the second writes
  profiles/kit_example.json           a profile that uses both
  models/kit_example/double.onnx      the network
```

## CMakeLists.txt

```cmake from=tests/kit/example/CMakeLists.txt
openiris2_add_plugin(kit_example
  DESCRIPTION "The SDK's example: two steps writing their own outputs, one running a network, and a profile"
  ENTRY plugin.cpp
  SOURCES example_stage.cpp model_stage.cpp
  LIBRARIES OpenIris2::onnxruntime
  INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR})
```

`openiris2_add_plugin` ([get the SDK](get-the-sdk.md#use-it) says where it comes from) builds the module
`openiris-kit_example` (`.dylib`, `.dll` or `.so`): the name after `openiris-` is the plugin's name, the one in
`OI_PLUGIN` below. `ENTRY` is the file with `OI_PLUGIN`, `SOURCES` the rest of the code, and `LIBRARIES` what it links
besides the core. If the folder has `outputs/` and `profiles/` folders, their files go into the module, and a `models/`
folder is copied next to it. The code is also built as a library of its own, `oi_plugin_kit_example`, which a test
program can link.

## plugin.cpp: the registration

```cpp from=tests/kit/example/plugin.cpp
OI_PLUGIN(kit_example, OI_PLUGIN_VERSION, OI_PLUGIN_DESCRIPTION) {
  // …
  oi::declare_family({"value", "give a number (the SDK's example)", {}}, plugin);
  kit_example::register_constant_step();
  kit_example::register_model_step();
}
```

`OI_PLUGIN` makes the two functions the program looks for in the module. Its body runs once, when the program loads the
module and before any profile is used; what it registers is stamped with the plugin's name. The version and the
description are the ones in `CMakeLists.txt`.

A component is registered with its **family** (a function of the tracker: `pupil`, `glints`, `gaze`) and its **method**,
and the program composes its ID, with the plugin's name first: `kit_example.value.constant`. The core has its families; a
plugin can add one, as this one does, and declares it first.

## The first step

```cpp from=tests/kit/example/example_stage.cpp
class ConstantStep : public oi::Stage {
 public:
  void declare(oi::Declarations& d) override {
    d.describe("Kit example", "Writes a number: an example", "Writes the same number for every frame, 42 unless changed.",
               "Writes kit_example/value: the setting `value`, for every eye.");
    // …
    number_ = oi::Param<double>{d.settings().declare_double(d.prefix() + "value", 42.0, 0.0, 1000.0, "",
                                                             "The number it writes.")};
    value_ = d.provide<oi::out::kit_example::Value>("The setting `value`.");
  }
  void process(oi::ViewContext& v) override {
    v.write(value_, oi::Status::Good).value = v.settings.get(number_);
  }
```

A step is a class with two parts. `declare` says what it is, once: its name, a short line and two descriptions (for the person
using it, and for the developer), the settings it has, and the outputs it gives and reads. `process` runs for every frame of
every view and writes the outputs. [Write a step](write-a-step.md) goes through both.

```cpp from=tests/kit/example/example_stage.cpp
void register_constant_step() {
  oi::StageRegistry::instance().add(
      {"value", "constant", "Writes a number: the SDK's example.", [] { return std::make_unique<ConstantStep>(); }});
}
```

The registration gives the family, the method, a line, and a function that makes the step. The program makes one for each
view when a profile uses it.

## The output

```json from=tests/kit/example/outputs/kit_example/value.json
{
  "id": "kit_example/value",
  "name": "Kit example's value",
  "kind": "measure",
  "scope": "view",
  "status": "proposed",
  "user": "A number the SDK's example writes: 42 unless its setting says another.",
  "developer": "Written by kit_example.value.constant, a step of the SDK's example plugin.",
  "fields": [
    {
      "id": "value",
      "name": "Value",
      "type": "number",
      "units": "",
      "signs": "none"
    }
  ]
}
```

An output is a small named piece of data that steps give and read, and what recordings and scripts see as columns. Its
file is the definition: the ID is `<library>/<family>/<what>`, the library being the plugin's name and the family one the
plugin declared (a family's one output may stop at two parts, as here), and the file is at its ID's path under
`outputs/`. `kind` is `measure` (numbers kept in every sample), `scope` says whose it is (`view`: one for each eye's
view), and each field has a type, its units, and what its signs mean. `status: proposed` is how a new output
starts: it may change in any version. The build turns the file into the C++ type the step writes
(`oi::out::kit_example::Value`, from `kit_example/outputs.hpp`), and a recording carries the definition, so its data can
be read without the plugin.

## The profile

```json from=tests/kit/example/profiles/kit_example.json
{
  "openiris2_profile": 6,
  "name": "Kit example",
  "description": "Synthetic eyes and the SDK example's two steps.",
  "source": {"type": "oi.cameras.synthetic"},
  "pipeline": {"eye": ["oi.pupil_approx.blob", "oi.glints.blob", "oi.pupil.centroid", "kit_example.value.constant", "kit_example.value.model"]},
  "settings": {"source.cameras.synthetic.frame_rate": 250.0}
}
```

A profile in the plugin's `profiles/` folder is a profile file as the program saves one ([set up a profile](../user/profiles.md)).
It is listed with the ones that come with OpenIris 2, under the plugin's name, and goes away with the plugin if the plugin
is turned off. This one uses the synthetic eyes, the core's pupil steps and the plugin's two.

## Build it and see it

```bash
cp -R ~/openiris2-sdk/share/openiris2/example ~/my-plugin
cmake -S ~/my-plugin -B ~/my-plugin/build -DCMAKE_PREFIX_PATH="$HOME/openiris2-sdk"
cmake --build ~/my-plugin/build
cmake --install ~/my-plugin/build
```

The last line copies the module, and its `models` folder, into the plugins folder of the user who runs it
(`~/Library/Application Support/OpenIris2/plugins` on macOS, `%LOCALAPPDATA%\OpenIris2\plugins` on Windows,
`~/.local/share/openiris2/plugins` on Linux). Open OpenIris 2: *Settings, Plugins* lists `kit_example` under *Added on
this computer*, on, and the start screen lists the profile *Kit example*. If the plugin is not built for this version, the
list says why instead. [Test, package and install](test-package-install.md) says how to check it without installing.
