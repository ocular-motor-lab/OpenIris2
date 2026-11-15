// Video files as a frame source (spec 16): one file per camera, played in a loop in milestone 1 as a
// stand-in for live cameras. Seekable: pause, seek, step. Needs OpenCV; without it,
// make_video_source() throws.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "openiris/source.hpp"

namespace oi {

/// True if this build can read video files.
bool video_files_supported();

/// Color to luminance (SPEC 8.1) in OpenCV's x86 fixed-point BT.601 arithmetic, the same on every
/// platform, as every source that reads color video converts it (PLUGINS-SPEC 16.5): `channels`
/// 3 (BGR) or 4 (BGRA), or 1 (copied).
void bgr_to_gray(const std::uint8_t* src, int width, int height, std::size_t src_stride, int channels, std::uint8_t* dst,
                 std::size_t dst_stride);
/// Color to yuv420 (SPEC 8.1), for a source keeping color: fills `frame`, resized to width x
/// height in yuv420, with the luminance exactly as bgr_to_gray() gives it, and U and V (full-range
/// BT.601, JPEG's) from each 2 x 2 block's mean color. `channels` 3 (BGR), 4 (BGRA), or 1 (no
/// color: U = V = 128).
void bgr_to_yuv420(const std::uint8_t* src, int width, int height, std::size_t src_stride, int channels, Frame& frame);

/// One camera per file. With one file, it shows the left eye; with two, left then right. Its
/// cameras give color (CameraInfo::color): a video's frames decode in color, even when what they
/// show is gray.
/// `stand_in_for` (videos replacing a setup's cameras, SPEC 16.1): the cameras they replace, one
/// per file; each video takes its camera's role and name ("camera 0: file.avi").
FrameSourcePtr make_video_source(const std::vector<std::string>& files, bool loop = true,
                                 const std::vector<CameraInfo>& stand_in_for = {});

/// A webcam or other camera OpenCV can open (spec 5, milestone 2), by index, showing the left eye (or one
/// camera seeing both eyes, with an eye mapping set later). Frames are timestamped on arrival:
/// webcams don't provide hardware timestamps. Not yet tested with a real camera.
/// Sample videos as live cameras (spec 16, milestone 1): choosing them only reads each file's size and rate;
/// when tracking starts (open()) they're decoded into memory, once, and played
/// in an endless loop at `frame_rate` (0: the files' own rate), with continuous frame numbers and
/// timestamps, like a camera that never stops. Not seekable. Memory is capped: very long videos
/// play only their first part. Its setting: source.samples.frame_rate.
FrameSourcePtr make_sample_loop_source(const std::vector<std::string>& files, double frame_rate = 0);

/// Where the sample videos are: $OPENIRIS_SAMPLE_VIDEOS, then a "sample-videos" folder in the
/// working directory or in an OpenIris checkout beside it, then in an OpenIris checkout beside the
/// source tree this was built from (wherever the app is started from), then ~/OpenIris.
/// Returns the left and right files, or nothing if they aren't found.
std::vector<std::string> find_sample_videos();

/// A webcam, asked for this size and rate (it gives the nearest it has): 1280 × 720, the common HD
/// size, at 30 Hz unless said otherwise.
FrameSourcePtr make_webcam_source(int index, int width = 1280, int height = 720, double fps = 30);

struct GrayImage {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> pixels;  ///< Rows tightly packed.
  [[nodiscard]] bool empty() const { return pixels.empty(); }
};
/// Reads an image file (PNG, JPEG…) as 8-bit grayscale. Empty if it can't (no OpenCV, bad file).
GrayImage read_gray_image(const std::string& path);

}  // namespace oi
