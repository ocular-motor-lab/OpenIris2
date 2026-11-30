// SaccadeJS's part of the webcam plugin (PLUGINS-SPEC 16, 17): its eye network as the frame-set
// stage "webcam.eyes.saccadejs" (stages_saccadejs.cpp), and its pieces, exposed for tests. The core's
// webcam.gaze.model_fit maps its numbers to the screen. Built only with ONNX Runtime.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "openiris/output_types.hpp"

namespace oi {

/// Registers SaccadeJS's stage and calibration when this build has ONNX Runtime and the one found
/// gives its API (register_saccadejs.cpp); nothing otherwise.
void register_saccadejs();
/// Registers "webcam.eyes.saccadejs".
void register_saccadejs_stage();
/// "webcam.gaze.model_fit": gaze on the screen from the network's numbers, by regression (SaccadeJS's).
void register_saccadejs_calibration();
/// ONNX Runtime's version ("1.31.1").
[[nodiscard]] std::string onnxruntime_version();

/// The strip's box in an image of width x height, from face mesh landmarks in that image's
/// pixels, exactly as SaccadeJS's cropBBox (left/top inclusive, right/bottom exclusive). False if
/// the landmarks are missing or the box is empty.
bool saccadejs_strip_box(const Point* landmarks, int count, int width, int height, int& left, int& top, int& right,
                         int& bottom);
/// Resizes a grayscale region to 144 x 36 (OpenCV bilinear) and equalizes it (CLAHE, clip 2.0,
/// 8 x 8 tiles) into `strip` (144 * 36 bytes, row by row), in OpenCV's x86 arithmetic, the same
/// on every platform (OpenCV on ARM rounds differently).
void saccadejs_prepare(const std::uint8_t* gray, int width, int height, int stride, std::uint8_t* strip);
/// The two steps: OpenCV's bilinear resize of 8-bit images (INTER_LINEAR, x86), and its CLAHE with
/// clip 2.0 and 8 x 8 tiles, bit for bit.
void saccadejs_resize(const std::uint8_t* src, int width, int height, int stride, std::uint8_t* out, int out_width,
                      int out_height);
void saccadejs_clahe(const std::uint8_t* src, int width, int height, std::uint8_t* out);

}  // namespace oi
