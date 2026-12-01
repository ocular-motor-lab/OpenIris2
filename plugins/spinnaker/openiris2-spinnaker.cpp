// openiris2-spinnaker: checks Teledyne cameras (Spinnaker SDK) without the user interface. Lists the
// cameras, tracks with them for a few seconds and prints what came in: frame rate, frames each
// camera dropped, frames without all their partners (several cameras: a trigger problem), and the
// input lines; then, per camera, whether its triggers arrived. It uses the spinnaker plugin as the
// app does, through the engine's commands.
//
//   openiris2-spinnaker [--cameras N] [--leader N] [--free] [--rate HZ] [--seconds S] [--width W --height H] [--record DIR]
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

#include "openiris/log.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/source.hpp"
#include "openiris/tracker.hpp"
#include "spinnaker_plan.hpp"

using namespace oi;

namespace {

/// "0 1 2 " from per-camera counts.
std::string counts(const std::vector<std::uint64_t>& v) {
  std::string out;
  for (auto n : v) out += std::to_string(n) + " ";
  return out;
}

}  // namespace

int main(int argc, char** argv) {
  oi::set_plugins_all_on();  // a tool: every plugin on, whatever this computer chose (PLUGINS-SPEC 21.8)
  start_log(default_log_folder(), "openiris2-spinnaker");
  int cameras = 0, leader = -1;
  bool free = false;
  double rate = 0, seconds = 5;
  int width = 0, height = 0;
  std::string record;
  const std::string most = std::to_string(spinnaker::kMaxSpinCameras);
  const std::string usage =
      "usage: openiris2-spinnaker [--cameras N] [--leader N] [--free] [--rate HZ] [--seconds S] [--width W --height H] [--record DIR]\n"
      "  --cameras  how many cameras (1 to " + most + "; default: every camera connected, at most " + most + ")\n"
      "  --leader   the camera that triggers the others (default: the setting, camera 0 at first)\n"
      "  --free     each camera on its own clock, not triggered (their frames paired by time; D560)\n";
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--cameras" && i + 1 < argc) cameras = std::atoi(argv[++i]);
    else if (a == "--leader" && i + 1 < argc) leader = std::atoi(argv[++i]);
    else if (a == "--free") free = true;
    else if (a == "--rate" && i + 1 < argc) rate = std::atof(argv[++i]);
    else if (a == "--seconds" && i + 1 < argc) seconds = std::atof(argv[++i]);
    else if (a == "--width" && i + 1 < argc) width = std::atoi(argv[++i]);
    else if (a == "--height" && i + 1 < argc) height = std::atoi(argv[++i]);
    else if (a == "--record" && i + 1 < argc) record = argv[++i];
    else {
      std::fputs(usage.c_str(), stderr);
      return 2;
    }
  }
  if (cameras < 0 || cameras > spinnaker::kMaxSpinCameras || leader >= spinnaker::kMaxSpinCameras) {
    std::fputs(usage.c_str(), stderr);
    return 2;
  }
  try {
    Tracker t;  // loads the plugins
    const Json type = {{"type", "spinnaker.cameras"}};
    if (!SourceRegistry::instance().find("spinnaker.cameras").has_value()) {
      std::fprintf(stderr, "no Spinnaker: the spinnaker plugin isn't loaded%s\n", plugins_not_loaded_note("spinnaker.cameras").c_str());
      return 1;
    }
    const Json found = t.commands().invoke("source.devices", type).value("devices", Json::array());
    std::printf("%zu Spinnaker camera(s):\n", found.size());
    for (const auto& c : found) {
      std::printf("  %s, serial %s\n", c.value("model", "").c_str(), c.value("serial", "").c_str());
    }
    if (found.empty()) return 1;
    t.commands().invoke("source.set", type);
    auto set = [&](const std::string& path, const Json& v) { t.commands().invoke("settings.set", {{"path", path}, {"value", v}}); };
    const int n = cameras > 0 ? cameras : std::min(static_cast<int>(found.size()), spinnaker::kMaxSpinCameras);
    set("rig.cameras", n);
    if (leader >= 0) set("source.spinnaker.cameras.leader", "camera " + std::to_string(leader));
    if (rate > 0) set("source.spinnaker.cameras.frame_rate", rate);
    // Triggered unless --free: the setting is saved, so it is said every time.
    set("source.spinnaker.cameras.trigger", !free);
    for (int c = 0; c < n; ++c) {
      const std::string p = "source.spinnaker.cameras.camera" + std::to_string(c) + ".roi.";
      if (width > 0) set(p + "width", width);
      if (height > 0) set(p + "height", height);
    }
    if (!record.empty()) set("recording.folder", record);
    const std::string leader_name = t.commands().invoke("settings.get", {{"path", "source.spinnaker.cameras.leader"}}).get<std::string>();
    const int lead = spinnaker::leader_index(leader_name, n);
    t.commands().invoke("tracking.start");
    if (!record.empty()) t.commands().invoke("recording.start", {{"name", "spinnaker_check"}});
    const auto cams = t.source()->cameras();
    for (std::size_t c = 0; c < cams.size(); ++c) {
      std::printf("camera %zu: %s, sensor %dx%d, %.1f Hz%s\n", c, cams[c].name.c_str(), cams[c].width, cams[c].height,
                  cams[c].frame_rate, n == 1 ? "" : free ? ", on its own clock" : static_cast<int>(c) == lead ? ", leads" : ", follows");
    }
    const double t0 = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    for (double el = 0; el < seconds;) {
      std::this_thread::sleep_for(std::chrono::seconds(1));
      el = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count() - t0;
      const auto st = t.stats();
      std::string lines;
      for (const auto& f : t.latest_frames()) {
        if (f) lines += std::to_string(f->info().lines) + " ";
      }
      std::printf("%4.1f s  grabbed %s| sets %llu (%.0f Hz live), unpaired %llu, camera gaps %s| input lines %s| latency %.2f ms, pipeline %.2f ms\n",
                  el, counts(st.grabbed).c_str(), static_cast<unsigned long long>(st.framesets), st.live_rate,
                  static_cast<unsigned long long>(st.unpaired), counts(st.camera_gaps).c_str(), lines.c_str(),
                  st.latency.median * 1000, st.process_time_median * 1000);
      if (const auto& l = st.frames_lost; l.total() > 0) {
        // Where the lost frames went: the cameras themselves, no free frame to put them in (while the recording's queue held
        // the pool, or otherwise), or a partner missing for no such reason (a trigger).
        std::printf("        lost: by the cameras %llu, recording behind %llu, no free frame %llu, without a partner %llu\n",
                    static_cast<unsigned long long>(l.camera), static_cast<unsigned long long>(l.recording_behind),
                    static_cast<unsigned long long>(l.no_free_frame), static_cast<unsigned long long>(l.unpaired));
      }
      std::fflush(stdout);
      if (st.state == State::Error) {
        std::fprintf(stderr, "error: %s\n", st.error.c_str());
        return 1;
      }
    }
    if (!record.empty()) std::printf("recorded in %s\n", t.stats().recording_folder.c_str());
    t.commands().invoke("tracking.stop");

    // Per camera: its frames and the frames it lost. A follower with none gets no triggers; one
    // that missed a trigger numbers its frames behind the others from then on, and every frame
    // after is unpaired.
    const auto st = t.stats();
    // Frames without partners are a trigger problem unless a camera was waiting for a free frame then (the disk behind).
    bool trouble = !free && st.frames_lost.unpaired > 0;  // on their own clocks, unpaired frames are expected
    for (std::size_t c = 0; c < st.grabbed.size(); ++c) {
      const auto got = st.grabbed[c];
      const auto gaps = c < st.camera_gaps.size() ? st.camera_gaps[c] : 0;
      const bool leads = n == 1 || free || static_cast<int>(c) == lead;
      std::string verdict;
      if (got == 0) {
        verdict = leads ? ": no frames: check its cable and that no other program (SpinView) uses it"
                        : ": no frames: its trigger isn't arriving (its red wire, the grounds)";
        trouble = true;
      }
      std::printf("camera %zu%s: %llu frames, %llu lost%s\n", c, n > 1 && !free && leads ? " (leads)" : "",
                  static_cast<unsigned long long>(got), static_cast<unsigned long long>(gaps), verdict.c_str());
    }
    if (n > 1 && free) {
      // Not triggered: frames are paired by time, and the faster camera's extra frame every few minutes has no partner.
      std::printf("%llu frames without a partner: on their own clocks, the cameras' first frames and the faster one's extra frames "
                  "(every few minutes) have none\n",
                  static_cast<unsigned long long>(st.unpaired));
    } else if (n > 1) {
      if (!trouble && st.unpaired == 0) {
        std::printf("every frame had its partners from all %d cameras: the triggers arrive\n", n);
      } else if (!trouble) {
        std::printf("the triggers arrive: the frames without partners lost them while a camera waited for a free frame\n");
      } else if (st.frames_lost.unpaired > 0) {
        std::printf("%llu frames without all their partners: a camera lost frames, or a follower missed a trigger "
                    "(docs/hardware.md)\n",
                    static_cast<unsigned long long>(st.frames_lost.unpaired));
      }
    }
    if (const auto& l = st.frames_lost; l.recording_behind + l.no_free_frame > 0) {
      std::printf("%llu frames lost for want of a free frame (%llu while the recording fell behind: a disk too slow)\n",
                  static_cast<unsigned long long>(l.recording_behind + l.no_free_frame),
                  static_cast<unsigned long long>(l.recording_behind));
    }
    std::printf("log: %s\n", log_path().string().c_str());
    return trouble ? 1 : 0;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "openiris2-spinnaker: %s\n", e.what());
    return 1;
  }
}
