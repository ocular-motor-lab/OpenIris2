// openiris2-bench: measures the performance targets (spec 6) with synthetic eyes.
//
//   openiris2-bench [--seconds 10] [--rate 1000] [--record FOLDER] [--video-format oivid|avi|mkv|mp4]
//                   [--noise 2] [--width 320] [--height 240] [--profile NAME] [--live-lag S] [--waits]
//
// Prints frames, drops, live skips, latency percentiles (arrival → published) and the pupil
// error against the synthetic ground truth. With --waits, how many frame sets waited more than
// 1, 2, 5... ms for the live thread (run it with a long --live-lag, so none is skipped: a line
// of that many ms would have skipped about those). With --profile, that profile instead of the basic
// synthetic eyes, as it is (its source, rate and steps; no pupil error).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "openiris/clock.hpp"
#include "openiris/synthetic.hpp"
#include "openiris/tracker.hpp"
#include "openiris/plugin_loader.hpp"

int main(int argc, char** argv) {
  oi::set_plugins_all_on();  // a tool: every plugin on, whatever this computer chose (PLUGINS-SPEC 21.8)
  double seconds = 10;
  double rate = 1000;
  double noise = 2;
  int width = 320;
  int height = 240;
  std::string record;
  std::string video_format;
  std::string profile;
  double live_lag = -1;  // s; negative: the setting's default
  bool waits = false;
  for (int i = 1; i < argc; ++i) {
    auto next = [&]() -> const char* {
      if (i + 1 >= argc) {
        std::fprintf(stderr, "missing value for %s\n", argv[i]);
        std::exit(2);
      }
      return argv[++i];
    };
    if (!std::strcmp(argv[i], "--seconds")) seconds = std::atof(next());
    else if (!std::strcmp(argv[i], "--rate")) rate = std::atof(next());
    else if (!std::strcmp(argv[i], "--noise")) noise = std::atof(next());
    else if (!std::strcmp(argv[i], "--width")) width = std::atoi(next());
    else if (!std::strcmp(argv[i], "--height")) height = std::atoi(next());
    else if (!std::strcmp(argv[i], "--record")) record = next();
    else if (!std::strcmp(argv[i], "--video-format")) video_format = next();
    else if (!std::strcmp(argv[i], "--profile")) profile = next();
    else if (!std::strcmp(argv[i], "--live-lag")) live_lag = std::atof(next());
    else if (!std::strcmp(argv[i], "--waits")) waits = true;
    else {
      std::fprintf(stderr,
                   "usage: %s [--seconds S] [--rate HZ] [--noise SD] [--width W] [--height H] [--record FOLDER] "
                   "[--video-format oivid|avi|mkv|mp4] [--profile NAME] [--live-lag S] [--waits]\n",
                   argv[0]);
      return 2;
    }
  }

  oi::SyntheticParams params;
  params.frame_rate = rate;
  params.noise = noise;
  params.width = width;
  params.height = height;

  oi::Tracker tracker;
  if (profile.empty()) {
    // Made here, with the bench's own image size, and told the ID it is registered under (PLUGINS-SPEC 25.6).
    auto source = std::make_unique<oi::SyntheticEyeSource>(params);
    oi::SourceRegistry::instance().tell(*source, "oi.cameras.synthetic");
    tracker.use_source(std::move(source));
    tracker.settings().set("source.cameras.synthetic.frame_rate", rate);
    tracker.settings().set("source.cameras.synthetic.noise", noise);
    // The synthetic eyes are drawn as a camera sees them directly, not through a mirror (the rig's default): unflipped, the
    // tracked pupil is where the truth says.
    for (int c = 0; c < 2; ++c) tracker.settings().set("rig.camera" + std::to_string(c) + ".mirror", false);
  } else {
    const auto problems = tracker.load_profile(profile);
    for (const auto& problem : problems) std::fprintf(stderr, "%s\n", problem.c_str());
    if (!problems.empty()) return 1;
  }
  if (live_lag >= 0) tracker.settings().set("engine.live_lag", live_lag);
  if (!record.empty()) tracker.settings().set("recording.folder", record);
  if (!video_format.empty()) tracker.settings().set("recording.video_format", video_format);

  // Pupil error against the ground truth, accumulated on the live thread.
  std::mutex m;
  double sum_err = 0;
  double max_err = 0;
  std::size_t n_err = 0;
  std::size_t not_good = 0;
  std::vector<double> waited;  // s each frame set waited for the live thread (on the live thread; read after the stop)
  if (waits) waited.reserve(static_cast<std::size_t>(seconds * rate * 1.2) + 1000);
  tracker.on_sample([&](const oi::SampleRef& s) {
    if (waits) waited.push_back(s->info.times.process_start - s->info.times.arrival);
    if (!profile.empty()) return;  // the truth is the basic synthetic eyes'
    std::lock_guard lock(m);
    for (oi::Eye e : oi::kEyes) {
      const oi::ViewInfo* view = s->view_info(e);
      if (!view || !view->tracked) continue;
      const auto c = s->read<oi::out::PupilCenter>(e);
      if (!c.good()) {
        ++not_good;
        continue;
      }
      const auto truth = oi::synthetic_truth(e, view->hw_timestamp, params);
      const double err = std::hypot(c->center.x - truth.centroid_x, c->center.y - truth.centroid_y);
      sum_err += err;
      max_err = std::max(max_err, err);
      ++n_err;
    }
  });

  if (profile.empty()) {
    std::printf("OpenIris 2 benchmark: 2 synthetic cameras, %dx%d, %.0f Hz, %.0f s%s\n", width, height, rate, seconds,
                record.empty() ? "" : ", recording");
  } else {
    std::printf("OpenIris 2 benchmark: \"%s\", %zu cameras, %.0f s%s\n", profile.c_str(), tracker.source()->cameras().size(),
                seconds, record.empty() ? "" : ", recording");
  }
  tracker.start(oi::Pacing::RealTime);
  if (!record.empty()) {
    const std::string folder = tracker.start_recording("bench");
    std::printf("recording to %s\n", folder.c_str());
  }
  // Skip the first half second: startup isn't steady state.
  std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
  const oi::TrackerStats st = tracker.stats();
  tracker.stop();

  std::uint64_t grabbed = 0;
  std::uint64_t gaps = 0;
  for (auto g : st.grabbed) grabbed += g;
  for (auto g : st.camera_gaps) gaps += g;
  std::printf("\nframes grabbed      %llu (all cameras)\n", static_cast<unsigned long long>(grabbed));
  std::printf("camera gaps         %llu\n", static_cast<unsigned long long>(gaps));
  if (const auto& l = st.frames_lost; l.total() > 0) {
    std::printf("frames lost         %llu\n", static_cast<unsigned long long>(l.total()));
    std::printf("  by the cameras    %llu\n", static_cast<unsigned long long>(l.camera));
    std::printf("  recording behind  %llu\n", static_cast<unsigned long long>(l.recording_behind));
    std::printf("  no free frame     %llu\n", static_cast<unsigned long long>(l.no_free_frame));
    std::printf("  without a partner %llu\n", static_cast<unsigned long long>(l.unpaired));
  }
  std::printf("pool exhausted      %llu\n", static_cast<unsigned long long>(st.pool_exhausted));
  std::printf("frame sets          %llu  (unpaired frames %llu)\n", static_cast<unsigned long long>(st.framesets),
              static_cast<unsigned long long>(st.unpaired));
  std::printf("live processed      %llu  skipped %llu (%.2f%%)\n", static_cast<unsigned long long>(st.live_processed),
              static_cast<unsigned long long>(st.live_skipped),
              st.framesets ? 100.0 * static_cast<double>(st.live_skipped) / static_cast<double>(st.framesets) : 0.0);
  std::printf("live rate           %.0f Hz\n", st.live_rate);
  std::printf("pipeline time       %.3f ms median (every view, in parallel)\n", st.process_time_median * 1000);
  std::printf("latency             median %.3f ms, p99 %.3f ms, p99.9 %.3f ms, max %.3f ms  (last %zu samples)\n",
              st.latency.median * 1000, st.latency.p99 * 1000, st.latency.p999 * 1000, st.latency.max * 1000,
              st.latency.count);
  if (st.recording) {
    std::printf("recorded            %llu frame sets, dropped by recording %llu, queue peak %zu of %zu\n",
                static_cast<unsigned long long>(st.recorder.framesets_written),
                static_cast<unsigned long long>(st.recorder.framesets_dropped), st.recorder.queue_peak,
                st.recorder.queue_capacity);
  }
  if (profile.empty()) {
    std::lock_guard lock(m);
    std::printf("pupil error         mean %.3f px, max %.3f px over %zu eye samples (%zu not good)\n",
                n_err ? sum_err / static_cast<double>(n_err) : 0.0, max_err, n_err, not_good);
  }
  if (waits) {
    std::printf("\nframe sets that waited for the live thread, of %zu processed:\n", waited.size());
    for (const double ms : {1.0, 2.0, 5.0, 10.0, 20.0, 50.0, 100.0}) {
      std::size_t n = 0;
      for (const double w : waited) n += w > ms / 1000.0;
      std::printf("  more than %3.0f ms  %7zu  (%.3f%%)\n", ms, n,
                  waited.empty() ? 0.0 : 100.0 * static_cast<double>(n) / static_cast<double>(waited.size()));
    }
  }
  const bool target = st.latency.p999 < 0.002;
  std::printf("\ntarget (< 2 ms at p99.9): %s\n", target ? "met" : "NOT met");
  return 0;
}
