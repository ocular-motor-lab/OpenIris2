// The command registry (spec 14.1). Every action is declared once, with the states in which it's
// allowed. The UI, keyboard shortcuts and (from milestone 2) remote clients all dispatch through it.
#pragma once

#include <functional>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/mark.hpp"
#include "openiris/settings.hpp"
#include "openiris/state.hpp"

namespace oi {

using Json = nlohmann::json;

/// Thrown by commands, and by the registry when a command isn't allowed now.
class CommandError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
  // Defined in the core, so the type is the core's in every program and plugin: an error thrown
  // in the core is caught as a CommandError in a program (one type, not one per library).
  ~CommandError() override;
};

struct CommandDesc {
  std::string name;  ///< e.g. "tracking.start"
  std::string help;
  StateSet allowed = StateSet::all();
  std::function<Json(const Json& params)> run;
  /// A query: without parameters it changes nothing (pipeline.list, status…). Not logged then, and
  /// an interface may ask for it every frame (ENGINE-SPEC 6.1).
  bool query = false;
  /// Runs only on the engine's computer (playback and reprocessing, SPEC 16.6): refused from a
  /// connection (Caller::client not 0), and left out of remote.commands.
  bool local_only = false;
  /// Whether scripts may rely on it (docs/interfaces.md). Set with CommandRegistry::set_stable.
  Mark mark = Mark::Changing;
};

/// Who runs a command (ENGINE-SPEC 5.3): an interface, or another program, and which connection.
/// A command reads it with CommandRegistry::caller() (settings.set: who changed the setting).
struct Caller {
  ChangeOrigin origin = ChangeOrigin::Remote;  ///< Ui for an interface; Remote for scripts.
  int client = 0;                              ///< The connection; 0 in this process.
};

class CommandRegistry {
 public:
  using Logger = std::function<void(const std::string& name, const Json& params)>;

  explicit CommandRegistry(const StateMachine& states) : states_(states) {}

  void add(CommandDesc desc);
  /// Runs a command for a caller. Throws CommandError if it's unknown, not allowed in the current
  /// state, or fails.
  Json invoke(const std::string& name, const Json& params = Json::object(), const Caller& caller = {});
  /// The caller of the command running on this thread (the default Caller outside commands).
  [[nodiscard]] static const Caller& caller();
  [[nodiscard]] bool available(const std::string& name) const;
  /// Whether a command exists and is a query (CommandDesc::query).
  [[nodiscard]] bool is_query(const std::string& name) const;
  /// Marks commands already added as queries. This and the two below throw std::invalid_argument
  /// for a name that is not a command, so a rename cannot silently drop what a list says of it.
  void set_queries(const std::vector<std::string>& names);
  /// Marks commands already added as local only (CommandDesc::local_only).
  void set_local_only(const std::vector<std::string>& names);
  /// Marks commands already added as stable (CommandDesc::mark): the scripts' API. A command added
  /// again later under one of these names stays stable.
  void set_stable(const std::vector<std::string>& names);
  [[nodiscard]] std::vector<CommandDesc> list() const;
  void set_logger(Logger logger);

 private:
  const StateMachine& states_;
  mutable std::mutex mutex_;
  std::vector<CommandDesc> commands_;
  std::set<std::string> stable_;
  Logger logger_;
};

}  // namespace oi
