// openiris2-serve: OpenIris 2 without a user interface, controlled remotely (spec 18: headless).
//
//   openiris2-serve [--port 9010] [--bind 127.0.0.1] [--profile NAME] [--seconds S]
//
// Runs until Ctrl-C (or for S seconds). Clients connect with JSON-RPC over TCP (see
// clients/python/openiris2.py).
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>

#include "openiris/log.hpp"
#include "openiris/clock.hpp"
#include "openiris/remote.hpp"
#include "openiris/shm.hpp"
#include "openiris/tracker.hpp"

namespace {
std::atomic<bool> g_stop{false};
void on_signal(int) { g_stop = true; }
}  // namespace

int main(int argc, char** argv) {
  oi::start_log(oi::default_log_folder(), "openiris2-serve");  // logs/openiris2-serve_<date>_<time>.log
  oi::RemoteConfig config;
  std::string profile;
  double seconds = 0;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--port" && i + 1 < argc) config.port = static_cast<std::uint16_t>(std::atoi(argv[++i]));
    else if (a == "--bind" && i + 1 < argc) config.bind = argv[++i];
    else if (a == "--profile" && i + 1 < argc) profile = argv[++i];
    else if (a == "--seconds" && i + 1 < argc) seconds = std::atof(argv[++i]);
    else {
      std::fprintf(stderr, "usage: %s [--port P] [--bind ADDRESS] [--profile NAME] [--seconds S]\n", argv[0]);
      return 2;
    }
  }
  std::signal(SIGINT, on_signal);
  std::signal(SIGTERM, on_signal);
  try {
    oi::Tracker tracker;
    if (!profile.empty()) tracker.load_profile(profile);
    oi::RemoteServer server(tracker, config);
    oi::LegacyConfig legacy_config;
    legacy_config.bind = config.bind;
    oi::LegacyServer legacy(tracker, legacy_config);
    // Shared memory is one channel among several: without it (its name is held by another
    // tracker) the others still work, as in the app.
    std::unique_ptr<oi::ShmWriter> shm;
    std::string shm_status;
    try {
      shm = std::make_unique<oi::ShmWriter>(tracker);
      shm_status = "shared memory " + shm->name();
    } catch (const std::exception& e) {
      shm_status = std::string(e.what()) + ", running without it";
      oi::log_warning("serve", e.what());
    }
    std::printf("OpenIris 2 listening on %s:%u (JSON-RPC), OpenIris protocol on TCP %u and UDP %u, %s\n", config.bind.c_str(),
                server.port(), legacy.tcp_port(), legacy.udp_port(), shm_status.c_str());
    std::fflush(stdout);
    const double end = seconds > 0 ? oi::now() + seconds : 1e300;
    while (!g_stop && oi::now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    tracker.stop();
  } catch (const std::exception& e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
  return 0;
}
