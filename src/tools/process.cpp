// openiris2-process: reprocesses a recording, or videos replacing the cameras, from start to end, as
// fast as possible, every frame once, into a new session (samples, events; no raw video).
// SPEC 16.5. A recording keeps its frame numbers, times, events and calibration models; another
// program's recording that a plugin reads (an OMLab Mobile folder, SPEC 16.8) keeps its own.
//
//   openiris2-process RECORDING_FOLDER [--profile NAME | --as-recorded] [--output FOLDER] [--name NAME]
//                                      [--settings FILE.json]
//                                      (an OpenIris session, or another program's a plugin reads)
//   openiris2-process VIDEO...         [--profile NAME] [--output FOLDER] [--name NAME] [--settings FILE.json]
//   --reference: first fit the profile's calibration that learns from every frame of the file (on the
//   reference tracker an OMLab Mobile recording gives, its ARKit gaze, OMLAB-SPEC 5.1; or on the
//   measures themselves, as sam.gaze.model_fit's straight ahead), then reprocess with that calibration.
//                                      (one video per camera of the profile's source, in camera order)
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "openiris/log.hpp"
#include "openiris/clock.hpp"
#include "openiris/tracker.hpp"
#include "openiris/plugin_loader.hpp"

namespace fs = std::filesystem;

int main(int argc, char** argv) {
  oi::set_plugins_all_on();  // a tool: every plugin on, whatever this computer chose (PLUGINS-SPEC 21.8)
  oi::start_log(oi::default_log_folder(), "openiris2-process");  // logs/openiris2-process_<date>_<time>.jsonl
  std::vector<std::string> inputs;
  std::string output;
  std::string name = "reprocessed";
  std::string settings_file;
  std::string profile;
  bool as_recorded = false;
  bool reference = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--output" && i + 1 < argc) output = argv[++i];
    else if (a == "--name" && i + 1 < argc) name = argv[++i];
    else if (a == "--settings" && i + 1 < argc) settings_file = argv[++i];
    else if (a == "--profile" && i + 1 < argc) profile = argv[++i];
    else if (a == "--as-recorded") as_recorded = true;
    else if (a == "--reference") reference = true;
    else if (!a.empty() && a[0] == '-') {
      std::fprintf(stderr, "unknown option %s\n", a.c_str());
      return 2;
    } else inputs.push_back(a);
  }
  if (inputs.empty()) {
    std::fprintf(stderr,
                 "usage: %s RECORDING_FOLDER | VIDEO... [--profile NAME | --as-recorded] [--reference] [--output FOLDER] "
                 "[--name NAME] [--settings FILE]\n",
                 argv[0]);
    return 2;
  }
  try {
    oi::Tracker tracker;
    // The processing: a profile, then the file in place of the cameras (a recording may bring its
    // own stages and settings: As recorded), then the settings file on top.
    if (!profile.empty()) tracker.commands().invoke("profile.load", {{"name", profile}});
    if (inputs.size() == 1 && fs::is_directory(inputs[0])) {
      tracker.commands().invoke("playback.open", {{"path", inputs[0]}, {"as_recorded", as_recorded}});
    } else {
      if (as_recorded) throw std::runtime_error("--as-recorded is for a recording's folder, not videos");
      tracker.commands().invoke("playback.videos", {{"files", inputs}});
    }
    if (!settings_file.empty()) tracker.commands().invoke("settings.load", {{"file", settings_file}});
    // Next to what's reprocessed, unless told otherwise; always a new folder.
    fs::path input = fs::path(inputs[0]);
    if (!input.has_filename()) input = input.parent_path();  // "session/" names the session, not a file in it
    tracker.settings().set("recording.folder", output.empty() ? input.parent_path().string() : output);
    if (reference) {
      // The profile's calibration that learns from the whole file, over the whole file first.
      std::string calibration, procedure;
      const auto listed = tracker.commands().invoke("calibration.list");
      for (const auto& c : listed.at("calibrations")) {
        for (const auto& p : c.at("procedures")) {
          if (p.contains("reference") && calibration.empty()) {
            calibration = c.at("name").get<std::string>();
            procedure = p.at("id").get<std::string>();
          }
        }
      }
      if (calibration.empty()) throw std::runtime_error("--reference: no calibration in this profile learns from a whole file");
      std::printf("calibrating %s on the whole file\n", calibration.c_str());
      tracker.commands().invoke("calibration.start", {{"component", calibration}, {"procedure", procedure}});
      while (!tracker.wait_until_finished(1.0)) {
        if (tracker.stats().state == oi::State::Error) throw std::runtime_error(tracker.stats().error);
      }
      tracker.commands().invoke("tracking.stop");
      const auto result = tracker.commands().invoke("calibration.status").at("result");
      std::printf("  %s\n", result.value("message", std::string("no result")).c_str());
      if (!result.value("ok", false)) throw std::runtime_error("--reference: the calibration wasn't fitted");
    }
    const double t0 = oi::now();
    const auto result = tracker.commands().invoke("processing.run", {{"name", name}});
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
    // Failed (the engine's error state among others): non-zero, so a script running many files
    // can tell. A session folder already made stays, its events saying why. What was printed
    // first comes first, also when both go to one file.
    std::fflush(stdout);
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
}
