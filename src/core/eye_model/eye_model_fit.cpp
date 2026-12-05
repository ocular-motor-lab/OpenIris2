// The eye model's joint fit (eye_model_fit.hpp).
#include "openiris/eye_model_fit.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/eye_p4.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/euler.hpp"
#include "openiris/prior_fit.hpp"
#include "openiris/stats.hpp"

namespace oi {

using Json = nlohmann::json;

namespace eye_fit {

/// The pupil's size term's prior (PLUGINS-SPEC 8.5.3), each of its parts centered on none, its width the biggest the paper saw. Hooge et al. 2021: the artefact
/// at the camera's axis is 0.055 to 0.674° per mm of pupil diameter over four participants; a pupil's decentration of x mm turns the gaze it reads by x / s
/// of the pupil's distance s from the center (about 10 mm, the cornea magnifying it 1.13): 0.674° is 0.1 mm per mm. And the artefact changes
/// with the pupil's axis off the camera's axis by a few hundredths of a degree per mm of diameter for each degree: 0.005 mm per mm per degree.
constexpr double kPupilShiftSd = 0.1;
constexpr double kPupilSlopeSd = 0.005;

Priors priors(const SettingsSnapshot& s, bool correcting) {
  HeadTolerance head = s.rig().shared.head_tolerance;
  if (!correcting) head.x = 0.0;
  return make_priors(population_of(s), head);
}

bool fit_eyes(const std::array<const FitJob*, kEyeCount>& jobs, const Priors& pr, std::array<FitEnd, kEyeCount>& outs,
                     HeadFit& head_out) {
  const EyePopulation& pop = pr.pop;
  const HeadTolerance& tol = pr.head;
  constexpr double kInf = std::numeric_limits<double>::infinity();
  std::vector<int> present;  // the eyes in the fit
  for (int e = 0; e < kEyeCount; ++e) {
    if (jobs[static_cast<std::size_t>(e)]) present.push_back(e);
  }
  if (present.empty()) return false;
  const bool both = present.size() == 2;
  // The head: x forward (the depth), y right, z down, mm; yaw, pitch, roll, deg; the eyes' distance over the radius.
  enum { kX, kY, kZ, kYaw, kPitch, kRoll, kIota, kHead };
  // One eye's own parameters, from `kHead + slot * stride`: these, then P4's, if the fit has it.
  // The globe's radius (the sclera's sphere through the limbus's ring: the cornea's and the iris's make it), the cornea's center and radius and the
  // pupil's offset behind the limbus's plane (those three over the radius): the iris, held at the fraction of the radius the eye starts with,
  // and the cornea's sphere make the limbus's plane, and the pupil is the offset behind it (EyeShape::from_cornea).
  // And the pupil's size term when the run moved the pupil's size (else held where the eye has it): the shift's (right, up) and the slope's four.
  enum { kRadius, kCorneaAt, kCorneaRadius, kPupilOffset, kReach, kKappaH, kKappaV, kGlintX, kGlintY, kShiftH, kShiftV, kSlopeHx, kSlopeHy, kSlopeVx, kSlopeVy, kOwn };
  std::size_t n_p4 = 0;
  for (const int e : present) n_p4 = std::max(n_p4, jobs[static_cast<std::size_t>(e)]->start.p4_parameters.size());
  const std::size_t stride = kOwn + n_p4;
  // The eyes' distance counts with both eyes seen, and the roll (it moves one eye up and the other down); one eye's place
  // has no more to say of them than its left and up do.
  std::vector<PriorParameter> p = {
      {.name = "x", .value = 0.0, .mean = 0.0, .width = tol.x, .step = 1e-3},
      {.name = "y", .value = 0.0, .mean = 0.0, .width = tol.y, .step = 1e-3},
      {.name = "z", .value = 0.0, .mean = 0.0, .width = tol.z, .step = 1e-3},
      {.name = "yaw", .value = 0.0, .mean = 0.0, .width = tol.yaw, .step = 1e-3},
      {.name = "pitch", .value = 0.0, .mean = 0.0, .width = tol.pitch, .step = 1e-3},
      {.name = "roll", .value = 0.0, .mean = 0.0, .width = both ? tol.roll : 0.0, .step = 1e-3},
      {.name = "eye_distance", .value = pop.eye_distance_mm() / pop.globe_radius_mm(), .mean = pop.eye_distance_mm() / pop.globe_radius_mm(),
       .width = both ? pop.eye_distance.sd * pop.radius_mm / pop.globe_radius_mm() : 0.0, .step = 1e-4}};
  struct Own {
    const FitStart* start = nullptr;
    const std::vector<Observation>* obs = nullptr;
    bool glints = false, use_glints = false, cornea = false, offset = false;
    double sigma = 0.2, side = 0.0;
    double glint_sigma = 0.2;                        // the glint's: P4's measurement when P4 is in the fit (P1 is measured as P4 is), else the pupil's
    double depth = 0.0, height = 0.0, middle = 0.0;  // where the eye's place is in the head, before the head moves it
    double iris_fraction = 0.0;                      // half the iris's width over the globe's radius: held
  };
  std::vector<Own> own(present.size());
  double mid_y = 0.0;
  for (const int e : present) mid_y += jobs[static_cast<std::size_t>(e)]->start.place.y / static_cast<double>(present.size());
  const double r0 = pop.radius_mm;  // the globe's radius the population has (its scale): the fit's parts are fractions of it
  for (std::size_t k = 0; k < present.size(); ++k) {
    const FitStart& start = jobs[static_cast<std::size_t>(present[k])]->start;
    Own& o = own[k];
    o.start = &start;
    o.obs = &jobs[static_cast<std::size_t>(present[k])]->obs;
    for (const auto& ob : *o.obs) o.glints = o.glints || ob.glint();
    // The glints count on the pupil-to-glint vector, and to measure the cornea in a grid.
    o.use_glints = o.glints && (start.vector || start.shape);
    o.cornea = start.shape && o.glints;
    o.offset = o.use_glints && !start.lights_known;
    o.side = present[k] == 0 ? -1.0 : 1.0;  // the left eye to -y, the right eye to +y
    o.depth = start.place.x;
    o.height = start.place.z;
    // One eye: its place's lateral part is its own; two: the midpoint is the pair's, the eyes' distance fills the rest.
    o.middle = both ? mid_y : start.place.y - o.side * pop.eye_distance_mm() / 2.0;
    const Eye3D& e0 = start.eye;
    const double size0 = e0.shape.pupil_distance_mm;
    // The globe it starts from: the sphere about the rest center through the limbus (the iris as the population has it and the cornea's
    // sphere), the pupil's offset behind that plane, the cornea's radius over the globe's.
    const double half_iris = std::min(0.5 * pop.iris_mm(), e0.shape.cornea_radius_mm - 0.05);
    const double limbus0 = e0.shape.cornea_offset_mm + std::sqrt(std::max(0.0, e0.shape.cornea_radius_mm * e0.shape.cornea_radius_mm - half_iris * half_iris));
    const double globe0 = std::hypot(limbus0, half_iris);
    o.iris_fraction = half_iris / globe0;
    const double distance = norm(e0.camera.position() - e0.rest_center);
    const double gain = size0 * e0.camera.lens.f / std::max(1.0, distance - size0);  // px per rad
    o.sigma = std::max(0.2, gain * 0.25 * kRadPerDeg);  // how well a target's pupil is known: 0.25° of the eye's turn, in px
    o.glint_sigma = start.with_p4() ? eye_p4::kNoisePx : o.sigma;  // with P4, P1 (the glint) is measured as P4 is
    p.push_back({.name = "radius", .value = globe0, .mean = r0, .width = start.shape ? r0 * pop.radius_sd_rel : 0.0, .step = 1e-3,
                 .lo = 5.0, .hi = 20.0});
    p.push_back({.name = "cornea_fraction", .value = e0.shape.cornea_offset_mm / globe0, .mean = pop.cornea_offset.mean,
                 .width = o.cornea ? pop.cornea_offset.sd : 0.0, .step = 1e-4});
    p.push_back({.name = "cornea_radius_fraction", .value = e0.shape.cornea_radius_mm / globe0, .mean = pop.cornea_radius.mean,
                 .width = o.cornea ? pop.cornea_radius.sd : 0.0, .step = 1e-4});
    p.push_back({.name = "pupil_offset_fraction", .value = (limbus0 - e0.shape.pupil_distance_mm) / globe0, .mean = pop.pupil_offset.mean,
                 .width = start.shape ? pop.pupil_offset.sd : 0.0, .step = 1e-4});
    p.push_back({.name = "reach_ratio", .value = e0.reach_ratio, .mean = pop.reach_ratio.mean,
                 .width = start.shape ? pop.reach_ratio.sd : 0.0, .step = 1e-4, .lo = 0.5, .hi = 1.5});
    p.push_back({.name = "kappa_h", .value = e0.kappa_h, .mean = start.kappa_h, .width = start.shape ? pop.kappa_sd_deg : 0.0, .step = 1e-3});
    p.push_back({.name = "kappa_v", .value = e0.kappa_v, .mean = pop.kappa_v_deg, .width = start.shape ? pop.kappa_sd_deg : 0.0, .step = 1e-3});
    p.push_back({.name = "glint_x", .value = start.glint_offset.x, .mean = 0.0, .width = o.offset ? kInf : 0.0, .step = 1e-2});
    p.push_back({.name = "glint_y", .value = start.glint_offset.y, .mean = 0.0, .width = o.offset ? kInf : 0.0, .step = 1e-2});
    const PupilSizeTerm& term = e0.pupil_size;
    const double shift_sd = start.pupil_term ? kPupilShiftSd : 0.0, slope_sd = start.pupil_term ? kPupilSlopeSd : 0.0;
    p.push_back({.name = "pupil_shift_h", .value = term.shift[0], .mean = 0.0, .width = shift_sd, .step = 1e-4});
    p.push_back({.name = "pupil_shift_v", .value = term.shift[1], .mean = 0.0, .width = shift_sd, .step = 1e-4});
    p.push_back({.name = "pupil_slope_hx", .value = term.slope[0][0], .mean = 0.0, .width = slope_sd, .step = 1e-5});
    p.push_back({.name = "pupil_slope_hy", .value = term.slope[0][1], .mean = 0.0, .width = slope_sd, .step = 1e-5});
    p.push_back({.name = "pupil_slope_vx", .value = term.slope[1][0], .mean = 0.0, .width = slope_sd, .step = 1e-5});
    p.push_back({.name = "pupil_slope_vy", .value = term.slope[1][1], .mean = 0.0, .width = slope_sd, .step = 1e-5});
    for (const PriorParameter& q : start.p4_parameters) p.push_back(q);
  }
  // The eyes' distance starts where the eyes start: apart as the places they come from have them (the head model in effect's, after a calibration
  // found it; a typical head's before), not the population's typical. The prior's mean is the population's.
  if (both) {
    const double apart = std::abs(jobs[static_cast<std::size_t>(present[0])]->start.place.y - jobs[static_cast<std::size_t>(present[1])]->start.place.y);
    double radius_start = 0.0;
    for (std::size_t j = 0; j < present.size(); ++j) radius_start += p[kHead + j * stride + kRadius].value / static_cast<double>(present.size());
    if (apart > 0.0 && radius_start > 0.0) p[kIota].value = apart / radius_start;
    // What a calibration knew of it is the prior (a correction's): a grid measured it, a placement hardly did.
    if (pr.eye_distance_known && radius_start > 0.0) {
      p[kIota].mean = pr.eye_distance_known->mean_mm / radius_start;
      p[kIota].width = pr.eye_distance_known->sd_mm / radius_start;
    }
  }
  // The head is not still from one target to the next. Each target has its own displacement of the head (y, z: sideways and up, mm; roll, deg), shared by the
  // eyes (they move with the head, roll lifting one as it lowers the other), with the rig's tolerance as the cap of its width (0 holds a dimension). It is told
  // from the eye's own turn by what the head does not touch: where the pupil is against the first glint, and P4 against it, the same wherever the head is; so the
  // eye the fit finds is the one those differences give, and the head's wander is a result in the record, not an error taken up into the eye. It needs the first
  // glint in every eye (without a second image a displacement and a turn are one) and more than one target. With it the data say the eye's size and where it
  // looks (kappa), and no more: the fractions that make its shape, the reach and P4's lens stay the population's.
  int n_targets = 0;
  bool wander = true;
  for (std::size_t k = 0; k < present.size(); ++k) {
    wander = wander && own[k].use_glints;
    for (const auto& ob : *own[k].obs) {
      wander = wander && ob.target >= 0;
      n_targets = std::max(n_targets, ob.target + 1);
    }
  }
  const std::array<double, 3> wander_cap = {tol.y, tol.z, both ? tol.roll : 0.0};  // mm, mm, deg
  wander = wander && n_targets > 1 && (wander_cap[0] > 0 || wander_cap[1] > 0 || wander_cap[2] > 0);
  const std::size_t kTarget0 = p.size();  // each target's y, z and roll, from here
  std::vector<char> target_seen(static_cast<std::size_t>(std::max(n_targets, 0)), 0);
  if (wander) {
    for (std::size_t k = 0; k < present.size(); ++k) {
      const std::size_t b = kHead + k * stride;
      for (const std::size_t i : {kCorneaAt, kCorneaRadius, kPupilOffset, kReach}) p[b + i].width = 0.0;
      for (std::size_t i = kOwn; i < stride; ++i) p[b + i].width = 0.0;
      for (const auto& ob : *own[k].obs) target_seen[static_cast<std::size_t>(ob.target)] = 1;
    }
    for (int t = 0; t < n_targets; ++t) {
      p.push_back({.name = "head_y", .value = 0.0, .mean = 0.0, .width = wander_cap[0], .step = 1e-3});
      p.push_back({.name = "head_z", .value = 0.0, .mean = 0.0, .width = wander_cap[1], .step = 1e-3});
      p.push_back({.name = "head_roll", .value = 0.0, .mean = 0.0, .width = wander_cap[2], .step = 1e-3});
    }
  }
  // Eye k's shape at the parameters `v`: the cornea's center and radius, the iris at its fraction of the globe's radius, and the pupil's offset.
  auto shape_at = [&](const std::vector<double>& v, std::size_t k) {
    const std::size_t b = kHead + k * stride;
    const double rr = v[b + kRadius];
    return EyeShape::from_cornea(v[b + kCorneaAt] * rr, v[b + kCorneaRadius] * rr, 2.0 * own[k].iris_fraction * rr, v[b + kPupilOffset] * rr);
  };
  // The head's pose, applied: yaw about down (+ to the right), pitch about the line between the ears (+ up), roll about forward (+ right ear down).
  // `target`: the head as that target had it, its displacement added to the head's pose; -1: the head's pose alone.
  auto eye_at = [&](const std::vector<double>& v, std::size_t k, int target = -1) {
    const Own& o = own[k];
    double radius_mean = 0.0;
    for (std::size_t j = 0; j < present.size(); ++j) radius_mean += v[kHead + j * stride + kRadius] / static_cast<double>(present.size());
    const Vec3 at{.x = o.depth, .y = o.middle + o.side * v[kIota] * radius_mean / 2.0, .z = o.height};
    const bool wandered = wander && target >= 0 && target < n_targets;
    const double* w = wandered ? &v[kTarget0 + 3 * static_cast<std::size_t>(target)] : nullptr;
    const Quaternion turn = quaternion_from_euler_zyx({.z = v[kYaw], .y = v[kPitch], .x = v[kRoll] + (w ? w[2] : 0.0)});
    const Vec3 moved = rotate(turn, at);
    const std::size_t b = kHead + k * stride;
    Eye3D m = o.start->eye;
    m.rest_center = {.x = moved.x + v[kX], .y = moved.y + v[kY] + (w ? w[0] : 0.0), .z = moved.z + v[kZ] + (w ? w[1] : 0.0)};
    m.shape = shape_at(v, k);
    m.reach_ratio = v[b + kReach];
    m.kappa_h = v[b + kKappaH];
    m.kappa_v = v[b + kKappaV];
    if (m.pupil_size.fitted()) {
      m.pupil_size.shift = {v[b + kShiftH], v[b + kShiftV]};
      m.pupil_size.slope = {{{v[b + kSlopeHx], v[b + kSlopeHy]}, {v[b + kSlopeVx], v[b + kSlopeVy]}}};
    }
    return m;
  };
  // The data's residuals in groups, in order: an observation's pupil (x, y) and, with glints, its glint (x, y). An outlier (a glint
  // that isn't the cornea's, a pupil on the wrong blob) is left out and the fit made again (`fit_with_clipping`): the pupils of an
  // eye are compared with each other, its glints with each other, and with fewer than six of a kind none is.
  struct Datum {
    std::size_t eye = 0, obs = 0;
    bool glint = false, p4 = false;
  };
  // Where a target gave P4 (and the eye can show it): the same for every evaluation, so the residuals keep their rows.
  std::vector<std::vector<char>> p4_at(present.size());  // [eye][observation]
  {
    std::vector<double> start_values;
    for (const auto& q : p) start_values.push_back(q.value);
    for (std::size_t k = 0; k < present.size(); ++k) {
      const Own& o = own[k];
      p4_at[k].assign(o.obs->size(), 0);
      if (!o.start->with_p4()) continue;
      const std::size_t b = kHead + k * stride;
      const std::vector<double> sp(start_values.begin() + static_cast<std::ptrdiff_t>(b + kOwn), start_values.begin() + static_cast<std::ptrdiff_t>(b + stride));
      const Eye3D m = eye_at(start_values, k);
      for (std::size_t j = 0; j < o.obs->size(); ++j) {
        const Observation& ob = (*o.obs)[j];
        if (!ob.p4()) continue;
        Point shown;
        if (!eye_p4::shown(pop, m, o.start->lights, pupil_axis_of(m, fick_direction(ob.h, ob.v), 0.0), sp, shown)) return false;
        p4_at[k][j] = 1;
      }
    }
  }
  std::vector<ResidualGroup> groups;
  std::vector<Datum> data;
  for (std::size_t k = 0; k < present.size(); ++k) {
    const Own& o = own[k];
    for (std::size_t j = 0; j < o.obs->size(); ++j) {
      groups.push_back({.size = 2, .set = static_cast<int>(2 * k)});
      data.push_back({k, j, false, false});
      if (o.use_glints && (*o.obs)[j].glint()) {
        groups.push_back({.size = 2, .set = static_cast<int>(2 * k + 1)});
        data.push_back({k, j, true, false});
      }
      if (p4_at[k][j]) {
        groups.push_back({.size = 2, .set = static_cast<int>(2 * present.size() + k)});
        data.push_back({k, j, false, true});
      }
    }
  }
  // An observation's residuals (up to six numbers: the pupil's, the glint's, P4's) depend on the head's and the eyes' parameters and on its own target's
  // displacement: a derivative with respect to one target's displacement moves that target's rows alone, so each observation keeps the rows it last had with what
  // they were worked out from, and works them out again only when that has changed.
  struct Rows {
    std::array<double, 3> shift{kNaN, kNaN, kNaN};
    std::array<char, 3> skip{};
    std::array<double, 6> r{};
    std::size_t n = 0;
    bool done = false;
  };
  std::vector<std::vector<Rows>> memo(present.size());
  for (std::size_t k = 0; k < present.size(); ++k) memo[k].resize(own[k].obs->size());
  std::vector<double> memo_key;  // the parameters the rows were worked out at, but for the targets' own
  auto residuals = [&](const std::vector<double>& v, const std::vector<char>& skip, std::vector<double>& r) {
    r.clear();
    if (memo_key.size() != kTarget0 || !std::equal(memo_key.begin(), memo_key.end(), v.begin())) {
      memo_key.assign(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(kTarget0));
      for (auto& eye_rows : memo) {
        for (Rows& rows : eye_rows) rows.done = false;
      }
    }
    std::size_t group = 0;
    for (std::size_t k = 0; k < present.size(); ++k) {
      const Own& o = own[k];
      const std::size_t b = kHead + k * stride;
      const Eye3D m0 = eye_at(v, k);
      if (!m0.shape.plausible() || !EyeShape::pupil_in_range(m0.shape.pupil_distance_mm, v[b + kRadius])) return false;
      const std::vector<double> sp(v.begin() + static_cast<std::ptrdiff_t>(b + kOwn), v.begin() + static_cast<std::ptrdiff_t>(b + stride));
      for (std::size_t j = 0; j < o.obs->size(); ++j) {
        const Observation& ob = (*o.obs)[j];
        const bool glint = o.use_glints && ob.glint(), p4 = p4_at[k][j];
        const std::array<char, 3> skipped = {skip[group], static_cast<char>(glint ? skip[group + 1] : 0), static_cast<char>(p4 ? skip[group + 1 + (glint ? 1 : 0)] : 0)};
        group += 1 + (glint ? 1 : 0) + (p4 ? 1 : 0);
        std::array<double, 3> shift = {0.0, 0.0, 0.0};
        if (wander) std::copy_n(v.begin() + static_cast<std::ptrdiff_t>(kTarget0 + 3 * static_cast<std::size_t>(ob.target)), 3, shift.begin());
        Rows& rows = memo[k][j];
        if (!rows.done || rows.shift != shift || rows.skip != skipped) {
          rows.done = false;
          rows.n = 0;
          const Eye3D m = wander ? eye_at(v, k, ob.target) : m0;
          const Vec3 line = fick_direction(ob.h, ob.v);
          const double w = std::sqrt(ob.weight);  // a target told apart by the pupil's size shares its one weight
          auto add = [&](double a, double c) {
            rows.r[rows.n++] = a;
            rows.r[rows.n++] = c;
          };
          if (skipped[0]) {
            add(0.0, 0.0);
          } else {
            double x = 0, y = 0;
            if (!eye_project(m, line, 0.0, ob.d, x, y)) return false;
            add((x - ob.x) / (o.sigma / w), (y - ob.y) / (o.sigma / w));
          }
          if (glint) {
            if (skipped[1]) {
              add(0.0, 0.0);
            } else {
              double gx = 0, gy = 0;
              // No cap here: the cornea's edge is for tracking; a fit's model is still being fitted, and a glint it can't explain is for the outlier rules.
              if (!nearest_glint(m, pupil_axis_of(m, line, 0.0), o.start->lights, ob.gx - v[b + kGlintX], ob.gy - v[b + kGlintY], gx, gy, false)) return false;
              add((gx + v[b + kGlintX] - ob.gx) / (o.glint_sigma / w), (gy + v[b + kGlintY] - ob.gy) / (o.glint_sigma / w));
            }
          }
          if (p4) {
            if (skipped[2]) {
              add(0.0, 0.0);
            } else {
              Point shown;
              if (!eye_p4::shown(pop, m, o.start->lights, pupil_axis_of(m, line, 0.0), sp, shown)) return false;
              add((shown.x - ob.p4x) / (eye_p4::kNoisePx / w), (shown.y - ob.p4y) / (eye_p4::kNoisePx / w));
            }
          }
          rows.shift = shift;
          rows.skip = skipped;
          rows.done = true;
        }
        r.insert(r.end(), rows.r.begin(), rows.r.begin() + static_cast<std::ptrdiff_t>(rows.n));
      }
    }
    return true;
  };
  std::vector<double> covariance;
  std::vector<ClippedGroup> dropped;
  if (!fit_with_clipping(p, groups, residuals, dropped, {}, 100, &covariance)) return false;
  // The head's wander as the fit has it: the displacements' rms over the targets, said in the record beside the tolerance that capped it.
  std::array<double, 3> wander_rms = {0.0, 0.0, 0.0};
  if (wander) {
    std::array<double, 3> ss = {0.0, 0.0, 0.0};
    int count = 0;
    for (int t = 0; t < n_targets; ++t) {
      if (!target_seen[static_cast<std::size_t>(t)]) continue;
      ++count;
      for (std::size_t d = 0; d < 3; ++d) {
        const double q = p[kTarget0 + 3 * static_cast<std::size_t>(t) + d].value;
        ss[d] += q * q;
      }
    }
    for (std::size_t d = 0; d < 3; ++d) wander_rms[d] = count > 0 ? std::sqrt(ss[d] / count) : 0.0;
  }
  std::vector<double> values;
  for (const auto& q : p) values.push_back(q.value);
  const std::size_t n = p.size();
  auto from = [&](std::size_t i) { return p[i].from_data; };
  // The head: each parameter's report, and the eyes' distance in mm.
  head_out = HeadFit{};
  if (wander) {
    int seen = 0;
    for (const char c : target_seen) seen += c;
    head_out.wander = {{"targets", seen}};
    const char* names[3] = {"y_mm", "z_mm", "roll_deg"};
    for (std::size_t d = 0; d < 3; ++d) {
      head_out.wander[names[d]] = {{"rms", wander_rms[d]}, {"tolerance", wander_cap[d]}};
    }
  }
  auto report = [&](Json& into, const char* name, double value, double prior, double width, double spread, double from_data) {
    into[name] = {{"value", value},
                  {"prior", prior},
                  {"width", std::isfinite(width) ? Json(width) : Json(nullptr)},
                  {"spread", std::isfinite(spread) ? Json(spread) : Json(nullptr)},
                  {"from_data", from_data}};
  };
  for (const int i : {kX, kY, kZ, kYaw, kPitch, kRoll}) {
    const PriorParameter& q = p[static_cast<std::size_t>(i)];
    if (!q.held()) report(head_out.priors, q.name.c_str(), q.value, q.mean, q.width, q.spread, q.from_data);
  }
  double radius_mean = 0.0;
  for (std::size_t k = 0; k < present.size(); ++k) radius_mean += values[kHead + k * stride + kRadius] / static_cast<double>(present.size());
  if (both) {
    head_out.eye_distance_mm = values[kIota] * radius_mean;
    // The eyes' distance is ι R̄: its spread from theirs, the radius's included (one scale).
    std::vector<double> g(n, 0.0), gp(n, 0.0);
    g[kIota] = radius_mean;
    for (std::size_t k = 0; k < present.size(); ++k) g[kHead + k * stride + kRadius] = values[kIota] / static_cast<double>(present.size());
    const double prior_width = std::hypot(radius_mean * p[kIota].width, values[kIota] * r0 * pop.radius_sd_rel / std::sqrt(2.0));
    const double spread = spread_of(covariance, g);
    if (prior_width > 0) {
      report(head_out.priors, "eye_distance", head_out.eye_distance_mm, pr.eye_distance_known ? pr.eye_distance_known->mean_mm : pop.eye_distance_mm(), prior_width, spread,
             std::clamp(1.0 - spread * spread / (prior_width * prior_width), 0.0, 1.0));
    }
  }
  // Each eye: what it is, in mm (a part is a fraction times the radius: its spread follows from theirs, the delta method),
  // what the data gave more than half of, and the report.
  for (std::size_t k = 0; k < present.size(); ++k) {
    const std::size_t b = kHead + k * stride;
    FitEnd& out = outs[static_cast<std::size_t>(present[k])];
    out = FitEnd{};
    for (const ClippedGroup& c : dropped) {
      const Datum& d = data[c.group];
      if (d.eye != k) continue;
      const Observation& ob = (*own[k].obs)[d.obs];
      const double sigma = (d.p4 ? eye_p4::kNoisePx : d.glint ? own[k].glint_sigma : own[k].sigma) / std::sqrt(ob.weight);
      out.rejected.push_back({{"input", d.p4 ? "p4" : d.glint ? "glint" : "pupil"}, {"h", ob.h}, {"v", ob.v}, {"off_px", c.length * sigma},
                              {"typical_px", c.median * sigma}});
    }
    out.eye = eye_at(values, k);
    out.shifts.clear();  // how far each target's wander had this eye from where the head's pose puts it
    for (int t = 0; wander && t < n_targets; ++t) out.shifts.push_back(eye_at(values, k, t).rest_center - out.eye.rest_center);
    out.p4_values.assign(values.begin() + static_cast<std::ptrdiff_t>(b + kOwn), values.begin() + static_cast<std::ptrdiff_t>(b + stride));
    out.eye.iris_px = kNaN;  // not measured here: the iris drawn at the width the eye keeps
    out.glint_offset = {values[b + kGlintX], values[b + kGlintY]};
    struct Part {
      double value = 0, prior = 0, width = 0, spread = 0, from_data = 0;
      bool moves = false;
    };
    // A part of the shape in mm (the pupil's distance, the cornea's center, its radius, the pupil's offset) is made of the shape's four
    // parameters: its spread follows from theirs (the delta method), its prior from theirs at their means.
    auto part = [&](double (*of)(const EyeShape&, double globe, double offset)) {
      Part q;
      auto value_at = [&](const std::vector<double>& v) {
        const EyeShape shape = shape_at(v, k);
        return of(shape, v[b + kRadius], v[b + kPupilOffset] * v[b + kRadius]);
      };
      q.value = value_at(values);
      std::vector<double> at_prior = values;
      for (const std::size_t i : {kRadius, kCorneaAt, kCorneaRadius, kPupilOffset}) at_prior[b + i] = p[b + i].mean;
      q.prior = value_at(at_prior);
      std::vector<double> g(n, 0.0);
      double variance = 0.0;
      for (const std::size_t i : {kRadius, kCorneaAt, kCorneaRadius, kPupilOffset}) {
        if (p[b + i].held()) continue;
        const double h = std::max(1e-6, 1e-4 * std::abs(values[b + i]));
        std::vector<double> up = values, down = values;
        up[b + i] += h;
        down[b + i] -= h;
        g[b + i] = (value_at(up) - value_at(down)) / (2 * h);
        variance += g[b + i] * g[b + i] * p[b + i].width * p[b + i].width;
      }
      q.width = std::sqrt(variance);
      q.moves = q.width > 0;
      q.spread = spread_of(covariance, g);
      q.from_data = q.moves ? std::clamp(1.0 - (q.spread * q.spread) / (q.width * q.width), 0.0, 1.0) : 0.0;
      return q;
    };
    const Part pupil = part([](const EyeShape& s, double, double) { return s.pupil_distance_mm; });
    const Part cornea_at = part([](const EyeShape& s, double, double) { return s.cornea_offset_mm; });
    const Part cornea_radius = part([](const EyeShape& s, double, double) { return s.cornea_radius_mm; });
    const Part offset = part([](const EyeShape&, double, double pupil_offset) { return pupil_offset; });
    out.fitted = Json::array();
    if ((from(kY) + from(kZ)) / 2 > 0.5) out.fitted.push_back("center");
    if (from(kX) > 0.5) out.fitted.push_back("depth");
    if (pupil.from_data > 0.5) out.fitted.push_back("pupil_distance");
    if (cornea_at.from_data > 0.5) out.fitted.push_back("cornea");
    if (from(b + kReach) > 0.5) out.fitted.push_back("reach_ratio");
    if ((from(b + kKappaH) + from(b + kKappaV)) / 2 > 0.5) out.fitted.push_back("kappa");
    if (own[k].start->pupil_term && (from(b + kShiftH) + from(b + kShiftV)) / 2 > 0.5) out.fitted.push_back("pupil_size");
    out.priors = Json::object();
    for (const std::size_t i : {kReach, kKappaH, kKappaV, kGlintX, kGlintY, kShiftH, kShiftV, kSlopeHx, kSlopeHy, kSlopeVx, kSlopeVy}) {
      const PriorParameter& q = p[b + i];
      if (!q.held()) report(out.priors, q.name.c_str(), q.value, q.mean, q.width, q.spread, q.from_data);
    }
    for (std::size_t i = kOwn; i < stride; ++i) {  // P4's
      const PriorParameter& q = p[b + i];
      if (!q.held()) report(out.priors, q.name.c_str(), q.value, q.mean, q.width, q.spread, q.from_data);
    }
    // In mm, what people read (the fractions are the population's; the radius is the globe's, the sclera's).
    if (!p[b + kRadius].held()) {
      const PriorParameter& q = p[b + kRadius];
      report(out.priors, "radius", q.value, q.mean, q.width, q.spread, q.from_data);
    }
    if (pupil.moves) report(out.priors, "pupil_distance", pupil.value, pupil.prior, pupil.width, pupil.spread, pupil.from_data);
    if (cornea_at.moves) report(out.priors, "cornea", cornea_at.value, cornea_at.prior, cornea_at.width, cornea_at.spread, cornea_at.from_data);
    if (cornea_radius.moves) {
      report(out.priors, "cornea_radius", cornea_radius.value, cornea_radius.prior, cornea_radius.width, cornea_radius.spread,
             cornea_radius.from_data);
    }
    if (offset.moves) report(out.priors, "pupil_offset", offset.value, offset.prior, offset.width, offset.spread, offset.from_data);
  }
  return true;
}

bool fit_jobs(std::array<EyeJob, kEyeCount>& jobs, const Priors& pr, const Pose& head, double distance, HeadFit& head_fit) {
  bool any = false;
  for (int pass = 0; pass < 4; ++pass) {
    std::array<const FitJob*, kEyeCount> in{};
    for (int e = 0; e < kEyeCount; ++e) {
      EyeJob& j = jobs[static_cast<std::size_t>(e)];
      if (!j.active) continue;
      if (pass > 0) aim(j.obs, j.here, distance, head);
      in[static_cast<std::size_t>(e)] = &j;
    }
    std::array<FitEnd, kEyeCount> ends;
    HeadFit fitted;
    if (!fit_eyes(in, pr, ends, fitted)) break;
    any = true;
    head_fit = std::move(fitted);
    double moved = 0.0;
    for (int e = 0; e < kEyeCount; ++e) {
      EyeJob& j = jobs[static_cast<std::size_t>(e)];
      if (!j.active) continue;
      j.end = std::move(ends[static_cast<std::size_t>(e)]);
      const Vec3 at = head(j.end.eye.rest_center);
      moved = std::max(moved, norm(at - j.here));
      j.here = at;
      j.start.eye = j.end.eye;
    }
    if (moved < 0.02) break;  // mm: settled
  }
  for (auto& j : jobs) j.placed = j.active && any;
  return any;
}

bool gaze_of(const Eye3D& eye, const std::vector<Vec3>& lights, bool glints, const Point& offset, double px,
                    double py, double gx, double gy, double diameter_mm, Vec3& axis) {
  if (glints) {
    if (!std::isfinite(gx)) return false;
    double cx = px, cy = py;  // the pupil's size term (the glint isn't moved by it) taken off the pupil of the vector
    if (!eye_pupil_without_size_term(eye, px, py, diameter_mm, cx, cy)) cx = px, cy = py;
    return pupil_axis_from_vector(eye, lights, cx, cy, gx - offset.x, gy - offset.y, axis);
  }
  return eye_pupil_axis(eye, px, py, diameter_mm, axis);
}

Camera camera_for(const EyeView& view, const Pose& head) { return view.rig_camera.in(inverse(head)); }

std::vector<Vec3> lights_for(const Rig& rig, int eye, const EyeView& view, const Pose& head, const Camera& camera) {
  std::vector<Vec3> lights;
  const Pose head_from_rig = inverse(head);
  for (const RigLight& l : reaching_lights(rig.camera(view.camera).lights, eye)) lights.push_back(head_from_rig(Vec3{.x = l.x, .y = l.y, .z = l.z}));
  return lights_or_camera(std::move(lights), camera);
}

bool model_in_effect(const std::shared_ptr<const Model>& current, int e, Eye3D& eye, bool& glints) {
  if (!current || !current->values.contains(eye_key(e))) return false;
  const Json& v = current->values[eye_key(e)];
  glints = v.value("input", "pupil") == "pupil-glint";
  return eye_3d_from_model(v, eye);
}

Json eye_values(const Eye3D& eye, const std::vector<Vec3>& lights, const Point& glint_offset, bool glints,
                const Json& fitted, const Json& priors, const EyeCorners& corners, const Json& rejected) {
  Json v = eye_3d_json(eye);
  v["lids"] = eye_corners_json(corners);
  v["glint_offset_px"] = {glint_offset.x, glint_offset.y};  // the fit's, whoever reads the glints: the pupil-to-glint vector, P1 with P4
  Json at = Json::array();
  for (const Vec3& l : lights) at.push_back({l.x, l.y, l.z});
  v["lights_mm"] = at;
  v["input"] = glints ? "pupil-glint" : "pupil";
  v["fitted"] = fitted;
  if (!priors.empty()) v["priors"] = priors;
  if (rejected.is_array() && !rejected.empty()) v["rejected"] = rejected;
  return v;
}

std::vector<std::pair<double, double>> gaze_at(const Eye3D& eye, const std::vector<Vec3>& lights, bool glints,
                                                      const Point& offset, const std::vector<Observation>& obs) {
  std::vector<std::pair<double, double>> out;
  for (const auto& o : obs) {
    Vec3 axis;
    if (!gaze_of(eye, lights, glints, offset, o.x, o.y, o.gx, o.gy, o.d, axis)) {
      out.emplace_back(kNaN, kNaN);
      continue;
    }
    const Target t = fick_of(line_of_sight(axis, eye.kappa_h, eye.kappa_v, 0.0, eye.primary_pitch_deg));
    out.emplace_back(t.h, t.v);
  }
  return out;
}

void turn_into_head(std::vector<Observation>& obs, const Pose& head) {
  for (auto& o : obs) {
    const Target t = turned_into({o.h, o.v}, head);
    o.h = t.h;
    o.v = t.v;
  }
}

void aim(std::vector<Observation>& obs, const Vec3& place, double distance, const Pose& head) {
  for (auto& o : obs) {
    const Target t = target_in_head(o.at, place, distance, head);
    o.h = t.h;
    o.v = t.v;
  }
}

Priors make_priors(const EyePopulation& pop, const HeadTolerance& head) {
  const double half = pop.eye_distance_mm() / 2.0;
  Priors pr;
  pr.pop = pop;
  pr.head = head;
  pr.depth = std::hypot(head.x, half * head.yaw * kRadPerDeg);                       // yaw: one eye nearer, the other farther
  pr.left = std::hypot(head.y, pop.eye_distance.sd * pop.radius_mm / 2.0);           // the eyes' distance: each eye's share
  pr.up = std::hypot(head.z, half * head.roll * kRadPerDeg);                         // roll: one eye up, the other down
  return pr;
}

}  // namespace eye_fit

}  // namespace oi
