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

/// A webcam or other camera OpenCV can open (spec 5, v2), by index, showing the left eye (or one
/// camera seeing both eyes, with an eye mapping set later). Frames are timestamped on arrival:
/// webcams don't provide hardware timestamps. Not yet tested with a real camera.
FrameSourcePtr make_webcam_source(int index, int width = 0, int height = 0, double fps = 0);

}  // namespace oi
