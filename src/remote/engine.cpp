#include "openiris/engine.hpp"

#include <exception>
#include <variant>

#include "openiris/app_folders.hpp"
#include "openiris/log.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/remote.hpp"
#include "openiris/shm.hpp"
#include "openiris/source.hpp"
#include "openiris/video_source.hpp"

namespace oi {

namespace {

bool setting_bool(const Settings& settings, const char* path) {
  return std::get<bool>(settings.snapshot()->value(settings.index_of(path)));
}

}  // namespace

Engine::Engine() {
  declare_remote_settings(tracker_.settings());
  // The tracker's status, and how many programs are connected, which only the engine knows
  // (ENGINE-SPEC 5.4). Replaces the tracker's own "status" command.
  tracker_.commands().add({"status",
                           "Engine statistics: state, rates, latency, recording, playback, the engine's clock "
                           "(now) and the remote clients connected.",
                           StateSet::all(), [this](const Json&) {
                             Json status = tracker_.stats_json();
                             status["clients"] = remote_clients();
                             return status;
                           },
                           true});
  // What this engine can do, for an interface to offer only that (ENGINE-SPEC 5.3).
  tracker_.commands().add({"engine.describe",
                           "What this engine can do: capabilities (video files, face tracking, the sample videos), the "
                           "views a camera can have, its folders, and its channels.",
                           StateSet::all(),
                           [this](const Json&) {
                             const auto snap = tracker_.settings().snapshot();
                             auto text = [&](const char* path) {
                               const int i = tracker_.settings().index_of(path);
                               return i < 0 ? std::string() : std::get<std::string>(snap->value(i));
                             };
                             Json channels = Json::array();
                             for (const auto& e : endpoints()) {
                               channels.push_back({{"name", e.name}, {"address", e.address}, {"ok", e.ok}});
                             }
                             // The sources of the plugins that are on (PLUGINS-SPEC 17, 21).
                             Json sources = Json::array();
                             Json source_info = Json::array();  // for the interface's source list
                             for (const auto& s : SourceRegistry::instance().all()) {
                               sources.push_back(s.name);
                               source_info.push_back({{"name", s.name},
                                                      {"title", s.title.empty() ? s.name : s.title},
                                                      {"summary", s.summary},
                                                      {"description", s.description},
                                                      {"lists", static_cast<bool>(s.list)}});
                             }
                             // The camera types a new profile starts from (PLUGINS-SPEC 8.15): the core's and the plugins' that are on,
                             // not the ones that name files.
                             Json camera_types = Json::array();
                             auto add_type = [&](const SourceInfo& s) {
                               if (s.files) return;
                               camera_types.push_back({{"name", s.name}, {"title", s.title.empty() ? s.name : s.title}, {"summary", s.summary}});
                             };
                             for (const auto& s : core_source_types()) add_type(s);
                             for (const auto& s : SourceRegistry::instance().all()) add_type(s);
                             return Json{{"capabilities",
                                          {{"video_files", video_files_supported()},
                                           {"sample_videos", find_sample_videos()},
                                           {"plugin_sources", sources},
                                           {"plugin_source_info", source_info},
                                           {"camera_types", camera_types}}},
                                         {"plugins", plugin_modules_json()},
                                         {"camera_views", camera_views()},
                                         {"folders",
                                          {{"recordings", text("recording.folder")},
                                           {"profiles", text("profiles.folder")},
                                           {"log", log_path().parent_path().string()},
                                           // A cloud service syncing the recordings (iCloud Drive…),
                                           // SPEC 19.1.
                                           {"recordings_synced_by", cloud_sync_of(text("recording.folder"))},
                                           // The USB drive the recordings go onto, if they do:
                                           // with USB cameras, frames can be lost at high rates.
                                           {"recordings_usb_drive", usb_drive_of(text("recording.folder"))}}},
                                         {"endpoints", channels}};
                           },
                           true});
}

std::vector<Endpoint> Engine::endpoints() const {
  std::lock_guard lock(endpoints_mutex_);
  return endpoints_;
}

Engine::~Engine() { shutdown(); }

void Engine::push_endpoint(Endpoint e) {
  std::lock_guard lock(endpoints_mutex_);
  endpoints_.push_back(std::move(e));
}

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
      rpc_.store(remote_.get());
      push_endpoint({"JSON-RPC (TCP)", rpc.bind + ":" + std::to_string(remote_->port()), true});
    } catch (const std::exception& e) {
      push_endpoint({"JSON-RPC (TCP)", std::string("unavailable: ") + e.what(), false});
    }
  } else {
    push_endpoint({"JSON-RPC (TCP)", "off", false});
  }

  // Shared memory, for programs on this computer.
  if (options.shm.value_or(setting_bool(settings, "remote.shm"))) {
    try {
      shm_ = std::make_unique<ShmWriter>(tracker_, options.shm_name);
      push_endpoint({"Shared memory", shm_->name(), true});
    } catch (const std::exception& e) {
      push_endpoint({"Shared memory", std::string("unavailable: ") + e.what(), false});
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
      push_endpoint({"OpenIris protocol",
                            "TCP " + std::to_string(legacy_->tcp_port()) + ", UDP " + std::to_string(legacy_->udp_port()),
                            true});
    } catch (const std::exception& e) {
      push_endpoint({"OpenIris protocol", std::string("unavailable: ") + e.what(), false});
    }
  }

  tracker_.changed({"engine"});
  for (const auto& e : endpoints()) {
    if (e.ok) log_info("remote", e.name + ": " + e.address);
    else if (e.address != "off") log_warning("remote", e.name + " " + e.address);
  }
}

void Engine::stop_channels() {
  // The opposite order of opening: each stops listening to the tracker before it goes.
  legacy_.reset();
  shm_.reset();
  rpc_.store(nullptr);  // before it goes: "status" may be reading it on another thread
  remote_.reset();
  std::lock_guard lock(endpoints_mutex_);
  endpoints_.clear();
}

void Engine::shutdown() {
  stop_channels();
  tracker_.stop();
}

std::uint16_t Engine::port() const {
  const RemoteServer* rpc = rpc_.load();
  return rpc ? rpc->port() : 0;
}

std::size_t Engine::remote_clients() const {
  const RemoteServer* rpc = rpc_.load();
  return rpc ? rpc->clients() : 0;
}

}  // namespace oi
