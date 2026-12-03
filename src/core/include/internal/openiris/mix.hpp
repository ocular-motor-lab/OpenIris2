// A hash of 64 bits that is the same on every platform and compiler: what the simulated eyes make
// their pseudo-random steps and noise from, so a run repeats exactly.
#pragma once

#include <cstdint>

namespace oi {

[[nodiscard]] constexpr std::uint64_t mix(std::uint64_t x) {
  x ^= x >> 33;
  x *= 0xff51afd7ed558ccdULL;
  x ^= x >> 33;
  x *= 0xc4ceb9fe1a85ec53ULL;
  x ^= x >> 33;
  return x;
}

}  // namespace oi
