#include "openiris/inspect.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <set>
#include <stdexcept>

#include "openiris/frame.hpp"
#include "openiris/playback.hpp"
#include "openiris/recording.hpp"
#include "openiris/rig.hpp"
#include "openiris/sample_codec.hpp"
#include "openiris/video_source.hpp"

namespace oi {

namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace {

/// The middle frame of every camera of `source`, each shrunk to at most `width` pixels across (by the mean of the pixels it covers),
/// as {"pixels": base64 gray, "width", "height"}; null for a camera that gave none. Throws nothing: a source that can't be read gives
/// no pictures.
Json thumbnails(FrameSource& source, int width) {
  Json out = Json::array();
  try {
    const auto cams = source.cameras();
    int max_w = 1, max_h = 1;
    for (const auto& c : cams) {
      max_w = std::max(max_w, c.width);
      max_h = std::max(max_h, c.height);
    }
    source.open();
    source.start(Pacing::AsFastAsPossible);
    const std::int64_t n = source.frame_count();
    if (n > 1) source.seek(n / 2);
    FramePool pool(static_cast<std::size_t>(cams.size()) + 1, max_w, max_h, PixelFormat::Yuv420);
    for (std::size_t c = 0; c < cams.size(); ++c) {
      FrameRef ref = pool.acquire();
      if (!ref || !source.grab(static_cast<int>(c), *ref.writable()) || ref->width() <= 0 || ref->height() <= 0) {
        out.push_back(nullptr);
        continue;
      }
      const Frame& f = *ref;
      const int w = std::min(width, f.width());
      const int h = std::max(1, static_cast<int>(std::lround(static_cast<double>(f.height()) * w / f.width())));
      std::vector<std::uint8_t> gray(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
      for (int y = 0; y < h; ++y) {
        const int y0 = static_cast<int>(static_cast<std::int64_t>(y) * f.height() / h);
        const int y1 = std::max(y0 + 1, static_cast<int>(static_cast<std::int64_t>(y + 1) * f.height() / h));
        for (int x = 0; x < w; ++x) {
          const int x0 = static_cast<int>(static_cast<std::int64_t>(x) * f.width() / w);
          const int x1 = std::max(x0 + 1, static_cast<int>(static_cast<std::int64_t>(x + 1) * f.width() / w));
          std::int64_t sum = 0;
          for (int yy = y0; yy < y1; ++yy) {
            for (int xx = x0; xx < x1; ++xx) sum += f.at(xx, yy);
          }
          gray[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)] =
              static_cast<std::uint8_t>(sum / ((y1 - y0) * (x1 - x0)));
        }
      }
      std::string pixels;
      append_base64(pixels, gray.data(), gray.size());
      out.push_back({{"width", w}, {"height", h}, {"pixels", std::move(pixels)}});
    }
    source.stop();
    source.close();
  } catch (const std::exception&) {
    while (out.size() < source.cameras().size()) out.push_back(nullptr);
  }
  return out;
}

Json camera_json(const CameraInfo& c) {
  return {{"name", c.name},
          {"width", c.width},
          {"height", c.height},
          {"frame_rate", c.frame_rate},
          {"role", to_string(c.role)}};
}

Json session_json(const RecordedSession& s, bool own_steps) {
  const Json& side = s.sidecar;
  Json j = Json::object();
  j["name"] = s.name;
  j["frames"] = s.frame_count;
  j["marks"] = s.events.size();
  j["models"] = s.model_ids();
  j["calibrated"] = !s.initial.models.empty();
  // The steps it was recorded with: each group of the pipeline (per eye, per camera…), the calibration's and the analysis'.
  std::size_t steps = s.calibration.is_array() ? s.calibration.size() : 0;
  if (s.pipeline.is_object()) {
    for (const auto& [group, list] : s.pipeline.items()) steps += list.is_array() ? list.size() : 0;
  }
  if (side.contains("analysis") && side["analysis"].is_array()) steps += side["analysis"].size();
  j["steps"] = steps;
  j["own_steps"] = own_steps && steps > 0;
  for (const char* key : {"profile", "started", "finished", "time_zero", "pacing"}) {
    if (side.contains(key)) j[key] = side[key];
  }
  if (side.contains("software") && side["software"].is_object()) {
    j["software"] = {{"name", side["software"].value("name", "")},
                     {"version", side["software"].value("version", "")},
                     {"build", side["software"].value("build", "")}};
  }
  j[kRecordingVersionKey] = side.value(kRecordingVersionKey, 0);
  Json cameras = Json::array();
  if (side.contains("source") && side["source"].contains("cameras")) {
    int n = 0;
    for (const auto& c : side["source"]["cameras"]) {
      Json cj = {{"name", c.value("name", "")},
                 {"width", c.value("width", 0)},
                 {"height", c.value("height", 0)},
                 {"frame_rate", c.value("frame_rate", 0.0)},
                 {"role", c.value("role", "")}};
      const std::string path = camera_sees_path(n++);
      if (side.contains("settings") && side["settings"].contains(path)) cj["sees"] = side["settings"][path];
      cameras.push_back(std::move(cj));
    }
  }
  j["cameras"] = std::move(cameras);
  // What is in the folder, by what its sidecar names.
  Json has = Json::object();
  const fs::path folder = s.folder;
  auto there = [&](const std::string& file) {
    std::error_code ec;
    return !file.empty() && fs::exists(folder / file, ec);
  };
  const Json files = side.value("files", Json::object());
  for (const char* key : {"samples", "events", "frames", "log"}) {
    has[key] = files.is_object() && files.contains(key) && files[key].is_string() && there(files[key].get<std::string>());
  }
  has["calibration"] = side.contains("calibration_record") && there(side["calibration_record"].value("file", ""));
  j["has"] = std::move(has);
  if (side.contains("summary") && side["summary"].is_object()) {
    const Json& sum = side["summary"];
    j["frames_recorded"] = sum.value("framesets_recorded", 0);
    j["frames_lost"] = sum.contains("framesets_dropped_by_recording") ? sum["framesets_dropped_by_recording"] : Json(0);
  }
  return j;
}

}  // namespace

Json inspect_playback(const Json& p, int thumbnail_width) {
  Json out = Json::object();
  const int width = std::clamp(thumbnail_width, 16, 512);
  if (p.contains("files")) {
    // Videos, one per camera: each by itself.
    Json list = Json::array();
    for (const auto& file : p["files"]) {
      Json v = {{"file", file}};
      const std::string path = file.get<std::string>();
      std::error_code ec;
      if (path.empty()) {  // a camera with no video yet keeps its place
        list.push_back(std::move(v));
        continue;
      }
      if (!fs::is_regular_file(path, ec)) {
        v["problem"] = fs::exists(path, ec) ? path + " is not a video file" : "no file " + path;
        list.push_back(std::move(v));
        continue;
      }
      try {
        auto source = make_video_source({path}, false);
        SourceRegistry::instance().tell(*source, kVideoSource);
        const auto cams = source->cameras();
        if (cams.empty() || cams[0].width <= 0) throw std::runtime_error("OpenIris can't read " + fs::path(path).filename().string());
        v["camera"] = camera_json(cams[0]);
        const std::int64_t n = source->frame_count();
        v["frames"] = n;
        if (n > 0 && cams[0].frame_rate > 0) v["duration"] = static_cast<double>(n) / cams[0].frame_rate;
        v["thumbnails"] = thumbnails(*source, width);
        std::error_code size_ec;
        v["bytes"] = static_cast<std::int64_t>(fs::file_size(path, size_ec));
      } catch (const std::exception& e) {
        v["problem"] = e.what();
      }
      list.push_back(std::move(v));
    }
    out["videos"] = std::move(list);
    return out;
  }

  const std::string path = p.at("path").get<std::string>();
  std::error_code ec;
  if (path.empty()) return {{"problem", "choose a recording"}};
  if (!fs::exists(path, ec)) return {{"problem", "no file or folder " + path}};
  if (is_recorded_session(path)) {
    out["kind"] = kRecordingSource;
    out["title"] = "OpenIris 2 recording";
    try {
      const RecordedSession s = read_recorded_session(path);
      out["recording"] = session_json(s, true);
      auto source = make_recording_source(path, false, false);
      SourceRegistry::instance().tell(*source, kRecordingSource);
      out["thumbnails"] = thumbnails(*source, width);
    } catch (const std::exception& e) {
      out["problem"] = e.what();
    }
    return out;
  }
  const auto reader = FileReaderRegistry::instance().reader_for(path);
  if (!reader) {
    std::string kinds = "OpenIris recordings";
    for (const auto& r : FileReaderRegistry::instance().all()) kinds += ", " + r.title + "s";
    return {{"problem", path + " isn't a recording OpenIris can play (it plays " + kinds + "; videos open one per camera)"}};
  }
  out["kind"] = reader->id;
  out["title"] = reader->title;
  try {
    const RecordedSession s = reader->read(path);
    Json r = session_json(s, false);
    r["calibrated"] = false;  // a file another program wrote has no calibration models of ours
    out["recording"] = std::move(r);
    auto source = reader->open(path, false, false);
    FileReaderRegistry::instance().tell(*source, reader->id);
    // A reader's cameras are what the source says, where the sidecar the reader makes names none.
    if (out["recording"]["cameras"].empty()) {
      for (const auto& c : source->cameras()) out["recording"]["cameras"].push_back(camera_json(c));
    }
    out["thumbnails"] = thumbnails(*source, width);
  } catch (const std::exception& e) {
    out["problem"] = e.what();
  }
  return out;
}

}  // namespace oi
