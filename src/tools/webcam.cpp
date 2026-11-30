// openiris2-webcam: tracks the face with a webcam for a few seconds and prints what it finds (the
// Webcam profile, without the user interface). For checking a webcam and timing face tracking.
//
//   openiris2-webcam [--index N] [--seconds S]
//
// On macOS, run it from Terminal (or another terminal app) the first time: macOS then asks that app
// for camera access.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

#include "openiris/clock.hpp"
#include "openiris/euler.hpp"
#include "openiris/tracker.hpp"
#include "openiris/plugin_loader.hpp"

using namespace oi;

int main(int argc, char** argv) {
  oi::set_plugins_all_on();  // a tool: every plugin on, whatever this computer chose (PLUGINS-SPEC 21.8)
  int index = 0;
  double seconds = 10;
  for (int i = 1; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--index") && i + 1 < argc) {
      index = std::atoi(argv[++i]);
    } else if (!std::strcmp(argv[i], "--seconds") && i + 1 < argc) {
      seconds = std::atof(argv[++i]);
    } else {
      std::fprintf(stderr, "usage: openiris2-webcam [--index N] [--seconds S]\n");
      return 2;
    }
  }
  try {
    Tracker t;
    for (const auto& p : t.load_profile("Webcam (MediaPipe)")) std::fprintf(stderr, "profile: %s\n", p.c_str());
    if (index != 0) t.commands().invoke("settings.set", {{"path", "source.cameras.webcam.camera0.device"}, {"value", index}});
    const auto cams = t.source()->cameras();
    std::printf("%s: %d x %d at %.1f Hz\n", cams[0].name.c_str(), cams[0].width, cams[0].height, cams[0].frame_rate);

    std::mutex m;
    int n = 0, faces = 0;
    double ms = 0, ms_max = 0, next_print = 0;
    const double t0 = now();
    t.on_sample([&](const SampleRef& ref) {
      const SampleBlock& s = *ref;
      std::lock_guard lock(m);
      ++n;
      const auto face = s.read<out::mediapipe::FaceDetection>();
      if (face.good()) ++faces;
      const double face_ms = face ? face->process_time : kNaN;
      if (!std::isnan(face_ms)) {
        ms += face_ms;
        ms_max = std::max(ms_max, face_ms);
      }
      const double el = now() - t0;
      if (el < next_print) return;
      next_print = el + 1;
      double yaw = kNaN, pitch = kNaN, roll = kNaN, right = kNaN, up = kNaN, distance = kNaN;
      if (const auto h = s.read<out::HeadCameraPose>(); h.good()) {
        yaw = h->euler.z, pitch = h->euler.y, roll = h->euler.x;
        camera_from_head_position(h->position, right, up, distance);
      }
      auto iris = [&](Eye e, double& x, double& y, double& r) {
        const auto c = s.read<out::IrisCenter>(e);
        const auto ellipse = s.read<out::IrisEllipse>(e);
        x = c ? c->center.x : kNaN;
        y = c ? c->center.y : kNaN;
        r = ellipse ? ellipse->ellipse.major / 2 : kNaN;
        return c.status();
      };
      double lx, ly, lr, rx, ry, rr;
      const Status ls = iris(Eye::Left, lx, ly, lr);
      const Status rs = iris(Eye::Right, rx, ry, rr);
      std::printf("%4.1f s  face %-7s %4.1f ms | head yaw %6.1f pitch %6.1f roll %6.1f, %4.0f mm away | "
                  "left eye %-5s iris (%5.0f, %4.0f) r %4.1f | right eye %-5s iris (%5.0f, %4.0f) r %4.1f\n",
                  el, to_string(face.status()), face_ms, yaw, pitch, roll, distance, to_string(ls), lx, ly, lr,
                  to_string(rs), rx, ry, rr);
      std::fflush(stdout);
    });
    t.commands().invoke("tracking.start");
    std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
    const auto st = t.stats();
    t.commands().invoke("tracking.stop");
    std::lock_guard lock(m);
    const double el = now() - t0;
    std::printf("\n%d samples in %.1f s (%.1f Hz); face found in %.0f%%; face tracking %.1f ms per frame (max %.1f); "
                "latency %.1f ms (median); frames skipped by the live path: %llu\n",
                n, el, n / el, 100.0 * faces / std::max(1, n), ms / std::max(1, n), ms_max, st.latency.median * 1000,
                static_cast<unsigned long long>(st.live_skipped));
    return 0;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "openiris2-webcam: %s\n", e.what());
    return 1;
  }
}
