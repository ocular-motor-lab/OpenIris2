// What each plugin reads and produces, and how it describes itself (PLUGINS-SPEC 2, 10): the
// catalog behind the in-app help and the `plugins.describe` command.
//
// A first step towards the declared contracts: for now the declarations are documentation, checked
// by tests but not yet used to check profiles or to wire plugins together.
#pragma once

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace oi {

/// One input: an output ID (`oi/pupil_approx/center`), or what the plugin works on (`image`: the
/// eye's image, `frame`: the whole frame, `samples`).
struct PluginInput {
  std::string id;
  bool required = true;  ///< false: used when present ("can use").
  std::string note;      ///< Why it's read, for the help.
};

/// One output: an output ID (`oi/pupil/center`), an event (`event/saccade_start`), or something
/// a stage hands on (`views`: the eye regions).
struct PluginOutput {
  std::string id;
  std::string note;
};

/// A procedure a plugin offers (PLUGINS-SPEC 8): started and stopped, such as a calibration. It
/// reads what's tracked while it runs and writes models.
struct ProcedureContract {
  std::string id;    ///< "grid"
  std::string name;  ///< "Fit gaze model"
  std::string user;  ///< What the subject does.
  std::vector<PluginInput> inputs;
  std::vector<PluginOutput> outputs;  ///< Models.
};

struct PluginContract {
  std::string name;       ///< Display name, e.g. "Pupil (centroid)"
  std::string user;       ///< For users: what it does and when to use it.
  std::string developer;  ///< For developers: how it works, assumptions.
  std::vector<PluginInput> inputs;    ///< Read every frame (or sample).
  std::vector<PluginOutput> outputs;  ///< Produced every frame (or sample).
};

/// Contracts of the plugins compiled into this build, by plugin ID ("pupil.centroid").
class PluginContracts {
 public:
  static PluginContracts& instance();
  void add(const std::string& id, PluginContract contract);
  [[nodiscard]] const PluginContract* find(const std::string& id) const;
  /// The procedures a plugin offers (calibrations), if any.
  void add_procedures(const std::string& id, std::vector<ProcedureContract> procedures);
  [[nodiscard]] const std::vector<ProcedureContract>* procedures(const std::string& id) const;

 private:
  std::vector<std::pair<std::string, PluginContract>> contracts_;
  std::vector<std::pair<std::string, std::vector<ProcedureContract>>> procedures_;
};

/// Every plugin in this build (frame-set stages, eye stages in slot order, calibration, analysis), with its
/// contract and its settings (from a temporary instance, so plugins not in use are listed too).
/// With `id`, only that plugin; empty array if unknown.
nlohmann::json describe_plugins(const std::string& id = {});

}  // namespace oi
