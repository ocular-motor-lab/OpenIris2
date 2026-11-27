// How the Teledyne cameras are arranged, apart from the SDK so it's tested on any computer: which
// connected camera each of OpenIris's cameras is, which one leads, the order they start in, and
// the USB bandwidth they need. spinnaker_source.cpp does what this says with the SDK.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "openiris/frameset.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/source.hpp"

namespace oi::spinnaker {

/// The most cameras: as many as a frame set holds. One leads, the others follow its triggers.
inline constexpr int kMaxSpinCameras = kMaxCameras;

/// What one USB 3 host controller carries, at most (bytes per second): about 320 to 380 MB/s
/// depending on the controller, of USB 3's 5 Gb/s. Cameras on one controller share it.
inline constexpr double kUsb3ControllerBytesPerSecond = 380e6;

/// The exposure a camera is asked for, in µs, before its own range limits it: `asked_ms` 0 asks for as long as
/// the frame rate allows (the frame period less 0.5 ms); no exposure is longer than the period less 0.1 ms.
inline double exposure_us_asked(double asked_ms, double frame_rate) {
  const double period_us = 1e6 / frame_rate;
  const double want = asked_ms * 1000.0;
  return want > 0 ? std::min(want, period_us - 100.0) : period_us - 500.0;
}

/// The note of a camera's report (CameraReport::note) where what it applied differs from what was asked,
/// empty where it doesn't: an exposure the frame rate or the camera's range cut, a gain its range cut.
/// `asked_exposure_ms` 0 asks for the longest the frame rate allows: no note for that. A value the camera
/// couldn't read back (NaN) says nothing.
inline std::string applied_note(double asked_exposure_ms, double applied_exposure_ms, double frame_rate, double asked_gain_db,
                                double applied_gain_db) {
  std::string note;
  if (asked_exposure_ms > 0 && exposure_differs(asked_exposure_ms, applied_exposure_ms)) {
    const bool by_rate = exposure_us_asked(asked_exposure_ms, frame_rate) < asked_exposure_ms * 1000.0;
    note = by_rate ? "exposure limited by the frame rate" : "exposure limited to the camera's range";
  }
  if (gain_differs(asked_gain_db, applied_gain_db)) note += (note.empty() ? "" : "; ") + std::string("gain limited to the camera's range");
  return note;
}

/// "camera 0" … "camera 7": the choices of source.spinnaker.leader.
inline std::vector<std::string> leader_choices() {
  std::vector<std::string> out;
  for (int c = 0; c < kMaxSpinCameras; ++c) out.push_back("camera " + std::to_string(c));
  return out;
}

/// The camera a choice of source.spinnaker.leader names, with `cameras` cameras. With one camera
/// there's nothing to trigger: camera 0, whatever the choice. Throws std::runtime_error, saying
/// what to do, when the choice names a camera beyond those used.
inline int leader_index(const std::string& choice, int cameras) {
  if (cameras <= 1) return 0;
  const auto choices = leader_choices();
  const auto it = std::find(choices.begin(), choices.end(), choice);
  if (it == choices.end()) throw std::runtime_error("source.spinnaker.leader: no camera \"" + choice + "\"");
  const int leader = static_cast<int>(it - choices.begin());
  if (leader >= cameras) {
    throw std::runtime_error("source.spinnaker.leader is camera " + std::to_string(leader) + ", but there are " +
                             std::to_string(cameras) + " cameras (0 to " + std::to_string(cameras - 1) +
                             "): choose one of them to lead");
  }
  return leader;
}

/// The order the cameras start acquiring in: every follower first, each then waiting for the
/// leader's first exposure, and the leader last, so all cameras' first frames are the same moment
/// and their frame numbers match.
inline std::vector<int> start_order(int cameras, int leader) {
  std::vector<int> out;
  for (int c = 0; c < cameras; ++c) {
    if (c != leader) out.push_back(c);
  }
  out.push_back(leader);
  return out;
}

/// Which connected camera each camera is.
struct Assignment {
  /// For each camera, its place in Spinnaker's list of connected cameras.
  std::vector<int> connected;
  /// What didn't go as the settings asked, one line each ("camera 2: no camera with serial …").
  std::vector<std::string> notes;
};

/// Each camera by its serial when it's given and connected, else the next connected camera not
/// taken, in the order Spinnaker lists them. `wanted` has a serial (or "") per camera; `connected`
/// the serials Spinnaker lists, at least as many. A serial given for two cameras is the first's.
inline Assignment assign_cameras(const std::vector<std::string>& wanted, const std::vector<std::string>& connected) {
  if (connected.size() < wanted.size()) {
    throw std::runtime_error("need " + std::to_string(wanted.size()) + " cameras, " + std::to_string(connected.size()) +
                             " connected");
  }
  Assignment a;
  a.connected.assign(wanted.size(), -1);
  std::vector<bool> taken(connected.size(), false);
  for (std::size_t c = 0; c < wanted.size(); ++c) {
    const std::string& s = wanted[c];
    if (s.empty()) continue;
    const auto it = std::find(connected.begin(), connected.end(), s);
    const auto i = static_cast<std::size_t>(it - connected.begin());
    if (it == connected.end()) {
      a.notes.push_back("camera " + std::to_string(c) + ": no camera with serial " + s + "; using the next one found");
    } else if (taken[i]) {
      a.notes.push_back("camera " + std::to_string(c) + ": serial " + s + " is another camera's too; using the next one found");
    } else {
      taken[i] = true;
      a.connected[c] = static_cast<int>(i);
    }
  }
  for (auto& slot : a.connected) {
    if (slot >= 0) continue;
    for (std::size_t i = 0; i < connected.size(); ++i) {
      if (taken[i]) continue;
      taken[i] = true;
      slot = static_cast<int>(i);
      break;
    }
  }
  return a;
}

/// What a camera sends, in bytes per second: Mono8, one byte a pixel.
inline double mono8_bytes_per_second(int width, int height, double rate) {
  return static_cast<double>(width) * static_cast<double>(height) * rate;
}

/// The cameras on one USB link (Spinnaker's interface) and what they send together.
struct LinkLoad {
  std::string link;
  std::vector<int> cameras;
  double bytes_per_second = 0;
  /// More than one USB 3 host controller carries (kUsb3ControllerBytesPerSecond).
  [[nodiscard]] bool too_much() const { return bytes_per_second > kUsb3ControllerBytesPerSecond; }
};

/// The cameras grouped by link, in the order each link is first named; a camera whose link isn't
/// known ("") is left out. `link` and `bytes_per_second` have one entry per camera.
inline std::vector<LinkLoad> link_loads(const std::vector<std::string>& link, const std::vector<double>& bytes_per_second) {
  std::vector<LinkLoad> out;
  for (std::size_t c = 0; c < link.size() && c < bytes_per_second.size(); ++c) {
    if (link[c].empty()) continue;
    auto it = std::find_if(out.begin(), out.end(), [&](const LinkLoad& l) { return l.link == link[c]; });
    if (it == out.end()) {
      out.push_back({link[c], {}, 0});
      it = out.end() - 1;
    }
    it->cameras.push_back(static_cast<int>(c));
    it->bytes_per_second += bytes_per_second[c];
  }
  return out;
}

/// "0, 2 and 4".
inline std::string camera_list(const std::vector<int>& cameras) {
  std::string out;
  for (std::size_t i = 0; i < cameras.size(); ++i) {
    if (i > 0) out += i + 1 == cameras.size() ? " and " : ", ";
    out += std::to_string(cameras[i]);
  }
  return out;
}

/// The arrangements of the cameras this plugin's profiles are made for (PLUGINS-SPEC 8.15): one per eye, one for both eyes, one on one
/// eye, five on a bar. The cameras are the lab's own and are not known, so each has the rig's default placement for the eye it sees, not
/// calibrated, and no sensor size (the camera says it); the five on a bar are placed as the realistic synthetic eyes' five-camera rig,
/// as the profile says. The first is the default.
inline std::vector<RigTemplate> templates() {
  auto camera = [](int eye) { return default_camera_rig(eye); };
  RigTemplate per_eye;
  per_eye.name = "One per eye";
  per_eye.description = "Two cameras, camera 0 on the left eye and camera 1 on the right, wired so camera 0 triggers camera 1";
  per_eye.cameras = {camera(0), camera(1)};
  per_eye.sees = {"left eye", "right eye"};
  RigTemplate both;
  both.name = "One camera for both eyes";
  both.description = "One camera seeing both eyes, as a desktop tracker does";
  both.cameras = {camera(-1)};
  both.sees = {"both eyes"};
  RigTemplate one;
  one.name = "One eye";
  one.description = "One camera on the right eye: a monocular tracker";
  one.cameras = {camera(1)};
  one.sees = {"right eye"};
  // Five cameras on a bar 50 cm in front of the eyes and 15° below them: camera 0 in the middle sees both eyes, 1 and 2 zoom in on the
  // left and right pupil, 3 and 4 see the whole left and right eye from 10° temporal.
  RenderedEyeParams bar;
  bar.rig = RenderedCameraRig::Five;
  RigTemplate five;
  five.name = "Five on a bar";
  five.description = "Five cameras on a bar 50 cm in front of the eyes and 15° below them: camera 0 sees both eyes, 1 and 2 zoom in on "
                     "the left and right pupil, 3 and 4 see the whole left and right eye; camera 0 triggers the others";
  five.sees = {"both eyes", "left eye", "right eye", "left eye", "right eye"};
  for (int c = 0; c < 5; ++c) {
    CameraRig r = rendered_camera_rig(bar, c);
    r.calibration = CameraKnown::None;  // real cameras: not the rendered ones' exact numbers
    r.sensor_width = r.sensor_height = 0;
    five.cameras.push_back(r);
  }
  const RigShared lights = rendered_rig_shared(bar);
  five.lights = lights.lights;
  five.lights_head_fixed = lights.lights_head_fixed;
  return {per_eye, both, one, five};
}

}  // namespace oi::spinnaker
