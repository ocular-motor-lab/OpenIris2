#include "openiris/standard_settings.hpp"

#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>

#include "openiris/calibration.hpp"
#include "openiris/calibration_grid.hpp"
#include "openiris/families.hpp"
#include "openiris/frameset.hpp"
#include "openiris/mark.hpp"
#include "openiris/settings.hpp"
#include "openiris/source.hpp"

namespace oi {

std::string camera_setting_path(const std::string& source, int camera, const std::string& leaf) {
  return settings_address(SourceInfo::kArea, source) + "camera" + std::to_string(camera) + "." + leaf;
}

std::string frame_rate_setting_path(const std::string& source) { return settings_address(SourceInfo::kArea, source) + "frame_rate"; }

std::string trigger_setting_path(const std::string& source) { return settings_address(SourceInfo::kArea, source) + "trigger"; }

namespace {

/// One standard setting as the core declares it: the path, its standard's name, and the words the standard gives a special value.
ParamDesc standard_desc(const std::string& path, const char* standard, ParamType type, Value def, double min, double max,
                        const char* units, std::string help) {
  ParamDesc d;
  d.path = path;
  d.standard = standard;
  d.type = type;
  d.default_value = std::move(def);
  d.min = min;
  d.max = max;
  d.units = units;
  d.help = std::move(help);
  return d;
}

ParamDesc int_desc(const std::string& path, const char* standard, const IntLimits& l, const char* units, std::string help) {
  return standard_desc(path, standard, ParamType::Int, l.def, static_cast<double>(l.min), static_cast<double>(l.max), units,
                       std::move(help));
}

ParamDesc number_desc(const std::string& path, const char* standard, const NumberLimits& l, const char* units, std::string help) {
  return standard_desc(path, standard, ParamType::Double, l.def, l.min, l.max, units, std::move(help));
}

void declare_stable(Settings& s, ParamDesc d) { s.declare(std::move(d)); }  // a standard's settings are stable (Settings::declare)

void declare_window(Settings& s, const std::string& type, int camera, const CameraWindow& w) {
  const std::string p = camera_setting_path(type, camera, "roi.");
  const struct {
    const char* part;
    const char* standard;
    const IntLimits* limits;
    const char* help;
  } parts[] = {{"x", "camera.roi.x", &w.x, "left edge on the sensor"},
               {"y", "camera.roi.y", &w.y, "top edge on the sensor"},
               {"width", "camera.roi.width", &w.width, "width"},
               {"height", "camera.roi.height", &w.height, "height"}};
  for (const auto& part : parts) {
    const bool edge = part.part[0] == 'x' || part.part[0] == 'y';
    std::string help = std::string("Hardware region of interest: ") + part.help;
    ParamDesc d = int_desc(p + part.part, part.standard, *part.limits, "px", "");
    if (edge && part.limits->min <= -1) {
      help += " (-1: centered; a centered window moves while tracking)";
      d.named = {{std::int64_t{-1}, "centered"}};
    } else if (!edge && part.limits->min <= 0) {
      help += " (0: the whole sensor). Smaller images are faster";
      d.named = {{std::int64_t{0}, "whole sensor"}};
    }
    d.help = help + ".";
    declare_stable(s, std::move(d));
  }
  GroupDesc roi;
  roi.path = camera_setting_path(type, camera, "roi");
  roi.kind = GroupKind::Rectangle;
  roi.label = "ROI";
  roi.help = "Hardware region of interest: what the sensor sends. Smaller images are faster.";
  roi.parts = {{"x", p + "x"}, {"y", p + "y"}, {"width", p + "width"}, {"height", p + "height"}};
  roi.camera = camera;
  if (w.x.min == 0 && w.width.min <= 0) roi.named = {{std::int64_t{0}, "Whole sensor"}};
  s.declare_group(std::move(roi));
}

void declare_size(Settings& s, const std::string& type, int camera, const CameraSize& z) {
  const std::string p = camera_setting_path(type, camera, "size.");
  declare_stable(s, int_desc(p + "width", "camera.size.width", z.width, "px",
                             "Image width to ask the camera for: it gives the nearest it has."));
  declare_stable(s, int_desc(p + "height", "camera.size.height", z.height, "px",
                             "Image height to ask the camera for: it gives the nearest it has."));
  GroupDesc size;
  size.path = camera_setting_path(type, camera, "size");
  size.kind = GroupKind::Size;
  size.label = "Size";
  size.help = "The image size to ask the camera for: it gives the nearest it has. 1280 × 720 is the common HD size.";
  size.parts = {{"width", p + "width"}, {"height", p + "height"}};
  size.camera = camera;
  s.declare_group(std::move(size));
}

void declare_camera(Settings& s, const std::string& type, int camera, const CameraControls& c) {
  if (c.device) {
    ParamDesc d = int_desc(camera_setting_path(type, camera, "device"), "camera.device", *c.device, "",
                           "Which physical device this camera is: its number in the list the system gives, from 0. A device "
                           "that has a serial number also has a serial, which wins when it is not empty; changing the number "
                           "clears it.");
    d.label = "Device";
    d.typed = true;  // a number that names a device: typed, not a slider (UI-SPEC 13.3)
    d.live = Live::Idle;
    declare_stable(s, std::move(d));
  }
  if (c.window) declare_window(s, type, camera, *c.window);
  if (c.size) declare_size(s, type, camera, *c.size);
  if (c.exposure_ms) {
    ParamDesc d = number_desc(camera_setting_path(type, camera, "exposure"), "camera.exposure", *c.exposure_ms, "ms",
                              "Exposure time: longer is brighter, and the frame rate can't exceed 1 / exposure.");
    // Not with_image: the exposure is the Rig's (D585); the gain is adjusted watching the image, in the Cameras tab.
    if (c.exposure_ms->min <= 0) d.named = {{0.0, "as long as the frame rate allows"}};
    declare_stable(s, std::move(d));
  }
  if (c.gain_db) {
    ParamDesc d = number_desc(camera_setting_path(type, camera, "gain"), "camera.gain", *c.gain_db, "dB",
                              "Gain: brighter, but the noise grows with it.");
    d.with_image = true;
    declare_stable(s, std::move(d));
  }
}

template <class T>
void read_into(const SettingsSnapshot& snap, const std::string& path, T& out) {
  const int i = snap.index_of(path);
  if (i < 0) return;
  const Value& v = snap.value(i);
  if constexpr (std::is_same_v<T, double>) {
    if (const auto* d = std::get_if<double>(&v)) out = *d;
    else if (const auto* n = std::get_if<std::int64_t>(&v)) out = static_cast<double>(*n);
  } else {
    if (const auto* n = std::get_if<std::int64_t>(&v)) out = static_cast<T>(*n);
  }
}

}  // namespace

std::string serial_path_of_device(const std::string& path) {
  static const std::string kTail = ".device";
  if (path.rfind("source.", 0) != 0 || path.size() <= kTail.size() || path.compare(path.size() - kTail.size(), kTail.size(), kTail) != 0) return {};
  const std::string head = path.substr(0, path.size() - kTail.size());
  const auto at = head.rfind(".camera");
  if (at == std::string::npos) return {};
  const std::string number = head.substr(at + 7);
  if (number.empty() || number.find_first_not_of("0123456789") != std::string::npos) return {};
  return head + ".serial";
}

namespace {

void declare_source_settings_on(Settings& settings, FrameSource& source) {
  source.declare_settings(settings);
  const std::string& type = source.id();
  if (const auto rate = source.frame_rate_limits()) {
    ParamDesc d = number_desc(frame_rate_setting_path(type), "source.frame_rate", *rate, "Hz",
                              "Frames per second of the cameras (what the source gives or plays at), as the camera allows it.");
    d.live = Live::Idle;
    if (rate->min <= 0) d.named = {{0.0, "the source's own rate"}};
    d.modes = source.frame_modes();
    declare_stable(settings, std::move(d));
  }
  if (const auto trigger = source.trigger_default()) {
    ParamDesc d = standard_desc(trigger_setting_path(type), "source.trigger", ParamType::Bool, *trigger, 0, 0, "",
                                "With several cameras: they are triggered together by hardware, so they take each frame together (on), "
                                "or each runs on its own clock at the frame rate (off: the frames are paired by time, and the faster "
                                "camera's extra frame every few minutes goes into no frame set).");
    d.live = Live::Idle;
    d.words = {"free running", "hardware synced"};
    declare_stable(settings, std::move(d));
  }
  for (int c = 0; c < kMaxCameras; ++c) {
    if (const auto controls = source.camera_controls(c)) declare_camera(settings, type, c, *controls);
  }
}

}  // namespace

void check_source_settings(FrameSource& source) {
  if (source.id().empty()) {
    throw NameRefused("a source that was told no ID has no address for its settings: one made by hand is told the ID it is "
                      "registered under (SourceRegistry::tell)");
  }
  // On settings of its own, which it keeps: what it holds of them (a pointer, its handles) stays good whether it is
  // refused or used later. Each is under its address, or a family's shared one.
  auto own = std::make_shared<Settings>();
  declare_source_settings_on(*own, source);
  source.checked_on_ = own;
  if (const auto problems = settings_problems(source.id(), source.settings_prefix(), own->descriptors()); !problems.empty()) {
    throw NameRefused("the source " + source.id() + ": " + problems.front());
  }
}

void declare_source_settings(Settings& settings, FrameSource& source) {
  check_source_settings(source);
  declare_source_settings_on(settings, source);  // last: what the source keeps of its settings is these
}

void read_camera_values(const SettingsSnapshot& snap, const std::string& type, int camera, CameraValues& out) {
  auto path = [&](const char* leaf) { return camera_setting_path(type, camera, leaf); };
  read_into(snap, path("device"), out.device);
  read_into(snap, path("roi.x"), out.roi.x);
  read_into(snap, path("roi.y"), out.roi.y);
  read_into(snap, path("roi.width"), out.roi.width);
  read_into(snap, path("roi.height"), out.roi.height);
  read_into(snap, path("size.width"), out.width);
  read_into(snap, path("size.height"), out.height);
  read_into(snap, path("exposure"), out.exposure_ms);
  read_into(snap, path("gain"), out.gain_db);
}

double read_frame_rate(const SettingsSnapshot& snap, const std::string& type, double fallback) {
  read_into(snap, frame_rate_setting_path(type), fallback);
  return fallback;
}

TargetGridSettings declare_target_grid(Settings& settings, const std::string& prefix, const TargetGridLimits& limits) {
  TargetGridSettings g;
  auto own = [&](ParamDesc d, const char* standard) {
    d.standard = standard;
    return settings.declare(std::move(d));
  };
  auto text = [&](const std::string& path, const char* standard, const std::string& def, std::vector<std::string> choices, std::string help) {
    ParamDesc d;
    d.path = path;
    d.type = ParamType::Choice;
    d.default_value = def;
    d.choices = std::move(choices);
    d.help = std::move(help);
    return own(std::move(d), standard);
  };
  auto number = [&](const std::string& path, const char* standard, double def, double min, double max, const char* units, std::string help) {
    ParamDesc d;
    d.path = path;
    d.type = ParamType::Double;
    d.default_value = def;
    d.min = min;
    d.max = max;
    d.units = units;
    d.help = std::move(help);
    return own(std::move(d), standard);
  };
  g.targets_path = prefix + "targets";
  g.targets = Param<std::string>{text(g.targets_path, "calibration.targets", limits.count,
                                      limits.counts.empty() ? calibration_target_counts() : limits.counts,
                                      "How many targets: 3 in a row, 5 in a cross, 9 in a 3 x 3 grid, or 13, the 9 and one in the middle of each quadrant." +
                                          (limits.counts_note.empty() ? std::string() : " " + limits.counts_note))};
  g.amplitude_path = prefix + "amplitude";
  g.amplitude = Param<double>{number(g.amplitude_path, "calibration.amplitude", limits.amplitude, 1, 40, "deg",
                                     "How far the outer targets are from the center, horizontally (vertically, that over the aspect ratio).")};
  g.aspect_path = prefix + "aspect";
  g.aspect = Param<std::string>{text(g.aspect_path, "calibration.aspect", "4:3", calibration_target_aspects(),
                                     "The targets' width to their height: 4:3 puts the top and bottom ones at three quarters of the sides' "
                                     "distance, as most screens are wider than tall.")};
  g.settle = Param<double>{number(prefix + "settle", "calibration.settle", limits.settle, 0.05, 5, "s",
                                  "After a target appears, time for the eye to get there before collecting.")};
  g.collect = Param<double>{number(prefix + "collect", "calibration.collect", limits.collect, 0.05, 10, "s", "Collected per target.")};
  // Not a standard's (no `standard`: changing): added after the five were promised.
  g.repeats_path = prefix + "repeats";
  g.repeats = Param<int>{settings.declare_int(
      g.repeats_path, 1, 1, kMaxGridRepeats, "",
      "How many times the whole grid is shown, in the same order. 1: one pass, and the calibration's error is estimated by leaving each "
      "target out in turn. 2 or more: the error is estimated by leaving each pass out in turn (fitted on the others, scored on it), "
      "which also shows what moved between passes.")};
  return g;
}

}  // namespace oi
