// The engine (ENGINE-SPEC 7.1): a tracker and the channels other programs reach it through, the
// things that run where the cameras are. JSON-RPC over TCP, shared memory and OpenIris's text
// protocol (spec 14.2) are opened from the remote.* settings, which the engine declares.
//
// The app creates one when it runs its own engine (the default); openiris2-serve is one and nothing
// else. Interfaces talk to the tracker it owns, through the command registry (spec 14.1).
//
//   oi::Engine engine;
//   engine.tracker().load_profile("…");  // optional: a profile can choose the channels
//   engine.start_channels();               // as the remote.* settings say
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "openiris/tracker.hpp"

namespace oi {

class RemoteServer;
class LegacyServer;
class ShmWriter;

/// A channel and where it listens, for the interface to show.
struct Endpoint {
  std::string name;     ///< "JSON-RPC (TCP)", "Shared memory", "OpenIris protocol"
  std::string address;  ///< "127.0.0.1:9010", "off", or "unavailable: <why>"
  bool ok = false;      ///< Open.
};

/// What takes precedence over the remote.* settings when the channels open: command-line options
/// and tests.
struct ChannelOptions {
  std::optional<bool> json_rpc;  ///< On or off, whatever remote.enabled says.
  std::optional<bool> shm;       ///< remote.shm
  std::optional<bool> legacy;    ///< remote.legacy
  std::optional<std::string> bind;    ///< Every channel's address (remote.bind).
  std::optional<std::uint16_t> port;  ///< JSON-RPC (remote.port); 0 picks a free port.
  std::uint16_t legacy_tcp_port = 9002;  ///< 0 picks a free port.
  std::uint16_t legacy_udp_port = 9003;  ///< 0 picks a free port.
  std::string shm_name = "openiris2_samples";
};

class Engine {
 public:
  /// A tracker, with the channels' settings (remote.*) declared. No channel is open yet: a profile
  /// loaded first can choose them.
  Engine();
  /// Closes the channels, then stops tracking.
  ~Engine();
  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  [[nodiscard]] Tracker& tracker() { return tracker_; }
  [[nodiscard]] const Tracker& tracker() const { return tracker_; }

  /// Opens the channels the remote.* settings turn on, as they are now (they're read when the
  /// engine starts: "after restart" in the interface), `options` first. Channels already open are
  /// closed first. A channel that can't open (its port is taken) is listed in endpoints() as
  /// unavailable, and the others open anyway. Call from one thread, like stop_channels().
  void start_channels(const ChannelOptions& options = {});
  /// Closes every channel; connected clients are disconnected.
  void stop_channels();
  /// Closes the channels, then stops tracking (what the destructor does, for owners that must do
  /// it before other members go).
  void shutdown();

  /// Every channel, open or not, in the order they were opened.
  [[nodiscard]] std::vector<Endpoint> endpoints() const;
  /// The JSON-RPC server's port, or 0 if it isn't open.
  [[nodiscard]] std::uint16_t port() const;
  /// Programs connected through JSON-RPC (also in the "status" command, as "clients").
  [[nodiscard]] std::size_t remote_clients() const;

 private:
  void push_endpoint(Endpoint e);

  Tracker tracker_;  // first: the channels hold a reference to it, and close before it goes
  std::unique_ptr<RemoteServer> remote_;
  std::atomic<const RemoteServer*> rpc_{nullptr};  // remote_, for "status" on other threads
  std::unique_ptr<LegacyServer> legacy_;
  std::unique_ptr<ShmWriter> shm_;
  mutable std::mutex endpoints_mutex_;  // engine.describe reads them on the server's thread
  std::vector<Endpoint> endpoints_;
};

}  // namespace oi
