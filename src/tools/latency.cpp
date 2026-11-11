// openiris2-latency: the closed-loop latency test (spec 17.2), after Anderson, Cooper &
// Otero-Millan (2026), Behavior Research Methods 58, 16. In milestone 1 it runs on a simulated
// loop (camera filming a display driven by a stimulus program) whose true latency is known; with
// a real camera (milestone 2) the same analyses run on the real loop.
//
//   openiris2-latency [--display HZ] [--camera HZ] [--added MS] [--display-delay MS] [--seconds S]
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "openiris/latency.hpp"
#include "openiris/tracker.hpp"
#include "openiris/plugin_loader.hpp"

int main(int argc, char** argv) {
  oi::set_plugins_all_on();  // a tool: every plugin on, whatever this computer chose (PLUGINS-SPEC 21.8)
  oi::LatencySimulation sim;
  double seconds = 6;
  for (int i = 1; i + 1 < argc; i += 2) {
    const double v = std::atof(argv[i + 1]);
    if (!std::strcmp(argv[i], "--display")) sim.display_rate = v;
    else if (!std::strcmp(argv[i], "--camera")) sim.camera_rate = v;
    else if (!std::strcmp(argv[i], "--added")) sim.added_delay = v / 1000.0;
    else if (!std::strcmp(argv[i], "--display-delay")) sim.display_delay = v / 1000.0;
    else if (!std::strcmp(argv[i], "--seconds")) seconds = v;
    else {
      std::fprintf(stderr, "usage: %s [--display HZ] [--camera HZ] [--added MS] [--display-delay MS] [--seconds S]\n", argv[0]);
      return 2;
    }
  }
  std::printf("Simulated loop: camera %.0f Hz, display %.0f Hz, display delay %.1f ms, added delay %.1f ms, %.0f s\n",
              sim.camera_rate, sim.display_rate, sim.display_delay * 1e3, sim.added_delay * 1e3, seconds);
  oi::Tracker tracker;
  double truth = 0;
  double truth_mean = 0;
  const auto r = oi::run_latency_simulation(tracker, sim, seconds, &truth, &truth_mean);
  std::printf("\ntrue latency (from the display's history)  %7.2f ms median, %.2f mean\n", truth * 1e3, truth_mean * 1e3);
  std::printf("matching each display update               %7.2f ms median, %.2f mean, %.2f sd, %.2f p95 (%zu updates)\n",
              r.median * 1e3, r.mean * 1e3, r.sd * 1e3, r.p95 * 1e3, r.updates);
  std::printf("alignment of the traces                    %7.2f ms\n", r.alignment * 1e3);
  std::printf("velocity-based                             %7.2f ms median\n", r.velocity_median * 1e3);
  return 0;
}
