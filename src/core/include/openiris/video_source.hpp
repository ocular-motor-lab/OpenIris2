// Video files as a frame source (spec 16): one file per camera, played in a loop in v1 as a
// stand-in for live cameras. Seekable: pause, seek, step. Needs OpenCV; without it,
// make_video_source() throws.
#pragma once

#include <string>
#include <vector>

#include "openiris/source.hpp"

namespace oi {

/// True if this build can read video files.
bool video_files_supported();

/// One camera per file. With one file, it shows the left eye; with two, left then right.
FrameSourcePtr make_video_source(const std::vector<std::string>& files, bool loop = true);

}  // namespace oi
