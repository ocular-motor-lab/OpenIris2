// Small statistics every part of the engine needs, once: a median had been copied into sixteen files.
#pragma once

#include <algorithm>
#include <cstddef>
#include <limits>
#include <vector>

namespace oi {

/// The median of `v`, the upper middle one when the count is even; NaN when `v` is empty. `v` is left
/// reordered (nothing is copied): for a vector that is scratch anyway.
template <typename T>
[[nodiscard]] double median_in_place(std::vector<T>& v) {
  if (v.empty()) return std::numeric_limits<double>::quiet_NaN();
  const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
  std::nth_element(v.begin(), mid, v.end());
  return static_cast<double>(*mid);
}

/// The same, `v` left as it is.
[[nodiscard]] inline double median(std::vector<double> v) { return median_in_place(v); }

}  // namespace oi
