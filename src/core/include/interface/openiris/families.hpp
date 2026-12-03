// Families, and the names made from them (PLUGINS-SPEC 25, D545).
//
// A family is a function of the tracker: measuring the pupil (`pupil`), finding the lights' reflections (`glints`), where the
// eyes look (`gaze`). It is a record in a registry, declared once: its name, what it does in words, and the settings its members
// share. The core declares its own (a table, core_families()); a plugin declares the ones it adds when it loads
// (declare_family, plugin.hpp). A family is data, never a class.
//
// A component registers with its family and its method, and the engine composes its ID, `<who>.<family>.<method>`, putting first
// the name of what registers it (`oi` for the core, else the plugin): `oi.pupil.centroid`, `smoothing.gaze.smooth`. A plugin's only
// component of a family may have no method: `spinnaker.cameras`. A setting's address follows the ID and leaves the core's `oi`
// out: `pipeline.pupil.centroid.angles`, `pipeline.p4.blob.edge_margin`; a family's shared setting sits at the family,
// `pipeline.pupil.threshold`.
#pragma once

#include <array>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/mark.hpp"
#include "openiris/settings.hpp"

namespace oi {

class Declarations;
struct ComponentDeclaration;

/// One setting the members of a family share (PLUGINS-SPEC 25.4): one value for every method, at
/// `<area>.<family>.<name>`. What the subject's eye looks like to this camera, set once and kept when the method changes.
struct FamilySetting {
  std::string area;       ///< The kind's area: "pipeline".
  bool per_eye = false;   ///< One for each eye (Settings::declare_per_eye).
  Mark mark = Mark::Changing;  ///< What it promises (docs/interfaces.md).
  /// The setting; its `path` is its name alone ("threshold"): the registry makes the address. A preview may name another
  /// setting of the family by its full path.
  ParamDesc desc;
};

/// A family as declared: one record for each.
struct Family {
  std::string name;      ///< "pupil": lowercase letters, digits and underscores.
  std::string function;  ///< What it does, in words: "measure the pupil".
  std::vector<FamilySetting> settings;  ///< What its members share; most have none.
};

/// A name that is refused: a family declared again as another record, a component whose ID does not follow the model, a
/// setting declared outside its component's address, a component or a procedure marked stable that requires an output
/// that is not. What it says names what is wrong and who did it.
class NameRefused : public std::runtime_error {
 public:
  explicit NameRefused(const std::string& what);
  ~NameRefused() override;  // defined in the core: one type in every library (as OutputClash)
};

/// The families declared, by the core and by the plugins loaded.
class FamilyRegistry {
 public:
  static FamilyRegistry& instance();
  /// Declares a family, stamped with what declares it (registering_plugin()). The same record again is nothing new, whoever
  /// declares it; another record under a name taken throws NameRefused, naming both. So does a name that is not lowercase
  /// letters, digits and underscores (the family's, or a shared setting's area or name), and one that is a plugin's name (a
  /// setting's address leaves the core's `oi` out, so `pipeline.<plugin>.` and `pipeline.<family>.` must never be the same).
  void declare(Family family);
  [[nodiscard]] std::optional<Family> find(const std::string& name) const;
  /// Every family, in the order declared (the core's first, in the order of the functions of a frame).
  [[nodiscard]] std::vector<Family> all() const;
  /// What declared it: "core", or a plugin's name; empty if none did.
  [[nodiscard]] std::string declared_by(const std::string& name) const;
  /// Takes out the families a module declared and frees the IDs of the components it registered (its registration was
  /// refused or failed: the loader takes its components out of their registries).
  void forget(const std::string& plugin);

 private:
  FamilyRegistry();
};

/// The core's families (D545's list), in the order of the functions of a frame.
[[nodiscard]] std::vector<Family> core_families();

/// A family as JSON, for components.describe: {"name", "function", "settings": [as a component's]}. Two declarations are
/// the same record when these are equal.
[[nodiscard]] nlohmann::json family_json(const Family& family);

/// The address of a family's shared setting: "pipeline.pupil.threshold".
[[nodiscard]] std::string family_setting_path(const Family& family, const FamilySetting& setting);

/// Declares a family's shared setting from its record (PLUGINS-SPEC 25.4) and returns where it is: both eyes' for a per-eye
/// one, else the same place twice. A step declares the ones it reads this way, whatever its own family (`oi.pupil_approx.blob`
/// reads the pupil's threshold). Throws NameRefused when the family declares no such setting, or declares it the other way
/// (per eye or not).
std::array<int, 2> declare_family_setting(Settings& settings, const std::string& family, const std::string& name, bool per_eye);
/// The same, as the handle a step reads it through.
template <class T>
[[nodiscard]] Param<T> shared_setting(Settings& settings, const std::string& family, const std::string& name) {
  return Param<T>{declare_family_setting(settings, family, name, false)[0]};
}
template <class T>
[[nodiscard]] EyeParam<T> shared_eye_setting(Settings& settings, const std::string& family, const std::string& name) {
  return EyeParam<T>{declare_family_setting(settings, family, name, true)};
}

/// What starts the IDs of what `plugin` registers: "oi" for the core ("core"), else the plugin's name.
[[nodiscard]] std::string id_owner(const std::string& plugin);

/// True if `part` can be a part of an ID: lowercase letters, digits and underscores, at least one.
[[nodiscard]] bool id_part(std::string_view part);

/// A component's ID as the engine composes it (PLUGINS-SPEC 25.2): "<who>.<family>.<method>", or "<who>.<family>" with no
/// method. Not checked: register_component does that.
[[nodiscard]] std::string component_id(const std::string& plugin, const std::string& family, const std::string& method);

/// An ID as the names made from it have it (PLUGINS-SPEC 25.3): without the core's `oi.`, a plugin's name kept. A setting's
/// address and a column's name are made from this.
[[nodiscard]] std::string_view without_oi(std::string_view id);

/// Where a step's own settings are (PLUGINS-SPEC 25.4): "<area>.<its ID without the core's oi>.", so "pipeline.pupil.centroid."
/// for the step "oi.pupil.centroid", "pipeline.smoothing.gaze.smooth." for "smoothing.gaze.smooth", "pipeline.glints.blob-2." for a second copy.
[[nodiscard]] std::string settings_address(std::string_view area, std::string_view step);

/// True if `output_id` has an output ID's form (PLUGINS-SPEC 25.2): `<library>/<family>` or `<library>/<family>/<what>`, each
/// part lowercase letters, digits and underscores.
[[nodiscard]] bool output_id_formed(std::string_view output_id);

/// The family of an output, from its ID: its second part. Empty for an ID of one part, which no output has.
[[nodiscard]] std::string output_family(std::string_view output_id);

/// Why an output can't have this ID (PLUGINS-SPEC 25.7, point 2), or empty when it can: it has the form, and its family is a
/// declared one. `families_here`: false for a definition read back from data (a recording, a calibration record, a remote
/// engine's layout), whose family was declared in the build that made it and may be a plugin's that is not loaded here.
[[nodiscard]] std::string output_id_problem(std::string_view output_id, bool families_here = true);

/// Registers a component's name (PLUGINS-SPEC 25.7): composes its ID from what registers it (`plugin`), its family and its
/// method, and returns it. Throws NameRefused, naming the component and what is wrong, when a part is not lowercase letters,
/// digits and underscores; the family is not declared; the core gives no method; the ID is taken (whatever the kind of the
/// component that has it); or, declared on settings of its own under its address (`declare`, which may be empty), it
/// declares a setting that is neither under that address nor a family's shared one; or it is marked stable and requires
/// an output that is not (promise_problems). An output never has the ID: an output's has slashes and no dot
/// (output_id_formed).
std::string register_component(const char* kind, const char* area, const std::string& plugin, const std::string& family,
                               const std::string& method, const std::function<void(Declarations&)>& declare);

/// The kind of the component registered under `id` ("eye_stage"…); empty if none is.
[[nodiscard]] std::string component_kind_of(const std::string& id);

/// Why the settings a component declared do not follow PLUGINS-SPEC 25.4, one line each; empty when they do. `settings`: every
/// setting it declared and nothing else; `address`: its own ("pipeline.glints.blob."). Each is under the address, or is a
/// declared family's shared setting as the record declares it (ParamDesc::family, its address, its type, per eye or not).
[[nodiscard]] std::vector<std::string> settings_problems(const std::string& id, const std::string& address,
                                                         const std::vector<ParamDesc>& settings);

/// Why a component may not be marked stable as it declares itself (D546, PLUGINS-SPEC 25.7), one line each; empty when it
/// may, and for one that is not marked. A stable component promises that it will never require an input it does not
/// require now, so each output it requires is stable too: the IDs a profile's connections name cannot change under it.
/// What it reads when it is there is not asked. A procedure with a mark of its own (a calibration's) is asked the same:
/// its component is stable, each input it lists names an output there is (the component's own, or a registered one), and
/// each it needs is stable.
[[nodiscard]] std::vector<std::string> promise_problems(const std::string& id, const ComponentDeclaration& declared);

}  // namespace oi
