// The core's own kinds of source, as the registry has a plugin's (PLUGINS-SPEC 8.15): synthetic eyes, the sample videos, videos,
// recordings and webcams. A profile names one by its type; each makes its source from the profile's source object and the rig's
// count, says how many cameras it can have and which templates of the rig it starts from. They are built by name, with no command
// of their own to choose them (source.synthetic, source.samples and source.webcam are the engine's), so they are not in the
// registry the plugins add to.
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/commands.hpp"
#include "openiris/recording.hpp"
#include "openiris/source.hpp"
#include "openiris/synthetic.hpp"
#include "openiris/video_source.hpp"

namespace oi {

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

SourceInfo synthetic_type() {
  SourceInfo s;
  s.name = "synthetic";
  s.title = "Basic synthetic eyes";
  s.summary = "Drawn eyes with exact ground truth: fast, for speed tests";
  s.description = "Use synthetic eyes (known ground truth).";
  s.max_cameras = 2;  // camera 0 draws the left eye and camera 1 the right
  s.create = [](const Json&, int cameras) { return std::make_unique<SyntheticEyeSource>(SyntheticParams{}, cameras > 0 ? cameras : 2); };
  s.templates = [](const Json&) {
    return std::vector<RigTemplate>{
        rig_template_of("One per eye", "Two cameras, the left eye's and the right's, as they are drawn", SyntheticEyeSource(SyntheticParams{}, 2)),
        rig_template_of("Left eye only", "One camera, the left eye's", SyntheticEyeSource(SyntheticParams{}, 1))};
  };
  return s;
}

SourceInfo samples_type() {
  SourceInfo s;
  s.name = "samples";
  s.title = "Demo video";
  s.summary = "Real eyes, looping like live cameras";
  s.description = "Use the sample videos as live cameras, looping.";
  s.create = [](const Json& spec, int cameras) {
    // Without files: the sample videos, wherever they are.
    auto files = spec.contains("files") ? spec.at("files").get<std::vector<std::string>>() : find_sample_videos();
    if (files.empty()) throw CommandError("sample videos not found: set OPENIRIS_SAMPLE_VIDEOS to the OpenIris sample-videos folder");
    FrameSourcePtr source = make_sample_loop_source(files, spec.value("frame_rate", 0.0));
    check_count(*source, cameras, "the sample videos");
    return source;
  };
  s.templates = [](const Json& spec) {
    std::vector<RigTemplate> out;
    const auto files = spec.contains("files") ? spec.at("files").get<std::vector<std::string>>() : find_sample_videos();
    if (files.empty() || !video_files_supported()) return out;
    const FrameSourcePtr source = make_sample_loop_source(files);  // reads each file's size and rate only
    out.push_back(rig_template_of("Demo video", "The demo videos' cameras, each calibrated by its eye's iris", *source));
    return out;
  };
  return s;
}

SourceInfo video_type() {
  SourceInfo s;
  s.name = "video";
  s.title = "Videos instead of the cameras";
  s.summary = "One video per camera; pause and scroll, or reprocess";
  s.description = "Use video files as the cameras, one file per camera.";
  s.files = true;
  s.create = [](const Json& spec, int cameras) {
    FrameSourcePtr source = make_video_source(spec.at("files").get<std::vector<std::string>>(), spec.value("loop", true));
    check_count(*source, cameras, "these videos");
    return source;
  };
  s.templates = [](const Json& spec) {
    std::vector<RigTemplate> out;
    if (!spec.contains("files") || !video_files_supported()) return out;
    const FrameSourcePtr source = make_video_source(spec.at("files").get<std::vector<std::string>>());
    out.push_back(rig_template_of("One camera per video", "The first video the left eye's, the second the right's; any more see nothing", *source));
    return out;
  };
  return s;
}

SourceInfo recording_type() {
  SourceInfo s;
  s.name = "recording";
  s.title = "A recording";
  s.summary = "Play it back or reprocess it, as recorded or with other steps";
  s.description = "Play a recorded session as the cameras.";
  s.files = true;
  // Its rig is its own, the sidecar's: no templates.
  s.create = [](const Json& spec, int cameras) {
    FrameSourcePtr source = make_recording_source(spec.at("folder").get<std::string>(), spec.value("loop", true));
    check_count(*source, cameras, "this recording");
    return source;
  };
  return s;
}

SourceInfo webcam_type() {
  SourceInfo s;
  s.name = "webcam";
  s.title = "Webcam";
  s.summary = "A camera on this computer";
  s.description = "Use a webcam.";
  s.max_cameras = 1;
  s.create = [](const Json&, int) { return make_webcam_source(0); };  // which camera, and its size: the source's settings
  s.templates = [](const Json&) {
    std::vector<RigTemplate> out;
    if (!video_files_supported()) return out;  // no OpenCV: no webcam
    const FrameSourcePtr source = make_webcam_source(0);  // not opened until Start
    out.push_back(rig_template_of("Webcam", "Facing the subject, on the world, about 60 cm away", *source));
    return out;
  };
  return s;
}

}  // namespace

const std::vector<SourceInfo>& core_source_types() {
  static const std::vector<SourceInfo> types = {synthetic_type(), samples_type(), video_type(), recording_type(), webcam_type()};
  return types;
}

std::optional<SourceInfo> source_type(const std::string& name) {
  for (const auto& type : core_source_types()) {
    if (type.name == name) return type;
  }
  return SourceRegistry::instance().find(name);
}

}  // namespace oi
