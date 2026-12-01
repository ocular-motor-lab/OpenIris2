// The output store (PLUGINS-SPEC 3.10): how outputs are held while tracking.
//
//   declare      each step lists what it provides and reads (Declarations), getting handles
//   load         SampleLayout::build checks the declarations (every input connected to a step that
//                runs before it and produces its ID, PLUGINS-SPEC 18.9) and gives each output
//                instance of each producer a slot in a block of memory
//   every frame  a SampleBlock from the SamplePool, cleared; steps write and read through their
//                handles (no names, no locks, no allocation); then it's shared by reference
//   consumers    read any output by type, or every field through the layout's field table
//
#pragma once

#include <array>
#include <atomic>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "openiris/debug_image.hpp"
#include "openiris/families.hpp"  // NameRefused
#include "openiris/frameset.hpp"
#include "openiris/mark.hpp"
#include "openiris/outputs.hpp"  // generated from docs/outputs/oi
#include "openiris/sample.hpp"   // StageTimes

namespace oi {

class Settings;

/// Every output definition registered, as written (a JSON array, one definition per output,
/// PLUGINS-SPEC 11.1), each with `source`: the core, or the module that brought it. What
/// outputs.describe returns.
nlohmann::json output_definitions();

/// The output definitions known to this process (PLUGINS-SPEC 18.10): the core's (docs/outputs/oi)
/// first, then those each module brings when it loads, then any that a remote engine describes.
/// One definition per ID: the same ID with the same hash is the same output, wherever it comes
/// from; with another hash it's a clash. Registered definitions stay for the process's life.
class OutputCatalog {
 public:
  static OutputCatalog& instance();
  /// nullptr if no definition has this ID.
  [[nodiscard]] const OutputDef* find(std::string_view id) const;
  /// By index (OutputDef::index); nullptr if out of range.
  [[nodiscard]] const OutputDef* at(int index) const;
  [[nodiscard]] int size() const;
  [[nodiscard]] std::vector<const OutputDef*> all() const;
  /// "core", a module's name, or "remote".
  [[nodiscard]] std::string source_of(const OutputDef& def) const;
  /// Registers the definitions a module brings, all or none. Throws OutputClash naming every
  /// definition whose ID is already there with another hash, that a module puts in oi/, or whose
  /// ID is not an output's (PLUGINS-SPEC 25.7: `<library>/<family>` or `<library>/<family>/<what>`,
  /// the family declared, output_id_problem in families.hpp).
  void add(std::vector<OutputDef> defs, const std::string& source);
  /// Registers definitions read back from data (a recording's, a calibration record's, a remote
  /// engine's layout: PLUGINS-SPEC 18.10), so the data reads without the module that defined them.
  /// As add(), but their families are not asked for: the build that made the data declared them,
  /// in a plugin that may not be loaded here. (One registered this way is asked its family when
  /// a module later defines it.)
  void add_carried(std::vector<OutputDef> defs, const std::string& source);
  /// What can be said of a module's definitions before the module has declared its families:
  /// throws OutputClash as add() would for one that differs from a definition registered, that
  /// the module puts in oi/, or whose ID has not the form. Registers nothing.
  void check(const std::vector<OutputDef>& defs, const std::string& source) const;
  /// One definition, as a generated type's def() gives it the first time: the one registered with
  /// its ID (the same hash), or this one, registered. Throws OutputClash, as add() does.
  const OutputDef& intern(OutputDef def, const std::string& source);

 private:
  OutputCatalog();
  struct Item {
    std::unique_ptr<OutputDef> def;
    std::string source;
    bool carried = false;  ///< Read back from data (add_carried): its family was not asked for.
  };
  // `family`: also that its family is declared. Each with the lock held.
  void add(std::vector<OutputDef> defs, const std::string& source, bool family);
  [[nodiscard]] std::string clash(const OutputDef& def, const std::string& source, bool family) const;
  [[nodiscard]] std::string problems(const std::vector<OutputDef>& defs, const std::string& source, bool family) const;
  mutable std::mutex mutex_;
  std::vector<Item> items_;
  std::unordered_map<std::string, int> by_id_;
};

/// A definition that can't be registered: its ID means something else already, or is not an output's.
class OutputClash : public NameRefused {
 public:
  explicit OutputClash(const std::string& what);
  ~OutputClash() override;
};

/// For generated types' def(): registers it, from the plugin registering now ("core" otherwise).
const OutputDef& register_output(OutputDef def);

/// A definition and where its fields are, as JSON (for files and remote clients, so they read
/// without the module that made it), and back: the definition read has no C++ type (init is
/// nullptr). Throws std::invalid_argument if it isn't one.
nlohmann::json output_def_json(const OutputDef& def);
OutputDef output_def_from_json(const nlohmann::json& j);

/// What an output's definition promises (docs/interfaces.md): stable when its file's `status` is; a draft, a proposed one and
/// a definition that carries no file are changing.
[[nodiscard]] Mark mark_of(const OutputDef& def);

/// A type generated from a definition file (oi::out::PupilCenter…).
template <class T>
concept OutputType = requires {
  { T::def() } -> std::same_as<const OutputDef&>;
  { T::kScope } -> std::convertible_to<Scope>;
};

/// What the core keeps with every output instance in a sample, before its value.
struct alignas(8) SlotHeader {
  Status status = Status::NotMeasured;
  std::uint16_t producer = kNoProducer;  ///< The step that wrote it (its place in the layout).
  float quality = std::numeric_limits<float>::quiet_NaN();  ///< 0 to 1, when the step can tell.

  static constexpr std::uint16_t kNoProducer = 0xFFFF;
};
static_assert(sizeof(SlotHeader) == 8, "the slot header is 8 bytes");

/// A step's right to write an output: given only by Declarations::provide(). Its producer
/// (the step's place in the order steps run) and which of its outputs it is.
template <OutputType T>
class Out {
 public:
  Out() = default;
  [[nodiscard]] bool declared() const { return producer_ >= 0; }
  [[nodiscard]] int producer() const { return producer_; }
  [[nodiscard]] int output() const { return output_; }

 private:
  friend class Declarations;
  Out(int producer, int output) : producer_(producer), output_(output) {}
  int producer_ = -1;
  int output_ = -1;
};

/// A step's input: given by Declarations::require() or can_use(). Which of the step's inputs
/// it is: the layout says which step's output it's connected to (PLUGINS-SPEC 18.3).
template <OutputType T>
class In {
 public:
  In() = default;
  [[nodiscard]] bool declared() const { return declared_; }
  [[nodiscard]] bool required() const { return required_; }
  [[nodiscard]] int producer() const { return producer_; }
  [[nodiscard]] int input() const { return input_; }

 private:
  friend class Declarations;
  In(int producer, int input, bool required) : declared_(true), required_(required), producer_(producer), input_(input) {}
  bool declared_ = false;
  bool required_ = false;
  int producer_ = -1;
  int input_ = -1;
};

/// A model a step fits (PLUGINS-SPEC 3.3): what provide() gives for a model's type. The step's
/// procedures return it (its id()), and the step reads or completes it through Models.
class ModelOut {
 public:
  ModelOut() = default;
  [[nodiscard]] bool declared() const { return def_ != nullptr; }
  [[nodiscard]] const OutputDef* def() const { return def_; }
  [[nodiscard]] const std::string& id() const;

 private:
  friend class Declarations;
  explicit ModelOut(const OutputDef* def) : def_(def) {}
  const OutputDef* def_ = nullptr;
};

/// A model a step reads (PLUGINS-SPEC 3.3): what require() or can_use() gives for a model's type,
/// connected to the step that fits it as any input is (18.3). Read through Models: the last one in
/// effect, fitted on frames before, so it may come from a step that runs later.
class ModelIn {
 public:
  ModelIn() = default;
  [[nodiscard]] bool declared() const { return def_ != nullptr; }
  [[nodiscard]] bool required() const { return required_; }
  [[nodiscard]] const OutputDef* def() const { return def_; }

 private:
  friend class Declarations;
  ModelIn(const OutputDef* def, bool required) : def_(def), required_(required) {}
  const OutputDef* def_ = nullptr;
  bool required_ = false;
};

/// An image or region a step hands on (PLUGINS-SPEC 3.2): what provide() gives for an image's or a
/// region's type. Never in the sample: the core hands it on for one frame.
class ImageOut {
 public:
  ImageOut() = default;
  [[nodiscard]] bool declared() const { return def_ != nullptr; }
  [[nodiscard]] const OutputDef* def() const { return def_; }

 private:
  friend class Declarations;
  explicit ImageOut(const OutputDef* def) : def_(def) {}
  const OutputDef* def_ = nullptr;
};

/// An image or region a step reads (PLUGINS-SPEC 3.2): what require() or can_use() gives for an
/// image's or a region's type, connected to the step that provides it as any input is (18.3). An
/// eye step's `oi/image/eye` is its view's (ViewContext::image), a frame-set step's whole frames the frame
/// set's: the camera's pixels, never copied.
class ImageIn {
 public:
  ImageIn() = default;
  [[nodiscard]] bool declared() const { return def_ != nullptr; }
  [[nodiscard]] bool required() const { return required_; }
  [[nodiscard]] const OutputDef* def() const { return def_; }

 private:
  friend class Declarations;
  ImageIn(const OutputDef* def, bool required) : def_(def), required_(required) {}
  const OutputDef* def_ = nullptr;
  bool required_ = false;
};

class ModelStore;
struct Model;
class SettingsSnapshot;
class Models;
double iris_width(const SettingsSnapshot& s, const Models& models, int eye);

/// The models a step reads and fits (PLUGINS-SPEC 3.3), as the core hands them over: through the
/// step's handles only, each the last one in effect. Copying it copies a pointer; get() too.
class Models {
 public:
  Models() = default;
  explicit Models(ModelStore* store) : store_(store) {}
  /// A model it reads: the one in effect, even if nothing in the profile fits it now (loaded with a
  /// calibration record); nullptr when there's none.
  [[nodiscard]] std::shared_ptr<const Model> get(const ModelIn& in) const;
  /// A model it fits, as in effect, or nullptr.
  [[nodiscard]] std::shared_ptr<const Model> get(const ModelOut& out) const;
  /// Changes a model it fits in place (ModelStore::update): rarely, never every frame.
  void update(const ModelOut& out, const std::function<void(Model&)>& change) const;

 private:
  /// The iris width a calibration uses (PLUGINS-SPEC 8.13) is the eye model's in effect, whoever reads it.
  friend double iris_width(const Models& models, int eye);
  ModelStore* store_ = nullptr;
};

/// One output a step provides or reads, with why (for the help).
struct DeclaredOutput {
  const OutputDef* def = nullptr;
  std::string note;
};
struct DeclaredInput {
  const OutputDef* def = nullptr;
  bool required = true;  ///< false: "can use", read when something provides it.
  std::string note;
  /// Read from earlier frames only (the context's `past`): it may come from a step that runs after
  /// this one in a frame, and doesn't order them (PLUGINS-SPEC 8.12 part 4: the slip's step, before
  /// the eyes, reads the eyes' centers of the frames before).
  bool past = false;
  /// Made before this frame: an output of earlier frames, or a model (fitted on frames before). It
  /// may come from a step that runs later, and doesn't order the steps.
  [[nodiscard]] bool from_before() const { return past || (def != nullptr && def->kind == OutputKind::Model); }
};
/// Something named by ID, for the help: a procedure's inputs and outputs, an event.
struct DeclaredItem {
  std::string id;
  std::string note;
  bool required = true;  ///< For what's read: false when used only if there.
};

/// One mark of a step's overlay (UI-SPEC 8.2, PLUGINS-SPEC 10): what it draws on the eye's image all
/// the time, made from one of its outputs' fields, so any interface draws it from the sample. A step's
/// marks are drawn in the order the steps run, one over the other.
struct OverlayMark {
  /// spot: a point with its size (a reflection), or each point of a polygon with its size from the
  /// same place of a vector field (torsion's wedges); cross: a point (a center); contour: a radial
  /// field's outline, with dots where it's unseen; ellipse: an ellipse field; outline: a polygon
  /// field, closed (eyelids, a face); square: a rotated square, its center a point field, its side and angle number
  /// fields (where a face was searched); eye: the 3D eye model (`model`, PLUGINS-SPEC 8.5.3) on the
  /// view its gaze is from, turned as a quaternion field says (oi/eye/orientation's), placed
  /// as the head and the slip put it when the bool setting `follow` is on: nothing of it is in the
  /// sample, the interface works it out where it draws (EyeModelOnImage); lights: where the eye model puts the reflection of each of the rig's lights (a cross each) and,
  /// when the search is round them, a circle of the search radius round each, worked out where it draws as the eye's is (GlintPlacesOnImage): the same marks as P4's
  /// predicted place and its search circle, from no output; shape: the closed curve of harmonics around a center (oi/pupil/shape).
  enum class Kind : std::uint8_t { Spot, Cross, Contour, Ellipse, Outline, Square, Eye, Lights, Shape };
  Kind kind = Kind::Spot;
  std::string output;  ///< "dpi/p4"
  /// The field drawn, by name: "p4"; in a list, "glints.position" (each item).
  std::string field;
  /// Spot: a number field with its diameter in px, or its area in px² (the glints'), of the disk it is ("size", "glints.size"); empty: a fixed spot.
  /// Square: its side.
  std::string size;
  std::uint32_t color = 0xFFFFFFFFu;  ///< 0xRRGGBBAA.
  std::string label;  ///< Written beside it ("P4"); empty: none.
  /// Square: a number field with its angle, in degrees, clockwise as displayed; empty: not turned.
  std::string angle;
  /// Shape: the two vector fields of the harmonics (cosine and sine terms, orders 2 up), the radius's number field is `size`, the
  /// center the point field `field`: the closed curve r(θ) = size + Σ (cosines cos kθ + sines sin kθ), drawn about the center.
  std::string cosines;
  std::string sines;
  /// A number field written after the label ("Face 0.87"), with its units when they're degrees
  /// ("2.3°"); empty: none.
  std::string value;
  /// An output of the whole frame (a face): the number field that says on which camera's image it
  /// is ("camera"); empty: the first camera's. An eye's output is on its view's image.
  std::string camera;
  /// Words shown on the image when the output isn't measured on a frame ("No face"); empty: none.
  std::string missing;
  /// Eye: the model drawn ("oi/eye/model"), the setting that says whether it follows the head and
  /// the slip ("calibration.gaze.eye_model.follow_head"), and its grid's spacing (deg): the globe's
  /// lines every `step`, the cornea's dots every 2 `step`, so each goes on from one of the globe's.
  std::string model;
  std::string follow;
  double step = 0.0;
  /// Lights: the per-eye setting (mm at the eye) that is the search radius, and the choice setting (`model`, `pupil`, `anywhere`) that says where it is looked for: the
  /// circles are drawn when it says `model`. The eye model is `model`. The places are worked out from the rough pupil's center (oi/pupil_approx/center), whether or not
  /// the step found a glint on the frame: `output` and `field` name the glints it gives, as every mark names one.
  std::string radius;
  std::string mode;
  /// A name that makes the step's marks sharing it a check of their own in the interface's Overlays list ("fitted shape": the pupil's), apart from the step's
  /// own marks (those with none). It is also the part of the hidden list's name after the step's ID (`<step ID>/<layer>`), so it has no comma or slash.
  std::string layer;
};
/// "spot", "cross", "contour", "ellipse", "outline", "square", "eye", "lights", "shape".
const char* to_string(OverlayMark::Kind kind);
/// {"mark": "spot", "output": "dpi/p4", "field": "p4", "size": "size", "color": "#RRGGBBAA", "label": "P4"}.
nlohmann::json to_json(const OverlayMark& mark);

/// A procedure a step offers (PLUGINS-SPEC 8), for the help: what it reads while it runs and the
/// models it fits.
struct DeclaredProcedure {
  std::string id;    ///< "grid"
  std::string name;  ///< "Calibrate"
  std::string user;  ///< What the subject does.
  std::vector<DeclaredItem> inputs;
  std::vector<DeclaredItem> outputs;
  /// What it promises (docs/interfaces.md): stable is its ID under its calibration, and that it will never need an input
  /// it does not need now. A mark of its own: marking the calibration marks no procedure. Set with
  /// Declarations::mark_procedure.
  Mark mark = Mark::Changing;
};

/// Everything one step declared: its contract (PLUGINS-SPEC 2, 3.10).
struct ComponentDeclaration {
  std::string step;       ///< Its step's ID, "oi.glints.blob-2" (in the catalog, the component's own: "oi.glints.blob")
  std::string prefix;     ///< Where its settings are: "pipeline.pupil."
  bool analysis = false;  ///< Runs after the sample is published; its outputs complete it.
  /// What its contract promises (docs/interfaces.md, D546): stable is its ID, kind and family, each stable output it
  /// gives, and that it will never require an input it does not require now. Set with Declarations::mark.
  Mark mark = Mark::Changing;
  std::string name;       ///< Display name: "Pupil (centroid)"
  /// What it gives, in at most 60 characters, for lists (UI-SPEC 13.4): "Head pose typed in, for a
  /// chin rest or bite bar".
  std::string summary;
  std::string user;       ///< For users: what it does and when to use it (PLUGINS-SPEC 11.2).
  std::string developer;  ///< For developers: how it works, assumptions.
  std::vector<DeclaredOutput> provides;
  std::vector<DeclaredInput> inputs;
  std::vector<DeclaredItem> events;
  std::vector<DeclaredProcedure> procedures;
  /// It reads the rig (PLUGINS-SPEC 8.14), through the settings' snapshot: what for, and whether it
  /// needs every camera to say how it's known (CameraKnown) to run (a calibration: PLUGINS-SPEC 8.14 (d)).
  std::string rig_note;
  bool needs_known_rig = false;
  /// What its settings in a folder of their own say they are (`<prefix>prior.*`): folder, then a
  /// phrase. An interface shows two or more settings sharing a folder as a block under the step's.
  std::vector<std::pair<std::string, std::string>> setting_folders;
  /// What it draws on the eye's image all the time (OverlayMark); empty: nothing.
  std::vector<OverlayMark> overlay;
  /// What it can draw of its own workings, only while debug mode is on and someone looks
  /// (PLUGINS-SPEC 10, debug_image.hpp); empty: nothing.
  std::vector<DebugImageDef> debug_images;
  /// How far back it reads the samples (PLUGINS-SPEC 23.3), in ms: the core keeps that much of the
  /// past for it (past.hpp). 0: none, a step of one frame. Or, when `past_setting` is set, the value
  /// of that setting of its own (seconds, like every window setting), read when tracking starts.
  double past_ms = 0.0;
  std::string past_setting;
  std::string past_note;  ///< What it reads the past for, for the help.
  /// It reads ahead (PLUGINS-SPEC 23.3): it runs beside the live path, that far behind the newest
  /// frame set, and its outputs join the sample later (lookahead.hpp). Set by reads_ahead(), even
  /// for a lookahead of 0 ms (one of its settings may say 0).
  bool reads_ahead = false;
  /// How far ahead (ms), or, when `ahead_setting` is set, that setting of its own (seconds), read when
  /// tracking starts.
  double ahead_ms = 0.0;
  std::string ahead_setting;
  std::string ahead_note;  ///< What it reads ahead for, for the help.
  /// A longer lookahead used only when reprocessing a recording (23.7, decision 3), in ms or from a
  /// setting of its own (seconds); 0 and empty: the same as live.
  double ahead_reprocessing_ms = 0.0;
  std::string ahead_reprocessing_setting;
};

/// What a step's declare() is given: settings, as before, and the outputs it provides and reads.
/// `producer` is the step's place in the order steps run (the layout's producer index).
class Declarations {
 public:
  Declarations(Settings& settings, std::string prefix, std::string step, int producer, bool analysis = false);

  [[nodiscard]] Settings& settings() { return settings_; }
  /// Where this step's own settings go: "pipeline.<step ID>." (PLUGINS-SPEC 18.7).
  [[nodiscard]] const std::string& prefix() const { return prefix_; }
  /// The step's place in the order steps run (the layout's producer index).
  [[nodiscard]] int producer() const { return producer_; }

  /// An output it gives: a measure, in the sample (Out<T>), a model it fits (ModelOut), or an image
  /// or a region it hands on for one frame (ImageOut). Which one is the definition's kind, not the
  /// step's choice (PLUGINS-SPEC 3).
  template <OutputType T>
  auto provide(std::string note = {}) {
    declaration_.provides.push_back({&T::def(), std::move(note)});
    if constexpr (T::kKind == OutputKind::Model) {
      return ModelOut(&T::def());
    } else if constexpr (T::kKind == OutputKind::Image || T::kKind == OutputKind::Region) {
      return ImageOut(&T::def());
    } else {
      return Out<T>(producer_, static_cast<int>(declaration_.provides.size()) - 1);
    }
  }
  /// An output known only at run time, by its definition: a recording giving back what its source
  /// gave (PLUGINS-SPEC 9.1). Written through the field table (write_number), not a typed handle.
  void provide(const OutputDef& def, std::string note = {}) { declaration_.provides.push_back({&def, std::move(note)}); }
  /// A model it fits, by its definition: for code shared by steps that fit different models (one
  /// regression, oi.gaze.regression's or webcam.gaze.embedding's). Typed code calls provide<T>().
  ModelOut provide_model(const OutputDef& def, std::string note = {}) {
    declaration_.provides.push_back({&def, std::move(note)});
    return ModelOut(&def);
  }
  /// An input it can't work without: a measure (In<T>), a model (ModelIn), or an image or a region
  /// (ImageIn), by the definition's kind.
  template <OutputType T>
  auto require(std::string note = {}) {
    return input<T>(true, std::move(note));
  }
  /// An input it uses when something provides it.
  template <OutputType T>
  auto can_use(std::string note = {}) {
    return input<T>(false, std::move(note));
  }
  /// It reads the rig, `SettingsSnapshot::rig()` (PLUGINS-SPEC 8.14): the cameras' lenses and poses, the
  /// lights, the screen. With `needs_known` it can't run until every camera says how it's known (a
  /// calibration's procedures wait for the cameras, 8.14 (d)).
  void reads_rig(std::string note, bool needs_known = false) {
    declaration_.rig_note = std::move(note);
    declaration_.needs_known_rig = needs_known;
  }
  /// Says what the settings in `folder` of its own prefix are, in a phrase ("how far the fit may move each
  /// from where it starts"): the block an interface gives them is titled after the folder and says it.
  void setting_folder(std::string folder, std::string note) {
    declaration_.setting_folders.emplace_back(std::move(folder), std::move(note));
  }
  /// An output read from earlier frames only (DeclaredInput::past), through the samples of the
  /// window the step declared (reads_past): `past.at(1)->get(handle, view)`. Used when there, unless
  /// `required`: then a profile with no step that provides it is a problem, as for require().
  template <OutputType T>
    requires(T::kKind == OutputKind::Measure)
  In<T> reads_from_past(std::string note = {}, bool required = false) {
    declaration_.inputs.push_back({&T::def(), required, std::move(note), true});
    return In<T>(producer_, static_cast<int>(declaration_.inputs.size()) - 1, required);
  }
  /// Display name, its short line (at most 60 characters, for lists) and the two descriptions
  /// (PLUGINS-SPEC 11.2).
  void describe(std::string name, std::string summary, std::string user, std::string developer) {
    declaration_.name = std::move(name);
    declaration_.summary = std::move(summary);
    declaration_.user = std::move(user);
    declaration_.developer = std::move(developer);
  }
  /// A mark of its overlay: what it draws on the eye all the time, from one of its outputs.
  void overlay(OverlayMark mark) { declaration_.overlay.push_back(std::move(mark)); }
  /// A debug image: what it can draw of its own workings, made only while debug mode is on and
  /// someone on this computer looks at it (ViewContext::debug, PLUGINS-SPEC 10). Eye steps only, for
  /// now.
  DebugImageOut debug_image(DebugImageDef def) {
    declaration_.debug_images.push_back(std::move(def));
    return DebugImageOut(static_cast<int>(declaration_.debug_images.size()) - 1);
  }
  void emits(std::string id, std::string note = {}) { declaration_.events.push_back({std::move(id), std::move(note)}); }
  void procedure(DeclaredProcedure p) { declaration_.procedures.push_back(std::move(p)); }
  /// Promises a procedure already declared (docs/interfaces.md): its ID under this calibration, and that it will never need
  /// an input it does not need now. The procedure's own mark, apart from the component's (mark()). It is refused when the
  /// component registers (promise_problems) for a procedure of a component that is not stable, for one that needs an output
  /// that is not stable, and for one that names an input no output has. Throws NameRefused when no such procedure was declared.
  void mark_procedure(const std::string& id, Mark mark);
  /// Reads the samples of the last `ms` milliseconds (PLUGINS-SPEC 23.3): the core keeps them and
  /// hands them over while it processes a frame (ViewContext::past, FrameSetContext::past). For eye
  /// and frame-set steps.
  void reads_past(double ms, std::string note = {}) {
    declaration_.past_ms = ms;
    declaration_.past_setting.clear();
    declaration_.past_note = std::move(note);
  }
  /// The same, as long as one of its own settings says (a number, in seconds; its full path), read when
  /// tracking starts (23.7, decision 4: the step declares it).
  void reads_past_setting(std::string path, std::string note = {}) {
    declaration_.past_ms = 0.0;
    declaration_.past_setting = std::move(path);
    declaration_.past_note = std::move(note);
  }
  /// Reads the samples of the next `ms` milliseconds (PLUGINS-SPEC 23.3): the step runs that far
  /// behind the newest frame set, beside the live path (never on it), and hands over the samples
  /// after this one (ViewContext::ahead). Its outputs join the sample later; what doesn't read them
  /// isn't delayed. For eye steps that work on the samples, not the images.
  void reads_ahead(double ms, std::string note = {}) {
    declaration_.reads_ahead = true;
    declaration_.ahead_ms = ms;
    declaration_.ahead_setting.clear();
    declaration_.ahead_note = std::move(note);
  }
  /// The same, as far as one of its own settings says (a number, in seconds; its full path), read when
  /// tracking starts.
  void reads_ahead_setting(std::string path, std::string note = {}) {
    declaration_.reads_ahead = true;
    declaration_.ahead_ms = 0.0;
    declaration_.ahead_setting = std::move(path);
    declaration_.ahead_note = std::move(note);
  }
  /// A longer lookahead used only when reprocessing a recording (PLUGINS-SPEC 23.7, decision 3): a
  /// recording's sidecar says which one each output was made with. After reads_ahead().
  void reads_ahead_when_reprocessing(double ms) {
    declaration_.ahead_reprocessing_ms = ms;
    declaration_.ahead_reprocessing_setting.clear();
  }
  void reads_ahead_when_reprocessing_setting(std::string path) {
    declaration_.ahead_reprocessing_ms = 0.0;
    declaration_.ahead_reprocessing_setting = std::move(path);
  }

  /// Promises this step's contract (docs/interfaces.md, D546): its ID, kind and family, each stable output it gives,
  /// and that it will never require an input it does not require now; so it may require only stable outputs, and one
  /// that requires another is refused when it registers (promise_problems). Its settings are not in it: each is
  /// promised by its own address, with Settings::mark.
  void mark(Mark mark);

  [[nodiscard]] const ComponentDeclaration& declaration() const { return declaration_; }
  [[nodiscard]] ComponentDeclaration take() { return std::move(declaration_); }

 private:
  template <OutputType T>
  auto input(bool required, std::string note) {
    declaration_.inputs.push_back({&T::def(), required, std::move(note)});
    if constexpr (T::kKind == OutputKind::Model) {
      return ModelIn(&T::def(), required);
    } else if constexpr (T::kKind == OutputKind::Image || T::kKind == OutputKind::Region) {
      return ImageIn(&T::def(), required);
    } else {
      return In<T>(producer_, static_cast<int>(declaration_.inputs.size()) - 1, required);
    }
  }

  Settings& settings_;
  std::string prefix_;
  int producer_;
  ComponentDeclaration declaration_;
};

/// A profile whose declarations don't fit together: every problem found, one per line.
class LayoutError : public std::runtime_error {
 public:
  explicit LayoutError(std::vector<std::string> problems);
  ~LayoutError() override;  // defined in the core: one type in every library (as CommandError)
  [[nodiscard]] const std::vector<std::string>& problems() const { return problems_; }

 private:
  std::vector<std::string> problems_;
};

/// How a value is stored, for consumers that read fields without knowing their type.
enum class ScalarType : std::uint8_t { Float64, Float32, Int32, Status };

/// One field of one output instance, down to its numbers: a row of the layout's field table.
struct FieldColumn {
  const OutputDef* output = nullptr;
  int producer = -1;  ///< The step that writes it (several may write one output, PLUGINS-SPEC 18.6).
  const FieldDef* field = nullptr;  ///< The field (or list item field) it belongs to; nullptr for the header's.
  int instance = 0;   ///< Which view, eye (0 left, 1 right), or 0 for the frame set.
  int eye = -1;       ///< The eye it's about; -1 for frame-set outputs.
  bool analysis = false;  ///< Written by an analysis: there when the sample is complete.
  /// Written by a step that reads ahead (PLUGINS-SPEC 23.3): its place among them, the sample's
  /// bit that says it's there (SampleBlock::ahead_done). -1: the live path's.
  int ahead = -1;
  std::string path;   ///< "status", "quality", "center.x", "glints[1].position.x", "contour.radii"
  std::string units;  ///< Of this column (the field's part: an ellipse's angle is deg, its center px).
  std::string signs;  ///< What its sign says (FieldDef::signs): "+ right", "+ clockwise", "none".
  ScalarType scalar = ScalarType::Float64;
  std::size_t offset = 0;  ///< In the block.
  int length = 1;          ///< > 1: an array of that many values (radii, heights, x and y of points).
  /// For arrays and list items: where the count in use is (Int32), or -1. A list item i is in
  /// use while i < count; an array's values beyond count (x2 for points) are unused.
  std::ptrdiff_t count_offset = -1;
  int item = -1;  ///< For a list item's field: which item.
  const FieldDef* list = nullptr;  ///< For a list item's field: the list.
};

/// Frees memory allocated for blocks (aligned to a cache line).
struct AlignedBytesFree {
  void operator()(std::byte* p) const;
};

/// Where each output of a profile lives in a sample (PLUGINS-SPEC 3.10). Built once, when the
/// profile loads; immutable afterwards, and shared by every block made with it.
class SampleLayout {
 public:
  struct Entry {
    const OutputDef* def = nullptr;
    int producer = -1;       ///< Index into producers().
    bool analysis = false;
    /// Its producer reads ahead: its place among those that do (its bit in the sample's
    /// ahead_done), -1 for the live path's (PLUGINS-SPEC 23.3).
    int ahead = -1;
    std::size_t offset = 0;  ///< Of instance 0's header.
    std::size_t stride = 0;  ///< Between instances.
    int count = 0;           ///< Instances: views, eyes, or 1.
  };

  /// For build(): what each input of each step is connected to (PLUGINS-SPEC 18.3), per step
  /// and per input in the order it declared them: a producer's index, kUnconnected, or kAny
  /// (the first step before it that provides the input's ID).
  using Connections = std::vector<std::vector<int>>;
  static constexpr int kUnconnected = -1;
  static constexpr int kAny = -2;
  /// Connected to nothing because the connection was refused, its problem already said.
  static constexpr int kRefused = -3;
  /// At most this many steps that read ahead (a bit each in a sample's ahead_done).
  static constexpr int kMaxAhead = 64;

  /// Checks the declarations of a profile's steps, given in the order they run (frame-set
  /// stages, eye stages, calibration, analysis), with what each input is connected to (none
  /// given: kAny for every input), and lays out what they provide for `view_eyes.size()` views
  /// (each view's eye). Throws LayoutError with every problem found.
  static std::shared_ptr<const SampleLayout> build(const std::vector<ComponentDeclaration>& steps,
                                                   std::vector<Eye> view_eyes, const Connections& connections = {});

  [[nodiscard]] std::size_t size() const { return size_; }  ///< Bytes per block.
  [[nodiscard]] const std::vector<Entry>& entries() const { return entries_; }
  /// The entry of an output type: the first step that provides it, in the order they run, or
  /// nullptr if none does. For readers that want "the" output (several may provide it).
  [[nodiscard]] const Entry* entry(int output_index) const {
    if (output_index < 0 || output_index >= static_cast<int>(by_index_.size())) return nullptr;
    const int e = by_index_[static_cast<std::size_t>(output_index)];
    return e < 0 ? nullptr : &entries_[static_cast<std::size_t>(e)];
  }
  /// The k-th output a producer declared, or nullptr.
  [[nodiscard]] const Entry* output_entry(int producer, int k) const { return lookup(output_base_, outputs_, producer, k); }
  /// What the k-th input of a producer is connected to, or nullptr (unconnected).
  [[nodiscard]] const Entry* input_entry(int producer, int k) const { return lookup(input_base_, inputs_, producer, k); }
  /// What a producer reads for an output ID (its first input of that ID), or nullptr.
  [[nodiscard]] const Entry* entry_read_by(int producer, const OutputDef* def) const;
  /// How many steps provide an output (columns then say which, PLUGINS-SPEC 18.8).
  [[nodiscard]] int producers_of(const OutputDef* def) const;
  [[nodiscard]] const std::vector<std::string>& producers() const { return producers_; }
  /// Each producer's place among the steps that read ahead (PLUGINS-SPEC 23.3), -1 for the others.
  [[nodiscard]] const std::vector<int>& ahead_of_producer() const { return ahead_; }
  /// How many producers read ahead.
  [[nodiscard]] int ahead_count() const { return ahead_count_; }
  /// Where each producer's settings are ("pipeline.glints."): sizes set by a setting are found there.
  [[nodiscard]] const std::vector<std::string>& producer_prefixes() const { return prefixes_; }
  [[nodiscard]] int view_count() const { return static_cast<int>(view_eyes_.size()); }
  [[nodiscard]] Eye view_eye(int view) const { return view_eyes_.at(static_cast<std::size_t>(view)); }
  /// The first view of an eye, or -1 if the eye has none.
  [[nodiscard]] int view_of(Eye eye) const {
    for (std::size_t v = 0; v < view_eyes_.size(); ++v) {
      if (view_eyes_[v] == eye) return static_cast<int>(v);
    }
    return -1;
  }
  /// How many instances an output of this scope has.
  [[nodiscard]] int instances(Scope scope) const;
  /// Every field of every output instance, in layout order: status, held, quality, then the
  /// fields, flattened to numbers.
  [[nodiscard]] const std::vector<FieldColumn>& field_table() const { return field_table_; }
  /// An empty block (every slot not measured, every field NaN or empty), copied to clear one.
  [[nodiscard]] const std::byte* blank() const { return blank_.get(); }

  ~SampleLayout();
  SampleLayout(const SampleLayout&) = delete;
  SampleLayout& operator=(const SampleLayout&) = delete;

 private:
  SampleLayout() = default;
  void make_field_table();
  [[nodiscard]] const Entry* lookup(const std::vector<int>& base, const std::vector<int>& flat, int producer, int k) const {
    if (producer < 0 || producer >= static_cast<int>(base.size()) || k < 0) return nullptr;
    const std::size_t at = static_cast<std::size_t>(base[static_cast<std::size_t>(producer)] + k);
    const std::size_t end = static_cast<std::size_t>(producer) + 1 < base.size() ? static_cast<std::size_t>(base[static_cast<std::size_t>(producer) + 1]) : flat.size();
    if (at >= end) return nullptr;
    const int e = flat[at];
    return e < 0 ? nullptr : &entries_[static_cast<std::size_t>(e)];
  }

  std::vector<Entry> entries_;
  std::vector<int> by_index_;  // output index → its first producer's entry, -1 if not laid out
  std::vector<int> output_base_, outputs_;  // producer p's outputs: outputs_[output_base_[p] + k], an entry
  std::vector<int> input_base_, inputs_;    // producer p's inputs: inputs_[input_base_[p] + k], an entry or -1
  std::vector<std::string> producers_;
  std::vector<std::string> prefixes_;
  std::vector<int> ahead_;  // per producer: its place among those that read ahead, or -1
  int ahead_count_ = 0;
  std::vector<Eye> view_eyes_;
  std::size_t size_ = 0;
  std::unique_ptr<std::byte, AlignedBytesFree> blank_;
  std::vector<FieldColumn> field_table_;
};

using SampleLayoutPtr = std::shared_ptr<const SampleLayout>;

/// What a slot holds, read through an input handle: its value and its header. Empty (false) when
/// the profile has no step that provides the output (a "can use" input).
template <OutputType T>
struct Output {
  const T* value = nullptr;
  const SlotHeader* header = nullptr;

  explicit operator bool() const { return value != nullptr; }
  [[nodiscard]] bool good() const { return header && header->status == Status::Good; }
  [[nodiscard]] Status status() const { return header ? header->status : Status::NotMeasured; }
  const T* operator->() const { return value; }
  const T& operator*() const { return *value; }
};


/// What the core knows about a view on a frame (PLUGINS-SPEC 4.1): which camera, which part of
/// it, and when that camera's frame was taken (its own raw `hw_timestamp`).
struct ViewInfo {
  bool tracked = false;  ///< The view has a camera and a frame this time.
  int camera = -1;
  Rect region;      ///< The part of the camera image looked at, full-sensor coordinates.
  Corners corners;  ///< When the view is a quadrilateral (a face stage's eye region).
  std::uint64_t frame_number = 0;
  double hw_timestamp = kNaN;
  int display_pixels = 0;  ///< Size its image is shown at, when a stage resamples it; 0: as is.
};

/// What's known about a sample besides its outputs.
struct SampleInfo {
  std::uint64_t sequence = 0;
  std::uint64_t frame_number = 0;
  std::int64_t source_position = -1;
  /// The set's time (SPEC 9.5): the real time of the sample's measurement, in seconds from the source's first set, the mean of the
  /// set's cameras' own times (FrameSet::time). Never when it arrived (`times.arrival`, for debugging).
  double time = kNaN;
  StageTimes times;
  /// The samples jumped before this one: a seek, a looping file starting again, a camera's frame
  /// numbers starting again. Plugins that keep state across frames have been reset.
  bool discontinuity = false;
  std::array<ViewInfo, kMaxViews> views{};
};

class SamplePool;

/// One frame's outputs, laid out by a SampleLayout. Owned by a SamplePool, or standalone.
class SampleBlock {
 public:
  SampleInfo info;

  /// A standalone block, outside any pool: empty, or a copy of another (a calibration keeps the
  /// samples it collected; tests make their own).
  static std::unique_ptr<SampleBlock> make(SampleLayoutPtr layout);
  static std::unique_ptr<SampleBlock> copy_of(const SampleBlock& other);

  [[nodiscard]] const SampleLayout& layout() const { return *layout_; }
  [[nodiscard]] const SampleLayoutPtr& layout_ptr() const { return layout_; }
  [[nodiscard]] const std::byte* data() const { return data_; }

  /// Reads an input: the output it's connected to (PLUGINS-SPEC 18.3). Empty when it's
  /// unconnected, or the handle isn't this layout's.
  template <OutputType T>
  [[nodiscard]] Output<T> get(In<T> in, int instance = 0) const {
    return at<T>(layout_->input_entry(in.producer(), in.input()), instance);
  }
  /// Reads what a step wrote through its own handle: on an earlier sample, its own past
  /// (PLUGINS-SPEC 23.3). Empty when the handle isn't this layout's.
  template <OutputType T>
  [[nodiscard]] Output<T> get(Out<T> out, int instance = 0) const {
    return at<T>(layout_->output_entry(out.producer(), out.output()), instance);
  }
  /// Reads any output (consumers: the interface, the recorder). Empty while it's an output of a step
  /// that reads ahead that hasn't added it yet (PLUGINS-SPEC 23.3).
  template <OutputType T>
  [[nodiscard]] Output<T> read(int instance = 0) const {
    const SampleLayout::Entry* e = layout_->entry(T::def().index);
    if (e && !ahead_there(e->ahead)) return {};
    return at<T>(e, instance);
  }
  /// Reads an entry of this layout (one producer's output, PLUGINS-SPEC 18.6).
  template <OutputType T>
  [[nodiscard]] Output<T> at(const SampleLayout::Entry* e, int instance = 0) const {
    if (!e || e->def->index != T::def().index || instance < 0 || instance >= e->count) return {};
    const std::byte* p = data_ + e->offset + static_cast<std::size_t>(instance) * e->stride;
    return {std::launder(reinterpret_cast<const T*>(p + sizeof(SlotHeader))), std::launder(reinterpret_cast<const SlotHeader*>(p))};
  }

  /// Reads any output for an eye: a per-view output from the eye's (first) view, a per-eye output
  /// for the eye, a frame-set output as is. Empty when the eye has no view.
  template <OutputType T>
  [[nodiscard]] Output<T> read(Eye eye) const {
    if constexpr (T::kScope == Scope::View) {
      return read<T>(layout_->view_of(eye));
    } else if constexpr (T::kScope == Scope::Eye) {
      return read<T>(index(eye));
    } else {
      return read<T>(0);
    }
  }
  /// The core's record of an eye's (first) view on this frame, or nullptr if the eye has none.
  [[nodiscard]] const ViewInfo* view_info(Eye eye) const {
    const int v = layout_->view_of(eye);
    return v < 0 ? nullptr : &info.views[static_cast<std::size_t>(v)];
  }

  /// Marks an output instance as measured on this frame (status, quality, producer) and returns
  /// its value to fill. Only the step that provides it can: a handle from another step, or
  /// one for an output the layout doesn't have, throws std::logic_error.
  template <OutputType T>
  T& write(Out<T> out, int instance, Status status, double quality = kNaN) {
    std::byte* p = slot(T::def().index, out.producer(), out.output(), instance);
    auto* h = std::launder(reinterpret_cast<SlotHeader*>(p));
    h->status = status;
    h->producer = static_cast<std::uint16_t>(out.producer());
    h->quality = static_cast<float>(quality);
    return *std::launder(reinterpret_cast<T*>(p + sizeof(SlotHeader)));
  }
  template <OutputType T>
  void set(Out<T> out, int instance, const T& value, Status status, double quality = kNaN) {
    write(out, instance, status, quality) = value;
  }
  /// Back to empty: every slot not measured, every field NaN, the info reset.
  void clear();

  /// The sample is ready in stages (PLUGINS-SPEC 3.10, 23.3): published with the live path's
  /// outputs, then each step that reads ahead adds its own, later, on another thread. Bit k: the k-th
  /// such step (SampleLayout::Entry::ahead) has added them. Readers that may get the sample before
  /// then (read(), read_number) see those outputs only once their bit is set (acquire: what the step
  /// wrote is visible).
  [[nodiscard]] std::uint64_t ahead_done() const { return ahead_done_.load(std::memory_order_acquire); }
  [[nodiscard]] bool ahead_there(int ahead) const {
    return ahead < 0 || (ahead_done() >> static_cast<unsigned>(ahead) & 1U) != 0;
  }
  /// The k-th step that reads ahead has written its outputs (release: they're visible to whoever
  /// sees the bit). Only the thread that runs those steps calls it.
  void mark_ahead_done(int ahead) {
    ahead_done_.fetch_or(std::uint64_t{1} << static_cast<unsigned>(ahead), std::memory_order_release);
  }

 private:
  friend class SamplePool;
  friend class SampleRef;
  friend void write_number(SampleBlock& block, const FieldColumn& column, int i, double value);
  std::byte* slot(int index, int producer, int output, int instance);

  SampleLayoutPtr layout_;
  std::byte* data_ = nullptr;
  std::unique_ptr<std::byte, AlignedBytesFree> own_;  // standalone blocks: their memory
  std::atomic<int> refs_{0};
  std::atomic<std::uint64_t> ahead_done_{0};
  SamplePool* pool_ = nullptr;
};

/// A counted reference to a block, like FrameRef: the last one returns it to its pool.
class SampleRef {
 public:
  SampleRef() = default;
  SampleRef(const SampleRef& other) : block_(other.block_) { retain(); }
  SampleRef(SampleRef&& other) noexcept : block_(other.block_) { other.block_ = nullptr; }
  SampleRef& operator=(const SampleRef& other);
  SampleRef& operator=(SampleRef&& other) noexcept;
  ~SampleRef() { release(); }
  /// Shares a standalone block (SampleBlock::make): the last reference deletes it. A remote client
  /// hands out the samples it rebuilds like the engine's own.
  static SampleRef adopt(std::unique_ptr<SampleBlock> block) { return SampleRef(block.release()); }

  [[nodiscard]] const SampleBlock* get() const { return block_; }
  const SampleBlock* operator->() const { return block_; }
  const SampleBlock& operator*() const { return *block_; }
  explicit operator bool() const { return block_ != nullptr; }
  /// Writable access, for the live path filling the block (before it's shared).
  [[nodiscard]] SampleBlock* writable() const { return block_; }
  [[nodiscard]] int use_count() const { return block_ ? block_->refs_.load() : 0; }
  void reset() {
    release();
    block_ = nullptr;
  }

 private:
  friend class SamplePool;
  explicit SampleRef(SampleBlock* block) : block_(block) { retain(); }
  void retain() const {
    if (block_) block_->refs_.fetch_add(1, std::memory_order_relaxed);
  }
  void release();

  SampleBlock* block_ = nullptr;
};

/// Preallocated blocks of one layout: getting one never allocates.
class SamplePool {
 public:
  SamplePool(SampleLayoutPtr layout, std::size_t count);
  ~SamplePool();
  SamplePool(const SamplePool&) = delete;
  SamplePool& operator=(const SamplePool&) = delete;

  /// A cleared block, or an empty reference if every block is in use.
  [[nodiscard]] SampleRef acquire();
  [[nodiscard]] std::size_t capacity() const { return blocks_.size(); }
  [[nodiscard]] std::size_t available() const;
  [[nodiscard]] const SampleLayout& layout() const { return *layout_; }

 private:
  friend class SampleRef;
  void give_back(SampleBlock* block);

  SampleLayoutPtr layout_;
  std::size_t stride_ = 0;
  std::byte* memory_ = nullptr;
  std::vector<std::unique_ptr<SampleBlock>> blocks_;
  mutable std::mutex mutex_;
  std::vector<SampleBlock*> free_;
};

/// A field table entry's value as a number (element i of an array): NaN for an unused list item
/// or array element; a status as its number; a label as its index.
double read_number(const SampleBlock& block, const FieldColumn& column, int i = 0);
/// The opposite: writes a field table number into a block (a remote client rebuilding a sample,
/// ENGINE-SPEC 5.9). NaN in an integer is 0.
void write_number(SampleBlock& block, const FieldColumn& column, int i, double value);

/// A point output for an eye, by ID ("oi/pupil/center"): its first point field, or its first
/// ellipse's center. For readers that know only the ID, such as a setting's preview (UI-SPEC 8.2).
/// Empty when no step of the profile provides it, or it isn't measured (status not good).
std::optional<Point> read_point(const SampleBlock& block, std::string_view id, Eye eye);
/// The same for one view (an eye's output for the view's eye).
std::optional<Point> read_point_of_view(const SampleBlock& block, std::string_view id, int view);

/// An output measured for a view (status good): its definition and its value's bytes, read by its
/// fields' offsets. Empty when no step gives it, or it isn't measured. For readers that know only
/// names, such as an overlay (OverlayMark).
struct OutputValue {
  const OutputDef* def = nullptr;
  const std::byte* data = nullptr;
  Status status = Status::NotMeasured;
};
/// `measured_only` false: also when its status isn't good (its fields may say why, or where).
std::optional<OutputValue> read_output_of_view(const SampleBlock& block, std::string_view id, int view,
                                               bool measured_only = true);
/// A field of an output by name ("center"; in a list, "glints.position"): the field, and the list
/// it's an item of (or nullptr). nullptr when the output has no such field.
const FieldDef* find_field(const OutputDef& def, std::string_view path, const FieldDef** list = nullptr);

}  // namespace oi
