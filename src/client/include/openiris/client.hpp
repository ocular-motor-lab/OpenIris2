// What an interface sees of an engine (ENGINE-SPEC 6): its commands, the state it shows, its
// statistics. The interface talks to a Client and never reaches into the tracker, so the same
// interface works with an engine in its own process (LocalClient) or, later, on another computer
// (a JSON-RPC client).
//
// Built so far (ENGINE-SPEC 9, step 3): commands, queries and the status. Settings, the frames to
// draw, traces and events come in the next steps; until then the app still reads those from the
// tracker.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include <nlohmann/json.hpp>

#include "openiris/tracker.hpp"

namespace oi {

class Client {
 public:
  /// A command's outcome: its result, or why it was refused or failed.
  struct Reply {
    bool ok = false;
    Json result;
    std::string error;
  };
  using Done = std::function<void(const Reply&)>;

  virtual ~Client() = default;

  /// The engine runs in this process: paths and files are this computer's (ENGINE-SPEC 7.3).
  [[nodiscard]] virtual bool local() const = 0;

  // ---- Commands (spec 14.1) ----

  /// Runs a command without waiting. `done` gets the reply from poll(), on the interface's thread.
  /// Commands sent with run() run in the order they were sent.
  virtual void run(std::string command, Json params = Json::object(), Done done = {}) = 0;
  /// Runs a command and waits for its reply. Throws CommandError if the command is unknown, not
  /// allowed now, or fails. It waits on the engine (remotely, on the network): meant for worker
  /// threads; it doesn't wait for commands sent with run() first.
  virtual Json call(const std::string& command, const Json& params = Json::object()) = 0;
  /// Whether a command exists and is allowed in the engine's state now.
  [[nodiscard]] virtual bool available(const std::string& command) const = 0;

  // ---- State ----

  /// The reply of a query, a command that, without parameters, changes nothing (CommandDesc::query;
  /// remote.commands says which): "status", "pipeline.list", "analysis.list", "calibration.list",
  /// "calibration.status", "models.list", "profile.list", "recording.outputs", "source.describe",
  /// "plugins.describe". As fresh as the last poll() or command; read it as often as needed.
  /// Throws std::invalid_argument for any other command.
  [[nodiscard]] virtual std::shared_ptr<const Json> query(const std::string& command) = 0;
  /// The engine's statistics: state, rates, latency, recording, playback.
  [[nodiscard]] virtual TrackerStats status() = 0;

  /// Delivers the replies of run() and lets queries fetch fresh state. Once per frame, on the
  /// interface's thread.
  virtual void poll() = 0;
};

}  // namespace oi
