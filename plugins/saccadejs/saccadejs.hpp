// The saccadejs plugin (PLUGINS-SPEC 16, 17): SaccadeJS's eye network as the frame-set stage
// "eyes.saccadejs" (stages_saccadejs.cpp), the calibration "gaze.ridge" that maps its numbers to
// the screen (calibration_ridge.cpp), and the pieces of both, exposed for tests. Built only with
// ONNX Runtime.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "openiris/output_types.hpp"

namespace oi {

/// Registers "eyes.saccadejs".
void register_saccadejs_stage();
/// "gaze.ridge": gaze on the screen from a feature vector (SaccadeJS).
void register_ridge_calibration();
/// ONNX Runtime's version ("1.31.1").
[[nodiscard]] std::string onnxruntime_version();

/// gaze.ridge's solver, for tests: weighted ridge without intercept, (Xᵀ W X + λ I) k = Xᵀ W t, one
/// row per embedding, weights used as sqrt(w + 1e-7) as SaccadeJS does. False if it can't solve.
bool ridge_kernels(const std::vector<std::vector<float>>& embeddings, const std::vector<double>& weights,
                   const std::vector<double>& x, const std::vector<double>& y, double lambda, std::vector<double>& kx,
                   std::vector<double>& ky);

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
