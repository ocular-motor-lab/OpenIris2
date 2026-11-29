#include "openiris/glint_pattern.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace oi {

namespace {
bool known(const Point& p) { return std::isfinite(p.x) && std::isfinite(p.y); }

/// One hypothesis: the pattern shifted by `shift`; each light takes the nearest spot within the gate that no nearer light has taken (the lights in the order of
/// their nearest spot, so a close pair settles first), then the shift is refit to what was taken.
PatternMatch settle(std::span<const Point> predicted, std::span<const PatternSpot> spots, double gate, double weight, Point shift, double& raw_shift) {
  // Once the pattern is shifted as a whole, a light's spot is where the model's arrangement puts it, to within how well the model knows the arrangement (a quarter
  // of the search size): far tighter than the search, or any bright spot near a light that has none would be taken for its glint.
  const double residual = 0.25 * gate;
  const std::size_t lights = std::min<std::size_t>(predicted.size(), kMaxLights);
  struct Pair {
    double d2;
    std::size_t light, spot;
  };
  std::vector<Pair> pairs;
  for (std::size_t k = 0; k < lights; ++k) {
    if (!known(predicted[k])) continue;
    for (std::size_t j = 0; j < spots.size(); ++j) {
      if (!known(spots[j].at)) continue;
      const double dx = spots[j].at.x - predicted[k].x - shift.x, dy = spots[j].at.y - predicted[k].y - shift.y;
      const double d2 = dx * dx + dy * dy;
      if (d2 <= residual * residual) pairs.push_back({d2, k, j});
    }
  }
  std::sort(pairs.begin(), pairs.end(), [](const Pair& a, const Pair& b) { return a.d2 < b.d2; });
  PatternMatch m;
  std::array<bool, 64> taken{};  // spots; more than 64 are not taken (a window with that many bright spots is no eye)
  for (const Pair& p : pairs) {
    if (m.spot_of_light[p.light] >= 0 || p.spot >= taken.size() || taken[p.spot]) continue;
    m.spot_of_light[p.light] = static_cast<int>(p.spot);
    taken[p.spot] = true;
    ++m.matched;
  }
  if (m.matched == 0) return m;
  // The shift the matched spots say, with the prior pulling it back to none: argmin of sum |spot - place - s|² + weight |s|².
  double sx = 0, sy = 0, cx = 0, cy = 0;
  for (std::size_t k = 0; k < lights; ++k) {
    const int j = m.spot_of_light[k];
    if (j < 0) continue;
    sx += spots[static_cast<std::size_t>(j)].at.x - predicted[k].x;
    sy += spots[static_cast<std::size_t>(j)].at.y - predicted[k].y;
    cx += spots[static_cast<std::size_t>(j)].at.x;
    cy += spots[static_cast<std::size_t>(j)].at.y;
  }
  const double n = static_cast<double>(m.matched);
  raw_shift = std::hypot(sx / n, sy / n);  // how far the matched spots are from the model's places, on average, before the prior
  m.shift = {sx / (n + weight), sy / (n + weight)};
  m.center = {cx / n, cy / n};
  // What it left over: the matched spots' distances from the pattern as fitted, each light without a spot at the gate's size, the shift.
  double cost = weight * (m.shift.x * m.shift.x + m.shift.y * m.shift.y);
  std::size_t asked = 0;
  for (std::size_t k = 0; k < lights; ++k) {
    if (!known(predicted[k])) continue;
    ++asked;
    const int j = m.spot_of_light[k];
    if (j < 0) continue;
    const double dx = spots[static_cast<std::size_t>(j)].at.x - predicted[k].x - m.shift.x, dy = spots[static_cast<std::size_t>(j)].at.y - predicted[k].y - m.shift.y;
    cost += dx * dx + dy * dy;
  }
  cost += static_cast<double>(asked - static_cast<std::size_t>(m.matched)) * residual * residual;
  m.cost = cost;
  // What it won: strong spots count one, the others a quarter of their share of a strong one's light.
  double brightest = 0;
  for (const PatternSpot& sp : spots) brightest = std::max(brightest, sp.light);
  double weak = 0;
  for (std::size_t k = 0; k < lights; ++k) {
    const int j = m.spot_of_light[k];
    if (j < 0) continue;
    const double q = brightest > 0 ? spots[static_cast<std::size_t>(j)].light / (0.1 * brightest) : 1.0;
    if (q >= 1.0) {
      ++m.strong;
    } else {
      weak += q;
    }
  }
  // Less what it took to fit: the shift (a head moves by a millimeter or two, so a shift of half a gate is already a long way) and how far each spot is from its
  // place in the shifted arrangement (an exact fit is not clutter's coincidence: a pair of lit patches of skin the lights' distance apart fits to a few pixels,
  // a glint at the model's own place to a fraction of one).
  const double moved = std::hypot(m.shift.x, m.shift.y) / (0.5 * gate);
  double off = 0;
  for (std::size_t k = 0; k < lights; ++k) {
    const int j = m.spot_of_light[k];
    if (j < 0) continue;
    const double dx = spots[static_cast<std::size_t>(j)].at.x - predicted[k].x - m.shift.x, dy = spots[static_cast<std::size_t>(j)].at.y - predicted[k].y - m.shift.y;
    off += (dx * dx + dy * dy) / (residual * residual);
  }
  // And less one for each fair spot sitting at a light's own place in the model's arrangement, unshifted, that this way of laying it leaves out: a pattern shifted
  // to match clutter would leave the real glint, which the model placed to within a few pixels, unexplained.
  double unexplained = 0;
  for (std::size_t j = 0; j < spots.size(); ++j) {
    if (!known(spots[j].at) || spots[j].light < 0.25 * brightest) continue;
    bool taken = false;
    for (std::size_t k = 0; k < lights; ++k) taken = taken || m.spot_of_light[k] == static_cast<int>(j);
    if (taken) continue;
    for (std::size_t k = 0; k < lights; ++k) {
      if (!known(predicted[k])) continue;
      if (std::hypot(spots[j].at.x - predicted[k].x, spots[j].at.y - predicted[k].y) <= 0.1 * gate) {
        unexplained += 1.0;
        break;
      }
    }
  }
  m.score = static_cast<double>(m.strong) + 0.25 * weak - 0.25 * moved * moved - 0.5 * off - unexplained;
  m.asked = static_cast<int>(asked);
  return m;
}
}  // namespace

PatternMatch match_pattern(std::span<const Point> predicted, std::span<const PatternSpot> spots, double gate_px, double shift_weight) {
  PatternMatch best;
  if (!(gate_px > 0) || spots.empty()) return best;
  best.cost = 1e300;
  bool any = false;
  auto consider = [&](Point shift) {
    // A pattern may move as far as a few gates, but only on the word of two lights: one light's spot is within the gate of where the model has it, or it is
    // not that light's (the shift cannot be told from another spot).
    if (std::hypot(shift.x, shift.y) > 3.0 * gate_px) return;
    double raw = 0.0;
    const PatternMatch m = settle(predicted, spots, gate_px, shift_weight, shift, raw);
    if (m.matched == 0 || m.strong == 0) return;  // nothing that rests on a strong spot
    if (m.matched < 2 && raw > gate_px) return;
    // A pattern of several lights shifted by more than a quarter of the gate: two strong spots say so, one does not.
    if (m.asked >= 2 && std::hypot(m.shift.x, m.shift.y) > 0.25 * gate_px && m.strong < 2) return;
    if (!any || m.score > best.score || (m.score == best.score && m.cost < best.cost)) {
      best = m;
      any = true;
    }
  };
  consider({0.0, 0.0});
  // The shifts the pairs of a light and a spot say.
  const std::size_t lights = std::min<std::size_t>(predicted.size(), kMaxLights);
  for (std::size_t k = 0; k < lights; ++k) {
    if (!known(predicted[k])) continue;
    for (const PatternSpot& s : spots) {
      if (known(s.at)) consider({s.at.x - predicted[k].x, s.at.y - predicted[k].y});
    }
  }
  if (!any) return PatternMatch{};
  // A speck that happened to be where a light with no glint should show is not that light's: of what matched, only the spots with a fair share of the strongest's
  // light stay (a tenth of it), and, when the spots say how big they are, as wide as two fifths of the widest (a glint's reflections are alike in size, a speck is a
  // fraction of one: 1.6 to 3 px beside a glint of 10).
  double strongest = 0, widest = 0;
  for (std::size_t k = 0; k < lights; ++k) {
    const int j = best.spot_of_light[k];
    if (j < 0) continue;
    strongest = std::max(strongest, spots[static_cast<std::size_t>(j)].light);
    if (std::isfinite(spots[static_cast<std::size_t>(j)].size)) widest = std::max(widest, spots[static_cast<std::size_t>(j)].size);
  }
  double cx = 0, cy = 0;
  best.matched = 0;
  for (std::size_t k = 0; k < lights; ++k) {
    const int j = best.spot_of_light[k];
    if (j < 0) continue;
    const double size = spots[static_cast<std::size_t>(j)].size;
    if (spots[static_cast<std::size_t>(j)].light < 0.1 * strongest || (std::isfinite(size) && size < 0.4 * widest)) {
      best.spot_of_light[k] = -1;
      continue;
    }
    ++best.matched;
    cx += spots[static_cast<std::size_t>(j)].at.x;
    cy += spots[static_cast<std::size_t>(j)].at.y;
  }
  if (best.matched > 0) best.center = {cx / best.matched, cy / best.matched};
  return best;
}

}  // namespace oi
