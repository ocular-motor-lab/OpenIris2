// The building blocks of output types (PLUGINS-SPEC 3.7, 3.10): the geometry types fields are made
// of, and the description every generated output type carries.
//
// The output types themselves (oi::out::PupilCenter…) are generated from the definition files in
// docs/outputs/ by openiris_outputs_gen, into openiris/outputs.hpp. Every type here is a plain
// aggregate with NaN (or empty) defaults, so a sample can be laid out, cleared and copied as bytes.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <vector>

#include "openiris/measures.hpp"  // kNaN, Status

namespace oi {

struct Point {
  double x = kNaN;
  double y = kNaN;
};

struct Vec3 {
  double x = kNaN;
  double y = kNaN;
  double z = kNaN;
};

struct Quaternion {
  double w = kNaN;
  double x = kNaN;
  double y = kNaN;
  double z = kNaN;
};

/// Three angles, each named by the axis it rotates about (PLUGINS-SPEC 3.7). The order they apply
/// in (the sequence) and their signs are in the output's definition, not here.
struct Euler {
  double z = kNaN;
  double y = kNaN;
  double x = kNaN;
};

/// Center, full major and minor axes, and the angle of the major axis (deg, from +x toward +y).
struct Ellipse {
  Point center;
  double major = kNaN;
  double minor = kNaN;
  double angle = kNaN;
};

/// A label: an index into the field's list of values, or the label's own number when the
/// definition lists none (an illuminator). kNoLabel when unknown.
using Label = std::int32_t;
inline constexpr Label kNoLabel = -1;

template <int N>
constexpr std::array<float, N> nan_floats() {
  std::array<float, N> a{};
  for (auto& v : a) v = std::numeric_limits<float>::quiet_NaN();
  return a;
}

/// Radii at `count` equally spaced angles around `origin` (angle i: 2π i / count, from +x toward
/// +y), NaN where the edge wasn't seen. Room for N.
template <int N>
struct Radial {
  Point origin;
  std::int32_t count = 0;
  std::array<float, N> radii = nan_floats<N>();
};

/// Up to N numbers with no geometry of their own: a feature vector, such as a network's embedding
/// (PLUGINS-SPEC 16.3). `count` are in use.
template <int N>
struct Vector {
  std::int32_t count = 0;
  std::array<float, N> values = nan_floats<N>();
};

/// Up to N points.
template <int N>
struct Polygon {
  std::int32_t count = 0;
  std::array<Point, N> points{};
};

/// Up to N items; `count` are in use.
template <class T, int N>
struct List {
  std::int32_t count = 0;
  std::array<T, N> items{};
};

// ---- What a generated output type says about itself ----

/// Where an output lives (PLUGINS-SPEC 3.10), so how many of it each sample holds: one per view,
/// one per eye, or one per frame set.
enum class Scope : std::uint8_t { View, Eye, Frame };
const char* to_string(Scope scope);

/// What an output is: its definition's `kind` (PLUGINS-SPEC 3), so where it lives and how it's read.
/// Declared, provided and connected alike.
enum class OutputKind : std::uint8_t {
  Measure,  ///< In the sample, every frame (Out<T>, In<T>).
  Model,    ///< Kept by the core, fitted now and then (3.3: ModelOut, ModelIn, through Models).
  Image,    ///< Pixels for one frame, never in the sample (3.2): a camera's whole frame, an eye's, its colors.
  Region,   ///< Where each eye's image is in a whole frame, for one frame (the eye regions, 4.1).
};

/// The field types of the definition files (docs/outputs/README.md).
enum class FieldType : std::uint8_t { Number, Label, Point, Vector3, Quaternion, Euler, Ellipse, Radial, Vector, Polygon, List };
const char* to_string(FieldType type);

struct FieldDef {
  std::string id;     ///< "center"
  std::string name;   ///< "Pupil center"
  /// The unit of every part that has none of its own in `part_units`: "px", "deg", "" (a unit
  /// vector, a score, a count: no unit).
  std::string units;
  /// The units of parts that differ (an ellipse's angle is deg, its axes px), by the part's path in
  /// the field (`part_of`): "angle", or "center" for both of the center's columns.
  std::map<std::string, std::string> part_units;
  /// What each column's sign says, by the part's path in the field ("" for a one-column field, "x",
  /// "center.y", "points.x"): "+ right" (the value grows toward the right), "+ clockwise", or "none"
  /// (a size, a count, a rating: no direction). A column's sign is written in the sidecar.
  std::map<std::string, std::string> signs;
  FieldType type = FieldType::Number;
  std::size_t offset = 0;        ///< In the output (or in a list's item).
  int capacity = 1;              ///< Radial, profile, polygon, list: room for this many (a list of one item per light: kMaxLights).
  /// When a setting of the producing component says how many are used (the glints' max_count): its
  /// name, under the component's prefix, and its default. Empty: always `capacity`.
  std::string size_setting;
  int size_default = 0;
  /// A list with one item per light (`"by_light"` in the definition): while the producing component's setting `by_light_setting`
  /// (under its prefix) has the value `by_light_value`, the list has an item for each of the rig's lights that reaches the eye
  /// (lights_reaching), item k the light with index k (numbered from 1 in the columns), and `size_setting` does not apply; otherwise
  /// `size_setting` says how many items. Empty: the list is sized as any other.
  std::string by_light_setting;
  std::string by_light_value;
  /// A vector short enough that a record list's wildcard carries it (the pupil shape's harmonics); any other vector, radial or
  /// polygon is recorded only when the list names its output by its ID, being tens to hundreds of columns.
  bool short_vector = false;  // "small" in the definitions and files; not `small`, a macro (char) in Windows' rpcndr.h
  /// False: the Monitor does not offer this field as a panel (the definition says so, `"monitor": false`); it is still an output.
  bool monitor = true;
  std::size_t count_offset = 0;  ///< Radial, profile, polygon, list: of the count, within the field.
  std::size_t data_offset = 0;   ///< Of the radii, heights, points or items, within the field.
  std::size_t item_size = 0;     ///< List: bytes per item.
  std::vector<FieldDef> items;   ///< List: the fields of each item.
  std::vector<std::string> values;  ///< Label: the values it can take, if listed.

  /// The unit of the column at `part` (see `part_units`): the part's own, else its first segment's
  /// ("center.x" is "center"), else `units`.
  [[nodiscard]] const std::string& units_of(const std::string& part) const {
    if (const auto it = part_units.find(part); it != part_units.end()) return it->second;
    if (const auto dot = part.find('.'); dot != std::string::npos) {
      if (const auto it = part_units.find(part.substr(0, dot)); it != part_units.end()) return it->second;
    }
    return units;
  }
  /// The sign of the column at `part` (see `signs`); a count is never signed; empty: the definition
  /// says none (which the generator refuses for a measure).
  [[nodiscard]] std::string sign_of(const std::string& part) const {
    if (part == "count") return "none";
    const auto it = signs.find(part);
    return it == signs.end() ? std::string() : it->second;
  }
};

struct OutputDef {
  int index = -1;   ///< Position in the catalog (OutputCatalog), given when it registers.
  std::string id;   ///< "oi/pupil/center"
  std::string name; ///< "Pupil center"
  Scope scope = Scope::View;
  std::size_t size = 0;   ///< sizeof the generated type
  std::size_t align = 0;  ///< alignof the generated type
  /// Of the definition's fields and scope (PLUGINS-SPEC 3.4): recorded with sessions, so a
  /// definition changed without a new ID is caught.
  std::uint64_t hash = 0;
  std::vector<FieldDef> fields;
  /// What the output's quality (0 to 1) means, when its producers give one; empty: it has none
  /// worth recording.
  std::string quality;
  /// Constructs the type's empty value (NaN fields). nullptr for a definition read from a file
  /// or a remote engine, with no C++ type: its fields are then set to NaN, counts to 0.
  void (*init)(void* where) = nullptr;
  std::string json;  ///< The definition file, as written.
  OutputKind kind = OutputKind::Measure;
  /// In the sample (a measure): what has a slot, a column, a value per frame.
  [[nodiscard]] bool in_sample() const { return kind == OutputKind::Measure; }
};

}  // namespace oi
