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
// Samples (PLUGINS-SPEC 3.8): "remote.subscribe" {"samples": true, "outputs": [IDs], "decimate"}
// on TCP, or "remote.udp" {"host", "port", "outputs": [IDs]}: one datagram per sample, straight
// from the live thread, the lowest-latency channel for gaze-contingent stimulus programs on
// another computer. Each sample is one flat JSON object keyed like the samples file's columns
// (decided 2026-11-09): {"frame_number": 1234, "hw_timestamp": 12.3456, ...,
// "left_pupil_center_status": "good", "left_pupil_center_x": 183.36, "left_gaze_angles_h": 2.31};
// NaN is null. Without "outputs", the default stream outputs (default_stream_outputs()).
//
// Eye images (docs/remote.md): "remote.subscribe" {"images": {"rate", "eyes", "step", "format"}}
// sends, at most 15 times a second, an "images" notification per frame: each eye's region of its
// camera image (x, y, width, height in camera pixels; corners when resampled), 8-bit gray,
// "delta-zstd" or "raw", base64, with the sample of the same frame. Taken on this server's thread:
// the newest frames are held until their sample is published, then cut, compressed and sent.
//
// The server listens on localhost by default: anyone who can connect controls the tracker, so
// listening on the network is an explicit choice (setting remote.bind).
#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include <nlohmann/json.hpp>

#include "openiris/output_store.hpp"
#include "openiris/sample.hpp"

namespace oi {

class Tracker;
class CommandRegistry;

/// `protocol` of remote.hello: the conversation between an app and an engine. Goes up with any
/// change that would break an older app (#81: the app and the engine must have the same one).
inline constexpr int kProtocolVersion = 1;
/// `api` of remote.hello: the scripts' API, the commands marked stable and the channels (#81).
/// Goes up only for a break of what is promised (#80); a script can require a minimum.
inline constexpr int kApiVersion = 1;

/// What remote.commands lists: every command that runs from a connection, as {name, help, allowed,
/// query, mark} (CommandDesc::local_only ones are left out).
nlohmann::json describe_commands(const CommandRegistry& commands);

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

/// Declares remote.enabled, remote.shm, remote.bind and remote.port, and reads them back.
class Settings;
void declare_remote_settings(Settings& settings);
RemoteConfig remote_config(const Settings& settings, bool* enabled = nullptr);


}  // namespace oi
