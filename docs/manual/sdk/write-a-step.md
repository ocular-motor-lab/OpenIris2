# Write a step

A step is the unit of tracking: it reads what earlier steps found and the picture, and writes outputs of its own (the pupil's
center, the glints, a number of yours). This page says what a step declares and does, using the [example plugin](first-plugin.md),
and ends with a step that runs a network through ONNX Runtime.

## Two kinds of step

| Kind | Runs | Class | Registered in |
|---|---|---|---|
| **Eye step** | once for each eye's view, on that view's picture | `oi::Stage` | `oi::StageRegistry` |
| **Frame-set step** | once for the whole set of cameras' frames, before the eye steps (a face finder, which looks at the whole camera image) | `oi::FrameSetStage` | `oi::FrameSetStageRegistry` |

Both are steps of a profile. This page writes an eye step. There is
one instance for each view, so a step may keep what it learned from earlier frames in its members: frames arrive in order,
and `reset()` is called to forget it when tracking starts and when the samples jump (a file looping, a seek).

## What a step declares

`declare` runs once, when the step is made. It says what the step is and what it needs:

```cpp from=tests/kit/example/model_stage.cpp
  void declare(oi::Declarations& d) override {
    d.describe("Kit example, model", "A model doubles the pupil's x: an example",
               "Gives the pupil's horizontal position to a tiny network that doubles it, and writes the result.",
               "Reads oi/pupil/center, runs models/kit_example/double.onnx with ONNX Runtime and writes kit_example/value/doubled.");
    model_file_ = oi::Param<std::string>{d.settings().declare_file(
        d.prefix() + "model_file", "", {"onnx"}, "The network's file (empty: kit_example/double.onnx, in a models folder).",
        oi::Live::Idle)};
    center_ = d.require<oi::out::PupilCenter>("The pupil's center: its x goes through the network.");
    doubled_ = d.provide<oi::out::kit_example::ValueDoubled>("The network's answer for the pupil's x.");
  }
```

- **`describe`** gives the step's name, a short line for lists (at most 60 characters), and two descriptions: one for the
  person who uses the step, which the program shows in its help, and one for a developer, which says exactly what it does. The
  texts are part of the step: the program's help is made from them.
- **`require<T>`** and **`can_use<T>`** declare an input, an output of another step: `require` one the step cannot work
  without, `can_use` one it uses when something gives it. They return a handle (`oi::In<T>`) that `process` reads. When a
  profile has the step but nothing before it gives a required input, the program says which step is missing and does not start
  tracking. It connects each input to the first step before it that gives it, and places the steps in the order that follows.
- **`provide<T>`** declares an output the step writes, and returns the handle to write it with. `T` is the type the build made
  from the output's definition file ([the first plugin](first-plugin.md#the-output)): `oi::out::PupilCenter` is the core's,
  `oi::out::kit_example::ValueDoubled` is the plugin's own.
- Other things a step may declare: the samples before it (`reads_past`) or after it (`reads_ahead`), a debug image, an
  overlay mark, whether it reads the rig. They are in `openiris/output_store.hpp`, with a comment each.

## What a step does

`process` runs for every frame of the view, on the live path: it must be done well before the next frame arrives.

```cpp from=tests/kit/example/model_stage.cpp
  void process(oi::ViewContext& v) override {
    const auto center = v.get(center_);
    if (!center.good()) {
      // Nothing to give the network (a blink, no pupil): the answer isn't measured either, and says why.
      v.write(doubled_, center ? center.status() : oi::Status::NotMeasured);
      return;
    }
    // …
    v.write(doubled_, oi::Status::Good).value = answer[0].GetTensorData<float>()[0];
  }
```

`v.get(handle)` gives what an earlier step wrote for this frame and view, and `v.write(handle, status)` the output to
fill in. Every output of every frame has a **status**, one of `NotMeasured`, `Good`, `NoPupil`, `Blink`, `OutOfRoi`, `Failed`,
`NoFace` and `CutShort`. A reader uses a number when the status is `Good` (`CutShort` marks a value made from fewer samples than
the step asked for). The rule the example follows: when an input is not good, write the output's status as the input's, and do not invent a number. A step that finds nothing says
`NoPupil` (or `Failed`), never a made-up position, so a recording shows what happened. An output may also have a **quality**,
a number from 0 to 1 passed as the third argument to `write`.

`v.image` is the view's picture: `v.image.at(x, y)` is a pixel's luminance, `v.image.rgb(...)` a region as color (for a step that declared it can use `oi::out::ImageColor`), and
`v.image.region` is where the view is on the camera's sensor. `v.settings` holds the settings (below), and `v.eye()` says
which eye.

## Settings

A step declares its settings in `declare`, with a default, a range, units and a help text, and reads them in `process`:

```cpp from=tests/kit/example/example_stage.cpp
    number_ = oi::Param<double>{d.settings().declare_double(d.prefix() + "value", 42.0, 0.0, 1000.0, "",
                                                             "The number it writes.")};
```

`declare_double`, `declare_int`, `declare_bool`, `declare_choice`, `declare_text`, `declare_file` and `declare_folder` are in
`openiris/settings.hpp`. A setting's path starts with `d.prefix()`, which is `pipeline.` and the step's ID (a core step's
without its `oi`), and ends with the setting's name:

```text
pipeline.kit_example.value.constant.value
```

so a profile, a script and the program's settings window all reach it by that address. The last argument of a declaration says
the busiest state it can change in: `Live::Idle` (only while nothing runs), `Live::Tracking` or `Live::Recording` (the
default). A setting is read through its handle (`v.settings.get(number_)`), which is an index, not a lookup. The program
shows each setting with its help.

## Speed

A slow step makes the live path skip frame sets, which the program counts; offline a step works on every frame. A few habits
keep a step fast:

- **Do the heavy work once.** The example loads its network when the first frame needs it and keeps the session in a
  member; it does not load it each frame.
- **Keep buffers between frames.** Members are the step's own for as long as the profile uses it: allocate once, reuse each frame.
- **Do not log each frame.** Log what happens once: a model loaded, a setting that was refused.
- **Look at the time.** *Details, Timing* shows the mean time of each step over the last ten seconds, and `pipeline.timing`
  says the same to a script; a recording keeps the summary.

## A step that runs a network

A network trained in Python, or in any tool that exports to ONNX, runs in a step through ONNX Runtime. The SDK carries
ONNX Runtime as `OpenIris2::onnxruntime`, which the example links:

```cpp from=tests/kit/example/model_stage.cpp
  void load(const oi::SettingsSnapshot& settings) {
    std::string file = settings.get(model_file_);
    if (file.empty()) {
      // The one lookup for models: the program's models folder, then the models folder of each plugins folder,
      // so an installed plugin brings its models.
      for (const auto& folder : oi::model_folders()) {
        const fs::path candidate = folder / "kit_example" / "double.onnx";
        if (fs::exists(candidate)) {
          file = candidate.string();
          break;
        }
      }
    }
    // …
    static Ort::Env env(ORT_LOGGING_LEVEL_WARNING, "kit_example");  // one per process
    Ort::SessionOptions options;
    options.SetIntraOpNumThreads(1);
    session_ = std::make_unique<Ort::Session>(env, fs::path(file).native().c_str(), options);
    // …
    // Recordings and calibration records list the model files a run used.
    const std::string sha = oi::sha256_file(fs::path(file));
    oi::note_model_file({id(), "double", "", sha, file, std::string("ONNX Runtime ") + OrtGetApiBase()->GetVersionString() + ", CPU, 1 thread"});
  }
```

- **The model file is the plugin's.** It goes in the plugin's `models/` folder, which the build copies next to the module and
  `cmake --install` copies into the plugins folder. `oi::model_folders()` is the one lookup: the program's own models, then the
  `models` folder of each folder plugins are loaded from. The step also has a setting to point at another file.
- **Say which file ran.** `note_model_file` records the file, its SHA-256 and what ran it, in the log, in every recording and in
  a calibration's record, so a result can be traced to the weights that made it. A network gives different numbers when its
  file changes.
- **Run on the CPU unless asked.** The CPU gives the same numbers everywhere; an accelerator computes in lower precision. If the
  step offers one, make it a setting and note it in `note_model_file`, as the program's own steps do.
- **Give the network what it was trained on.** Prepare the picture exactly as the training did (the same crop, size and
  normalization), and say so in the step's developer text.

A network is a step like any other: it reads outputs, writes outputs with a status, and has settings. The network's numbers
are usually not meant to be read by themselves; a later step, or a calibration, turns them into something measured.

## When something is wrong

A step that cannot go on throws an exception with a message a person can act on, and the example does:

```cpp from=tests/kit/example/model_stage.cpp
    if (file.empty() || !fs::exists(file)) {
      throw std::runtime_error("the example's network (kit_example/double.onnx) is not in any models folder: set OPENIRIS_MODELS, "
                               "or the step's model_file");
    }
```

The program stops tracking, shows the message as the error, and writes it to the log. A missing network is better told once, at
the start, than as a number that is wrong in every frame.
