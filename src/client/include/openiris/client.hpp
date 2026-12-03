// What an interface sees of an engine (ENGINE-SPEC 6): its commands, the state it shows, its
// statistics. The interface talks to a Client and never reaches into the tracker, so the same
// interface works with an engine in its own process (LocalClient) or, later, on another computer
// (a JSON-RPC client).
//
// Built (ENGINE-SPEC 9, steps 3 to 6): commands, queries, the status, the settings, the frames to
// draw, the traces, the events and the engine's clock: everything the app shows.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/tracker.hpp"

namespace oi {

/// The settings as an interface sees them (ENGINE-SPEC 5.5): every declared setting with its value,
/// the profile's values (what reset goes back to), and the paths being edited. Immutable: a change
/// gives a new view.
class SettingsView {
 public:
  using Index = std::unordered_map<std::string, int>;
  /// `index` (path → place in the snapshot) is made if not given; views of one schema share it.
  SettingsView(SettingsSnapshotPtr snapshot, Json profile, std::vector<std::string> editing,
               std::shared_ptr<const Index> index = nullptr);

  /// The descriptors and values (shared with the engine when it's in this process).
  [[nodiscard]] const SettingsSnapshotPtr& snapshot() const { return snapshot_; }
  [[nodiscard]] const std::vector<ParamDesc>& descriptors() const { return snapshot_->descriptors(); }
  [[nodiscard]] std::uint64_t version() const { return snapshot_->version(); }
  [[nodiscard]] const std::shared_ptr<const Index>& index() const { return index_; }
  /// A setting's place in descriptors() and the snapshot, or -1 if it isn't declared.
  [[nodiscard]] int index_of(const std::string& path) const;
  /// Its value, or nullptr if it isn't declared.
  [[nodiscard]] const Value* value(const std::string& path) const;
  /// The value the profile gives it (a per-eye path also matches the profile's base path), or null.
  [[nodiscard]] Json profile_value(const std::string& path) const;
  /// What reset goes back to: the profile's value, or the default (the default Value if the setting
  /// isn't declared).
  [[nodiscard]] Value reset_value(const std::string& path) const;
  /// Someone is dragging it (settings.begin_edit).
  [[nodiscard]] bool editing(const std::string& path) const;

 private:
  SettingsSnapshotPtr snapshot_;
  std::shared_ptr<const Index> index_;
  Json profile_;
  std::vector<std::string> editing_;
};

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

  /// Whether the engine can be reached: always for one in this process. A remote client is
  /// connecting (nothing fetched yet), ready, or lost (it shows the last state it had, and tries
  /// again). Refused: the engine answered and speaks another `protocol` (ENGINE-SPEC 8): the client
  /// says so in connection_message() and does not talk to it, nor try again.
  enum class Connection { Connecting, Ready, Lost, Refused };
  [[nodiscard]] virtual Connection connection() const { return Connection::Ready; }
  /// Why it's connecting or lost ("connection refused"), for the interface to say.
  [[nodiscard]] virtual std::string connection_message() const { return {}; }
  /// Where the engine is ("192.168.1.20:9010"), or empty for one in this process.
  [[nodiscard]] virtual std::string address() const { return {}; }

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
  /// "components.describe". As fresh as the last poll() or command; read it as often as needed.
  /// Throws std::invalid_argument for any other command.
  [[nodiscard]] virtual std::shared_ptr<const Json> query(const std::string& command) = 0;
  /// The engine's statistics: state, rates, latency, recording, playback.
  [[nodiscard]] virtual TrackerStats status() = 0;

  // ---- Settings (ENGINE-SPEC 5.5): changes count as the interface's ----

  /// The settings now. Read it as often as needed.
  [[nodiscard]] virtual std::shared_ptr<const SettingsView> settings() = 0;
  /// Changes a setting (a per-eye base path changes both eyes). `done` gets the reply from poll():
  /// an error says why the value was refused.
  virtual void set(const std::string& path, const Value& value, Done done = {}) = 0;
  /// Changes several settings as one change (a group's parts, UI-SPEC 13.3): all applied or none.
  virtual void set_together(const std::vector<std::pair<std::string, Value>>& values, Done done = {}) = 0;
  /// An interactive edit (a dragged slider): values set in between apply live, and only the start
  /// and the final value are logged.
  virtual void begin_edit(const std::string& path) = 0;
  virtual void end_edit(const std::string& path) = 0;
  /// Back to the profile's value, or the default (settings.reset).
  virtual void reset(const std::string& path, Done done = {}) = 0;
  /// Declares a setting of the interface's own, under ui. (settings.declare): profiles keep it.
  /// Throws CommandError if it's refused.
  virtual void declare(const ParamDesc& setting) = 0;

  // ---- What is drawn (ENGINE-SPEC 5.8, 5.10) ----

  /// The newest frames and the sample measured on them, shared.
  [[nodiscard]] virtual Display display() = 0;
  /// The newest of step `step`'s debug image `id` on view `view` (PLUGINS-SPEC 10), and that it's
  /// looked at: the step makes it while it's asked for, in debug mode. Only on the computer that
  /// tracks: a remote client has none (nullptr), as before the first one is made.
  [[nodiscard]] virtual std::shared_ptr<const DebugImage> debug_image(int view, const std::string& step,
                                                                      const std::string& id) = 0;
  /// The traces of the last `seconds` of the camera's time (from the newest row back), at most `max_points`: the columns the
  /// Monitor's panels plot, and the base ones (Tracker::trace_last).
  [[nodiscard]] virtual Traces trace_last(double seconds, std::size_t max_points) = 0;
  /// The traces whose set time is from `from` to `until`, at most `max_points`, thinned evenly (Tracker::trace_between): a paused Monitor scrolled
  /// back or zoomed in time.
  [[nodiscard]] virtual Traces trace_between(double from, double until, std::size_t max_points) = 0;
  /// A file playing (SPEC 16): the traces within `before` and `after` seconds of the frame shown,
  /// by time in the file, the newest of each frame (Tracker::trace_of_file).
  [[nodiscard]] virtual Traces trace_of_file(double before, double after, std::size_t max_points) = 0;
  /// The recent events, oldest first.
  [[nodiscard]] virtual std::vector<Event> recent_events() = 0;
  /// The engine's clock (ENGINE-SPEC 7.2): what every time in samples, events and traces is on.
  [[nodiscard]] virtual double now() = 0;

  /// Delivers the replies of run() and lets queries fetch fresh state. Once per frame, on the
  /// interface's thread.
  virtual void poll() = 0;
};

/// The queries a change notice's topic makes stale (ENGINE-SPEC 5.2): "profile" → profile.status,
/// profile.list… A client fetches them again after the notice.
const std::vector<std::string>& queries_for_topic(const std::string& topic);
/// Queries that change all the time (the status; a calibration's progress): fetched again at every
/// poll(). Queries in no topic and not volatile (outputs.describe) don't change
/// while the engine runs.
bool is_volatile_query(const std::string& query);

}  // namespace oi
