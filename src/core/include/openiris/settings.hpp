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
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json_fwd.hpp>

namespace oi {

enum class ParamType : std::uint8_t { Bool, Int, Double, Choice, Text };

using Value = std::variant<bool, std::int64_t, double, std::string>;

/// Where the UI shows a setting (UI-SPEC 8.2): subject parameters are the few that change from
/// subject to subject, shown per eye in the Adjust tab; everything else is advanced.
enum class ParamRole : std::uint8_t { Advanced, Subject };

struct ParamDesc {
  std::string path;   ///< e.g. "pipeline.pupil.threshold"
  std::string label;  ///< Short name for the UI. Defaults to the last part of the path.
  ParamType type = ParamType::Double;
  Value default_value = 0.0;
  double min = 0.0;   ///< For Int and Double.
  double max = 0.0;   ///< For Int and Double; min == max means no range.
  std::string units;
  std::string help;
  bool dynamic = true;               ///< false: can change only while not tracking.
  std::vector<std::string> choices;  ///< For Choice: the allowed values (stored as Text).
  /// Optional extra check: returns an error message, or empty if the value is fine.
  std::function<std::string(const Value&)> check;
  ParamRole role = ParamRole::Advanced;
  /// What the UI draws on the eye image while the value changes (UI-SPEC 8.2): "threshold-below",
  /// "threshold-above", "edge-band", "size-area", "size-radius", "iris-diameter", or empty.
  std::string preview;
  /// Per-eye settings (UI-SPEC 8.1): declared once as `base`, stored as base + ".left" and
  /// base + ".right". `eye` is 0 (left) or 1 (right); -1 for ordinary settings.
  std::string base;
  int eye = -1;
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
  [[nodiscard]] const Value& value(int index) const;
  [[nodiscard]] const ParamDesc& desc(int index) const;
  [[nodiscard]] int size() const { return static_cast<int>(values_.size()); }

  [[nodiscard]] bool get(Param<bool> p) const { return std::get<bool>(value(p.index)); }
  [[nodiscard]] std::int64_t get(Param<std::int64_t> p) const { return std::get<std::int64_t>(value(p.index)); }
  [[nodiscard]] int get(Param<int> p) const { return static_cast<int>(std::get<std::int64_t>(value(p.index))); }
  [[nodiscard]] double get(Param<double> p) const { return std::get<double>(value(p.index)); }
  [[nodiscard]] const std::string& get(Param<std::string> p) const { return std::get<std::string>(value(p.index)); }

 private:
  friend class Settings;
  std::uint64_t version_ = 0;
  std::shared_ptr<const std::vector<ParamDesc>> descs_;
  std::vector<Value> values_;
};

using SettingsSnapshotPtr = std::shared_ptr<const SettingsSnapshot>;

/// Who changed a setting. Logged with every change.
enum class ChangeOrigin : std::uint8_t { Ui, Remote, Profile, Code };

class Settings {
 public:
  /// Called with a message for the event log: edits finished, remote changes (spec 13.4).
  using EventSink = std::function<void(const std::string& message)>;
  /// Asked before a static setting changes: true if static settings may change now.
  using StaticGate = std::function<bool()>;

  Settings();
  ~Settings();

  /// Declares a setting and returns its index. Declaring the same path again returns the
  /// existing index (the type must match).
  int declare(ParamDesc desc);
  /// Declares a per-eye setting: desc.path + ".left" and + ".right", with the same default.
  /// Setting desc.path itself sets both eyes (UI-SPEC 8.1).
  std::array<int, 2> declare_per_eye(ParamDesc desc);
  template <class T>
  EyeParam<T> declare_per_eye_param(ParamDesc desc) {
    return EyeParam<T>{declare_per_eye(std::move(desc))};
  }
  int declare_double(std::string path, double def, double min, double max, std::string units,
                     std::string help, bool dynamic = true);
  int declare_int(std::string path, std::int64_t def, std::int64_t min, std::int64_t max,
                  std::string units, std::string help, bool dynamic = true);
  int declare_bool(std::string path, bool def, std::string help, bool dynamic = true);
  int declare_choice(std::string path, std::string def, std::vector<std::string> choices,
                     std::string help, bool dynamic = true);
  int declare_text(std::string path, std::string def, std::string help, bool dynamic = true);

  template <class T>
  [[nodiscard]] Param<T> param(const std::string& path) const {
    return Param<T>{index_of(path)};
  }
  [[nodiscard]] int index_of(const std::string& path) const;  ///< -1 if not declared.

  /// Changes a setting. Returns an empty string on success, or why the value was rejected. The
  /// path of a per-eye setting without ".left" or ".right" changes both eyes.
  std::string set(const std::string& path, const Value& value, ChangeOrigin origin = ChangeOrigin::Code);
  /// Same, converting from JSON (numbers, booleans, strings).
  std::string set_json(const std::string& path, const nlohmann::json& value, ChangeOrigin origin);

  /// Marks the start and end of an interactive edit (a dragged slider). Values set in between
  /// apply live, but only the start and the final value are logged (spec 13.4).
  void begin_edit(const std::string& path);
  void end_edit(const std::string& path);

  [[nodiscard]] SettingsSnapshotPtr snapshot() const;
  [[nodiscard]] std::vector<ParamDesc> descriptors() const;

  void set_event_sink(EventSink sink);
  void set_static_gate(StaticGate gate);
  /// Log every change, not just remote ones (true while recording).
  void set_logging(bool on);

  /// Resets every setting to its default, except those for which `keep(path)` is true.
  void reset_to_defaults(const std::function<bool(const std::string&)>& keep = {});

  /// All values, as a flat {path: value} object (for sidecars and profiles).
  [[nodiscard]] nlohmann::json to_json() const;
  /// Applies values from a flat {path: value} object. Unknown paths are reported, not fatal.
  std::vector<std::string> load_json(const nlohmann::json& values, ChangeOrigin origin);
  [[nodiscard]] static nlohmann::json value_to_json(const Value& v);

 private:
  std::string validate(const ParamDesc& d, Value& v) const;
  void publish_locked();
  void log(const std::string& message);

  mutable std::mutex mutex_;
  std::shared_ptr<const std::vector<ParamDesc>> descs_;
  std::vector<Value> values_;
  std::uint64_t version_ = 0;
  SettingsSnapshotPtr snapshot_;
  EventSink sink_;
  StaticGate static_gate_;
  bool logging_ = false;
  std::vector<std::string> editing_;  ///< Paths being edited interactively.
};

std::string to_display_string(const Value& v);

}  // namespace oi
