// The binomial smoothing the threshold steps share (smoothing.hpp).
#include "openiris/smoothing.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "openiris/pupil.hpp"

namespace oi {

namespace {

Rect clip(const Rect& r, const Rect& bounds) {
  const int x0 = std::max(r.x, bounds.x);
  const int y0 = std::max(r.y, bounds.y);
  const int x1 = std::min(r.x + r.width, bounds.x + bounds.width);
  const int y1 = std::min(r.y + r.height, bounds.y + bounds.height);
  return {x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0)};
}

}  // namespace

std::array<float, 2 * kMaxBlur + 1> binomial_kernel(int radius) {
  const int r = std::clamp(radius, 0, kMaxBlur);
  const int taps = 2 * r + 1;
  // Binomial coefficients of order 2r, normalized (they sum to 4^r).
  std::array<double, 2 * kMaxBlur + 1> c{};
  c[0] = 1;
  for (int i = 1; i < taps; ++i) {
    for (int j = i; j > 0; --j) c[static_cast<std::size_t>(j)] += c[static_cast<std::size_t>(j - 1)];
  }
  const double sum = std::pow(4.0, r);
  std::array<float, 2 * kMaxBlur + 1> k{};
  for (int i = 0; i < taps; ++i) k[static_cast<std::size_t>(i)] = static_cast<float>(c[static_cast<std::size_t>(i)] / sum);
  return k;
}

void Smoothed::compute(const EyeImage& image, const Rect& area, int radius) {
  const Rect region = eye_region(image);
  area_ = clip(area, region);
  if (area_.empty()) {
    values_.clear();
    return;
  }
  const int r = std::clamp(radius, 0, kMaxBlur);
  const int taps = 2 * r + 1;
  const std::array<float, 2 * kMaxBlur + 1> k = binomial_kernel(r);
  const int W = area_.width;
  const int H = area_.height;
  const auto uW = static_cast<std::size_t>(W);
  const Rect& roi = image.frame->info().roi;
  // The source rows the vertical pass reads; beyond the region, its edge row repeats.
  const int y0 = std::max(region.y, area_.y - r);
  const int y1 = std::min(region.y + region.height - 1, area_.y + H - 1 + r);
  rows_.resize(static_cast<std::size_t>(y1 - y0 + 1) * uW);
  line_.resize(uW + 2 * static_cast<std::size_t>(r));
  for (int y = y0; y <= y1; ++y) {
    const std::uint8_t* src = image.frame->row(y - roi.y);
    for (int i = 0; i < W + 2 * r; ++i) {
      const int x = std::clamp(area_.x - r + i, region.x, region.x + region.width - 1);
      line_[static_cast<std::size_t>(i)] = src[x - roi.x];
    }
    float* out = &rows_[static_cast<std::size_t>(y - y0) * uW];
    std::fill(out, out + W, 0.0f);
    for (int j = 0; j < taps; ++j) {
      const float kj = k[static_cast<std::size_t>(j)];
      const float* in = &line_[static_cast<std::size_t>(j)];
      for (int x = 0; x < W; ++x) out[x] += kj * in[x];
    }
  }
  values_.resize(static_cast<std::size_t>(H) * uW);
  for (int y = 0; y < H; ++y) {
    float* out = &values_[static_cast<std::size_t>(y) * uW];
    std::fill(out, out + W, 0.0f);
    for (int j = 0; j < taps; ++j) {
      const int sy = std::clamp(area_.y + y - r + j, y0, y1) - y0;
      const float kj = k[static_cast<std::size_t>(j)];
      const float* in = &rows_[static_cast<std::size_t>(sy) * uW];
      for (int x = 0; x < W; ++x) out[x] += kj * in[x];
    }
  }
}

}  // namespace oi
