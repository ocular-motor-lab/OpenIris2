// Declared settings (spec 13.3, 13.4).
//
// Each setting is declared once: path, type, default, range, units, help, static or dynamic. The
// UI builds its forms from the declarations; profiles, the remote API and the logs use the path.
// Processing reads an immutable snapshot at the start of each frame, so a change applies at the
// next frame boundary, with no locks on the hot path and nothing half-applied.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <map>
#include <optional>
#include <shared_mutex>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "openiris/mark.hpp"
#include "openiris/rig.hpp"

namespace oi {

enum class ParamType : std::uint8_t { Bool, Int, Double, Choice, Text };

using Value = std::variant<bool, std::int64_t, double, std::string>;

/// What the interface draws on an eye's image while a setting is hovered or changed (UI-SPEC 8.2,
/// PLUGINS-SPEC 10): one of a few primitives with parameters, so a component describes its own
/// preview and any interface (the app, a remote client, the help) draws or shows it the same way.
///
/// - Tint: the pixels a gray level selects: darker than it, at least as bright, or within a band
///   of half-width `width` around it.
/// - Circle: the setting as a circle's radius, diameter or area.
/// - Range: the smallest and largest circle of a range set by two settings (each a radius,
///   diameter or area). The end that is the setting in use is drawn bold, the other faint.
///
/// A value is a setting, by path, or the setting itself when empty. A path without a dot is a
/// sibling, under the same prefix (Settings::declare makes it a full path). A per-eye setting is
/// named by its base path and read for the eye shown. Circles are centered on a point output
/// (`center`, its first point or ellipse field), else on the image's center.
struct Preview {
  enum class Kind : std::uint8_t { None, Tint, Circle, Range, Zoom };
  enum class Test : std::uint8_t { Below, Above, Band };
  enum class Size : std::uint8_t { Radius, Diameter, Area };
  /// A circle's size: a setting (empty: the setting itself), and what it is of the circle.
  struct Circle {
    std::string setting;
    Size size = Size::Radius;
    bool operator==(const Circle&) const = default;
  };

  /// The colors of the shorthands, as 0xRRGGBBAA.
  static constexpr std::uint32_t kBlue = 0x4C8DFFFFu;
  static constexpr std::uint32_t kYellow = 0xFFD60AFFu;
  static constexpr std::uint32_t kCyan = 0x34D3EBFFu;
  static constexpr std::uint32_t with_alpha(std::uint32_t rgba, std::uint32_t a) { return (rgba & 0xFFFFFF00u) | (a & 0xFFu); }

  Kind kind = Kind::None;
  Test test = Test::Below;  ///< Tint.
  std::string level;        ///< Tint: the gray level's setting (empty: this one).
  std::string width;        ///< Tint, Band: the half-width's setting (empty: this one).
  /// Tint: the setting of a smoothing radius (a binomial kernel, smoothing.hpp) the gray levels go
  /// through first, as the step that reads them does; empty: none.
  std::string blur;
  Circle circle;            ///< Circle.
  std::string label;        ///< Circle: a word written beside the circle ("P4"); the interface numbers it when there are several places ("P1.2"); empty: none.
  Circle min, max;          ///< Range.
  std::string center;       ///< Circle, Range, Zoom: a point output's ID ("oi/pupil/center"); empty: the image's center (Zoom: none, nothing is drawn).
  /// Zoom: a window onto the image, magnified in the corner of it farthest from the window, around the place `center` names (else `fallback`'s: where a spot should be
  /// on a frame that has none), `window_mm` the half of its side at the eye. The pixels above a level are tinted: the number a step gives (field `level_field` of the
  /// output `level_output`, as the step worked it out for the frame, so a level that follows the frame's brightness is drawn as it is used), on the image
  /// smoothed by `blur` as the step does. P4's threshold is one (P4-SPEC 7).
  std::string fallback;
  std::string level_output, level_field;
  /// Zoom: the pixels the step leaves out of its search are shaded: those outside the ellipse the output `keep_output` gives (its ellipse field: the pupil's), shrunk
  /// by the setting `keep_shrink` (px), and those within the setting `drop_radius` (px) of the point output `drop_center` (its first point: P1). Each is optional.
  std::string keep_output, keep_shrink, drop_center, drop_radius;
  /// Zoom: a cross in this color (0xRRGGBBAA; 0: none) at the place `center` names, when the step has found one (not at the fallback).
  std::uint32_t mark = 0;
  double window_mm = 0;
  std::uint32_t color = 0;  ///< 0xRRGGBBAA.

  Preview() = default;
  /// A shorthand (UI-SPEC 8.2): "threshold-below", "threshold-above", "edge-band" (around the
  /// sibling `threshold`); empty: none. Throws std::invalid_argument for any other name.
  Preview(const char* shorthand);         // NOLINT(google-explicit-constructor): d.preview = "edge-band"
  Preview(const std::string& shorthand);  // NOLINT(google-explicit-constructor)

  static Preview tint(Test test, std::string level = {}, std::string width = {}, std::uint32_t color = 0);
  static Preview tint_below(std::string level = {}) { return tint(Test::Below, std::move(level), {}, with_alpha(kBlue, 130)); }
  static Preview tint_above(std::string level = {}) { return tint(Test::Above, std::move(level), {}, with_alpha(kYellow, 150)); }
  /// The pixels within this setting (or `width`) of `around`.
  static Preview tint_band(std::string around, std::string width = {}) {
    return tint(Test::Band, std::move(around), std::move(width), with_alpha(kCyan, 150));
  }
  /// A zoom with the pixels a search leaves out shaded (see `keep_output`).
  [[nodiscard]] Preview leaving_out(std::string keep_output, std::string keep_shrink, std::string drop_center, std::string drop_radius) const {
    Preview p = *this;
    p.keep_output = std::move(keep_output);
    p.keep_shrink = std::move(keep_shrink);
    p.drop_center = std::move(drop_center);
    p.drop_radius = std::move(drop_radius);
    return p;
  }
  /// A zoom with a cross at the place found, in the color the image's own mark of it has.
  [[nodiscard]] Preview marking(std::uint32_t rgba) const {
    Preview p = *this;
    p.mark = rgba;
    return p;
  }
  /// The same tint (a zoom's too), on the image smoothed by the radius `setting` gives.
  [[nodiscard]] Preview smoothed_by(std::string setting) const {
    Preview p = *this;
    p.blur = std::move(setting);
    return p;
  }
  static Preview circle_of(Size size, std::string center = {}, std::uint32_t color = kCyan, std::string setting = {}, std::string label = {});
  /// A magnified window around `center` (else `fallback`), `window_mm` half its side, the pixels above the number `level_output`'s `level_field` gives tinted.
  static Preview zoom(std::string center, std::string fallback, std::string level_output, std::string level_field, double window_mm,
                      std::uint32_t color = with_alpha(kYellow, 150));
  static Preview range(Circle min, Circle max, std::string center = {}, std::uint32_t color = kBlue);

  [[nodiscard]] bool empty() const { return kind == Kind::None; }
  /// Sibling names made full paths, for a setting at `path` (its base path if per eye).
  [[nodiscard]] Preview resolved(const std::string& path) const;
  bool operator==(const Preview&) const = default;
};

const char* to_string(Preview::Test test);
const char* to_string(Preview::Size size);
/// As JSON for the component catalog, settings named by path, this setting's omitted: {"tint":
/// "below", "blur": "pipeline.pupil.blur"}, {"tint": "band", "level": "pipeline.pupil.threshold"}, {"circle": {"size":
/// "diameter"}, "center": "oi/pupil/center"}, {"range": {"min": {…}, "max": {…}}}, {"zoom": {"window_mm": 0.75, "fallback": "oi/p4/predicted",
/// "level": {"output": "oi/p4", "field": "level"}, "keep": {"output": "oi/pupil/ellipse", "shrink": "pipeline.p4.blob.edge_margin"}, "drop": {"center":
/// "oi/glints", "radius": "pipeline.p4.blob.p1_exclusion"}}, "center": "oi/p4", "blur": "pipeline.p4.blob.blur"}; "color" as "#RRGGBBAA". Null when empty.
nlohmann::json to_json(const Preview& p);
/// The opposite, for a remote interface: a preview from that JSON (empty for null).
Preview preview_from_json(const nlohmann::json& j);

/// A value that means something special, shown as words in place of the number (UI-SPEC 13.3):
/// 0 threads is "All cores".
struct NamedValue {
  Value value;
  std::string words;
  bool operator==(const NamedValue&) const = default;
};

/// A typical way to run a source's cameras (D585): the image size and the frame rate, picked together. The size is what every
/// camera is asked for (`camera.size.*`) or its window's width and height (`camera.roi.width|height`), whichever the source has.
struct CameraMode {
  int width = 0;
  int height = 0;
  double frame_rate = 0;
  bool operator==(const CameraMode&) const = default;
};

/// What several settings that are one thing are (UI-SPEC 13.3), and so how they're drawn.
enum class GroupKind : std::uint8_t { Rectangle, Size, Point, Place, Angles, Range };
/// "rectangle", "size", "point", "place", "angles", "range".
const char* to_string(GroupKind kind);
/// The opposite; throws std::invalid_argument for any other name.
GroupKind group_kind_from_string(const std::string& name);

/// Settings that are one thing, drawn as one row and changed as one (UI-SPEC 13.3): an eye's region
/// is a rectangle of four settings. The parts stay settings of their own (profiles, scripts and logs
/// name them as before); a group is a declaration over them (Settings::declare_group).
struct GroupDesc {
  /// The group's own path ("eyes.left", "source.cameras.synthetic.camera0.roi"); for a group of per-eye
  /// settings, its base path with the eye's suffix ("pipeline.pupil.size.left").
  std::string path;
  /// For a group of per-eye settings: the path without the eye ("pipeline.pupil.size"). Empty
  /// otherwise.
  std::string base;
  GroupKind kind = GroupKind::Rectangle;
  std::string label;
  std::string help;
  /// The parts, in the order they're drawn: (its part, the setting's path). Parts by kind:
  /// rectangle x, y, width, height; size width, height; point x, y; place x, y, z; angles yaw,
  /// pitch (and roll); range min, max.
  std::vector<std::pair<std::string, std::string>> parts;
  /// A rectangle or size on a camera's image: that camera (its sensor bounds a rectangle; a size
  /// is what's asked of it). -1: none.
  int camera = -1;
  /// A rectangle on the camera that sees this eye (0 left, 1 right), whichever it is. -1: none.
  int eye_camera = -1;
  /// A place: the path of the angles group of what is placed (a camera, a light), which points somewhere from there. The interface keeps it
  /// pointing at an eye when the place is edited, and gives that angles group an Aim row (the typical head's eyes, or custom). Empty: none.
  std::string aim;
  /// Words for when every part has the value ("Automatic" when all are 0).
  std::vector<NamedValue> named;
  /// Optional check of the whole, given the parts' values in order: an error, or empty. A range's
  /// min at most its max is always checked.
  std::function<std::string(const std::vector<Value>&)> check;
};

/// The busiest state a setting can change in. A setting that can't change while recording can still
/// change while tracking, and one that can change only while idle can't change in either.
enum class Live : std::uint8_t { Idle, Tracking, Recording };
const char* to_string(Live live);  ///< "idle", "tracking", "recording"
/// False for anything else.
bool parse_live(const std::string& text, Live& out);

struct ParamDesc {
  std::string path;   ///< e.g. "pipeline.pupil.threshold"
  std::string label;  ///< Short name for the UI. Defaults to the last part of the path.
  ParamType type = ParamType::Double;
  Value default_value = 0.0;
  double min = 0.0;   ///< For Int and Double.
  double max = 0.0;   ///< For Int and Double; min == max means no range.
  std::string units;
  std::string help;
  Live live = Live::Recording;       ///< The busiest state it can change in.
  /// The interface that declared it draws and changes it itself (a list kept by clicking on its
  /// views): the Settings window doesn't list it. The profile still keeps it.
  bool internal = false;
  std::vector<std::string> choices;  ///< For Choice: the allowed values (stored as Text).
  /// Optional extra check: returns an error message, or empty if the value is fine.
  std::function<std::string(const Value&)> check;
  /// What the UI draws on the eye image while the value changes (UI-SPEC 8.2): a Preview, or one
  /// of its shorthands ("threshold-below"…). A setting with one is a subject parameter: it's
  /// adjusted watching the eye, in the Eyes tab (UI-SPEC 5.3).
  Preview preview;
  /// The command the interface's *Auto* button runs for this setting (issue #77): it measures the value from the picture, once, or sets
  /// the value that is usually right, and writes it into the setting; called without arguments it does every eye's, with {"setting": path}
  /// one. The value stays a setting, visible, saved in the profile, the same in a recording and its reprocessing. The interface offers
  /// one Auto for the subject parameters that declare one, each command once. Empty: none.
  std::string auto_command;
  /// A camera's setting that is adjusted watching its image, in the Cameras tab (as `preview` is for the eye's,
  /// in the Eyes tab): its exposure and gain, how it is mounted. The setting's path says which camera.
  bool with_image = false;
  /// The standard this setting is declared from (standard_settings.hpp, D538): "camera.exposure", "source.frame_rate"; empty: the component's own.
  /// What the core declares as common to a kind of component is what it promises: declaring one marks the setting stable.
  /// An interface or a script finds a camera's exposure by it, whatever the source.
  std::string standard;
  /// For the standard `source.frame_rate`: the typical modes the source declares (D585), each a size and a rate set together. Empty: none,
  /// the size and the rate are only set one by one ("Custom").
  std::vector<CameraMode> modes;
  /// The family whose shared setting this is (families.hpp, PLUGINS-SPEC 25.4): "pupil" for `pipeline.pupil.threshold`, declared from the
  /// family's record, one value for every method; empty: a component's own, or the engine's.
  std::string family;
  /// For Choice: its values are clockwise turns in degrees ("0", "90", "180", "270"). The interface draws them as buttons side by
  /// side, each an up arrow turned by it, in place of a drop-down.
  bool turns = false;
  /// For a setting that joins the camera's sentence in the Cameras tab ("Camera 0 sees the left eye directly with up pointing ↑"): the words
  /// that lead into it ("with up pointing"). Empty: it follows without any.
  std::string lead;
  /// For a Bool: how its two values are said, {false, true} ("directly", "via mirror"). The interface draws it as a
  /// drop-down of the two in place of a check box, and a camera's (`with_image`) joins the sentence "Camera N sees … …" in the Cameras tab.
  std::vector<std::string> words;
  /// A setting of the simulated world (a simulator's subject, its look and its image: not the device), the interface keeps in the
  /// Rig, folded, grouped under `section` (the PI, 2026-11-25). A camera's own controls (region, exposure, gain) are the device's.
  bool simulation = false;
  std::string section;  ///< For a simulation setting: the heading it is grouped under.
  /// Per-eye settings (UI-SPEC 8.1): declared once as `base`, stored as base + ".left" and
  /// base + ".right". `eye` is 0 (left) or 1 (right); -1 for ordinary settings.
  std::string base;
  int eye = -1;
  /// Which of the eye's views (PLUGINS-SPEC 19.4): 0 its first (base + ".left"), r an other one,
  /// its own setting base + ".left_" + (r + 1), for an eye seen by several cameras.
  int view = 0;
  /// A text that is a path on the engine's computer: "folder" or "file", so an interface can offer
  /// its dialog to choose one. Empty: not a path.
  std::string path_kind;
  /// For a file: the extensions it may have, without the dot ("onnx"), for that dialog's filter.
  /// Empty: any file.
  std::vector<std::string> file_types;
  /// A number that names something rather than measuring an amount (a port, a camera's index): a
  /// box to type in, never a slider (UI-SPEC 13.3).
  bool typed = false;
  /// Values that mean something special, shown as words (UI-SPEC 13.3).
  std::vector<NamedValue> named;
  /// A text that is a list of points, "x y z; x y z", each with these fields (in `units`): an
  /// interface shows a row of number boxes per point, with Add and Remove (UI-SPEC 13.3). Empty:
  /// not a list.
  std::vector<std::string> points;
  /// A distance the interface shows from a point this many mm in front of where its stored value is measured from (the rig's distances: stored from
  /// the eyes' centers of rotation, shown from the cornea's tip, what can be measured when a subject is placed): it shows `stored - shown_offset`,
  /// and a number typed is stored as `typed + shown_offset`. The range, the default and what the engine and the files hold are the stored ones.
  double shown_offset = 0.0;
  /// The group it's a part of (Settings::declare_group), and which part; null if none.
  std::shared_ptr<const GroupDesc> group;
  std::string part;
};

/// A typed handle to a declared setting, resolved once; reading through it is an index lookup.
template <class T>
struct Param {
  int index = -1;
};

/// A per-eye setting: one index per eye (0 left, 1 right).
template <class T>
struct EyeParam {
  std::array<int, 2> index{-1, -1};
  [[nodiscard]] Param<T> operator[](int eye) const { return Param<T>{index[static_cast<std::size_t>(eye)]}; }
};

class SettingsSnapshot {
 public:
  [[nodiscard]] std::uint64_t version() const { return version_; }
  /// Changes when settings are declared (the schema); not when values change.
  [[nodiscard]] std::uint64_t schema() const { return schema_; }
  [[nodiscard]] const Value& value(int index) const;
  [[nodiscard]] const ParamDesc& desc(int index) const;
  [[nodiscard]] int size() const { return static_cast<int>(values_.size()); }
  /// Every declared setting, in the order of the values (shared between snapshots of one schema).
  [[nodiscard]] const std::vector<ParamDesc>& descriptors() const { return *descs_; }
  [[nodiscard]] const std::shared_ptr<const std::vector<ParamDesc>>& descriptors_ptr() const { return descs_; }
  /// The index of a setting by its path, -1 if not declared: a search, for code off the live path
  /// that reads settings it didn't declare (a calibration reading the rig).
  [[nodiscard]] int index_of(const std::string& path) const;
  /// The rig the rig.* settings say (rig.hpp): decoded when one of them changes, the same object in
  /// every snapshot until then (a step compares the pointer to know it changed). Never null.
  [[nodiscard]] const Rig& rig() const { return *rig_; }
  [[nodiscard]] const std::shared_ptr<const Rig>& rig_ptr() const { return rig_; }

  [[nodiscard]] bool get(Param<bool> p) const { return std::get<bool>(value(p.index)); }
  [[nodiscard]] std::int64_t get(Param<std::int64_t> p) const { return std::get<std::int64_t>(value(p.index)); }
  [[nodiscard]] int get(Param<int> p) const { return static_cast<int>(std::get<std::int64_t>(value(p.index))); }
  [[nodiscard]] double get(Param<double> p) const { return std::get<double>(value(p.index)); }
  [[nodiscard]] const std::string& get(Param<std::string> p) const { return std::get<std::string>(value(p.index)); }

 private:
  friend class Settings;
  std::uint64_t version_ = 0;
  std::uint64_t schema_ = 0;
  std::shared_ptr<const std::vector<ParamDesc>> descs_;
  std::vector<Value> values_;
  std::shared_ptr<const Rig> rig_;
};

using SettingsSnapshotPtr = std::shared_ptr<const SettingsSnapshot>;

/// Who changed a setting. Logged with every change.
enum class ChangeOrigin : std::uint8_t { Ui, Remote, Profile, Code };
/// "interface", "remote", "profile", "code".
const char* to_string(ChangeOrigin origin);
const char* to_string(ParamType type);

/// What changed in the settings (ENGINE-SPEC 5.5), for listeners: values, or the declarations.
struct SettingsChange {
  std::uint64_t version = 0;  ///< The snapshot's after the change.
  bool schema = false;        ///< Settings were declared.
  ChangeOrigin origin = ChangeOrigin::Code;
  std::vector<std::pair<std::string, Value>> values;  ///< Paths whose values changed, with the new values.
};

/// A setting's declaration as JSON (ENGINE-SPEC 5.5): path, label, type, default, units, help,
/// live, role; range, choices, preview, and per-eye base and eye when there are some.
nlohmann::json describe(const ParamDesc& d);
/// A declaration from that JSON (path and type required; the check isn't read). Throws
/// std::invalid_argument when it isn't one.
ParamDesc param_from_json(const nlohmann::json& j);

class Settings {
 public:
  /// Called with a message for the event log: edits finished, remote changes (spec 13.4).
  using EventSink = std::function<void(const std::string& message)>;
  /// Asked before a setting changes: the busiest state the engine is in now. A setting changes only
  /// if it can change in that state (ParamDesc::live).
  using StateGate = std::function<Live()>;

  Settings();
  ~Settings();

  /// Declares a setting and returns its index. Declaring the same path again returns the
  /// existing index (the type must match).
  int declare(ParamDesc desc);
  /// What a camera's settings are declared under that are ParamDesc::with_image (its gain, how it is
  /// mounted): everything declared while one exists on this thread has the flag.
  class WithImage {
   public:
    WithImage();
    ~WithImage();
    WithImage(const WithImage&) = delete;
    WithImage& operator=(const WithImage&) = delete;

   private:
    bool was_;
  };
  /// What a simulator declares while one exists on this thread is ParamDesc::simulation, under the section last named with `section`.
  class AsSimulation {
   public:
    AsSimulation();
    ~AsSimulation();
    AsSimulation(const AsSimulation&) = delete;
    AsSimulation& operator=(const AsSimulation&) = delete;

   private:
    bool was_;
    std::string was_section_;
  };
  /// The section the simulation settings declared next are grouped under (see AsSimulation).
  static void section(const std::string& name);
  /// Choices declared while one exists on this thread are ParamDesc::turns (a camera's rotation).
  class AsTurns {
   public:
    explicit AsTurns(std::string lead = {});  ///< `lead`: ParamDesc::lead of the choices declared.
    ~AsTurns();
    AsTurns(const AsTurns&) = delete;
    AsTurns& operator=(const AsTurns&) = delete;

   private:
    bool was_;
    std::string was_lead_;
  };
  /// Declares a per-eye setting: desc.path + ".left" and + ".right", with the same default.
  /// Setting desc.path itself sets both eyes (UI-SPEC 8.1), and every view of them. Inside a
  /// ViewScope for an eye's other view, that eye's setting is the view's own instead.
  std::array<int, 2> declare_per_eye(ParamDesc desc);
  /// While a step is declared for one of an eye's other views (its rank among the eye's views, 1
  /// or more): the per-eye settings it declares are that view's own (base + ".left_2"…), starting
  /// at the eye's first view's value. On this thread, for as long as it lives.
  class ViewScope {
   public:
    ViewScope(int eye, int rank);
    ~ViewScope();
    ViewScope(const ViewScope&) = delete;
    ViewScope& operator=(const ViewScope&) = delete;

   private:
    int eye_, rank_;
  };
  /// The suffix of a per-eye setting for an eye's view: ".left", ".left_2"…
  static std::string view_suffix(int eye, int rank);
  /// Whether a path is a per-eye setting's for an eye's other view (".left_2"…, by its suffix):
  /// those are declared with the views' steps, once the cameras are known.
  static bool is_other_view_path(const std::string& path);
  template <class T>
  EyeParam<T> declare_per_eye_param(ParamDesc desc) {
    return EyeParam<T>{declare_per_eye(std::move(desc))};
  }
  int declare_double(std::string path, double def, double min, double max, std::string units,
                     std::string help, Live live = Live::Recording);
  int declare_int(std::string path, std::int64_t def, std::int64_t min, std::int64_t max,
                  std::string units, std::string help, Live live = Live::Recording);
  int declare_bool(std::string path, bool def, std::string help, Live live = Live::Recording, std::vector<std::string> words = {});
  int declare_choice(std::string path, std::string def, std::vector<std::string> choices,
                     std::string help, Live live = Live::Recording);
  int declare_text(std::string path, std::string def, std::string help, Live live = Live::Recording);
  /// A text that is a folder, or a file, on the engine's computer (ParamDesc::path_kind); a file
  /// with the extensions it may have (ParamDesc::file_types).
  int declare_folder(std::string path, std::string def, std::string help, Live live = Live::Recording);
  int declare_file(std::string path, std::string def, std::vector<std::string> file_types, std::string help,
                   Live live = Live::Recording);

  template <class T>
  [[nodiscard]] Param<T> param(const std::string& path) const {
    return Param<T>{index_of(path)};
  }
  [[nodiscard]] int index_of(const std::string& path) const;  ///< -1 if not declared.

  /// Declares a group over settings already declared (UI-SPEC 13.3): each part's ParamDesc then
  /// names it. Parts that are per-eye settings (their base paths) make one group per eye and view,
  /// at base + suffix ("pipeline.pupil.size.left"), for each view whose parts are all declared;
  /// declaring it again covers views declared since. Throws std::invalid_argument when a part isn't
  /// declared (for per-eye parts: in any view).
  void declare_group(GroupDesc group);

  /// Changes a setting. Returns an empty string on success, or why the value was rejected. The
  /// path of a per-eye setting without ".left" or ".right" changes both eyes.
  std::string set(const std::string& path, const Value& value, ChangeOrigin origin = ChangeOrigin::Code);
  /// Changes several settings as one change (a group's parts): one version, one line in the log.
  /// Every value is checked first, then each group touched as a whole; all apply or none, and the
  /// error says why. Base paths of per-eye settings change both eyes.
  std::string set(const std::vector<std::pair<std::string, Value>>& values, ChangeOrigin origin = ChangeOrigin::Code);
  /// Same, converting from JSON (numbers, booleans, strings).
  std::string set_json(const std::string& path, const nlohmann::json& value, ChangeOrigin origin);

  /// Marks the start and end of an interactive edit (a dragged slider). Values set in between
  /// apply live, but only the start and the final value are logged (spec 13.4). A group's path
  /// edits all its parts.
  void begin_edit(const std::string& path);
  void end_edit(const std::string& path);

  [[nodiscard]] SettingsSnapshotPtr snapshot() const;
  [[nodiscard]] std::vector<ParamDesc> descriptors() const;

  /// What the settings whose path starts with `prefix` promise (docs/interfaces.md): `Mark::Stable`
  /// for names, types, units and choices that only grow (#80); the default is `Changing`. By
  /// prefix, so a block decided together is one call, next to its declarations; the longest prefix
  /// wins, so one setting can stay changing inside a stable block. Before or after they are declared.
  void mark(const std::string& prefix, Mark mark);
  /// A setting's mark: that of the longest prefix marked that starts its path, else `Changing`.
  [[nodiscard]] Mark mark_of(const std::string& path) const;
  /// Every prefix marked, in the order they were marked.
  [[nodiscard]] std::vector<std::pair<std::string, Mark>> marks() const;

  void set_event_sink(EventSink sink);
  void set_state_gate(StateGate gate);
  /// What a person's change brings with it (from the interface or a remote client: ChangeOrigin::Ui,
  /// Remote), applied as one change with it: the paths and values to add, given those changed (the
  /// tracker's: a camera's number typed types the camera in, PLUGINS-SPEC 8.14 (d)). Never for code's.
  using Brings = std::function<std::vector<std::pair<std::string, Value>>(const std::vector<std::pair<std::string, Value>>&)>;
  void set_brings(Brings brings);
  /// The paths being edited interactively (begin_edit without end_edit yet).
  [[nodiscard]] std::vector<std::string> editing() const;

  /// Called after every change (values or declarations), outside the settings' lock, on the
  /// thread that made it. Keep it short, and don't change settings from it. Returns an id for
  /// remove_change_listener.
  using ChangeListener = std::function<void(const SettingsChange&)>;
  int on_change(ChangeListener listener);
  /// After it returns, that listener is never called again.
  void remove_change_listener(int id);

  /// Resets every setting to its default, except those for which `keep(path)` is true.
  void reset_to_defaults(const std::function<bool(const std::string&)>& keep = {});

  /// All values, as a flat {path: value} object (for sidecars and profiles).
  [[nodiscard]] nlohmann::json to_json() const;
  /// Applies values from a flat {path: value} object. Unknown paths are reported, not fatal.
  std::vector<std::string> load_json(const nlohmann::json& values, ChangeOrigin origin);
  [[nodiscard]] static nlohmann::json value_to_json(const Value& v);

 private:
  std::string validate(const ParamDesc& d, Value& v) const;
  /// The paths a path stands for: itself, a per-eye base's eyes, or a group's parts.
  std::vector<std::string> expand_locked(const std::string& path) const;
  void publish_locked();
  void log(const std::string& message);
  void notify(const SettingsChange& change);

  mutable std::mutex mutex_;
  std::vector<std::pair<std::string, Mark>> marks_;  // mark() calls
  std::shared_ptr<const std::vector<ParamDesc>> descs_;
  std::vector<Value> values_;
  std::uint64_t version_ = 0;
  SettingsSnapshotPtr snapshot_;
  std::vector<std::size_t> rig_indices_;  // the rig.* settings, for the snapshot's rig
  bool rig_dirty_ = true;                 // one was declared since the rig was decoded
  EventSink sink_;
  StateGate state_gate_;
  Brings brings_;
  std::vector<std::string> editing_;  ///< Paths being edited interactively.
  std::uint64_t schema_ = 0;
  // Listeners are called with listeners_mutex_ held shared; removing one takes it exclusively.
  mutable std::shared_mutex listeners_mutex_;
  std::map<int, ChangeListener> listeners_;
  int next_listener_ = 1;
};

std::string to_display_string(const Value& v);


}  // namespace oi
