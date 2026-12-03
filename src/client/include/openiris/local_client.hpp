// A client of an engine in the same process (ENGINE-SPEC 6.2): commands go through the engine's
// registry, state is read from its tracker. Nothing is copied that the tracker doesn't copy already.
#pragma once

#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#include "openiris/client.hpp"
#include "openiris/engine.hpp"

namespace oi {

class LocalClient final : public Client {
 public:
  /// The engine must outlive the client.
  explicit LocalClient(Engine& engine);
  /// Waits for the command running, if any; commands not started yet are dropped.
  ~LocalClient() override;
  LocalClient(const LocalClient&) = delete;
  LocalClient& operator=(const LocalClient&) = delete;

  [[nodiscard]] bool local() const override { return true; }
  void run(std::string command, Json params = Json::object(), Done done = {}) override;
  Json call(const std::string& command, const Json& params = Json::object()) override;
  [[nodiscard]] bool available(const std::string& command) const override;
  [[nodiscard]] std::shared_ptr<const Json> query(const std::string& command) override;
  [[nodiscard]] TrackerStats status() override;
  [[nodiscard]] std::shared_ptr<const SettingsView> settings() override;
  void set(const std::string& path, const Value& value, Done done = {}) override;
  void set_together(const std::vector<std::pair<std::string, Value>>& values, Done done = {}) override;
  void begin_edit(const std::string& path) override;
  void end_edit(const std::string& path) override;
  void reset(const std::string& path, Done done = {}) override;
  void declare(const ParamDesc& setting) override;
  [[nodiscard]] Display display() override;
  [[nodiscard]] std::shared_ptr<const DebugImage> debug_image(int view, const std::string& step, const std::string& id) override;
  [[nodiscard]] Traces trace_last(double seconds, std::size_t max_points) override;
  [[nodiscard]] Traces trace_between(double from, double until, std::size_t max_points) override;
  [[nodiscard]] Traces trace_of_file(double before, double after, std::size_t max_points) override;
  [[nodiscard]] std::vector<Event> recent_events() override;
  [[nodiscard]] double now() override;
  void poll() override;

 private:
  struct Job {
    std::string command;
    Json params;
    Done done;
  };
  void work();
  /// Runs a command through the registry; queries fetch again afterwards.
  Reply invoke(const std::string& command, const Json& params);
  void forget_queries();
  void reply_later(Done done, Reply reply);

  Engine& engine_;
  // Change notices since the last poll() (ENGINE-SPEC 5.2): the queries they make stale.
  std::mutex dirty_mutex_;
  std::set<std::string> dirty_;
  int change_listener_ = 0;
  // Queries as last fetched: kept until a change notice, or a command of this client, makes them
  // stale (the status and a calibration's progress: until the next poll()).
  std::mutex queries_mutex_;
  std::map<std::string, std::shared_ptr<const Json>> queries_;
  // The settings view: made again when the snapshot changes, or after a poll() or command (the
  // profile's values or the edits may have changed).
  std::shared_ptr<const SettingsView> settings_;
  std::shared_ptr<const Json> profile_values_;
  // run(): one worker thread, in order; replies wait for poll().
  std::mutex jobs_mutex_;
  std::condition_variable jobs_cv_;
  std::deque<Job> jobs_;
  bool quit_ = false;
  std::mutex replies_mutex_;
  std::deque<std::pair<Done, Reply>> replies_;
  std::thread worker_;  // last: it starts once everything above exists
};

}  // namespace oi
