// openiris2-process: tracks a recording or video files from start to end, as fast as possible,
// into a new session (samples, events, shapes; no raw video). Spec 16.
//
//   openiris2-process RECORDING_FOLDER [--output FOLDER] [--name NAME] [--settings FILE.json]
//   openiris2-process VIDEO [VIDEO2]   [--output FOLDER] [--name NAME] [--settings FILE.json]
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "openiris/log.hpp"
#include "openiris/clock.hpp"
#include "openiris/tracker.hpp"

namespace fs = std::filesystem;

int main(int argc, char** argv) {
  oi::start_log(oi::default_log_folder(), "openiris2-process");  // logs/openiris2-process_<date>_<time>.log
  std::vector<std::string> inputs;
  std::string output;
  std::string name = "processed";
  std::string settings_file;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--output" && i + 1 < argc) output = argv[++i];
    else if (a == "--name" && i + 1 < argc) name = argv[++i];
    else if (a == "--settings" && i + 1 < argc) settings_file = argv[++i];
    else if (!a.empty() && a[0] == '-') {
      std::fprintf(stderr, "unknown option %s\n", a.c_str());
      return 2;
    } else inputs.push_back(a);
  }
  if (inputs.empty() || inputs.size() > 2) {
    std::fprintf(stderr, "usage: %s RECORDING_FOLDER | VIDEO [VIDEO2] [--output FOLDER] [--name NAME] [--settings FILE]\n", argv[0]);
    return 2;
  }
  try {
    oi::Tracker tracker;
    if (!settings_file.empty()) tracker.commands().invoke("settings.load", {{"file", settings_file}});
    if (!output.empty()) tracker.settings().set("recording.folder", output);
    oi::Json params = {{"name", name}};
    if (inputs.size() == 1 && fs::is_directory(inputs[0])) {
      params["folder"] = inputs[0];
      if (output.empty()) tracker.settings().set("recording.folder", fs::path(inputs[0]).parent_path().string());
    } else {
      params["files"] = inputs;
      if (output.empty()) tracker.settings().set("recording.folder", fs::path(inputs[0]).parent_path().string());
    }
    const double t0 = oi::now();
    const auto result = tracker.commands().invoke("processing.run", params);
    std::printf("processing into %s\n", result.at("folder").get<std::string>().c_str());
    const std::int64_t total = tracker.source()->frame_count();
    while (!tracker.wait_until_finished(1.0)) {
      const auto st = tracker.stats();
      if (st.state == oi::State::Error) throw std::runtime_error(st.error);
      std::printf("  %llu of %lld frame sets\r", static_cast<unsigned long long>(st.live_processed),
                  static_cast<long long>(total));
      std::fflush(stdout);
    }
    const auto st = tracker.stats();
    tracker.commands().invoke("tracking.stop");
    const double dt = oi::now() - t0;
    std::printf("done: %llu frame sets in %.1f s (%.0f per second)\n", static_cast<unsigned long long>(st.live_processed), dt,
                static_cast<double>(st.live_processed) / dt);
    return 0;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
}
