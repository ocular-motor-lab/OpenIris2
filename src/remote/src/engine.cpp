#include "openiris/engine.hpp"

#include <exception>
#include <variant>

#include "openiris/log.hpp"
#include "openiris/remote.hpp"
#include "openiris/shm.hpp"

namespace oi {

namespace {

bool setting_bool(const Settings& settings, const char* path) {
  return std::get<bool>(settings.snapshot()->value(settings.index_of(path)));
}

}  // namespace

Engine::Engine() { declare_remote_settings(tracker_.settings()); }

Engine::~Engine() { shutdown(); }

void Engine::start_channels(const ChannelOptions& options) {
  stop_channels();
  const Settings& settings = tracker_.settings();

  // JSON-RPC (spec 14.2): localhost only unless the settings say otherwise.
  bool rpc_on = false;
  RemoteConfig rpc = remote_config(settings, &rpc_on);
  if (options.json_rpc) rpc_on = *options.json_rpc;
  if (options.bind) rpc.bind = *options.bind;
  if (options.port) rpc.port = *options.port;
  if (rpc_on) {
    try {
      remote_ = std::make_unique<RemoteServer>(tracker_, rpc);
      endpoints_.push_back({"JSON-RPC (TCP)", rpc.bind + ":" + std::to_string(remote_->port()), true});
    } catch (const std::exception& e) {
      endpoints_.push_back({"JSON-RPC (TCP)", std::string("unavailable: ") + e.what(), false});
    }
  } else {
    endpoints_.push_back({"JSON-RPC (TCP)", "off", false});
  }

  // Shared memory, for programs on this computer.
  if (options.shm.value_or(setting_bool(settings, "remote.shm"))) {
    try {
      shm_ = std::make_unique<ShmWriter>(tracker_, options.shm_name);
      endpoints_.push_back({"Shared memory", shm_->name(), true});
    } catch (const std::exception& e) {
      endpoints_.push_back({"Shared memory", std::string("unavailable: ") + e.what(), false});
    }
  }

  // OpenIris's text protocol, for existing scripts.
  bool legacy_on = false;
  LegacyConfig legacy = legacy_config(settings, &legacy_on);
  if (options.legacy) legacy_on = *options.legacy;
  if (options.bind) legacy.bind = *options.bind;
  legacy.tcp_port = options.legacy_tcp_port;
  legacy.udp_port = options.legacy_udp_port;
  if (legacy_on) {
    try {
      legacy_ = std::make_unique<LegacyServer>(tracker_, legacy);
      endpoints_.push_back({"OpenIris protocol",
                            "TCP " + std::to_string(legacy_->tcp_port()) + ", UDP " + std::to_string(legacy_->udp_port()),
                            true});
    } catch (const std::exception& e) {
      endpoints_.push_back({"OpenIris protocol", std::string("unavailable: ") + e.what(), false});
    }
  }

  for (const auto& e : endpoints_) {
    if (e.ok) log_info("remote", e.name + ": " + e.address);
    else if (e.address != "off") log_warning("remote", e.name + " " + e.address);
  }
}

void Engine::stop_channels() {
  // The opposite order of opening: each stops listening to the tracker before it goes.
  legacy_.reset();
  shm_.reset();
  remote_.reset();
  endpoints_.clear();
}

void Engine::shutdown() {
  stop_channels();
  tracker_.stop();
}

std::uint16_t Engine::port() const { return remote_ ? remote_->port() : 0; }

std::size_t Engine::remote_clients() const { return remote_ ? remote_->clients() : 0; }

}  // namespace oi
