#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/commands.hpp"
#include "openiris/latency.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/recording.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/source.hpp"
#include "openiris/synthetic.hpp"
#include "openiris/video_source.hpp"

namespace oi {

std::string simulated_camera_note(const Rect& asked_roi, const Rect& roi, double asked_rate, double rate) {
  std::string note;
  if (!asked_roi.empty() && !(asked_roi == roi)) {
    note = "window cut to fit the sensor: " + std::to_string(roi.width) + " x " + std::to_string(roi.height) + " at " +
           std::to_string(roi.x) + ", " + std::to_string(roi.y) + " (asked " + std::to_string(asked_roi.width) + " x " +
           std::to_string(asked_roi.height) + " at " + std::to_string(asked_roi.x) + ", " + std::to_string(asked_roi.y) + ")";
  }
  if (rate > 0 && asked_rate > 0 && rate < asked_rate * (1 - 1e-9)) {
    char buf[96];
    std::snprintf(buf, sizeof buf, "frame rate limited by the exposure: %.4g Hz (asked %.4g Hz)", rate, asked_rate);
    note += (note.empty() ? "" : "; ") + std::string(buf);
  }
  return note;
}

std::vector<EyeRegion> FrameSource::views() const {
  std::vector<EyeRegion> out;
  const auto m = eye_mapping();
  for (Eye e : kEyes) {
    EyeRegion r = m[static_cast<std::size_t>(index(e))];
    if (r.camera < 0) continue;
    r.eye = e;
    out.push_back(r);
  }
  return out;
}

std::string camera_view_of(const FrameSource& source, int camera) {
  const auto cams = source.cameras();
  const bool known = camera >= 0 && camera < static_cast<int>(cams.size());
  if (known && cams[static_cast<std::size_t>(camera)].role == FrameRole::Face) return "face";
  bool left = false, right = false;
  for (const auto& v : source.views()) {
    if (v.camera != camera) continue;
    left = left || v.eye == Eye::Left;
    right = right || v.eye == Eye::Right;
  }
  if (left && right) return "both eyes";
  if (left) return "left eye";
  if (right) return "right eye";
  if (known) {
    if (cams[static_cast<std::size_t>(camera)].role == FrameRole::Scene) return "scene";
    if (cams[static_cast<std::size_t>(camera)].role == FrameRole::Retina) return "retina";
  }
  return "nothing";
}

int FrameSource::eye_seen_by(int camera) const {
  int eye = -1, seen = 0;
  for (const EyeRegion& r : views()) {
    if (r.camera != camera || r.both) continue;
    if (seen == 0 || index(r.eye) != eye) ++seen;
    eye = index(r.eye);
  }
  return seen == 1 ? eye : -1;
}

SourceRegistry& SourceRegistry::instance() {
  static SourceRegistry registry;
  return registry;
}

namespace {

using Json = nlohmann::json;

/// A source that is a file's or files': its cameras are theirs, so a count the profile gives has to be theirs.
void check_count(const FrameSource& source, int cameras, const std::string& what) {
  const auto have = static_cast<int>(source.cameras().size());
  if (cameras > 0 && cameras != have) {
    throw CommandError(what + ": " + std::to_string(have) + (have == 1 ? " camera" : " cameras") + ", not " + std::to_string(cameras) +
                       " (the rig's cameras, rig.cameras, are the file's)");
  }
}

SourceInfo synthetic_source() {
  SourceInfo s;
  s.family = "cameras";
  s.method = "synthetic";
  s.title = "Basic synthetic eyes";
  s.summary = "Drawn eyes with exact ground truth: fast, for speed tests";
  s.description = "Synthetic eyes (known ground truth), drawn in 2D: fast, for speed tests.";
  s.max_cameras = 2;  // camera 0 draws the left eye and camera 1 the right
  s.create = [](const Json&, int cameras) { return std::make_unique<SyntheticEyeSource>(SyntheticParams{}, cameras > 0 ? cameras : 2); };
  return s;
}

SourceInfo rendered_source() {
  SourceInfo s;
  s.family = "cameras";
  s.method = "rendered";
  s.title = "Realistic synthetic eyes";
  s.summary = "Ray-traced eyes with exact ground truth: cornea, iris, lids";
  s.description = "Realistic synthetic eyes: a physical eye model (Le Grand's eye, iris, lids, lashes), ray traced, with "
                  "exact ground truth (RENDERED-EYE-SPEC).";
  // It draws the rig's cameras and lights, handed to it at Start (PLUGINS-SPEC 8.15): the count it is given is the rig's.
  s.create = [](const Json&, int cameras) { return std::make_unique<RenderedEyeSource>(RenderedEyeParams{}, cameras); };
  s.preview = &rendered_rig_preview;
  s.max_cameras = kRenderedMaxCameras;
  return s;
}

SourceInfo samples_source() {
  SourceInfo s;
  s.family = "cameras";
  s.method = "samples";
  s.title = "Demo video";
  s.summary = "Real eyes, looping like live cameras";
  s.description = "The sample videos as live cameras, looping: \"files\" (optional: found where they are), \"frame_rate\" (optional, "
                  "Hz; 0: the files' rate).";
  s.object_keys = {"files", "frame_rate"};
  s.create = [](const Json& spec, int cameras) {
    // Without files: the sample videos, wherever they are.
    auto files = spec.contains("files") ? spec.at("files").get<std::vector<std::string>>() : find_sample_videos();
    if (files.empty()) throw CommandError("sample videos not found: set OPENIRIS_SAMPLE_VIDEOS to the OpenIris sample-videos folder");
    FrameSourcePtr source = make_sample_loop_source(files, spec.value("frame_rate", 0.0));
    check_count(*source, cameras, "the sample videos");
    return source;
  };
  return s;
}

SourceInfo video_source() {
  SourceInfo s;
  s.family = "cameras";
  s.method = "video";
  s.title = "Videos instead of the cameras";
  s.summary = "One video per camera; pause and scroll, or reprocess";
  s.description = "Video files as the cameras, one file per camera: \"files\", \"loop\" (default true).";
  s.files = true;
  s.object_keys = {"files", "loop"};
  s.create = [](const Json& spec, int cameras) {
    FrameSourcePtr source = make_video_source(spec.at("files").get<std::vector<std::string>>(), spec.value("loop", true));
    check_count(*source, cameras, "these videos");
    return source;
  };
  return s;
}

SourceInfo recording_source() {
  SourceInfo s;
  s.family = "cameras";
  s.method = "recording";
  s.title = "A recording";
  s.summary = "Played back or reprocessed, as recorded or with other steps";
  s.description = "A recorded session as the cameras: \"folder\", \"loop\" (default true).";
  s.files = true;
  s.object_keys = {"folder", "loop"};
  // Its rig is its own, the sidecar's.
  s.create = [](const Json& spec, int cameras) {
    FrameSourcePtr source = make_recording_source(spec.at("folder").get<std::string>(), spec.value("loop", true));
    check_count(*source, cameras, "this recording");
    return source;
  };
  return s;
}

SourceInfo webcam_source() {
  SourceInfo s;
  s.family = "cameras";
  s.method = "webcam";
  s.title = "Webcam";
  s.summary = "A camera on this computer";
  s.description = "A webcam. Which camera, its size and its rate are its settings.";
  s.max_cameras = 1;
  s.create = [](const Json&, int) { return make_webcam_source(0); };  // which camera, and its size: the source's settings
  return s;
}

SourceInfo standard_cameras_source() {
  SourceInfo s;
  s.family = "cameras";
  s.method = "standard";
  s.title = "Standard cameras";
  s.summary = "Cameras that need no driver, by the system's camera API";
  s.description = "The cameras of this computer that the system reaches without a vendor's driver (UVC and the like), one per camera of the rig, with "
                  "the system's capture times. Which camera, its size and the rate are its settings; \"infrared\" says whether they see eyes or a face.";
  s.max_cameras = 8;
  s.create = [](const Json&, int cameras) { return make_standard_cameras_source(cameras); };
  return s;
}

/// The latency test's (latency.hpp): a camera filming a simulated screen. Its tool makes it, with the simulation it runs, so
/// it has no `create`: no profile names it and no command chooses it.
SourceInfo latency_source() {
  SourceInfo s;
  s.family = "cameras";
  s.method = "latency";
  s.title = "Latency test";
  s.summary = "A camera filming a simulated screen, for the latency test";
  s.description = "The latency test's simulated camera, stimulus program and display. Made by the test, not by a profile.";
  s.max_cameras = 1;
  return s;
}

}  // namespace

void register_builtin_sources() {
  static std::once_flag once;
  std::call_once(once, [] {
    for (auto& source : {synthetic_source(), rendered_source(), samples_source(), video_source(), recording_source(), webcam_source(), standard_cameras_source(),
                         latency_source()}) {
      SourceRegistry::instance().add(source);
    }
  });
}

}  // namespace oi
