// A client of an engine on another computer, or in another process (ENGINE-SPEC 6.3): JSON-RPC
// over TCP. It says it's an interface (remote.hello), fetches what an interface shows once,
// subscribes to what changes (settings, change notices, status, events, images with full
// samples), and keeps a copy of everything, so the interface reads it every frame without
// waiting on the network. When the connection drops it keeps the last copy, says so, and connects
// again every second.
#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "openiris/client.hpp"

namespace oi {

class RemoteClient final : public Client {
 public:
  /// Starts connecting to an engine's JSON-RPC channel at once (see connection()).
  RemoteClient(std::string host, std::uint16_t port);
  ~RemoteClient() override;
  RemoteClient(const RemoteClient&) = delete;
  RemoteClient& operator=(const RemoteClient&) = delete;

  [[nodiscard]] bool local() const override { return false; }
  [[nodiscard]] Connection connection() const override;
  [[nodiscard]] std::string connection_message() const override;
  [[nodiscard]] std::string address() const override;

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

  /// Splits "host:port" (port 9010 when left out). False if it isn't one.
  static bool parse_address(const std::string& text, std::string& host, std::uint16_t& port);

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace oi
