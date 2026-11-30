// openiris2-serve: OpenIris 2 without a user interface, controlled remotely (spec 18: headless).
// An engine (ENGINE-SPEC 7.1) and nothing else.
//
//   openiris2-serve [--port 9010] [--bind 127.0.0.1] [--shm NAME] [--profile NAME] [--seconds S]
//   openiris2-serve --interfaces
//
// Runs until Ctrl-C (or for S seconds). Clients connect with JSON-RPC over TCP (see
// clients/python/openiris2.py). The channels follow the remote.* settings, after the profile if
// one is given; --port, --bind and --shm take precedence, and JSON-RPC is always on: it's the only
// way in. --shm names the shared-memory object (default openiris2_samples): two engines on one
// computer each need a name of their own, and a program reading one passes the same name.
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <thread>

#include "openiris/clock.hpp"
#include "openiris/engine.hpp"
#include "openiris/interfaces.hpp"
#include "openiris/log.hpp"

namespace {
std::atomic<bool> g_stop{false};
void on_signal(int) { g_stop = true; }
}  // namespace

int main(int argc, char** argv) {
  oi::start_log(oi::default_log_folder(), "openiris2-serve");  // logs/openiris2-serve_<date>_<time>.jsonl
  oi::ChannelOptions channels;
  channels.json_rpc = true;
  std::string profile;
  double seconds = 0;
  bool list_interfaces = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--interfaces") list_interfaces = true;  // print the interface inventory and quit (#62)
    else if (a == "--port" && i + 1 < argc) channels.port = static_cast<std::uint16_t>(std::atoi(argv[++i]));
    else if (a == "--bind" && i + 1 < argc) channels.bind = argv[++i];
    else if (a == "--shm" && i + 1 < argc) channels.shm_name = argv[++i];
    else if (a == "--profile" && i + 1 < argc) profile = argv[++i];
    else if (a == "--seconds" && i + 1 < argc) seconds = std::atof(argv[++i]);
    else {
      std::fprintf(stderr, "usage: %s [--port P] [--bind ADDRESS] [--shm NAME] [--profile NAME] [--seconds S] | --interfaces\n", argv[0]);
      return 2;
    }
  }
  std::signal(SIGINT, on_signal);
  std::signal(SIGTERM, on_signal);
  try {
    oi::Engine engine;
    if (list_interfaces) {
      std::fputs(oi::inventory_text(oi::describe_interfaces(engine)).c_str(), stdout);
      return 0;
    }
    if (!profile.empty()) {
      for (const auto& problem : engine.tracker().load_profile(profile)) {
        std::fprintf(stderr, "profile %s: %s\n", profile.c_str(), problem.c_str());
      }
    }
    engine.start_channels(channels);
    std::printf("OpenIris 2:");
    for (const auto& e : engine.endpoints()) std::printf(" %s %s;", e.name.c_str(), e.address.c_str());
    std::printf("\n");
    std::fflush(stdout);
    if (engine.port() == 0) {
      std::fprintf(stderr, "error: JSON-RPC couldn't start, so nothing could control this engine\n");
      return 1;
    }
    const double end = seconds > 0 ? oi::now() + seconds : 1e300;
    while (!g_stop && oi::now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    engine.shutdown();
  } catch (const std::exception& e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
  return 0;
}
