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

/// The legacy adapter (spec 14.2): OpenIris's text protocol, so existing scripts keep working.
/// One command per line on TCP (port 9002 by default), one per datagram on UDP (9003), as
/// "COMMAND" or "COMMAND|data":
///   STARTRECORDING, STOPRECORDING           no reply
///   SETSESSIONNAME|name                     no reply
///   RECORDEVENT|message                     replies with the current frame number
///   GETDATA                                 replies with the latest data as JSON (OpenIris layout)
///   WAITFORDATA                             the same, for the next new sample
///   CALIBRATION|message                     replies "ack" (calibration arrives in v3)
///   TESEMPTY                                replies "D"
/// Unknown commands are ignored, as in OpenIris.
struct LegacyConfig {
  std::string bind = "127.0.0.1";
  std::uint16_t tcp_port = 9002;  ///< 0 picks a free port
  std::uint16_t udp_port = 9003;  ///< 0 picks a free port
};

class LegacyServer {
 public:
  LegacyServer(Tracker& tracker, LegacyConfig config);
  ~LegacyServer();
  LegacyServer(const LegacyServer&) = delete;
  LegacyServer& operator=(const LegacyServer&) = delete;
  [[nodiscard]] std::uint16_t tcp_port() const;
  [[nodiscard]] std::uint16_t udp_port() const;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

/// The reply OpenIris gave to GETDATA, for a sample (exposed for tests).
nlohmann::json legacy_data_json(const Sample* s);

/// Declares remote.enabled, remote.bind and remote.port, and reads them back.
class Settings;
void declare_remote_settings(Settings& settings);
RemoteConfig remote_config(const Settings& settings, bool* enabled = nullptr);
LegacyConfig legacy_config(const Settings& settings, bool* enabled = nullptr);

/// The compact JSON form of a sample, used by UDP datagrams and TCP sample notifications.
nlohmann::json sample_json(const Sample& s);

}  // namespace oi
