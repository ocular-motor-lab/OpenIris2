// openiris2-lsl: publishes a running OpenIris 2's samples and events as Lab Streaming Layer
// streams ("OpenIris2", type Gaze; "OpenIris2-Events", type Markers), timestamped on LSL's clock.
//
//   openiris2-lsl [--name OpenIris2] [--rate HZ] [--port 9010 | --no-events] [--shm openiris2_samples]
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "lsl_bridge.hpp"

namespace {
std::atomic<bool> g_stop{false};
void on_signal(int) { g_stop = true; }
}  // namespace

int main(int argc, char** argv) {
  LslBridgeOptions o;
  for (int i = 1; i < argc; ++i) {
    const char* a = argv[i];
    auto next = [&] { return i + 1 < argc ? argv[++i] : ""; };
    if (!std::strcmp(a, "--name")) o.stream_name = next();
    else if (!std::strcmp(a, "--rate")) o.nominal_rate = std::atof(next());
    else if (!std::strcmp(a, "--port")) o.events_port = static_cast<std::uint16_t>(std::atoi(next()));
    else if (!std::strcmp(a, "--no-events")) o.events_port = 0;
    else if (!std::strcmp(a, "--shm")) o.shm_name = next();
    else if (!std::strcmp(a, "--seconds")) o.seconds = std::atof(next());
    else {
      std::fprintf(stderr, "usage: %s [--name NAME] [--rate HZ] [--port P | --no-events] [--shm NAME] [--seconds S]\n", argv[0]);
      return 2;
    }
  }
  std::signal(SIGINT, on_signal);
  std::signal(SIGTERM, on_signal);
  try {
    std::printf("publishing \"%s\" (and \"%s-Events\") to LSL; Ctrl-C to stop\n", o.stream_name.c_str(), o.stream_name.c_str());
    std::fflush(stdout);
    const auto st = run_lsl_bridge(o, g_stop);
    std::printf("%llu samples, %llu missed, %llu events\n", static_cast<unsigned long long>(st.samples),
                static_cast<unsigned long long>(st.missed), static_cast<unsigned long long>(st.events));
  } catch (const std::exception& e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
  return 0;
}
