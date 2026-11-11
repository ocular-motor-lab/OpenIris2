// Varjo's axes to OpenIris's, and the frames' record (see varjo.hpp).
#include <algorithm>
#include <cmath>
#include <numbers>

#include "openiris/head_angles.hpp"
#include "varjo.hpp"

namespace oi::varjo {

namespace {

constexpr double kDeg = 180.0 / std::numbers::pi;

using M3 = std::array<std::array<double, 3>, 3>;  // [row][column]

// Varjo's axes in OpenIris's: forward = -z, left = -x, up = y. C maps Varjo coordinates to
// OpenIris's (a proper rotation: det C = 1).
constexpr M3 kC{{{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}}};

M3 mul(const M3& a, const M3& b) {
  M3 r{};
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) {
      double s = 0;
      for (int k = 0; k < 3; ++k) s += a[i][k] * b[k][j];
      r[i][j] = s;
    }
  }
  return r;
}

M3 transpose(const M3& a) {
  M3 r{};
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) r[i][j] = a[j][i];
  }
  return r;
}

M3 matrix_of(const Quaternion& q) {
  const double w = q.w, x = q.x, y = q.y, z = q.z;
  return M3{{{1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)},
             {2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)},
             {2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)}}};
}

// A rotation matrix's quaternion, w >= 0 (Shepperd's method: the largest of the four first).
Quaternion quaternion_of(const M3& r) {
  const double tr = r[0][0] + r[1][1] + r[2][2];
  Quaternion q;
  if (tr > 0) {
    const double s = std::sqrt(tr + 1.0) * 2;
    q = {.w = 0.25 * s, .x = (r[2][1] - r[1][2]) / s, .y = (r[0][2] - r[2][0]) / s, .z = (r[1][0] - r[0][1]) / s};
  } else if (r[0][0] > r[1][1] && r[0][0] > r[2][2]) {
    const double s = std::sqrt(1.0 + r[0][0] - r[1][1] - r[2][2]) * 2;
    q = {.w = (r[2][1] - r[1][2]) / s, .x = 0.25 * s, .y = (r[0][1] + r[1][0]) / s, .z = (r[0][2] + r[2][0]) / s};
  } else if (r[1][1] > r[2][2]) {
    const double s = std::sqrt(1.0 + r[1][1] - r[0][0] - r[2][2]) * 2;
    q = {.w = (r[0][2] - r[2][0]) / s, .x = (r[0][1] + r[1][0]) / s, .y = 0.25 * s, .z = (r[1][2] + r[2][1]) / s};
  } else {
    const double s = std::sqrt(1.0 + r[2][2] - r[0][0] - r[1][1]) * 2;
    q = {.w = (r[1][0] - r[0][1]) / s, .x = (r[0][2] + r[2][0]) / s, .y = (r[1][2] + r[2][1]) / s, .z = 0.25 * s};
  }
  if (q.w < 0) q = {.w = -q.w, .x = -q.x, .y = -q.y, .z = -q.z};
  const double n = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
  return {.w = q.w / n, .x = q.x / n, .y = q.y / n, .z = q.z / n};
}

// Right-hand angles about z, then y, then x (R = Rz Ry Rx: quaternion_from_euler_zyx's), deg.
Euler euler_zyx_of(const M3& r) {
  return {.z = std::atan2(r[1][0], r[0][0]) * kDeg,
          .y = std::asin(std::clamp(-r[2][0], -1.0, 1.0)) * kDeg,
          .x = std::atan2(r[2][1], r[2][2]) * kDeg};
}

}  // namespace

HeadPose head_pose_from_varjo(const double (&m)[16]) {
  M3 rv{};
  for (int row = 0; row < 3; ++row) {
    for (int col = 0; col < 3; ++col) rv[row][col] = m[col * 4 + row];  // column-major
  }
  const M3 r = mul(mul(kC, rv), transpose(kC));
  HeadPose p;
  p.orientation = quaternion_of(r);
  p.euler = euler_zyx_of(r);
  const double t[3] = {m[12], m[13], m[14]};
  p.position = {.x = -t[2] * 1000.0, .y = -t[0] * 1000.0, .z = t[1] * 1000.0};
  return p;
}

void varjo_matrix_from_head(const Quaternion& orientation, const Vec3& position_mm, double (&m)[16]) {
  const M3 rv = mul(mul(transpose(kC), matrix_of(orientation)), kC);
  for (int row = 0; row < 4; ++row) {
    for (int col = 0; col < 4; ++col) m[col * 4 + row] = (row < 3 && col < 3) ? rv[row][col] : (row == col ? 1.0 : 0.0);
  }
  // Varjo's x right = -left, y up = up, z back = -forward; meters.
  m[12] = -position_mm.y / 1000.0;
  m[13] = position_mm.z / 1000.0;
  m[14] = -position_mm.x / 1000.0;
}

Vec3 head_direction_from_varjo_gaze(const double (&f)[3]) {
  const double n = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
  if (!(n > 0)) return {};
  return {.x = f[2] / n, .y = -f[0] / n, .z = f[1] / n};
}

void varjo_gaze_from_head_direction(const Vec3& d, double (&f)[3]) {
  f[0] = -d.y;
  f[1] = d.z;
  f[2] = d.x;
}

void fick_angles(const Vec3& d, double& h_deg, double& v_deg) {
  h_deg = std::atan2(-d.y, d.x) * kDeg;
  v_deg = std::atan2(d.z, std::hypot(d.x, d.y)) * kDeg;
}

// ---------------------------------------------------------------------------------------------

void FrameRecord::reset() { run_.fetch_add(1, std::memory_order_acq_rel); }

void FrameRecord::put_pose(std::uint64_t frame_number, double time, const HeadPose& pose) {
  PoseSlot& s = poses_[frame_number % kPoses];
  const std::uint64_t seq = s.seq.load(std::memory_order_relaxed);
  s.seq.store(seq + 1, std::memory_order_relaxed);
  std::atomic_thread_fence(std::memory_order_release);
  const double values[kPoseValues] = {pose.orientation.w, pose.orientation.x, pose.orientation.y, pose.orientation.z,
                                      pose.euler.z,       pose.euler.y,       pose.euler.x,       pose.position.x,
                                      pose.position.y,    pose.position.z};
  for (int i = 0; i < kPoseValues; ++i) s.v[static_cast<std::size_t>(i)].store(values[i], std::memory_order_relaxed);
  s.frame.store(frame_number, std::memory_order_relaxed);
  s.time.store(time, std::memory_order_relaxed);
  s.run.store(run_.load(std::memory_order_relaxed), std::memory_order_relaxed);
  s.seq.store(seq + 2, std::memory_order_release);
}

bool FrameRecord::pose(std::uint64_t frame_number, double time, HeadPose& out) const {
  const PoseSlot& s = poses_[frame_number % kPoses];
  const std::uint64_t before = s.seq.load(std::memory_order_acquire);
  if (before & 1) return false;
  double v[kPoseValues];
  for (int i = 0; i < kPoseValues; ++i) v[i] = s.v[static_cast<std::size_t>(i)].load(std::memory_order_relaxed);
  const std::uint64_t frame = s.frame.load(std::memory_order_relaxed);
  const double t = s.time.load(std::memory_order_relaxed);
  const std::uint64_t run = s.run.load(std::memory_order_relaxed);
  std::atomic_thread_fence(std::memory_order_acquire);
  if (s.seq.load(std::memory_order_relaxed) != before) return false;  // written meanwhile
  if (before == 0 || frame != frame_number || t != time || run != run_.load(std::memory_order_acquire)) return false;
  out.orientation = {.w = v[0], .x = v[1], .y = v[2], .z = v[3]};
  out.euler = {.z = v[4], .y = v[5], .x = v[6]};
  out.position = {.x = v[7], .y = v[8], .z = v[9]};
  return true;
}

void FrameRecord::put_gaze(const GazeSample& g) {
  const std::uint64_t n = gaze_count_.load(std::memory_order_relaxed);
  GazeSlot& s = gazes_[n % kGazes];
  const std::uint64_t seq = s.seq.load(std::memory_order_relaxed);
  s.seq.store(seq + 1, std::memory_order_relaxed);
  std::atomic_thread_fence(std::memory_order_release);
  s.v[0].store(g.time, std::memory_order_relaxed);
  for (int e = 0; e < 2; ++e) {
    const EyeSample& x = g.eyes[static_cast<std::size_t>(e)];
    const double values[6] = {static_cast<double>(x.status), x.direction.x, x.direction.y, x.direction.z, x.pupil_mm,
                              x.openness};
    for (int i = 0; i < 6; ++i) s.v[static_cast<std::size_t>(1 + 6 * e + i)].store(values[i], std::memory_order_relaxed);
  }
  s.run.store(run_.load(std::memory_order_relaxed), std::memory_order_relaxed);
  s.seq.store(seq + 2, std::memory_order_release);
  gaze_count_.store(n + 1, std::memory_order_release);
}

bool FrameRecord::read_gaze(int slot, GazeSample& out) const {
  const GazeSlot& s = gazes_[static_cast<std::size_t>(slot)];
  const std::uint64_t before = s.seq.load(std::memory_order_acquire);
  if (before == 0 || (before & 1)) return false;
  double v[kGazeValues];
  for (int i = 0; i < kGazeValues; ++i) v[i] = s.v[static_cast<std::size_t>(i)].load(std::memory_order_relaxed);
  const std::uint64_t run = s.run.load(std::memory_order_relaxed);
  std::atomic_thread_fence(std::memory_order_acquire);
  if (s.seq.load(std::memory_order_relaxed) != before || run != run_.load(std::memory_order_acquire)) return false;
  out.time = v[0];
  for (int e = 0; e < 2; ++e) {
    EyeSample& x = out.eyes[static_cast<std::size_t>(e)];
    const double* p = v + 1 + 6 * e;
    x.status = static_cast<int>(p[0]);
    x.direction = {.x = p[1], .y = p[2], .z = p[3]};
    x.pupil_mm = p[4];
    x.openness = p[5];
  }
  return true;
}

bool FrameRecord::gaze_near(double time, double tolerance, GazeSample& out) const {
  // From the newest back: the samples come in time order, so stop once they're too early.
  const std::uint64_t count = gaze_count_.load(std::memory_order_acquire);
  const std::uint64_t oldest = count > kGazes - 1 ? count - (kGazes - 1) : 0;  // the slot being written is skipped
  double best = tolerance;
  bool found = false;
  for (std::uint64_t n = count; n-- > oldest;) {
    GazeSample g;
    if (!read_gaze(static_cast<int>(n % kGazes), g)) continue;
    const double d = std::abs(g.time - time);
    if (d <= best) {
      best = d;
      out = g;
      found = true;
    }
    if (g.time < time - tolerance) break;
  }
  return found;
}

FrameRecord& frame_record() {
  static FrameRecord record;
  return record;
}

}  // namespace oi::varjo
