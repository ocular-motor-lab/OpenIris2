// The remote API (spec 14.2), first part: JSON-RPC 2.0 over TCP, and samples pushed over UDP.
//
// TCP: one JSON message per line. Requests run commands from the registry (the same ones the UI
// uses) and get a reply with a result or an error. The server also pushes notifications to
// clients that subscribe: events (commands, settings edits, state changes) and, optionally,
// samples.
//
//   → {"jsonrpc": "2.0", "id": 1, "method": "tracking.start", "params": {}}
//   ← {"jsonrpc": "2.0", "id": 1, "result": {}}
//   → {"jsonrpc": "2.0", "id": 2, "method": "remote.subscribe", "params": {"events": true}}
//   ← {"jsonrpc": "2.0", "method": "event", "params": {"source": "state", "message": "tracking", ...}}
//
// UDP: "remote.udp" {"host", "port"} sends one datagram per sample, straight from the live
// thread: the lowest-latency channel for gaze-contingent stimulus programs on another computer.
// Each datagram is a compact JSON object (see sample_json()).
//
// The server listens on localhost by default: anyone who can connect controls the tracker, so
// listening on the network is an explicit choice (setting remote.bind).
#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include <nlohmann/json.hpp>

#include "openiris/sample.hpp"

namespace oi {

class Tracker;

struct RemoteConfig {
  std::string bind = "127.0.0.1";
  std::uint16_t port = 9010;  ///< 0 picks a free port (see RemoteServer::port()).
};

class RemoteServer {
 public:
  RemoteServer(Tracker& tracker, RemoteConfig config);
  ~RemoteServer();
  RemoteServer(const RemoteServer&) = delete;
  RemoteServer& operator=(const RemoteServer&) = delete;

  [[nodiscard]] std::uint16_t port() const;
  [[nodiscard]] std::size_t clients() const;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

/// Declares remote.enabled, remote.bind and remote.port, and reads them back.
class Settings;
void declare_remote_settings(Settings& settings);
RemoteConfig remote_config(const Settings& settings, bool* enabled = nullptr);

/// The compact JSON form of a sample, used by UDP datagrams and TCP sample notifications.
nlohmann::json sample_json(const Sample& s);

}  // namespace oi
