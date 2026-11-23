# Plugins

Everything OpenIris 2 can do beyond its core comes in a plugin: one folder here each, with its code, its
tests and a README. Each is built as a module (`openiris-<name>.dylib`, `.dll` or `.so`, in
`build/bin/plugins`) that every OpenIris 2 program loads when it starts, if it's on, so the core
stays small and a missing dependency (a camera's SDK, ONNX Runtime) leaves out only the plugin that
needs it. Which are on is chosen per computer, in Settings, Plugins
([PLUGINS-SPEC 21](../docs/spec/PLUGINS-SPEC.md#21-turning-plugins-on-and-off)); at first only
`omlab`, `spinnaker` and `webcam` are. The
design is in [PLUGINS-SPEC 17](../docs/spec/PLUGINS-SPEC.md#17-loading-plugins); what each plugin
reads, produces and lets you set is in [docs/plugins.md](../docs/plugins.md), or from the program
itself: `openiris2 --describe`.

| Plugin | Gives | Needs |
|---|---|---|
| [`dpi`](dpi/README.md) | `glints.p1`, `dpi.p4` and `dpi.center` (eye stages, with the core's `pupil.centroid`), `gaze.dpi` (calibration, the 3D eye model with P1 and P4): dual Purkinje imaging, Ryan Ressmeyer's method, with its own outputs (`dpi/p1`, `dpi/p1_predicted`, `dpi/p4`, `dpi/p4_predicted`, `dpi/p4_p1`) and profiles | nothing beyond the core |
| [`events`](events/README.md) | `saccades.velocity` and `blinks.status` (analysis): saccades and blinks, live, as events; the default analysis | nothing beyond the core |
| [`omlab`](omlab/README.md) | the `omlab` file reader: OMLab Mobile's recordings played in place of the cameras and reprocessed, with ARKit's gaze (`oi/gaze/reference`), the demos' targets (`oi/target`) and the plugin's own outputs (`omlab/blend_shapes`, `omlab/look_at`) given with each frame | OpenCV's `videoio` module |
| [`sam`](sam/README.md) | `iris.sam` (eye stage) and `gaze.iris` (calibration): the iris in videos of eyes in visible light with SAM 2.1, and rough angles from it; slow, for files | ONNX Runtime, OpenCV, SAM 2.1's model files (made with `export_onnx.py`, not in the repository) |
| [`smoothing`](smoothing/README.md) | `gaze.smooth` (eye step): each eye's gaze averaged over the samples just before and after each one, zero phase, a few ms late; the first step that reads ahead, with its own output (`smoothing/gaze`) | nothing beyond the core |
| [`spinnaker`](spinnaker/README.md) | the `spinnaker` source (Teledyne cameras), `openiris2-spinnaker` | Teledyne's Spinnaker SDK |
| [`varjo`](varjo/README.md) | the `varjo` source (a Varjo headset's eye cameras, or a simulated headset), which also gives the head's pose with each frame and Varjo's own gaze, with the plugin's own outputs (`varjo/gaze`, `varjo/pupil`) | Varjo's Native SDK for a real headset (Windows); nothing for the simulated one |
| [`webcam`](webcam/README.md) | everything for a camera that sees the face: MediaPipe's `face.mediapipe` and `eyes.mediapipe` (frame-set stages) and `iris.mediapipe` (eye stage); SaccadeJS's `eyes.saccadejs` (frame-set stage) and `gaze.embedding` (calibration), webcam gaze on the screen | OpenCV's `dnn` and `calib3d` modules; ONNX Runtime for SaccadeJS's part |

The core keeps the engine, the sources that play files and test (synthetic eyes, video files,
recordings) and webcams, and one infrared path that tracks, calibrates and measures torsion: the
pupil and glint stages, the 3D eye model (which also sets the torsion reference), the regression
on the pupil, the head reference ([PLUGINS-SPEC 21.2](../docs/spec/PLUGINS-SPEC.md#212-what-stays-in-the-core)).

A plugin can also live in a repository of its own, built against a build of OpenIris 2 with its
plugin kit and installed in the user's plugins folder
([PLUGINS-SPEC 22](../docs/spec/PLUGINS-SPEC.md#22-plugins-built-outside-openiris-2)): the
same recipe as the plugins here (`openiris2_add_plugin`, [cmake/OpenIris2Plugin.cmake](../cmake/OpenIris2Plugin.cmake)),
with its `outputs/` and `profiles/` folders; [tests/kit](../tests/kit/CMakeLists.txt) is a small
example.

## Writing a plugin

A folder with a `CMakeLists.txt`, added to the list in [CMakeLists.txt](CMakeLists.txt):

```cmake
oi_add_plugin(myplugin
  TITLE "My pupil finder"           # for people, in Settings, Plugins
  DESCRIPTION "What it does, in one line"
  GIVES pupil.mine                  # the IDs of what it registers (a test checks them)
  ON_AT_FIRST                       # on until someone turns it off; leave out: off until turned on
  ENTRY plugin.cpp                  # the file with OI_PLUGIN
  SOURCES my_stage.cpp              # its code
  LIBRARIES some::dependency        # what it links
  INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}
  TESTS tests/test_my_stage.cpp)    # compiled into openiris_tests
```

The title, line, what it gives and whether it's on at first are known to the core without opening
the module, so a plugin that's off is listed but never loaded; its module's file is named after
it. Then one registration, in `plugin.cpp`, which registers its components exactly as the core does:

```cpp
#include "openiris/plugin.hpp"
#include "openiris/pipeline.hpp"

OI_PLUGIN(myplugin, OI_CORE_VERSION, OI_PLUGIN_DESCRIPTION) {  // the DESCRIPTION above
  oi::StageRegistry::instance().add({"pupil.mine", "My pupil stage.",
                                     [] { return std::make_unique<MyPupilStage>(); }});
}
```

A plugin can register sources (`SourceRegistry`), frame-set and eye stages (`FrameSetStageRegistry`,
`StageRegistry`), calibrations (`CalibrationRegistry`) and analysis (`AnalysisRegistry`);
each declares its settings, inputs and outputs in `declare()` ([PLUGINS-SPEC 3.10](../docs/spec/PLUGINS-SPEC.md#310-at-run-time-the-sample)).
Its outputs must be defined in the core's library (`docs/outputs`) or in its own `outputs` folder:
`oi_add_plugin` generates their C++ types with the plugin (`#include "myplugin/outputs.hpp"`), and
`OI_PLUGIN` registers them when the module loads, before its components; a definition that clashes
with one already registered refuses the module
([PLUGINS-SPEC 18.10](../docs/spec/PLUGINS-SPEC.md#1810-output-definitions-load-with-their-module)).
A stage names no slot: a profile uses it as a step, connected by what it reads and produces
([PLUGINS-SPEC 18](../docs/spec/PLUGINS-SPEC.md#18-steps-and-connections)), and its own
settings are named after the step (`d.prefix()`: `pipeline.pupil.mine.`). Its models go in
`models/<plugin>/`, found with `model_folders()`. Its log lines use its stage's or source's ID as
their source.

Tests: the plugin's code is linked into `openiris_tests`, so its tests can call its code; the
stages and sources themselves come from the loaded module (`load_plugins()`), as in the programs.
