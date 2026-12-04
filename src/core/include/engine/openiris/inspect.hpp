// What a file holds, before it plays (UI-SPEC 7.3, the Play dialog): `playback.inspect`.
#pragma once

#include <nlohmann/json.hpp>

namespace oi {

/// Describes what playback.open or playback.videos would open, without opening it or touching the engine:
/// {"path": a recording} → {"kind" (the source that would play it), "title", "recording" (its name, profile, started, finished,
/// software, openiris2_recording, cameras, frames, calibrated, models, steps, has, marks), "thumbnails" (a frame per camera: base64
/// gray, width, height), "problem" (why it can't play, in words for people)}; {"files": [videos]} → {"videos": [{"file", "camera",
/// "frames", "duration", "bytes", "thumbnails", "problem"}]}. A thumbnail is the middle frame, at most `thumbnail_width` pixels across.
[[nodiscard]] nlohmann::json inspect_playback(const nlohmann::json& request, int thumbnail_width = 192);

}  // namespace oi
