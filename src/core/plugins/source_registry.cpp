#include <cstdio>
#include <string>

#include <nlohmann/json.hpp>

#include "openiris/plugin_loader.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/source.hpp"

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

void register_builtin_sources() {
  static bool done = false;
  if (done) return;
  done = true;
  SourceRegistry::instance().add(
      {"rendered",
       "Use realistic synthetic eyes: a physical eye model (Le Grand's eye, iris, lids, lashes), ray traced, with "
       "exact ground truth (RENDERED-EYE-SPEC). Their settings are source.rendered.*.",
       // It draws the rig's cameras and lights, handed to it at Start (PLUGINS-SPEC 8.15): the count it is given is the rig's.
       [](const nlohmann::json&, int cameras) { return std::make_unique<RenderedEyeSource>(RenderedEyeParams{}, cameras); },
       {},
       "Realistic synthetic eyes",
       "A ray-traced eye: refraction, Purkinje images, iris, lids; exact ground truth",
       &rendered_rig_preview,
       1,
       kRenderedMaxCameras});
}


}  // namespace oi
