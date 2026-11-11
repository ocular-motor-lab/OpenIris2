// openiris2-spinnaker: checks Teledyne cameras (Spinnaker SDK) without the user interface. Lists the
// cameras, tracks with them for a few seconds and prints what came in: frame rate, frames the
// cameras dropped, frames without a partner (two cameras: a trigger problem), and the input lines.
// It uses the spinnaker plugin as the app does, through the engine's commands.
//
//   openiris2-spinnaker [--cameras 1|2] [--rate HZ] [--seconds S] [--width W --height H] [--record DIR]
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#include "openiris/log.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/source.hpp"
#include "openiris/tracker.hpp"

using namespace oi;

int main(int argc, char** argv) {
  oi::set_plugins_all_on();  // a tool: every plugin on, whatever this computer chose (PLUGINS-SPEC 21.8)
  start_log(default_log_folder(), "openiris2-spinnaker");
  int cameras = 0;
  double rate = 0, seconds = 5;
  int width = 0, height = 0;
  std::string record;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--cameras" && i + 1 < argc) cameras = std::atoi(argv[++i]);
    else if (a == "--rate" && i + 1 < argc) rate = std::atof(argv[++i]);
    else if (a == "--seconds" && i + 1 < argc) seconds = std::atof(argv[++i]);
    else if (a == "--width" && i + 1 < argc) width = std::atoi(argv[++i]);
    else if (a == "--height" && i + 1 < argc) height = std::atoi(argv[++i]);
    else if (a == "--record" && i + 1 < argc) record = argv[++i];
    else {
      std::fprintf(stderr, "usage: openiris2-spinnaker [--cameras 1|2] [--rate HZ] [--seconds S] [--width W --height H] [--record DIR]\n");
      return 2;
    }
  }
  try {
    Tracker t;  // loads the plugins
    if (!SourceRegistry::instance().find("spinnaker").has_value()) {
      std::fprintf(stderr, "no Spinnaker: the spinnaker plugin isn't loaded%s\n", plugins_not_loaded_note("spinnaker").c_str());
      return 1;
    }
    const Json found = t.commands().invoke("spinnaker.list").value("devices", Json::array());
    std::printf("%zu Spinnaker camera(s):\n", found.size());
    for (const auto& c : found) {
      std::printf("  %s, serial %s\n", c.value("model", "").c_str(), c.value("serial", "").c_str());
    }
    if (found.empty()) return 1;
    t.commands().invoke("source.spinnaker");
    auto set = [&](const std::string& path, const Json& v) { t.commands().invoke("settings.set", {{"path", path}, {"value", v}}); };
    set("source.spinnaker.cameras", cameras > 0 ? cameras : (found.size() >= 2 ? 2 : 1));
    if (rate > 0) set("source.spinnaker.frame_rate", rate);
    for (int c = 0; c < 2; ++c) {
      const std::string p = "source.spinnaker.camera" + std::to_string(c) + ".roi.";
      if (width > 0) set(p + "width", width);
      if (height > 0) set(p + "height", height);
    }
    if (!record.empty()) set("recording.folder", record);
    t.commands().invoke("tracking.start");
    if (!record.empty()) t.commands().invoke("recording.start", {{"name", "spinnaker_check"}});
    const auto cams = t.source()->cameras();
    for (std::size_t c = 0; c < cams.size(); ++c) {
      std::printf("camera %zu: %s, sensor %dx%d, %.1f Hz\n", c, cams[c].name.c_str(), cams[c].width, cams[c].height, cams[c].frame_rate);
    }
    const double t0 = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    for (double el = 0; el < seconds;) {
      std::this_thread::sleep_for(std::chrono::seconds(1));
      el = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count() - t0;
      const auto st = t.stats();
      std::string grabbed, lines;
      for (auto g : st.grabbed) grabbed += std::to_string(g) + " ";
      for (const auto& f : t.latest_frames()) {
        if (f) lines += std::to_string(f->info().lines) + " ";
      }
      std::printf("%4.1f s  grabbed %s| sets %llu (%.0f Hz live), unpaired %llu, camera gaps %llu %llu | input lines %s| latency %.2f ms\n",
                  el, grabbed.c_str(), static_cast<unsigned long long>(st.framesets), st.live_rate,
                  static_cast<unsigned long long>(st.unpaired), static_cast<unsigned long long>(st.camera_gaps.empty() ? 0 : st.camera_gaps[0]),
                  static_cast<unsigned long long>(st.camera_gaps.size() > 1 ? st.camera_gaps[1] : 0), lines.c_str(), st.latency.median * 1000);
      std::uint64_t gaps = 0, no_frame = 0;
      for (auto g : st.camera_gaps) gaps += g;
      for (auto g : st.lost_no_free_frame) no_frame += g;
      if (gaps > 0) {
        // Where the camera gaps came from: the cameras themselves, or no free frame to put them in
        // (and of those, while the recording's queue held the pool).
        std::printf("        lost: by the cameras %llu, no free frame %llu (recording behind %llu)\n",
                    static_cast<unsigned long long>(gaps - no_frame), static_cast<unsigned long long>(no_frame),
                    static_cast<unsigned long long>(st.lost_recording_behind));
      }
      std::fflush(stdout);
      if (st.state == State::Error) {
        std::fprintf(stderr, "error: %s\n", st.error.c_str());
        return 1;
      }
    }
    if (!record.empty()) std::printf("recorded in %s\n", t.stats().recording_folder.c_str());
    t.commands().invoke("tracking.stop");
    std::printf("log: %s\n", log_path().string().c_str());
    return 0;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "openiris2-spinnaker: %s\n", e.what());
    return 1;
  }
}
