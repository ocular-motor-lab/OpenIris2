// Rendered eyes (docs/spec/RENDERED-EYE-SPEC.md): Le Grand's eye, a procedural iris, eyelids and
// lashes, seen by a pinhole camera under infrared LEDs, ray traced on the CPU.
#include "openiris/rendered_eye.hpp"
#include "openiris/eye_model.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <numbers>
#include <thread>
#include <vector>

#include "openiris/clock.hpp"
#include "openiris/euler.hpp"
#include "openiris/eye_places.hpp"
#include "openiris/rig.hpp"
#include "openiris/mix.hpp"
#include "openiris/settings.hpp"
#include "openiris/simulated_subject.hpp"

namespace oi {

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

// ---- Vectors and rotations ----

struct V3 {
  double x = 0, y = 0, z = 0;
  bool operator==(const V3&) const = default;
};
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator-(V3 a) { return {-a.x, -a.y, -a.z}; }
inline V3 operator*(double s, V3 a) { return {s * a.x, s * a.y, s * a.z}; }
inline double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double norm(V3 a) { return std::sqrt(dot(a, a)); }
inline V3 normalize(V3 a) {
  const double n = norm(a);
  return n > 0 ? (1.0 / n) * a : a;
}
inline double sq(double x) { return x * x; }
inline double smoothstep(double e0, double e1, double x) {
  const double t = std::clamp((x - e0) / (e1 - e0), 0.0, 1.0);
  return t * t * (3.0 - 2.0 * t);
}

/// A rotation matrix, row-major: v' = m · v.
struct M3 {
  double m[3][3]{};
  bool operator==(const M3&) const = default;
  V3 operator*(V3 v) const {
    return {m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z, m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
            m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z};
  }
  M3 operator*(const M3& b) const {
    M3 r;
    for (int i = 0; i < 3; ++i) {
      for (int j = 0; j < 3; ++j) r.m[i][j] = m[i][0] * b.m[0][j] + m[i][1] * b.m[1][j] + m[i][2] * b.m[2][j];
    }
    return r;
  }
  [[nodiscard]] M3 t() const {
    M3 r;
    for (int i = 0; i < 3; ++i) {
      for (int j = 0; j < 3; ++j) r.m[i][j] = m[j][i];
    }
    return r;
  }
};

// Right-handed rotations by `a` radians.
M3 rot_x(double a) {
  const double c = std::cos(a), s = std::sin(a);
  return M3{{{1, 0, 0}, {0, c, -s}, {0, s, c}}};
}
M3 rot_y(double a) {
  const double c = std::cos(a), s = std::sin(a);
  return M3{{{c, 0, s}, {0, 1, 0}, {-s, 0, c}}};
}
M3 rot_z(double a) {
  const double c = std::cos(a), s = std::sin(a);
  return M3{{{c, -s, 0}, {s, c, 0}, {0, 0, 1}}};
}
/// Rotation by `a` radians about the unit axis n (Rodrigues).
M3 axis_angle(V3 n, double a) {
  const double c = std::cos(a), s = std::sin(a), k = 1.0 - c;
  return M3{{{c + k * n.x * n.x, k * n.x * n.y - s * n.z, k * n.x * n.z + s * n.y},
             {k * n.y * n.x + s * n.z, c + k * n.y * n.y, k * n.y * n.z - s * n.x},
             {k * n.z * n.x - s * n.y, k * n.z * n.y + s * n.x, c + k * n.z * n.z}}};
}

/// The unit vector of a Fick direction (deg, h + to the subject's right, v up), head frame (x forward, y right, z down).
V3 fick_dir(double h_deg, double v_deg) {
  const double ch = std::cos(h_deg * kRadPerDeg), sh = std::sin(h_deg * kRadPerDeg);
  const double cv = std::cos(v_deg * kRadPerDeg), sv = std::sin(v_deg * kRadPerDeg);
  return {cv * ch, cv * sh, -sv};
}
/// Fick angles (deg) → rotation: Rz(h) Ry(v) Rx(t), as fick_quaternion() in eye_model.hpp.
M3 fick_matrix(double h_deg, double v_deg, double t_deg) {
  return rot_z(h_deg * kRadPerDeg) * rot_y(v_deg * kRadPerDeg) * rot_x(t_deg * kRadPerDeg);
}

Quaternion to_quaternion(const M3& r) {
  const auto& m = r.m;
  const double tr = m[0][0] + m[1][1] + m[2][2];
  Quaternion q;
  if (tr > 0) {
    const double s = std::sqrt(tr + 1.0) * 2;
    q = {0.25 * s, (m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s};
  } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
    const double s = std::sqrt(1.0 + m[0][0] - m[1][1] - m[2][2]) * 2;
    q = {(m[2][1] - m[1][2]) / s, 0.25 * s, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s};
  } else if (m[1][1] > m[2][2]) {
    const double s = std::sqrt(1.0 + m[1][1] - m[0][0] - m[2][2]) * 2;
    q = {(m[0][2] - m[2][0]) / s, (m[0][1] + m[1][0]) / s, 0.25 * s, (m[1][2] + m[2][1]) / s};
  } else {
    const double s = std::sqrt(1.0 + m[2][2] - m[0][0] - m[1][1]) * 2;
    q = {(m[1][0] - m[0][1]) / s, (m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, 0.25 * s};
  }
  if (q.w < 0) q = {-q.w, -q.x, -q.y, -q.z};
  return q;
}

// ---- Deterministic random numbers (the same on every platform and compiler) ----

double unit(std::uint64_t key) { return static_cast<double>(mix(key) >> 11) * 0x1.0p-53; }

struct Rng {
  std::uint64_t state;
  double next() {
    state += 0x9E3779B97F4A7C15ULL;
    return unit(state);
  }
  double range(double a, double b) { return a + (b - a) * next(); }
  double normal() {
    const double u1 = std::max(next(), 1e-300), u2 = next();
    return std::sqrt(-2.0 * std::log(u1)) * std::cos(kTwoPi * u2);
  }
};

/// Where the skin's and the sclera's noise is looked up for a point of the head's or the eye's frame: on its own
/// (forward, left, up) coordinates, as every picture the renderer has drawn since its first: the textures are
/// laid out on the face as they always were (a noise has no axes of its own), so the pictures stay the same,
/// byte for byte, whatever the frame is called.
V3 texture_at(V3 p) { return {p.x, -p.y, -p.z}; }

/// Value noise in 3D, about −1..1, smooth at the scale of 1 unit.
double value_noise(V3 p, std::uint64_t seed) {
  const double fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z);
  const auto ix = static_cast<std::int64_t>(fx), iy = static_cast<std::int64_t>(fy), iz = static_cast<std::int64_t>(fz);
  const double tx = smoothstep(0, 1, p.x - fx), ty = smoothstep(0, 1, p.y - fy), tz = smoothstep(0, 1, p.z - fz);
  auto at = [&](std::int64_t x, std::int64_t y, std::int64_t z) {
    const auto k = static_cast<std::uint64_t>(x) * 0x9E3779B1ULL ^ static_cast<std::uint64_t>(y) * 0x85EBCA77ULL ^
                   static_cast<std::uint64_t>(z) * 0xC2B2AE3DULL ^ seed * 0x27D4EB2FULL;
    return unit(k) * 2.0 - 1.0;
  };
  auto lerp = [](double a, double b, double t) { return a + (b - a) * t; };
  const double c00 = lerp(at(ix, iy, iz), at(ix + 1, iy, iz), tx);
  const double c10 = lerp(at(ix, iy + 1, iz), at(ix + 1, iy + 1, iz), tx);
  const double c01 = lerp(at(ix, iy, iz + 1), at(ix + 1, iy, iz + 1), tx);
  const double c11 = lerp(at(ix, iy + 1, iz + 1), at(ix + 1, iy + 1, iz + 1), tx);
  return lerp(lerp(c00, c10, ty), lerp(c01, c11, ty), tz);
}

// A table of standard normal noise for the sensor.
constexpr std::size_t kNoiseSize = 1u << 20;
const std::vector<float>& noise_table() {
  static const std::vector<float> table = [] {
    std::vector<float> t(kNoiseSize);
    Rng rng{271828};
    for (auto& x : t) x = static_cast<float>(rng.normal());
    return t;
  }();
  return table;
}

// ---- Le Grand's full theoretical eye, in the optical frame (RENDERED-EYE-SPEC 2) ----
// x along the optical axis, origin at the center of rotation, 13.5 mm behind the corneal apex.

constexpr double kNCornea = 1.3771, kNAqueous = 1.3374, kNVitreous = 1.336, kNTear = 1.336;
// The lens's two indices are the eye's (EyeSurfaces::n_lens and n_cortex): the lens reflects at its surfaces, its cortex, whose index is lower
// than the uniform lens's (the index that gives a uniform lens the real one's power); Le Grand's: 1.42 and Gullstrand's exact eye's 1.386. So P3
// and P4 are about 1/80 of P1, as on real eyes ("about 100 times dimmer"), not 1/28.

/// Unpolarized Fresnel reflectance at a surface between indices n1 (incoming side) and n2, for a
/// ray making the angle whose cosine is ci with the normal.
double fresnel(double ci, double n1, double n2) {
  const double eta = n1 / n2;
  const double s2 = eta * eta * (1.0 - ci * ci);
  if (s2 >= 1.0) return 1.0;
  const double ct = std::sqrt(1.0 - s2);
  const double rs = (eta * ci - ct) / (eta * ci + ct);
  const double rp = (ci - eta * ct) / (ci + eta * ct);
  return 0.5 * (rs * rs + rp * rp);
}

// Gray levels: the irradiance an LED gives at the eye's center when led_power is 1, so that the
// sclera (albedo 0.74) facing it is about 190.
constexpr double kE0 = 255.0;
constexpr double kAmbient = 0.12;  // light scattered around the goggles or the room

constexpr double kAlbedoSkin = 0.50, kAlbedoLimbus = 0.30,
                 kAlbedoCanthus = 0.22, kAlbedoLash = 0.12;

// Which surface a ray ends on (the low 4 bits of a sample's id); higher bits: which LED reflections. The head's: the face's plane past the
// lids' sphere (kFace), the sphere (kSkin), and the plane where it cuts the sphere (kJoin), one skin with both: no edge between it and either.
enum Category : std::uint64_t { kFace = 1, kSkin = 2, kJoin = 3, kCanthus = 4, kSclera = 5, kLimbus = 6, kIris = 7, kPupil = 8 };
constexpr std::uint64_t kCategoryMask = 15;
constexpr int kReflectionBit = 4;  // the first of the ids' bits for the LEDs' reflections: five to a light

// ---- Ray–surface helpers ----

/// The nearest positive root of the ray o + t d (d unit) on a sphere around (cx, 0, 0).
bool nearest_root(V3 o, V3 d, double cx, double r, double& t) {
  const V3 oc{o.x - cx, o.y, o.z};
  const double b = dot(oc, d);
  const double disc = b * b - (dot(oc, oc) - r * r);
  if (disc < 0) return false;
  const double s = std::sqrt(disc);
  constexpr double kEps = 1e-9;
  if (-b - s > kEps) {
    t = -b - s;
    return true;
  }
  if (-b + s > kEps) {
    t = -b + s;
    return true;
  }
  return false;
}
/// The far root: leaving a sphere from inside.
bool far_root(V3 o, V3 d, double cx, double r, double& t) {
  const V3 oc{o.x - cx, o.y, o.z};
  const double b = dot(oc, d);
  const double disc = b * b - (dot(oc, oc) - r * r);
  if (disc < 0) return false;
  t = -b + std::sqrt(disc);
  return t > 1e-9;
}
/// Refraction of the unit direction d at a surface with unit normal n facing the incoming ray,
/// eta = n_from / n_to. Gives the unpolarized Fresnel reflectance R. False: total internal reflection.
bool refract(V3 d, V3 n, double eta, V3& out, double& R) {
  const double ci = -dot(d, n);
  const double s2 = eta * eta * (1.0 - ci * ci);
  if (s2 >= 1.0) {
    R = 1.0;
    return false;
  }
  const double ct = std::sqrt(1.0 - s2);
  out = eta * d + (eta * ci - ct) * n;
  const double rs = (eta * ci - ct) / (eta * ci + ct);
  const double rp = (ci - eta * ct) / (ci + eta * ct);
  R = 0.5 * (rs * rs + rp * rp);
  return true;
}
inline V3 reflect(V3 d, V3 n) { return d - (2.0 * dot(d, n)) * n; }

// ---- The iris (RENDERED-EYE-SPEC 3) ----

struct IrisTexture {
  static constexpr int kAngles = 2048;
  static constexpr int kRadii = 256;
  std::vector<float> v;  // albedo, [radius][angle]
  float mean = 0.5f;     // its mean albedo: what a look's contrast is about

  /// θ in radians (any), ρ from 0 (pupil's edge) to 1 (root).
  [[nodiscard]] double at(double theta, double rho) const {
    double a = theta / kTwoPi * kAngles;
    a -= std::floor(a / kAngles) * kAngles;
    const double r = std::clamp(rho, 0.0, 1.0) * (kRadii - 1);
    int a0 = static_cast<int>(a);
    const double fa = a - a0;
    a0 %= kAngles;
    const int a1 = (a0 + 1) % kAngles;
    const int r0 = std::min(static_cast<int>(r), kRadii - 1);
    const int r1 = std::min(r0 + 1, kRadii - 1);
    const double fr = r - r0;
    const float* row0 = &v[static_cast<std::size_t>(r0) * kAngles];
    const float* row1 = &v[static_cast<std::size_t>(r1) * kAngles];
    const double top = row0[a0] + (row0[a1] - row0[a0]) * fa;
    const double bottom = row1[a0] + (row1[a1] - row1[a0]) * fa;
    return top + (bottom - top) * fr;
  }
};

IrisTexture make_iris(std::uint64_t seed) {
  constexpr int NA = IrisTexture::kAngles, NR = IrisTexture::kRadii;
  constexpr double dA = kTwoPi / NA;
  std::vector<double> f(static_cast<std::size_t>(NA) * NR, 0.0);
  auto cell = [&](int a, int r) -> double& {
    a = ((a % NA) + NA) % NA;
    return f[static_cast<std::size_t>(r) * NA + static_cast<std::size_t>(a)];
  };
  auto rho_of = [](int r) { return static_cast<double>(r) / (NR - 1); };
  auto wrap = [](double d) { return d - kTwoPi * std::floor((d + kPi) / kTwoPi); };
  Rng rng{seed * 7919 + 17};

  // Base albedo with slow variations around the iris, and the collarette's position.
  const double s1 = rng.range(0, kTwoPi), s2 = rng.range(0, kTwoPi), s3 = rng.range(0, kTwoPi);
  const double z1 = rng.range(0, kTwoPi), z2 = rng.range(0, kTwoPi), z3 = rng.range(0, kTwoPi);
  const double collarette = rng.range(0.30, 0.36);
  auto collarette_at = [&](double th) {
    return collarette + 0.035 * std::sin(7 * th + z1) + 0.02 * std::sin(13 * th + z2) + 0.012 * std::sin(23 * th + z3);
  };
  for (int a = 0; a < NA; ++a) {
    const double th = a * dA;
    const double sector = 0.03 * std::sin(th + s1) + 0.02 * std::sin(2 * th + s2) + 0.015 * std::sin(5 * th + s3);
    const double rc = collarette_at(th);
    for (int r = 0; r < NR; ++r) {
      const double rho = rho_of(r);
      const double d = rho - rc;
      double v = 0.40 + sector;
      v += 0.02 * (1.0 - smoothstep(rc - 0.04, rc + 0.02, rho));          // the pupillary zone, a little paler
      v += 0.05 * std::exp(-d * d / (2 * sq(0.02)));                       // the collarette's ridge
      v -= 0.04 * std::exp(-sq(d - 0.06) / (2 * sq(0.03)));                // and the band beyond it
      v -= 0.10 * smoothstep(0.80, 1.0, rho);                              // the darker periphery
      cell(a, r) = v;
    }
  }
  // Radial fibers.
  for (int k = 0; k < 300; ++k) {
    const double th0 = rng.range(0, kTwoPi);
    const double amp = rng.range(-0.06, 0.09);
    const double sigma = rng.range(0.6, 1.4) * kRadPerDeg;
    const double wig = rng.range(0, 2.5) * kRadPerDeg, freq = rng.range(0.5, 2.0), ph = rng.range(0, kTwoPi);
    const double r0 = rng.range(0.0, 0.4), r1 = rng.range(0.6, 1.0);
    const int span = static_cast<int>(std::ceil(3 * sigma / dA));
    for (int r = static_cast<int>(r0 * (NR - 1)); r <= static_cast<int>(r1 * (NR - 1)); ++r) {
      const double rho = rho_of(r);
      const double env = std::sqrt(std::max(0.0, std::sin(kPi * (rho - r0) / (r1 - r0))));
      const double thc = th0 + wig * std::sin(kTwoPi * freq * rho + ph);
      const int ac = static_cast<int>(std::lround(thc / dA));
      for (int a = ac - span; a <= ac + span; ++a) {
        const double dd = wrap(a * dA - thc);
        cell(a, r) += amp * env * std::exp(-dd * dd / (2 * sigma * sigma));
      }
    }
  }
  // Crypts: dark pits, most along the collarette.
  const int crypts = 70 + static_cast<int>(rng.range(0, 30));
  for (int k = 0; k < crypts; ++k) {
    // A crypt is two or three overlapping pits: irregular, radially elongated.
    static thread_local double th_prev = 0, rho_prev = 0;
    const bool part = k > 0 && rng.next() < 0.55;
    const double th0 = part ? th_prev + rng.range(-1.5, 1.5) * kRadPerDeg : rng.range(0, kTwoPi);
    const double rho0 = part ? rho_prev + rng.range(-0.03, 0.03)
                             : (rng.next() < 0.7 ? collarette_at(th0) + rng.range(0.0, 0.12) : rng.range(0.45, 0.85));
    th_prev = th0;
    rho_prev = rho0;
    const double st = rng.range(0.6, 2.2) * kRadPerDeg, sr = rng.range(0.015, 0.05);
    const double amp = rng.range(0.07, 0.18);
    const int ar = static_cast<int>(std::ceil(2.5 * st / dA));
    const int rr = static_cast<int>(std::ceil(2.5 * sr * (NR - 1)));
    const int ac = static_cast<int>(std::lround(th0 / dA)), rc = static_cast<int>(std::lround(rho0 * (NR - 1)));
    for (int r = std::max(0, rc - rr); r <= std::min(NR - 1, rc + rr); ++r) {
      for (int a = ac - ar; a <= ac + ar; ++a) {
        const double q2 = sq(wrap(a * dA - th0) / st) + sq((rho_of(r) - rho0) / sr);
        cell(a, r) -= amp * std::exp(-std::pow(q2, 1.3));
      }
    }
  }
  // Contraction furrows: concentric dark arcs in the outer third.
  for (const double base : {0.60, 0.69, 0.77, 0.85, 0.92}) {
    const double rho0 = base + rng.range(-0.015, 0.015);
    const double start = rng.range(0, kTwoPi), extent = rng.range(1.0, 3.5);
    const double ph = rng.range(0, kTwoPi);
    for (int a = 0; a < static_cast<int>(extent / dA); ++a) {
      const double th = start + a * dA;
      const double env = std::sin(kPi * a * dA / extent);
      const double rho_c = rho0 + 0.006 * std::sin(9 * th + ph);
      for (int r = 0; r < NR; ++r) {
        const double d = rho_of(r) - rho_c;
        if (std::abs(d) > 0.03) continue;
        cell(static_cast<int>(std::lround(th / dA)), r) -= 0.06 * env * std::exp(-d * d / (2 * sq(0.007)));
      }
    }
  }
  // The pupillary ruff: a dark, crenellated rim at the pupil's edge.
  const double rp1 = rng.range(0, kTwoPi), rp2 = rng.range(0, kTwoPi);
  for (int a = 0; a < NA; ++a) {
    const double th = a * dA;
    const double bumps = (0.5 + 0.5 * std::sin(37 * th + rp1)) * (0.5 + 0.5 * std::sin(5 * th + rp2));
    const double edge = 0.015 + 0.014 * bumps + 0.008 * value_noise(V3{std::cos(th) * 25, std::sin(th) * 25, 0.5}, seed + 3);
    for (int r = 0; r < NR; ++r) cell(a, r) -= 0.10 * (1.0 - smoothstep(edge - 0.008, edge + 0.008, rho_of(r)));
  }
  // Fine texture: two octaves of noise on a lattice that wraps around the iris.
  for (int a = 0; a < NA; ++a) {
    const double th = a * dA;
    for (int r = 0; r < NR; ++r) {
      const double rho = rho_of(r);
      const V3 c{std::cos(th), std::sin(th), 0};
      const double n1 = value_noise(V3{c.x * 40, c.y * 40, rho * 30}, seed + 1);
      const double n2 = value_noise(V3{c.x * 110, c.y * 110, rho * 80}, seed + 2);
      cell(a, r) += 0.03 * n1 + 0.018 * n2;
    }
  }
  IrisTexture tex;
  tex.v.resize(f.size());
  for (int r = 0; r < NR; ++r) {
    for (int a = 0; a < NA; ++a) {
      // A light smoothing along the angle, so the pattern has no detail finer than the table.
      const double v = 0.25 * cell(a - 1, r) + 0.5 * cell(a, r) + 0.25 * cell(a + 1, r);
      tex.v[static_cast<std::size_t>(r) * NA + static_cast<std::size_t>(a)] = static_cast<float>(std::clamp(v, 0.25, 0.85));  // crypts are dark, never as dark as the pupil
    }
  }
  double sum = 0;
  for (const float x : tex.v) sum += x;
  tex.mean = static_cast<float>(sum / static_cast<double>(tex.v.size()));
  return tex;
}

std::shared_ptr<const IrisTexture> iris_texture(std::uint64_t seed) {
  static std::mutex mutex;
  static std::map<std::uint64_t, std::shared_ptr<const IrisTexture>> cache;
  std::lock_guard lock(mutex);
  auto& slot = cache[seed];
  if (!slot) slot = std::make_shared<const IrisTexture>(make_iris(seed));
  return slot;
}

// ---- Eyelids (RENDERED-EYE-SPEC 4) ----

struct Lids {
  static constexpr double kTemporalAlpha = -55, kNasalAlpha = 55, kTemporalEps = 3, kNasalEps = -2;
  double upper_mid = 18, lower_mid = -22;  // deg

  static double s_of(double alpha) { return (alpha - kTemporalAlpha) / (kNasalAlpha - kTemporalAlpha); }
  static double alpha_of(double s) { return kTemporalAlpha + (kNasalAlpha - kTemporalAlpha) * s; }
  static double base(double s) { return kTemporalEps + (kNasalEps - kTemporalEps) * s; }
  static double shape(double s) { return std::pow(std::max(0.0, std::sin(kPi * s)), 0.7); }
  /// The margins at s; `sh` is shape(s), which a point of the head knows (it doesn't change with the lids).
  [[nodiscard]] double upper(double s, double sh) const { return base(s) + (upper_mid - base(s)) * sh; }
  [[nodiscard]] double lower(double s, double sh) const { return base(s) + (lower_mid - base(s)) * sh; }
  [[nodiscard]] double upper(double s) const { return upper(s, shape(s)); }
  [[nodiscard]] double lower(double s) const { return lower(s, shape(s)); }
};

// ---- The scene of one frame ----

/// What of a light is fixed to the head: where it is, which way it points, how bright.
struct HeadLight {
  V3 h;                  // center, head frame
  V3 axis_h;             // the beam's axis (the rig's direction; a rendered setup's, toward the eye's center), head frame
  double beam_n = 3.0;   // the falloff: cos^n about the axis, half at the beam's angle (cos^3: 37°)
  double intensity = 0;  // gray levels × mm²: irradiance × distance²
  bool operator==(const HeadLight&) const = default;
};
/// A light as the eye's frame sees it: it turns with the eye.
struct Light : HeadLight {
  V3 o;                  // center, optical frame
  V3 normal_o;           // the disc's normal: along its axis, optical frame
  double reach = 1.0;    // the beam's factor toward the eye's center: what its reflections are scaled by
  double r2 = 0;
  double radiance = 0;   // gray levels (with `reach`)
};

struct Camera {
  V3 pos, right, down, fwd;  // head frame
  double f = 1000, cx = 0, cy = 0;
  bool operator==(const Camera&) const = default;
  bool project(V3 p, double& u, double& v) const {
    const V3 r = p - pos;
    const double z = dot(r, fwd);
    if (z < 1e-3) return false;
    u = cx + f * dot(r, right) / z;
    v = cy + f * dot(r, down) / z;
    return true;
  }
  [[nodiscard]] V3 ray(double u, double v) const { return normalize(fwd + ((u - cx) / f) * right + ((v - cy) / f) * down); }
};

/// The LED's beam: cos^n about its axis, half its intensity at the beam's angle (37° and cos³ by default).
double beam(const HeadLight& l, V3 p_h) {
  const double c = dot(normalize(p_h - l.h), l.axis_h);
  if (c <= 0) return 0.0;
  return l.beam_n == 3.0 ? c * c * c : std::pow(c, l.beam_n);
}

/// Where a ray meets the head, whatever the lids and the eye do: the face, or the lids' sphere at the margins' parameter s and the
/// elevation eps (deg), and the skin there: its albedo and the light on it. All of it is fixed to the head, the camera and the lights, so
/// it is the same in every frame of a scene, and a `HeadMap` keeps it per pixel. Only the lids' margins move: they say whether a point of
/// the sphere is the eye's opening or skin, and how dark the skin is near them (RENDERED-EYE-SPEC 4).
struct HeadHit {
  bool sphere = false;  // the lids' sphere (else the face's plane)
  bool missed = false;  // the ray misses the sphere: the face past it, not where the plane cuts the sphere, which is one skin with it
  double s = 0, eps = 0;
  double shape = 0;     // Lids::shape(s), 0 outside the margins' span
  double texture = 0;   // the skin's albedo, with its texture
  double light = 0;     // the irradiance on it
};

/// The scene's part that is fixed to the head: the camera, the lights, the orbit's lids and face, the skin. Everything a ray's meeting with
/// the head (`HeadHit`) depends on, and nothing else, so two scenes with equal heads have equal hits (a HeadMap is found by it).
struct Head {
  M3 orbit, orbit_t;                        // the orbit's frame (the lids' and the face's) in the head frame, and its inverse
  double lid_r = 0, face_x = 0, scale = 1;  // the lids' sphere, the face's plane, the eye's size (EyeSurfaces lid_r, face_x, s)
  double nasal_sign = 1;
  Camera cam;
  double ambient = 0;
  int nleds = 0;
  std::array<HeadLight, kRenderedMaxLights> leds{};
  std::uint64_t face_seed = 0;  // the face's skin: its texture's seed and where this eye is on the face
  V3 face_shift;
  double fur = 0;
  bool operator==(const Head&) const = default;

  /// A ray's first meeting with the head, before the skin (the point in the head's frame and in the orbit's).
  struct Located {
    HeadHit hit;
    V3 p, pl;
  };
  [[nodiscard]] V3 orbit_axis() const { return orbit * V3{1, 0, 0}; }

  /// Where the ray from the camera along d (head frame) meets the face or the lids' sphere.
  [[nodiscard]] Located locate(V3 d_head) const {
    Located r;
    const V3 o = orbit_t * cam.pos, d = orbit_t * d_head;  // in the orbit's frame
    const double tf = d.x < 0 ? (face_x - o.x) / d.x : kInf;
    double tl = kInf;
    const bool hit = nearest_root(o, d, 0.0, lid_r, tl);
    if (!hit || tf < tl) {
      r.pl = o + (std::isfinite(tf) ? tf : 1000.0) * d;
      r.p = orbit * r.pl;
      r.hit.missed = !hit;
      return r;
    }
    r.pl = o + tl * d;
    r.p = orbit * r.pl;
    HeadHit& h = r.hit;
    h.sphere = true;
    const double alpha = nasal_sign * std::atan2(r.pl.y, r.pl.x) / kRadPerDeg;
    h.eps = std::asin(std::clamp(-r.pl.z / lid_r, -1.0, 1.0)) / kRadPerDeg;
    h.s = Lids::s_of(alpha);
    h.shape = h.s > 0 && h.s < 1 ? Lids::shape(h.s) : 0.0;
    return r;
  }

  /// The skin at a located point: its albedo and the irradiance on it.
  void light(Located& l) const {
    HeadHit& h = l.hit;
    h.texture = skin_albedo(l.p);
    if (!h.sphere) {
      h.light = irradiance(l.p, orbit_axis());
      return;
    }
    // The lids' sphere turns into the face: its shading normal turns toward the face's away from the eye, so the sphere's edge doesn't show.
    const double rho = std::hypot(l.pl.y, l.pl.z);
    const double wf = smoothstep(5.0 * scale, std::sqrt(lid_r * lid_r - face_x * face_x), rho);
    const V3 nrm = normalize((1.0 - wf) * ((1.0 / lid_r) * l.p) + wf * orbit_axis());
    h.light = irradiance(l.p, nrm);
  }

  /// Irradiance at p (head frame) with normal n.
  [[nodiscard]] double irradiance(V3 p, V3 n) const {
    double e = ambient;
    for (int j = 0; j < nleds; ++j) {
      const HeadLight& l = leds[static_cast<std::size_t>(j)];
      const V3 d = l.h - p;
      const double d2 = dot(d, d);
      const double c = dot(n, d) / std::sqrt(d2);
      if (c > 0) e += l.intensity * c / d2 * beam(l, p);
    }
    return e;
  }

  /// The skin's albedo at a point of the head's frame: the same texture on the lids and the face, so the seam between them doesn't show.
  [[nodiscard]] double skin_albedo(V3 q) const {
    q = q + face_shift;
    const V3 qt = texture_at(q);
    double albedo = 1.0 + 0.06 * value_noise(0.8 * qt, face_seed) + 0.03 * value_noise(3.0 * qt, face_seed + 1);
    if (fur > 0.0) {
      // Fur: short hairs, all running one way across the face (down and back from the eye, 30 deg from the vertical of the orbit's frame), as a mouse's lie.
      // Noise on the orbit's plane, in units of the eye's size (a hair is as long and as thick against the eye whatever its size, the scene's one rule): a
      // coarse and a fine layer, narrow across the hair and long along it; bright hairs on a darker coat.
      const V3 o = orbit_t * q;
      const double across = (-o.y * std::cos(0.52) - o.z * std::sin(0.52)) / scale, along = (o.y * std::sin(0.52) - o.z * std::cos(0.52)) / scale;  // y is the right, z down: the orbit's left and up are -y and -z
      const double coarse = value_noise(V3{across * 3.0, along / 3.0, 0.5}, face_seed + 5);
      const double fine = value_noise(V3{across * 9.0, along / 1.2, 1.5}, face_seed + 6);
      albedo *= (1.0 - 0.2 * fur) * (1.0 + fur * (0.9 * std::max(0.0, coarse - 0.2) + 0.5 * std::max(0.0, fine - 0.1)));
    }
    return kAlbedoSkin * albedo;
  }
};

constexpr int kLashSegments = 12;  // each lash is a curve of this many segments

struct Segment {
  double x0, y0, x1, y1, r0, r1;
  float radiance;
  int xmin, xmax, ymin, ymax;
  int lash;

  /// The columns [xa, xb] (sensor pixels) on row `sy` where the segment can cover anything: the row's slice of the capsule, within the box. False: none.
  bool row_span(int sy, int& xa, int& xb) const {
    if (sy < ymin || sy > ymax) return false;
    const double reach = std::max({r0, r1, 0.5}) + 0.5 + 1e-3;  // no segment covers anything farther than this from its axis
    const double dy = y1 - y0;
    double lo = std::min(x0, x1), hi = std::max(x0, x1);
    if (dy != 0.0) {
      // Where along the axis it is within `reach` of the row, and the columns there.
      double ta = (sy - reach - y0) / dy, tb = (sy + reach - y0) / dy;
      if (ta > tb) std::swap(ta, tb);
      ta = std::max(ta, 0.0);
      tb = std::min(tb, 1.0);
      if (ta > tb) return false;
      const double xa_ = x0 + ta * (x1 - x0), xb_ = x0 + tb * (x1 - x0);
      lo = std::min(xa_, xb_);
      hi = std::max(xa_, xb_);
    } else if (std::abs(sy - y0) > reach) {
      return false;
    }
    xa = std::max(xmin, static_cast<int>(std::ceil(lo - reach)));
    xb = std::min(xmax, static_cast<int>(std::floor(hi + reach)));
    return xa <= xb;
  }
};
/// One lash's segments, [first, last), and their bounding box.
struct LashRange {
  std::size_t first, last;
  int xmin, xmax, ymin, ymax;
};

struct Scene {
  M3 orbit;               // the orbit's frame (the lids' and the face's) in the head frame: x along the direction the orbit opens (EyeSurfaces::orbit_h, orbit_v)
  EyeSurfaces geo;        // the eye's surfaces (the population's globe, Le Grand's inside)
  EyeLook look;           // how it looks: the sclera's and iris's brightness, the lashes
  double nasal_sign = 1;  // +1: the subject's right is nasal (left eye)
  int width = 0, height = 0;
  Camera cam;
  M3 R_he, R_ho, R_oh;
  V3 cam_o;
  /// Where the globe's center is in the head's frame at this gaze, from the rest (the eye's two centers, PLUGINS-SPEC
  /// 8.5.3): 0 for one center of rotation. The head's things (the camera, the lights, the lids) stay; the
  /// optical frame's origin moves.
  V3 shift{0, 0, 0};
  int nleds = 0;
  std::array<Light, kRenderedMaxLights> leds{};
  double pupil_r = 2;
  Lids lids;
  double ambient = 0;
  double fundus = 0;
  double canthus = 0;
  std::shared_ptr<const IrisTexture> iris;
  std::uint64_t skin_seed = 0;  // the eye's (its sclera)
  /// What is fixed to the head: the same in every frame (set last, from the rest).
  Head head;
  std::vector<Segment> lashes;
  std::vector<LashRange> lash_ranges;

  /// The iris as if it weren't there (just inside its outer edge).
  [[nodiscard]] double no_iris() const { return 0.999 * geo.iris_r; }

  /// Irradiance at p with normal n (head frame if !optical).
  [[nodiscard]] double irradiance(V3 p, V3 n, bool optical) const {
    if (!optical) return head.irradiance(p, n);
    const V3 p_h = R_ho * p + shift;
    double e = ambient;
    for (int j = 0; j < nleds; ++j) {
      const Light& l = leds[static_cast<std::size_t>(j)];
      const V3 d = l.o - p;
      const double d2 = dot(d, d);
      const double c = dot(n, d) / std::sqrt(d2);
      if (c > 0) e += l.intensity * c / d2 * beam(l, p_h);
    }
    return e;
  }

  /// How much of the pixel at (u, v) the lashes cover: within a lash the most any of its segments
  /// covers, and lashes over each other cover more together.
  [[nodiscard]] double lash_cover(double u, double v) const {
    double through = 1.0;
    for (const auto& r : lash_ranges) {
      if (u < r.xmin || u > r.xmax || v < r.ymin || v > r.ymax) continue;
      double c = 0;
      for (std::size_t k = r.first; k < r.last; ++k) {
        const Segment& s = lashes[k];
        if (u < s.xmin || u > s.xmax || v < s.ymin || v > s.ymax) continue;
        c = std::max(c, segment_cover(s, u, v));
      }
      through *= 1.0 - c;
    }
    return 1.0 - through;
  }
  static double segment_cover(const Segment& s, double u, double v) {
    const double dx = s.x1 - s.x0, dy = s.y1 - s.y0;
    const double l2 = dx * dx + dy * dy;
    const double tau = l2 > 0 ? std::clamp(((u - s.x0) * dx + (v - s.y0) * dy) / l2, 0.0, 1.0) : 0.0;
    const double ex = u - (s.x0 + tau * dx), ey = v - (s.y0 + tau * dy);
    const double r = s.r0 + tau * (s.r1 - s.r0);
    const double reach = (r >= 0.5 ? r + 0.5 : 1.0) + 1e-6;  // beyond it the segment covers nothing: no need for the distance
    if (ex * ex + ey * ey > reach * reach) return 0.0;
    const double dist = std::hypot(ex, ey);
    if (r >= 0.5) return std::clamp(r + 0.5 - dist, 0.0, 1.0);
    return 2.0 * r * std::clamp(1.0 - dist, 0.0, 1.0);  // thinner than a pixel
  }

  /// The direction of a point on the lids' sphere at (α nasal, ε) from the orbit's axis, head frame.
  [[nodiscard]] V3 lid_dir(double alpha, double eps) const { return orbit * fick_dir(alpha * nasal_sign, eps); }
  /// The direction the orbit opens, head frame.
  [[nodiscard]] V3 orbit_axis() const { return head.orbit_axis(); }
};

bool hits_led(const Light& l, V3 o, V3 d) {
  const double den = dot(d, l.normal_o);
  if (den >= 0) return false;
  const double t = dot(l.o - o, l.normal_o) / den;
  if (t <= 0) return false;
  const V3 q = o + t * d - l.o;
  return dot(q, q) <= l.r2;
}

// ---- Tracing ----

/// Whether a point of the lids' sphere is in the lids' opening (the eye is what the camera sees there) or skin.
bool in_opening(const Lids& lids, const HeadHit& h) {
  return h.sphere && h.s > 0 && h.s < 1 && h.eps < lids.upper(h.s, h.shape) && h.eps > lids.lower(h.s, h.shape);
}

/// What a ray entering the eye sees, and the exit rays of its four Purkinje paths (optical frame).
struct EyePath {
  std::uint64_t cat = kCanthus;
  V3 p, n;      // the first surface
  V3 inner;     // where it meets the iris plane
  bool plane = false;
  double t_in = 1;  // transmission from the air into the aqueous
  std::array<bool, 4> ok{};
  std::array<V3, 4> eo{}, ed{};
  std::array<double, 4> w{};
  bool sclera_reflection = false;
  V3 sd;
  double sw = 0;
};

/// From the anterior cornea's inside, out into the air.
bool exit_anterior_cornea(const EyeSurfaces& g, V3& o, V3& d, double& w) {
  double t;
  if (!far_root(o, d, g.c1, g.r1, t)) return false;
  const V3 p = o + t * d;
  if (p.x < g.limbus_x) return false;
  const V3 n = (1.0 / g.r1) * (V3{g.c1, 0, 0} - p);
  V3 out;
  double R;
  if (!refract(d, n, kNCornea, out, R)) return false;
  w *= 1.0 - R;
  o = p;
  d = out;
  return true;
}
/// From behind the iris plane (at the lens), back out through the pupil, the cornea and into the air.
bool exit_aqueous(const EyeSurfaces& g, double pupil_r, V3& o, V3& d, double& w) {
  if (d.x <= 0) return false;
  const double tp = (g.iris_x - o.x) / d.x;
  if (tp < -1e-9) return false;
  const V3 q = o + std::max(tp, 0.0) * d;
  if (q.y * q.y + q.z * q.z >= pupil_r * pupil_r) return false;  // the iris stops it
  double t;
  if (!far_root(q, d, g.c2, g.r2, t)) return false;
  const V3 p = q + t * d;
  if (p.x < g.iris_x) return false;
  const V3 n = (1.0 / g.r2) * (V3{g.c2, 0, 0} - p);
  V3 out;
  double R;
  if (!refract(d, n, kNAqueous / kNCornea, out, R)) return false;
  w *= 1.0 - R;
  o = p;
  d = out;
  return exit_anterior_cornea(g, o, d, w);
}

void trace_eye(const EyeSurfaces& g, double pupil_r, V3 o, V3 d, EyePath& e) {
  double t = 0;
  const bool cornea = nearest_root(o, d, g.c1, g.r1, t) && o.x + t * d.x >= g.limbus_x;
  if (!cornea) {
    double ts;
    if (!nearest_root(o, d, 0.0, g.sclera_r, ts)) {
      e.cat = kCanthus;
      return;
    }
    e.cat = kSclera;
    e.p = o + ts * d;
    e.n = (1.0 / g.sclera_r) * e.p;
    V3 unused;
    double R;
    refract(d, e.n, 1.0 / kNTear, unused, R);
    e.sclera_reflection = true;
    e.sd = reflect(d, e.n);
    e.sw = R;
    return;
  }
  e.p = o + t * d;
  e.n = (1.0 / g.r1) * (e.p - V3{g.c1, 0, 0});
  V3 d1;
  double R1;
  refract(d, e.n, 1.0 / kNCornea, d1, R1);
  e.ok[0] = true;  // P1
  e.eo[0] = e.p;
  e.ed[0] = reflect(d, e.n);
  e.w[0] = R1;
  e.cat = kLimbus;
  double t2;
  if (!nearest_root(e.p, d1, g.c2, g.r2, t2)) return;
  const V3 p2 = e.p + t2 * d1;
  if (p2.x < g.iris_x) return;
  const V3 n2 = (1.0 / g.r2) * (p2 - V3{g.c2, 0, 0});
  {  // P2: reflected at the posterior cornea, back out
    V3 o2 = p2, r = reflect(d1, n2);
    double w = (1.0 - R1);
    double R2;
    V3 unused;
    refract(d1, n2, kNCornea / kNAqueous, unused, R2);
    w *= R2;
    if (exit_anterior_cornea(g, o2, r, w)) {
      e.ok[1] = true;
      e.eo[1] = o2;
      e.ed[1] = r;
      e.w[1] = w;
    }
  }
  V3 d2;
  double R2;
  if (!refract(d1, n2, kNCornea / kNAqueous, d2, R2)) return;
  if (d2.x >= 0) return;
  const double tp = (g.iris_x - p2.x) / d2.x;
  const V3 q = p2 + tp * d2;
  e.inner = q;
  e.plane = true;
  e.t_in = (1.0 - R1) * (1.0 - R2);
  const double rr = q.y * q.y + q.z * q.z;
  if (rr >= g.iris_r * g.iris_r) return;  // the chamber's angle: the limbus
  if (rr >= pupil_r * pupil_r) {
    e.cat = kIris;
    return;
  }
  e.cat = kPupil;
  double t3;
  if (!nearest_root(q, d2, g.c3, g.r3, t3)) return;
  const V3 p3 = q + t3 * d2;
  const V3 n3 = (1.0 / g.r3) * (p3 - V3{g.c3, 0, 0});
  V3 d3;
  double R3;
  const bool into_lens = refract(d2, n3, kNAqueous / g.n_lens, d3, R3);
  R3 = fresnel(-dot(d2, n3), kNAqueous, g.n_cortex);
  {  // P3: reflected at the anterior lens
    V3 o3 = p3, r = reflect(d2, n3);
    double w = e.t_in * R3;
    if (exit_aqueous(g, pupil_r, o3, r, w)) {
      e.ok[2] = true;
      e.eo[2] = o3;
      e.ed[2] = r;
      e.w[2] = w;
    }
  }
  if (!into_lens) return;
  double t4;
  if (!far_root(p3, d3, g.c4, g.r4, t4)) return;
  const V3 p4 = p3 + t4 * d3;
  const V3 n4 = (1.0 / g.r4) * (V3{g.c4, 0, 0} - p4);  // facing the lens, where the ray comes from
  {  // P4: reflected at the posterior lens, back through the lens and out
    const double R4 = fresnel(-dot(d3, n4), g.n_cortex, kNVitreous);
    const V3 r = reflect(d3, n4);
    double w = e.t_in * (1.0 - R3) * R4;
    double t5;
    if (far_root(p4, r, g.c3, g.r3, t5)) {
      V3 o5 = p4 + t5 * r;
      const V3 n5 = (1.0 / g.r3) * (V3{g.c3, 0, 0} - o5);
      V3 d5;
      double R5;
      if (refract(r, n5, g.n_lens / kNAqueous, d5, R5)) {
        w *= 1.0 - fresnel(-dot(r, n5), g.n_cortex, kNAqueous);
        if (exit_aqueous(g, pupil_r, o5, d5, w)) {
          e.ok[3] = true;
          e.eo[3] = o5;
          e.ed[3] = d5;
          e.w[3] = w;
        }
      }
    }
  }
}

struct Sample {
  double radiance = 0;
  std::uint64_t id = 0;
};

/// The skin's radiance at a head hit that isn't in the lids' opening: the albedo (darker toward the margins and at the crease, by this frame's lids) times the light.
Sample shade_skin(const Lids& lids, const HeadHit& h) {
  Sample out;
  double albedo = h.texture;
  if (h.sphere && h.s > 0 && h.s < 1) {
    const double du = h.eps - lids.upper(h.s, h.shape), dl = lids.lower(h.s, h.shape) - h.eps;
    // The margin's rounded edge, within 2.5° of it, and the crease, about 10° above the upper margin: beyond them the factors are 1 to the last bit.
    const double m = du > 0 && (dl <= 0 || du < dl) ? du : std::max(dl, 0.0);
    if (m < 2.5) albedo *= 0.55 + 0.45 * smoothstep(0.0, 2.5, m);
    if (du > 0 && du < 22.7) albedo *= 1.0 - 0.2 * std::exp(-sq((du - 10.0) / 2.0));
  }
  out.radiance = albedo * h.light;
  out.id = h.sphere ? kSkin : h.missed ? kFace : kJoin;
  return out;
}

/// What the eye shows along the camera ray d (head frame), for a ray through the lids' opening.
Sample shade_eye(const Scene& sc, V3 d) {
  Sample out;
  EyePath e;
  trace_eye(sc.geo, sc.pupil_r, sc.cam_o, sc.R_oh * d, e);
  std::uint64_t id = e.cat;
  double L = 0;
  auto specular = [&](int k, V3 o, V3 dir, double w) {
    for (int j = 0; j < sc.nleds; ++j) {
      const Light& l = sc.leds[static_cast<std::size_t>(j)];
      if (hits_led(l, o, dir)) {
        L += w * l.radiance;
        id |= std::uint64_t{1} << (kReflectionBit + 5 * j + k);
      }
    }
  };
  switch (e.cat) {
    case kCanthus:
      L = sc.canthus;
      break;
    case kSclera: {
      const double tex = 1.0 + 0.04 * value_noise(1.5 * texture_at(e.p), sc.skin_seed + 2);
      L = sc.look.sclera_albedo * tex * sc.irradiance(e.p, e.n, true);
      if (e.sclera_reflection) specular(4, e.p, e.sd, e.sw);
      break;
    }
    case kLimbus:
      L = kAlbedoLimbus * sc.irradiance(e.p, e.n, true);
      break;
    case kIris: {
      const double r = std::sqrt(e.inner.y * e.inner.y + e.inner.z * e.inner.z);
      const double theta = std::atan2(-e.inner.z, -e.inner.y);  // from the eye's left toward its up (y is its right, z down)
      const double rho = (r - sc.pupil_r) / (sc.geo.iris_r - sc.pupil_r);
      const double mean = sc.iris->mean;
      const double albedo = std::max(0.02, sc.look.iris_albedo * (mean + sc.look.iris_contrast * (sc.iris->at(theta, rho) - mean)));
      L = albedo * sc.irradiance(e.inner, V3{1, 0, 0}, true) * e.t_in;
      break;
    }
    case kPupil:
      L = sc.fundus * e.t_in;
      break;
    default:
      break;
  }
  for (int k = 0; k < 4; ++k) {
    if (e.ok[static_cast<std::size_t>(k)]) specular(k, e.eo[static_cast<std::size_t>(k)], e.ed[static_cast<std::size_t>(k)], e.w[static_cast<std::size_t>(k)]);
  }
  out.radiance = L;
  out.id = id;
  return out;
}

/// What the camera sees at pixel (u, v) when the ray's meeting with the head is known (`hit`: from a HeadMap, or worked out).
Sample shade(const Scene& sc, double u, double v, const HeadHit& hit) {
  return in_opening(sc.lids, hit) ? shade_eye(sc, sc.cam.ray(u, v)) : shade_skin(sc.lids, hit);
}

/// The same, working the head's part out (at a point between pixels: the edges' extra rays).
Sample shade(const Scene& sc, double u, double v) {
  const V3 d = sc.cam.ray(u, v);
  Head::Located l = sc.head.locate(d);
  if (in_opening(sc.lids, l.hit)) return shade_eye(sc, d);
  sc.head.light(l);
  return shade_skin(sc.lids, l.hit);
}

// ---- Building a frame's scene ----

void add_lashes(Scene& sc, std::uint64_t seed, bool mascara) {
  // Lashes grow from the front edge of the lid margin in two or three irregular rows, longest in
  // the middle and short at the corners. An upper lash leaves the margin pointing forward and a
  // little down, then curls up, more toward its tip; a lower lash points forward and down. Thick at
  // the root, tapering to a fine tip; neighbors grow in small clumps that point the same way.
  Rng rng{seed * 31 + 7};
  const V3 up_axis{0, 0, -1};  // up: z is down
  // Mascara: lashes about twice as thick, a little longer, and much darker (its pigment, carbon
  // black, absorbs infrared).
  const double thick = mascara ? 2.2 : 1.0, longer = mascara ? 1.1 : 1.0, darker = mascara ? 0.3 : 1.0;
  for (int lid = 0; lid < 2; ++lid) {
    const bool upper = lid == 0;
    const int n = upper ? sc.look.upper_lashes : sc.look.lower_lashes;
    double clump_beta = 0, clump_splay = 0, clump_bend = 0;
    int clump_left = 0;
    for (int i = 0; i < n; ++i) {
      if (clump_left-- <= 0) {
        clump_left = 1 + static_cast<int>(rng.range(0, 3));
        clump_beta = rng.range(-8.0, 8.0);
        clump_splay = rng.range(-7.0, 7.0);
        clump_bend = rng.range(-10.0, 10.0);
      }
      // Along the margin, denser in the middle.
      const double x = 2.0 * (i + rng.range(0.1, 0.9)) / n - 1.0;
      const double s = 0.5 + (upper ? 0.42 : 0.36) * x * (0.6 + 0.4 * std::abs(x));
      const double middle = std::sin(kPi * s);  // 1 in the middle, 0 at the corners
      const double alpha = Lids::alpha_of(s);
      const double margin = upper ? sc.lids.upper(s) : sc.lids.lower(s);
      const double row = rng.next();
      const double eps = margin + (upper ? 1.0 : -1.0) * (0.4 + 0.8 * row);
      const V3 root = (sc.geo.lid_r + (0.1 + 0.4 * row) * sc.geo.s) * sc.lid_dir(alpha, eps);
      const V3 nrm = normalize(root);
      const V3 up = normalize(up_axis - dot(up_axis, nrm) * nrm);
      const V3 side = normalize(sc.lid_dir(alpha + 0.5, eps) - sc.lid_dir(alpha - 0.5, eps));  // toward the nose
      const V3 fwd = normalize(0.75 * sc.orbit_axis() + 0.25 * nrm);
      double length, beta0, curl, r0;
      if (upper) {
        length = (3.0 + 4.5 * std::pow(middle, 0.8)) * rng.range(0.6, 1.05);
        beta0 = rng.range(-40.0, -10.0) + clump_beta;
        curl = rng.range(35.0, 80.0);
        r0 = 0.055 * rng.range(0.7, 1.3) * (0.6 + 0.4 * middle);
      } else {
        length = (1.5 + 2.5 * middle) * rng.range(0.6, 1.1);
        beta0 = rng.range(-45.0, -15.0) + clump_beta;
        curl = rng.range(-15.0, 15.0);
        r0 = 0.03 * rng.range(0.7, 1.3);
      }
      const double splay = ((s - 0.5) * (upper ? 80.0 : 60.0) * rng.range(0.5, 1.0) + clump_splay + rng.range(-8.0, 8.0)) * kRadPerDeg;
      const double bend = (clump_bend + rng.range(-12.0, 12.0)) * kRadPerDeg;
      const double shade = rng.range(0.6, 1.4) * darker;  // some lashes are darker than others
      const V3 out = normalize(std::cos(splay) * fwd + std::sin(splay) * side);
      constexpr int kSegments = kLashSegments;
      std::array<V3, kSegments + 1> pts;
      std::array<double, kSegments + 1> radii;
      length *= longer * sc.look.lash_length * sc.geo.s;  // a lash grows with the eye
      r0 *= thick * sc.geo.s;
      pts[0] = root;
      radii[0] = r0;
      for (int k = 0; k < kSegments; ++k) {
        const double tau = (k + 0.5) / kSegments;
        const double beta = (beta0 + curl * std::pow(tau, 1.5)) * kRadPerDeg;
        const double gamma = bend * tau * tau;
        const V3 dir = normalize(std::cos(beta) * normalize(std::cos(gamma) * out + std::sin(gamma) * side) + std::sin(beta) * up);
        pts[static_cast<std::size_t>(k) + 1] = pts[static_cast<std::size_t>(k)] + (length / kSegments) * dir;
        radii[static_cast<std::size_t>(k) + 1] = r0 * (1.0 - 0.85 * std::pow((k + 1.0) / kSegments, 1.6));
      }
      // Lit by the LEDs and the scattered light.
      const V3 mid = pts[kSegments / 2];
      double e = sc.ambient;
      for (int j = 0; j < sc.nleds; ++j) {
        const Light& l = sc.leds[static_cast<std::size_t>(j)];
        const V3 dl = l.h - mid;
        e += l.intensity / dot(dl, dl) * beam(l, mid);
      }
      const auto radiance = static_cast<float>(kAlbedoLash * shade * e);
      const int lash = static_cast<int>(sc.lash_ranges.size());
      const std::size_t first = sc.lashes.size();
      for (int k = 0; k < kSegments; ++k) {
        double u0, v0, u1, v1;
        const V3 a = pts[static_cast<std::size_t>(k)], b = pts[static_cast<std::size_t>(k) + 1];
        if (!sc.cam.project(a, u0, v0) || !sc.cam.project(b, u1, v1)) continue;
        const double za = dot(a - sc.cam.pos, sc.cam.fwd), zb = dot(b - sc.cam.pos, sc.cam.fwd);
        const double ra = radii[static_cast<std::size_t>(k)] * sc.cam.f / za;
        const double rb = radii[static_cast<std::size_t>(k) + 1] * sc.cam.f / zb;
        const double pad = std::max(ra, rb) + 1.5;
        Segment seg{u0, v0, u1, v1, ra, rb, radiance,
                    static_cast<int>(std::floor(std::min(u0, u1) - pad)), static_cast<int>(std::ceil(std::max(u0, u1) + pad)),
                    static_cast<int>(std::floor(std::min(v0, v1) - pad)), static_cast<int>(std::ceil(std::max(v0, v1) + pad)), lash};
        if (seg.xmax < 0 || seg.ymax < 0 || seg.xmin >= sc.width || seg.ymin >= sc.height) continue;
        sc.lashes.push_back(seg);
      }
      if (sc.lashes.size() > first) {
        LashRange r{first, sc.lashes.size(), sc.lashes[first].xmin, sc.lashes[first].xmax, sc.lashes[first].ymin,
                    sc.lashes[first].ymax};
        for (std::size_t k = first; k < sc.lashes.size(); ++k) {
          r.xmin = std::min(r.xmin, sc.lashes[k].xmin);
          r.xmax = std::max(r.xmax, sc.lashes[k].xmax);
          r.ymin = std::min(r.ymin, sc.lashes[k].ymin);
          r.ymax = std::max(r.ymax, sc.lashes[k].ymax);
        }
        sc.lash_ranges.push_back(r);
      }
    }
  }
}

/// Whether camera `camera` sees both eyes.
bool sees_both(const RenderedEyeParams& p, int camera) { return rendered_eyes_of(p, camera).size() > 1; }

}  // namespace

Vec3 rendered_subject_eye(const RenderedEyeParams& p, Eye eye) {
  const double side = (eye == Eye::Left ? -0.5 : 0.5) * (p.ipd + p.eyes_wider);  // the left eye to -y
  const double r = p.head_roll * kRadPerDeg;  // right ear down: the right eye (+y) goes down (+z)
  return {.x = p.head_x, .y = side * std::cos(r) + p.head_y, .z = side * std::sin(r) + p.head_z};
}

namespace {

Scene make_scene(const RenderedEyeParams& p, int camera, Eye eye, const RenderedEyeState& s) {
  Scene sc;
  sc.geo = p.geometry;
  sc.look = p.look;
  const RenderedRig rig = rendered_rig(p, camera);
  sc.nasal_sign = eye == Eye::Left ? 1.0 : -1.0;
  // The orbit opens toward the temporal side by orbit_h and up by orbit_v: the lids and the face are in its frame, Le Grand's straight ahead.
  sc.orbit = fick_matrix(-sc.nasal_sign * p.geometry.orbit_h, p.geometry.orbit_v, 0.0);
  sc.width = rendered_camera_width(p, camera);
  sc.height = rendered_camera_height(p, camera);
  // Where the rig is placed from, in this eye's frame: its center of rotation, or for a camera
  // that sees both eyes, the point midway between them (toward the nose: the subject's right, +y,
  // for the left eye).
  const V3 origin = sees_both(p, camera) ? V3{0, sc.nasal_sign * 0.5 * p.ipd, 0} : V3{0, 0, 0};
  // The subject's eye may sit off where the rig expects it (PLUGINS-SPEC 8.12): in the eye's frame
  // the rig, its cameras and lights, sit off the other way.
  const Vec3 at = rendered_subject_eye(p, eye);
  const V3 off{at.x, at.y + sc.nasal_sign * 0.5 * p.ipd, at.z};  // the usual place of the left eye (nasal_sign +1) is -ipd / 2

  // The camera.
  Camera& c = sc.cam;
  // Where its pose puts it in the rig's frame, this eye `ipd` / 2 to its side of the point between
  // the eyes, and aimed where its pose points (PLUGINS-SPEC 8.14).
  c.pos = V3{rig.position.x, rig.position.y + sc.nasal_sign * 0.5 * p.ipd, rig.position.z} - off;
  c.fwd = normalize(V3{rig.forward.x, rig.forward.y, rig.forward.z});
  c.right = V3{rig.right.x, rig.right.y, rig.right.z};
  c.down = V3{rig.down.x, rig.down.y, rig.down.z};
  // The head rolled (right ear down +) against the rig, rigidly: in the head's frame, which the
  // scene is in, the rig turns the other way about the head's forward axis (its place came with the
  // eye's, rendered_subject_eye), so the eye, its lids and the skin roll against the camera.
  const M3 unroll = axis_angle(V3{1, 0, 0}, -p.head_roll * kRadPerDeg);
  c.pos = unroll * c.pos;
  c.fwd = unroll * c.fwd;
  c.right = unroll * c.right;
  c.down = unroll * c.down;
  c.f = rig.focal_length / (rig.pixel_size * 1e-3);
  c.cx = (sc.width - 1) / 2.0;
  c.cy = (sc.height - 1) / 2.0;

  // The eye's orientation: Listing's law or Fick, then kappa to the optical axis.
  if (s.listing) {
    const V3 g = fick_dir(s.h, s.v);
    const V3 axis = cross(V3{1, 0, 0}, g);
    const double sn = norm(axis);
    const M3 listing = sn > 1e-12 ? axis_angle((1.0 / sn) * axis, std::atan2(sn, g.x)) : axis_angle(V3{0, 0, 1}, 0.0);
    sc.R_he = axis_angle(g, s.torsion * kRadPerDeg) * listing;
  } else {
    sc.R_he = fick_matrix(s.h, s.v, s.torsion);
  }
  const double kappa_h = sc.nasal_sign * p.kappa;  // line of sight minus optical axis, Fick
  sc.R_ho = sc.R_he * (rot_z(-kappa_h * kRadPerDeg));  // the optical axis is kappa to the temporal side of the line of sight
  sc.R_oh = sc.R_ho.t();
  {
    // The globe follows the horizontal part of the visual axis: rest + d P_h (v - e_x), d = s (1/rho - 1), v the line
    // of sight (Eye3D's law, PLUGINS-SPEC 8.5.3).
    const V3 v = sc.R_he * V3{1, 0, 0};
    const double d = sc.geo.entrance_pupil_x * (1.0 / std::clamp(p.reach_ratio, 0.3, 3.0) - 1.0);
    sc.shift = V3{d * (v.x - 1.0), d * v.y, 0};
  }
  sc.cam_o = sc.R_oh * (c.pos - sc.shift);
  sc.pupil_r = std::max(0.2, s.pupil_diameter / 2.0);
  sc.lids.upper_mid = std::max(s.upper_lid, s.lower_lid);
  sc.lids.lower_mid = s.lower_lid;
  sc.ambient = kAmbient * kE0 * p.led_power;

  // The lights: the rig's, all of them (given), or this camera's own (a rendered setup's).
  sc.nleds = std::clamp(p.given ? p.given_lights : rig.leds, 0, kRenderedMaxLights);
  for (int j = 0; j < sc.nleds; ++j) {
    Light& l = sc.leds[static_cast<std::size_t>(j)];
    double dist = 0;
    if (p.given) {
      // In the rig's frame; the eye's own frame has the subject's eye at its origin. No nearer than the lids' sphere.
      const RigLight& at_rig = p.light[static_cast<std::size_t>(j)];
      V3 h = V3{at_rig.x - at.x, at_rig.y - at.y, at_rig.z - at.z};
      const double n = norm(h);
      dist = std::max(n, sc.geo.lid_r + sc.geo.s);
      l.h = unroll * (n > 0 ? (dist / n) * h : V3{dist, 0, 0});
      // Its own axis and beam, fixed in the rig: not turned toward this eye.
      const Vec3 axis = light_axis(at_rig);
      l.axis_h = unroll * V3{axis.x, axis.y, axis.z};
      l.normal_o = sc.R_oh * l.axis_h;
      l.beam_n = std::log(0.5) / std::log(std::cos(std::clamp(at_rig.beam, 1.0, 89.0) * kRadPerDeg));
    } else {
      const RenderedLed& led = rig.led[static_cast<std::size_t>(j)];
      dist = std::max(led.distance, sc.geo.lid_r + sc.geo.s);
      l.h = unroll * (origin + dist * fick_dir(led.azimuth, led.elevation) - off);
    }
    l.o = sc.R_oh * (l.h - sc.shift);
    if (!p.given) {
      l.normal_o = sc.R_oh * normalize(-l.h);
      l.axis_h = normalize(-l.h);
    }
    l.intensity = p.led_power / sc.nleds * kE0 * dist * dist;  // led_power: all the LEDs together
    l.r2 = rig.led_radius * rig.led_radius;
    if (p.given) l.reach = beam(l, sc.shift);  // its reflections in this eye are as bright as its beam is toward it
    l.radiance = l.intensity / l.r2 * l.reach;
  }
  // The fundus seen through the pupil: dark, unless a light is near the camera's direction.
  {
    const V3 pc = sc.R_ho * V3{sc.geo.iris_x - sc.geo.s, 0, 0} + sc.shift;
    const V3 to_cam = normalize(c.pos - pc);
    double fundus = 0.07 * sc.ambient, open = sc.ambient;
    for (int j = 0; j < sc.nleds; ++j) {
      const V3 dl = sc.leds[static_cast<std::size_t>(j)].h - pc;
      const double e = sc.leds[static_cast<std::size_t>(j)].intensity / dot(dl, dl);
      const double gamma = std::acos(std::clamp(dot(normalize(dl), to_cam), -1.0, 1.0));
      fundus += e * (0.07 + 1.1 * std::exp(-sq(gamma / (2.5 * kRadPerDeg))));
      open += e;
    }
    sc.fundus = fundus;
    sc.canthus = kAlbedoCanthus * open;
  }
  // The eye's own: the same from every camera.
  const auto e = static_cast<std::uint64_t>(index(eye));
  sc.iris = iris_texture(static_cast<std::uint64_t>(p.iris_seed) + e * 1000);
  sc.skin_seed = e * 101 + 3;
  {
    // What is fixed to the head. The face's skin: its texture's seed and where this eye is on the face (a camera that sees both
    // eyes sees one face, its texture continuous between them).
    Head& h = sc.head;
    h.orbit = sc.orbit;
    h.orbit_t = sc.orbit.t();
    h.lid_r = sc.geo.lid_r;
    h.face_x = sc.geo.face_x;
    h.scale = sc.geo.s;
    h.nasal_sign = sc.nasal_sign;
    h.cam = sc.cam;
    h.ambient = sc.ambient;
    h.nleds = sc.nleds;
    for (int j = 0; j < sc.nleds; ++j) h.leds[static_cast<std::size_t>(j)] = sc.leds[static_cast<std::size_t>(j)];
    h.face_seed = sees_both(p, camera) ? 3 : sc.skin_seed;
    h.face_shift = -1.0 * origin;
    h.fur = sc.look.fur;
  }
  if (p.lashes && p.model == RenderedModel::RayTraced) add_lashes(sc, e + 11, p.mascara);
  return sc;
}

// ---- Ground truth solvers (RENDERED-EYE-SPEC 9) ----

/// Newton's method on a pixel (u, v) for a residual of two components. False if it doesn't converge.
template <class F>
bool solve_pixel(F residual, double& u, double& v, double tolerance = 1e-9) {
  double r[2];
  if (!residual(u, v, r)) return false;
  double err = std::hypot(r[0], r[1]);
  for (int it = 0; it < 60; ++it) {
    if (err < tolerance) return true;
    constexpr double h = 1e-3;
    double a[2], b[2], c[2], d[2];
    if (!residual(u + h, v, a) || !residual(u - h, v, b) || !residual(u, v + h, c) || !residual(u, v - h, d)) {
      return err < 1e-6;
    }
    const double j00 = (a[0] - b[0]) / (2 * h), j10 = (a[1] - b[1]) / (2 * h);
    const double j01 = (c[0] - d[0]) / (2 * h), j11 = (c[1] - d[1]) / (2 * h);
    double du = 0, dv = 0;
    if (!solve_2x2(j00, j01, j10, j11, r[0], r[1], du, dv, 1e-300)) return false;
    du = -du;
    dv = -dv;
    const double step = std::hypot(du, dv);
    if (step > 40) {
      du *= 40 / step;
      dv *= 40 / step;
    }
    bool better = false;
    for (int k = 0; k < 30 && !better; ++k) {
      double rn[2];
      if (residual(u + du, v + dv, rn) && std::hypot(rn[0], rn[1]) < err) {
        u += du;
        v += dv;
        r[0] = rn[0];
        r[1] = rn[1];
        err = std::hypot(r[0], r[1]);
        better = true;
      }
      du *= 0.5;
      dv *= 0.5;
    }
    if (!better) return err < 1e-6;
  }
  return err < 1e-6;
}

/// Where Purkinje image k of LED j is, by Newton's method from a start; NaN if none.
// The pixel whose ray, reflected at surface k (P1 to P4), leaves the eye straight at LED j's center.
// With pupil_r the iris's outer radius, the iris doesn't stop the path: where a reflection hidden
// behind the iris would be.
bool solve_purkinje(const Scene& sc, int k, int j, double& u, double& v, double pupil_r, bool search = true) {
  const V3 right_o = sc.R_oh * sc.cam.right, down_o = sc.R_oh * sc.cam.down;
  const V3 led = sc.leds[static_cast<std::size_t>(j)].o;
  auto residual = [&](double x, double y, double* r) {
    EyePath e;
    trace_eye(sc.geo, pupil_r, sc.cam_o, sc.R_oh * sc.cam.ray(x, y), e);
    if (!e.ok[static_cast<std::size_t>(k)]) return false;
    const V3 w = led - e.eo[static_cast<std::size_t>(k)];
    const V3 dir = e.ed[static_cast<std::size_t>(k)];
    const V3 perp = w - dot(w, dir) * dir;
    r[0] = dot(perp, right_o);
    r[1] = dot(perp, down_o);
    return true;
  };
  // A start: the mirror's point whose normal bisects the directions to the LED and the camera,
  // ignoring refraction.
  const V3 cam = sc.cam_o;
  V3 start;
  if (k <= 1) {
    const V3 c{sc.geo.c1, 0, 0};
    start = c + sc.geo.r1 * normalize(normalize(led - c) + normalize(cam - c));
  } else if (k == 2) {
    const V3 c{sc.geo.c3, 0, 0};
    start = c + sc.geo.r3 * normalize(normalize(led - c) + normalize(cam - c));
  } else {
    const V3 c{sc.geo.c4, 0, 0};
    start = c - sc.geo.r4 * normalize(normalize(led - c) + normalize(cam - c));
  }
  double u0, v0;
  if (sc.cam.project(sc.R_ho * start + sc.shift, u0, v0)) {
    u = u0;
    v = v0;
    if (solve_pixel(residual, u, v)) return true;
  }
  if (!search) return false;
  // Else a search over the pupil's image, then Newton from the best point.
  double pu, pv;
  if (!sc.cam.project(sc.R_ho * V3{sc.geo.iris_x, 0, 0} + sc.shift, pu, pv)) return false;
  double pr = 0;
  {
    double eu, ev;
    if (sc.cam.project(sc.R_ho * V3{sc.geo.iris_x, sc.pupil_r, 0} + sc.shift, eu, ev)) pr = std::hypot(eu - pu, ev - pv);
  }
  pr = std::max(pr * 1.3, 3.0);
  double best = kInf;
  for (int iy = -6; iy <= 6; ++iy) {
    for (int ix = -6; ix <= 6; ++ix) {
      const double x = pu + pr * ix / 6.0, y = pv + pr * iy / 6.0;
      double r[2];
      if (residual(x, y, r) && std::hypot(r[0], r[1]) < best) {
        best = std::hypot(r[0], r[1]);
        u = x;
        v = y;
      }
    }
  }
  return std::isfinite(best) && solve_pixel(residual, u, v);
}
bool solve_purkinje(const Scene& sc, int k, int j, double& u, double& v) { return solve_purkinje(sc, k, j, u, v, sc.pupil_r); }

/// The fraction of the LED's radiance that the reflection at surface k shows at pixel (u, v): the
/// reflectance there and the transmittances on the way in and out; 0 if the path fails.
double purkinje_weight(const Scene& sc, int k, double u, double v, double pupil_r) {
  EyePath e;
  trace_eye(sc.geo, pupil_r, sc.cam_o, sc.R_oh * sc.cam.ray(u, v), e);
  return e.ok[static_cast<std::size_t>(k)] ? e.w[static_cast<std::size_t>(k)] : 0.0;
}

/// Whether the camera sees the eye at pixel (u, v): through the lids' opening, no lash over it.
bool open_at(const Scene& sc, double u, double v) {
  if (!in_opening(sc.lids, sc.head.locate(sc.cam.ray(u, v)).hit)) return false;
  return sc.lash_cover(u, v) < 0.5;
}

struct Outline {
  double cx = kNaN, cy = kNaN, area = kNaN;
};
Outline polygon(const std::vector<double>& xs, const std::vector<double>& ys) {
  double a = 0, mx = 0, my = 0;
  const std::size_t n = xs.size();
  for (std::size_t i = 0; i < n; ++i) {
    const std::size_t k = (i + 1) % n;
    const double c = xs[i] * ys[k] - xs[k] * ys[i];
    a += c;
    mx += (xs[i] + xs[k]) * c;
    my += (ys[i] + ys[k]) * c;
  }
  Outline p;
  if (std::abs(a) < 1e-12) return p;
  p.area = std::abs(a) / 2;
  p.cx = mx / (3 * a);
  p.cy = my / (3 * a);
  return p;
}

// ---- Workers: rows shared among all cores ----

class Workers {
 public:
  static Workers& instance() {
    static Workers w;
    return w;
  }
  /// Runs fn(0) … fn(tasks − 1) on up to `threads` threads (the caller is one). Blocks until done.
  void run(int tasks, int threads, const std::function<void(int)>& fn) {
    std::lock_guard job(job_mutex_);
    const int helpers = std::min(static_cast<int>(threads_.size()), threads - 1);
    if (tasks <= 1 || helpers <= 0) {
      for (int i = 0; i < tasks; ++i) fn(i);
      return;
    }
    {
      std::lock_guard lock(mutex_);
      fn_ = &fn;
      tasks_ = tasks;
      next_ = 0;
      helpers_ = helpers;
      pending_ = helpers;
      ++generation_;
    }
    wake_.notify_all();
    work();
    std::unique_lock lock(mutex_);
    done_.wait(lock, [&] { return pending_ == 0; });
    fn_ = nullptr;
  }
  [[nodiscard]] int size() const { return static_cast<int>(threads_.size()) + 1; }

 private:
  Workers() {
    const unsigned n = std::max(1u, std::thread::hardware_concurrency());
    for (unsigned i = 0; i + 1 < n; ++i) threads_.emplace_back([this, i] { loop(static_cast<int>(i)); });
  }
  ~Workers() {
    {
      std::lock_guard lock(mutex_);
      stop_ = true;
    }
    wake_.notify_all();
    for (auto& t : threads_) t.join();
  }
  void loop(int index) {
    std::uint64_t seen = 0;
    for (;;) {
      std::unique_lock lock(mutex_);
      wake_.wait(lock, [&] { return stop_ || generation_ != seen; });
      if (stop_) return;
      seen = generation_;
      if (index >= helpers_) continue;
      lock.unlock();
      work();
      lock.lock();
      if (--pending_ == 0) done_.notify_all();
    }
  }
  void work() {
    for (;;) {
      const int i = next_.fetch_add(1);
      if (i >= tasks_) return;
      (*fn_)(i);
    }
  }

  std::mutex job_mutex_;
  std::mutex mutex_;
  std::condition_variable wake_, done_;
  std::vector<std::thread> threads_;
  const std::function<void(int)>* fn_ = nullptr;
  int tasks_ = 0;
  std::atomic<int> next_{0};
  int helpers_ = 0;
  int pending_ = 0;
  std::uint64_t generation_ = 0;
  bool stop_ = false;
};

/// fn(y0, y1) over rows [0, rows) in bands of 4.
void parallel_rows(int rows, int threads, const std::function<void(int, int)>& fn) {
  constexpr int kBand = 4;
  const int tasks = (rows + kBand - 1) / kBand;
  Workers::instance().run(tasks, threads, [&](int t) { fn(t * kBand, std::min(rows, (t + 1) * kBand)); });
}

/// What the camera sees of the head at every pixel of a region of the sensor (full-sensor pixels), worked out once and kept: a scene's head
/// is the same in every frame, so a frame only asks the map where the lids' opening is and how dark the skin is near its margins.
struct HeadMap {
  Head head;
  Rect region;
  std::vector<HeadHit> hits;  // row by row
  [[nodiscard]] const HeadHit& at(int sx, int sy) const {
    return hits[static_cast<std::size_t>(sy - region.y) * static_cast<std::size_t>(region.width) + static_cast<std::size_t>(sx - region.x)];
  }
};

/// The map of `region` for a head: the one kept for an equal head and region, else made (on `threads`) and kept; the newest few, within a memory limit.
std::shared_ptr<const HeadMap> head_map(const Head& head, const Rect& region, int threads) {
  static std::mutex mutex;
  static std::deque<std::shared_ptr<const HeadMap>> kept;  // newest first
  constexpr std::size_t kMaxBytes = 256u << 20;
  auto find = [&]() -> std::shared_ptr<const HeadMap> {  // mutex held
    for (auto it = kept.begin(); it != kept.end(); ++it) {
      if ((*it)->region == region && (*it)->head == head) {
        auto map = *it;
        kept.erase(it);
        kept.push_front(map);
        return map;
      }
    }
    return nullptr;
  };
  {
    std::lock_guard lock(mutex);
    if (auto map = find()) return map;
  }
  auto map = std::make_shared<HeadMap>();
  map->head = head;
  map->region = region;
  map->hits.resize(static_cast<std::size_t>(region.width) * static_cast<std::size_t>(region.height));
  parallel_rows(region.height, threads, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      for (int x = 0; x < region.width; ++x) {
        Head::Located l = head.locate(head.cam.ray(region.x + x, region.y + y));
        head.light(l);
        map->hits[static_cast<std::size_t>(y) * static_cast<std::size_t>(region.width) + static_cast<std::size_t>(x)] = l.hit;
      }
    }
  });
  std::lock_guard lock(mutex);
  if (auto other = find()) return other;  // another camera made it meanwhile
  kept.push_front(map);
  std::size_t bytes = 0;
  for (std::size_t i = 0; i < kept.size(); ++i) {
    bytes += kept[i]->hits.size() * sizeof(HeadHit);
    if (bytes > kMaxBytes && i > 0) {
      kept.erase(kept.begin() + static_cast<std::ptrdiff_t>(i), kept.end());
      break;
    }
  }
  return map;
}

/// How closed the lids are at time t (0 open, 1 closed), with blinks per minute.
double blink_closure(double t, double per_minute) {
  if (per_minute <= 0) return 0.0;
  const double period = 60.0 / per_minute;
  const auto k = static_cast<std::int64_t>(std::floor(t / period));
  double c = 0;
  for (std::int64_t i = k - 1; i <= k; ++i) {
    const double start = (static_cast<double>(i) + 0.3 + 0.4 * unit(static_cast<std::uint64_t>(i) + 77)) * period;
    const double tau = t - start;
    if (tau < 0) continue;
    if (tau < 0.075) {
      c = std::max(c, smoothstep(0, 0.075, tau));
    } else if (tau < 0.125) {
      c = 1.0;
    } else if (tau < 0.275) {
      c = std::max(c, 1.0 - smoothstep(0.125, 0.275, tau));
    }
  }
  return c;
}

void set_lids(RenderedEyeState& s, double t, const RenderedEyeParams& p) {
  s.upper_lid = std::min(45.0, p.upper_lid + p.lid_follow * s.v);
  s.lower_lid = std::max(-45.0, p.lower_lid + 0.3 * p.lid_follow * s.v);
  const double c = blink_closure(t, p.blinks);
  if (c > 0) s.upper_lid += (s.lower_lid - 0.5 - s.upper_lid) * c;
}

}  // namespace

// ---- Public functions ----

const char* to_string(RenderedSetup s) {
  switch (s) {
    case RenderedSetup::Goggles: return "goggles";
    case RenderedSetup::Headset: return "headset";
    case RenderedSetup::Desk: return "desk";
    case RenderedSetup::Dpi: return "dpi";
    case RenderedSetup::Custom: return "custom";
  }
  return "goggles";
}
const char* to_string(RenderedLights l) {
  switch (l) {
    case RenderedLights::One: return "one";
    case RenderedLights::Two: return "two";
    case RenderedLights::Ring: return "ring";
    case RenderedLights::Coaxial: return "coaxial";
    case RenderedLights::Custom: return "custom";
  }
  return "one";
}
const char* to_string(RenderedCameraRig r) {
  switch (r) {
    case RenderedCameraRig::OnePerEye: return "one per eye";
    case RenderedCameraRig::OneEye: return "one eye";
    case RenderedCameraRig::BothEyes: return "both eyes";
    case RenderedCameraRig::ThreePerEye: return "three per eye";
    case RenderedCameraRig::Five: return "five cameras";
  }
  return "one per eye";
}

const char* to_string(RenderedModel m) { return m == RenderedModel::Simple ? "simple" : "ray traced"; }

int rendered_camera_width(const RenderedEyeParams& p, int camera) {
  const int w = p.given && camera >= 0 && camera < kRenderedMaxCameras ? p.cameras[static_cast<std::size_t>(camera)].width : 0;
  return w > 0 ? w : p.width;
}
int rendered_camera_height(const RenderedEyeParams& p, int camera) {
  const int h = p.given && camera >= 0 && camera < kRenderedMaxCameras ? p.cameras[static_cast<std::size_t>(camera)].height : 0;
  return h > 0 ? h : p.height;
}

int rendered_camera_count(const RenderedEyeParams& p) {
  if (p.given) return p.given_cameras;
  switch (p.rig) {
    case RenderedCameraRig::OnePerEye: return 2;
    case RenderedCameraRig::OneEye: return 1;
    case RenderedCameraRig::BothEyes: return 1;
    case RenderedCameraRig::ThreePerEye: return 6;
    case RenderedCameraRig::Five: return 5;
  }
  return 2;
}

std::vector<RenderedEyeView> rendered_eyes_of(const RenderedEyeParams& p, int camera) {
  if (camera < 0 || camera >= rendered_camera_count(p)) return {};
  const int w = rendered_camera_width(p, camera);
  if (p.given) {
    const auto& cam = p.cameras[static_cast<std::size_t>(camera)];
    if (cam.sees_left && cam.sees_right) return {{Eye::Left, w / 2, w}, {Eye::Right, 0, w / 2}};
    if (cam.sees_left) return {{Eye::Left, 0, w}};
    if (cam.sees_right) return {{Eye::Right, 0, w}};
    return {};
  }
  switch (p.rig) {
    case RenderedCameraRig::OnePerEye: return {{camera == 0 ? Eye::Left : Eye::Right, 0, w}};
    case RenderedCameraRig::OneEye: return {{p.rig_eye, 0, w}};
    case RenderedCameraRig::BothEyes: return {{Eye::Left, w / 2, w}, {Eye::Right, 0, w / 2}};
    case RenderedCameraRig::ThreePerEye: return {{camera < 3 ? Eye::Left : Eye::Right, 0, w}};
    case RenderedCameraRig::Five:
      if (camera == 0) return {{Eye::Left, w / 2, w}, {Eye::Right, 0, w / 2}};
      return {{camera % 2 == 1 ? Eye::Left : Eye::Right, 0, w}};
  }
  return {};
}

namespace {
// The five cameras' bar (RENDERED-EYE-SPEC 6.1): in front of the eyes and 15° below them, 500 mm
// from their centers of rotation; identical cameras (4.8 µm pixels) with three lenses; one LED
// 50 mm above the middle camera, the least that keeps the pupil dark in it (5.6° off its axis).
constexpr double kBarDistance = 500;    // mm, from an eye's center of rotation to the camera in front of it
constexpr double kBarBelow = 15;        // deg, the bar below the eyes, as they see it
constexpr double kBarPixel = 4.8;       // µm
constexpr double kBarSideAngle = 10;    // deg, the side cameras temporal of their eyes, seen from above
constexpr double kBarLedHeight = 50;    // mm above the middle camera
constexpr double kBarLedRadius = 5;     // mm

/// A point on the bar as an eye (or the point between the eyes) sees it: `across` mm to the
/// subject's right of straight ahead, `up` mm above the bar. Azimuth, elevation (deg), distance (mm).
struct BarPlace {
  double azimuth, elevation, distance;
};
BarPlace bar_place(double across, double up) {
  const double forward = kBarDistance * std::cos(kBarBelow * kRadPerDeg);
  const double height = -kBarDistance * std::sin(kBarBelow * kRadPerDeg) + up;
  const double level = std::hypot(forward, across);
  return {std::atan2(across, forward) / kRadPerDeg, std::atan2(height, level) / kRadPerDeg, std::hypot(level, height)};
}

/// Whether the rig places its cameras itself, on the five cameras' bar (not a custom setup).
bool on_bar(const RenderedEyeParams& p) { return p.rig == RenderedCameraRig::Five && p.setup != RenderedSetup::Custom; }

/// Whether the cameras and lights stand in front of the subject (a desk, the P4 bench, the bar)
/// rather than on the head.
bool on_world(const RenderedEyeParams& p) {
  return p.setup == RenderedSetup::Desk || p.setup == RenderedSetup::Dpi || on_bar(p);
}
}  // namespace

RenderedEyeParams::RenderedEyeParams() {
  // Custom lights start as the One preset of the goggles, temporal for each eye (the cameras'
  // eyes with one per eye; past those, with three per eye).
  for (int c = 0; c < kRenderedMaxCameras; ++c) {
    auto& cam = cameras[static_cast<std::size_t>(c)];
    const double temporal = (c < 2 ? c == 0 : c < 3) ? -1.0 : 1.0;
    cam.led[0] = {temporal * 14.0, -24.0, 40.0};
    cam.led[1] = {-temporal * 14.0, -24.0, 40.0};
    cam.led[2] = {0.0, 5.0, 40.0};
    cam.led[3] = {0.0, -25.0, 40.0};
  }
}

CameraRig rendered_camera_rig(const RenderedEyeParams& p, int camera) {
  const RenderedRig g = rendered_rig(p, camera);
  CameraRig r;
  // A desk, the P4 bench, the five cameras' bar, one camera for both eyes: on the world; goggles and
  // a headset: the head.
  r.head_fixed = !(on_world(p) || rendered_eyes_of(p, camera).size() > 1);
  r.mirror = g.mirror;
  // Its pose, as the rendered rig draws it (PLUGINS-SPEC 8.14): its body's right is its image's, as the pipeline sees it (the preset draws
  // that picture; the source draws it mirrored when the rig says `mirror`, which the tracker flips back).
  r.x = g.position.x;
  r.y = g.position.y;
  r.z = g.position.z;
  set_camera_orientation(r, g.forward, g.right);
  r.focal_px = g.focal_length / (g.pixel_size * 1e-3);
  r.sensor_width = rendered_camera_width(p, camera);  // the lens's axis at its center, as make_scene draws
  r.sensor_height = rendered_camera_height(p, camera);
  r.calibration = CameraKnown::Typed;  // exact: the camera that draws them (PLUGINS-SPEC 8.14 (d))
  return r;
}

namespace {
/// A pose's axes as the rendered camera draws them. `arrives`: as the camera's frames arrive (a mirror's flip not yet undone: the picture is
/// mirrored when the rig says the camera is behind a mirror, which the tracker then flips back); not: as the pipeline sees them.
void pose_camera(RenderedCameraParams& cam, const CameraRig& rig, bool arrives) {
  const oi::Camera c = rig_camera(rig);
  cam.mirror = arrives && rig.mirror;
  cam.posed = true;
  cam.position = c.position();
  cam.forward = c.forward();
  cam.right = cam.mirror ? -c.right() : c.right();
  cam.down = c.down();
  // The tracker turns the delivered frame clockwise by `rotation` (then flips it): drawn turned the other way, it comes back upright.
  cam.turn = arrives ? rig.rotation : 0;
  const Vec3 r = cam.right, d = cam.down;
  switch (cam.turn) {
    case 90: cam.right = d; cam.down = -r; break;
    case 180: cam.right = -r; cam.down = -d; break;
    case 270: cam.right = -d; cam.down = r; break;
    default: break;
  }
  cam.pixel_size = 6.0;  // a lens in pixels: its focal length on the pixels the renderer takes
  cam.focal_length = rig.focal_px * cam.pixel_size * 1e-3;
  cam.width = rig.sensor_width;
  cam.height = rig.sensor_height;
}
}  // namespace

RigPreviewImage rendered_rig_preview(const RigPreviewRequest& q) {
  RigPreviewImage out;
  if (!q.left && !q.right) return out;
  // One camera of the rig, given as the source is given it: where its pose puts it and aimed where it points (PLUGINS-SPEC 8.14), the
  // eye in its image wherever that puts it, and every light of the rig.
  RenderedEyeParams p;
  p.width = std::clamp(q.width, 16, 2048);
  p.height = std::clamp(q.height, 16, 2048);
  p.noise = 0;
  p.motion = 0;
  p.blinks = 0;
  p.samples = 2;
  p.ipd = kTypicalEyeDistanceMm;  // the preview's eyes: a typical head's (PLUGINS-SPEC 8.14)
  p.given = true;
  p.given_cameras = 1;
  // The eye drawn is the subject's, as the live source draws it.
  if (!q.population_name.empty()) {
    p.population = q.population_name;
    p.geometry = EyeSurfaces::from_population(q.population);
  }
  auto& cam = p.cameras[0];
  pose_camera(cam, q.camera, false);  // what the app shows later: the picture with the mirror's flip undone
  cam.width = p.width;  // the image the preview asked for (the camera's lens is scaled to it)
  cam.height = p.height;
  cam.sees_left = q.left;
  cam.sees_right = q.right;
  cam.roi = {};
  for (const auto& l : q.shared.lights) {
    if (p.given_lights >= kRenderedMaxLights) break;
    p.light[static_cast<std::size_t>(p.given_lights++)] = l;
  }
  // Each eye looks at the display's center, straight ahead from the point between the eyes.
  std::array<RenderedEyeState, kEyeCount> states{};
  for (Eye e : kEyes) {
    const double toward_middle = (e == Eye::Left ? 0.5 : -0.5) * p.ipd;  // the left eye is half the distance to the left of the middle
    const double h = std::atan2(toward_middle, std::max(1.0, q.display_distance)) * kDegPerRad;  // to the subject's right: toward the middle for the left eye
    states[static_cast<std::size_t>(index(e))] = rendered_eye_looking(e, 0.0, h, 0.0, p);
  }
  FramePool pool(1, p.width, p.height);
  FrameRef ref = pool.acquire();
  if (!ref) return out;
  Frame& frame = *ref.writable();
  frame.resize(p.width, p.height);
  render_rendered_camera(frame, p, 0, states, Rect{0, 0, p.width, p.height}, 1);
  out.width = frame.width();
  out.height = frame.height();
  out.pixels.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height));
  for (int r = 0; r < out.height; ++r) {
    std::copy_n(frame.row(r), out.width, out.pixels.data() + static_cast<std::size_t>(r) * static_cast<std::size_t>(out.width));
  }
  return out;
}

RigShared rendered_rig_shared(const RenderedEyeParams& p) {
  RigShared shared;
  if (p.given) {
    for (int j = 0; j < p.given_lights; ++j) shared.lights.push_back(p.light[static_cast<std::size_t>(j)]);
    return shared;
  }
  shared.lights_head_fixed = !on_world(p);
  // Each LED is aimed at the eye of the camera it belonged to (the point between the eyes for a camera that sees both), as the Rig tab's Aim options
  // aim (the typical head's pupils): an LED two cameras share is one light, aimed at the nearer of their eyes.
  auto nearer = [](const RigLight& l, AimAt a, AimAt b) {
    auto d2 = [&](AimAt t) {
      const Vec3 e = aim_place(t);
      return (e.x - l.x) * (e.x - l.x) + (e.y - l.y) * (e.y - l.y) + (e.z - l.z) * (e.z - l.z);
    };
    return d2(b) < d2(a) ? b : a;
  };
  std::vector<AimAt> aimed;
  for (int c = 0; c < rendered_camera_count(p); ++c) {
    const RenderedRig g = rendered_rig(p, c);
    const auto eyes = rendered_eyes_of(p, c);
    // Each LED is placed from the eye its camera sees, or from the point between the eyes.
    const double side = eyes.size() == 1 ? (eyes[0].eye == Eye::Left ? -0.5 : 0.5) * p.ipd : 0.0;
    const AimAt target = eyes.size() == 1 ? (eyes[0].eye == Eye::Left ? AimAt::LeftEye : AimAt::RightEye) : AimAt::Between;
    for (int k = 0; k < g.leds; ++k) {
      const auto& l = g.led[static_cast<std::size_t>(k)];
      const V3 d = l.distance * fick_dir(l.azimuth, l.elevation);
      // Rounded to a tenth of a mm: the same LED seen by two cameras is one light.
      auto r1 = [](double v) { return std::round(v * 10.0) / 10.0; };
      RigLight light{r1(d.x), r1(side + d.y), r1(d.z)};
      const auto same = std::find_if(shared.lights.begin(), shared.lights.end(), [&](const RigLight& o) { return o.x == light.x && o.y == light.y && o.z == light.z; });
      if (same == shared.lights.end()) {
        shared.lights.push_back(light);
        aimed.push_back(target);
      } else {
        AimAt& was = aimed[static_cast<std::size_t>(same - shared.lights.begin())];
        was = nearer(light, was, target);
      }
    }
  }
  for (std::size_t i = 0; i < shared.lights.size(); ++i) {
    const RigLight& l = shared.lights[i];
    shared.lights[i] = light_aimed_at(l.x, l.y, l.z, aim_place(aimed[i]));
  }
  return shared;
}


RenderedRig rendered_rig(const RenderedEyeParams& p, int camera) {
  RenderedRig r;
  if (p.given) {
    // The rig's camera (PLUGINS-SPEC 8.15): where its pose puts it, its lens and its mirror; the lights are the rig's, in the params.
    const auto& cam = p.cameras[static_cast<std::size_t>(std::clamp(camera, 0, kRenderedMaxCameras - 1))];
    r.mirror = cam.mirror;
    r.focal_length = cam.focal_length;
    r.pixel_size = cam.pixel_size;
    r.leds = 0;
    r.led_radius = p.led_radius;
    r.position = cam.position;
    r.forward = cam.forward;
    r.right = cam.right;
    r.down = cam.down;
    return r;
  }
  const auto eyes = rendered_eyes_of(p, camera);
  const bool both = eyes.size() > 1;
  // The temporal side's azimuth sign (a camera that sees both eyes: the subject's right).
  const double temporal = both || (!eyes.empty() && eyes[0].eye == Eye::Right) ? 1.0 : -1.0;
  const double nasal = -temporal;
  double light_distance = 40, offset = 14;
  const auto& cam = p.cameras[static_cast<std::size_t>(std::clamp(camera, 0, kRenderedMaxCameras - 1))];
  switch (p.setup) {
    case RenderedSetup::Goggles:
      r = {true, 70, 0, -10, 8, 6};
      r.led_radius = 1.5;
      break;
    case RenderedSetup::Headset:
      r = {false, 45, 20 * temporal, -30, 2.5, 3};
      r.led_radius = 1.5;
      offset = 8;
      break;
    case RenderedSetup::Desk:
      r = {false, 500, 4 * nasal, -15, 50, 5.5};
      r.led_radius = 6;
      light_distance = 480;
      offset = 10;
      break;
    case RenderedSetup::Dpi:
      r = {false, 380, 0, 0, 50, 3.45};
      r.led_radius = 5;
      light_distance = 300;
      offset = 16;
      break;
    case RenderedSetup::Custom:
      r = {cam.mirror, cam.distance, cam.azimuth, cam.elevation, cam.focal_length, cam.pixel_size};
      r.led_radius = p.led_radius;
      light_distance = 0.6 * cam.distance;
      break;
  }
  if (both && p.setup != RenderedSetup::Custom) {
    // One camera for both eyes: on the midline, 55 cm away and 15° below, a lens that fits both
    // eyes on the sensor (about 0.1 mm per pixel), its LED beside it.
    r = {false, 550, 0, -15, 30, 5.5};
    r.led_radius = 6;
    light_distance = 530;
    offset = 6;
  }
  if (p.rig == RenderedCameraRig::ThreePerEye && p.setup != RenderedSetup::Custom) {
    // Three cameras on each eye: the setup's, one 20° temporal of it and one 20° nasal.
    const int k = camera % 3;
    if (k == 1) r.azimuth += 20 * temporal;
    if (k == 2) r.azimuth += 20 * nasal;
  }
  if (on_bar(p)) {
    // Five cameras on a bar 15° below the eyes (RENDERED-EYE-SPEC 6.1): the middle one, on the
    // midline, sees both eyes; one in front of each eye zooms in on its pupil; one 10° temporal of
    // each eye, with a lens in between, sees the whole eye.
    const double forward = kBarDistance * std::cos(kBarBelow * kRadPerDeg);
    const BarPlace at = bar_place(camera <= 2 ? 0.0 : temporal * forward * std::tan(kBarSideAngle * kRadPerDeg), 0.0);
    const double lens = camera == 0 ? 12.5 : camera <= 2 ? 125 : 45;
    r = {false, at.distance, at.azimuth, at.elevation, lens, kBarPixel};
  }
  const double az = r.azimuth, el = r.elevation;
  switch (p.lights) {
    case RenderedLights::One:
      r.leds = 1;
      r.led[0] = {az + offset * temporal, el - offset, light_distance};
      break;
    case RenderedLights::Two:
      r.leds = 2;
      r.led[0] = {az + offset * temporal, el - offset, light_distance};
      r.led[1] = {az + offset * nasal, el - offset, light_distance};
      break;
    case RenderedLights::Ring: {
      const double a = offset * 1.07;
      r.leds = 4;
      r.led[0] = {az, el + a, light_distance};
      r.led[1] = {az, el - a, light_distance};
      r.led[2] = {az + a * nasal, el, light_distance};
      r.led[3] = {az + a * temporal, el, light_distance};
      break;
    }
    case RenderedLights::Coaxial:
      r.leds = 1;
      r.led[0] = {az, el - 1.5, r.distance};  // beside the lens
      break;
    case RenderedLights::Custom:
      r.leds = std::clamp(cam.leds, 0, 4);
      r.led = cam.led;
      r.led_radius = p.led_radius;
      break;
  }
  if (on_bar(p) && p.lights != RenderedLights::Custom) {
    // The bar's one LED, above the middle camera, placed from this camera's eye (the middle is half
    // the eyes' distance nasal of it) or from the point between the eyes: every camera sees it.
    const BarPlace led = bar_place(both ? 0.0 : nasal * 0.5 * p.ipd, kBarLedHeight);
    r.leds = 1;
    r.led[0] = {led.azimuth, led.elevation, led.distance};
    r.led_radius = kBarLedRadius;
  }
  // Its pose in the rig's frame (PLUGINS-SPEC 8.14), the one way it's drawn and read: given (a
  // preview's), or from the place above, seen from the eye it sees `ipd` / 2 to its side (or the
  // point between the eyes), aimed at that eye's pupil, upright (no roll: a camera that is turned is a rig's, `posed`).
  if (p.setup == RenderedSetup::Custom && cam.posed) {
    r.position = cam.position;
    r.forward = cam.forward;
    r.right = cam.right;
    r.down = cam.down;
  } else {
    const double side = eyes.size() == 1 ? (eyes[0].eye == Eye::Left ? -0.5 : 0.5) * p.ipd : 0.0;
    const V3 origin{0, side, 0};
    const V3 pos = origin + r.distance * fick_dir(r.azimuth, r.elevation);
    const V3 fwd = normalize(origin + V3{p.geometry.entrance_pupil_x, 0, 0} - pos);
    V3 right0 = V3{0, -1, 0};  // straight up or down: the subject's left
    if (norm(cross(fwd, V3{0, 0, -1})) >= 1e-9) right0 = normalize(cross(fwd, V3{0, 0, -1}));  // level: fwd × up
    const V3 down0 = cross(fwd, right0);
    r.position = {.x = pos.x, .y = pos.y, .z = pos.z};
    r.forward = {.x = fwd.x, .y = fwd.y, .z = fwd.z};
    r.right = {.x = right0.x, .y = right0.y, .z = right0.z};
    r.down = {.x = down0.x, .y = down0.y, .z = down0.z};
  }
  return r;
}

RenderedEyeState rendered_eye_state(Eye eye, double t, const RenderedEyeParams& p) {
  RenderedEyeState s;
  s.h = p.motion * (6.0 * std::sin(kTwoPi * 0.7 * t) + 15.0 * saccade_offset(t, 17));
  s.v = p.motion * (4.0 * std::sin(kTwoPi * 0.45 * t + 0.4) + 8.0 * saccade_offset(t, 91));
  // The line of sight (the same sines and steps for both eyes) is toward a point on the screen at the rig's distance, seen from between the eyes;
  // each eye turns to it from its own place, as it does to a calibration's target.
  if (std::isfinite(p.look_distance_mm)) {
    const Target own = eye_target({s.h, s.v}, rendered_subject_eye(p, eye), p.look_distance_mm);
    s.h = own.h;
    s.v = own.v;
  }
  s.torsion = p.torsion * std::sin(kTwoPi * 0.23 * t);
  s.listing = p.listing;
  s.pupil_diameter = p.pupil_diameter * (1.0 + p.pupil_variation * std::sin(kTwoPi * 0.15 * t));
  set_lids(s, t, p);
  return s;
}

RenderedEyeState rendered_eye_looking(Eye eye, double t, double h_deg, double v_deg, const RenderedEyeParams& p) {
  RenderedEyeState s = rendered_eye_state(eye, t, p);
  s.h = h_deg;
  s.v = v_deg;
  set_lids(s, t, p);
  return s;
}

namespace {
Eye first_eye(const RenderedEyeParams& p, int camera) {
  const auto eyes = rendered_eyes_of(p, camera);
  return eyes.empty() ? (camera == 0 ? Eye::Left : Eye::Right) : eyes[0].eye;
}
}  // namespace

RenderedEyeTruth rendered_eye_truth(const RenderedEyeParams& p, int camera, const RenderedEyeState& s) {
  return rendered_eye_truth(p, camera, first_eye(p, camera), s);
}

RenderedEyeTruth rendered_eye_truth(const RenderedEyeParams& drawn, int camera, Eye eye, const RenderedEyeState& s) {
  // As the pipeline sees the picture: a camera drawn mirrored (the source's, behind a mirror) has the tracker flip its frames back (PLUGINS-SPEC
  // 8.9), so the truth is of the picture seen from the same place with the image's right the other way.
  RenderedEyeParams p = drawn;
  if (p.given) {
    auto& cam = p.cameras[static_cast<std::size_t>(std::clamp(camera, 0, kRenderedMaxCameras - 1))];
    if (cam.turn != 0) {  // and turned back: its axes as the pipeline's picture has them, which is `height` × `width` for 90 and 270
      const Vec3 r = cam.right, d = cam.down;
      switch (cam.turn) {
        case 90: cam.right = -d; cam.down = r; break;
        case 180: cam.right = -r; cam.down = -d; break;
        case 270: cam.right = d; cam.down = -r; break;
        default: break;
      }
      if (cam.turn != 180) {
        const int w = rendered_camera_width(drawn, camera), h = rendered_camera_height(drawn, camera);
        cam.width = h;
        cam.height = w;
      }
      cam.turn = 0;
    }
    if (cam.mirror) {
      cam.mirror = false;
      cam.right = -cam.right;
    }
  }
  const Scene sc = make_scene(p, camera, eye, s);
  const bool simple = p.model == RenderedModel::Simple;
  RenderedEyeTruth t;
  // Gaze.
  {
    const auto& m = sc.R_he.m;
    t.h = std::atan2(m[1][0], m[0][0]) / kRadPerDeg;
    t.v = std::asin(std::clamp(-m[2][0], -1.0, 1.0)) / kRadPerDeg;
    t.torsion = std::atan2(m[2][1], m[2][2]) / kRadPerDeg;
    const V3 g = sc.R_he * V3{1, 0, 0}, a = sc.R_ho * V3{1, 0, 0};
    t.gaze = {g.x, g.y, g.z};
    t.optical_axis = {a.x, a.y, a.z};
    t.orientation = to_quaternion(sc.R_he);
  }
  t.pupil_diameter_mm = 2 * sc.pupil_r;
  // The globe: the center of rotation (the eye's origin) and the cornea's center, projected straight.
  {
    double u = 0, v = 0;
    if (sc.cam.project(sc.shift, u, v)) {
      t.center_x = u;
      t.center_y = v;
    }
    if (sc.cam.project(sc.R_ho * V3{sc.geo.c1, 0, 0} + sc.shift, u, v)) {
      t.cornea_x = u;
      t.cornea_y = v;
    }
  }
  // The pupil's edge seen through the cornea, and projected straight.
  constexpr int kEdge = 360;
  std::vector<double> xs, ys, ux, uy;
  int visible = 0;
  double u = kNaN, v = kNaN;
  for (int i = 0; i < kEdge; ++i) {
    const double phi = kTwoPi * i / kEdge;
    const V3 m{sc.geo.iris_x, sc.pupil_r * std::cos(phi), sc.pupil_r * std::sin(phi)};
    double su, sv;
    if (!sc.cam.project(sc.R_ho * m + sc.shift, su, sv)) continue;
    ux.push_back(su);
    uy.push_back(sv);
    if (simple) {  // drawn projected straight
      xs.push_back(su);
      ys.push_back(sv);
      if (open_at(sc, su, sv)) ++visible;
      continue;
    }
    if (!std::isfinite(u)) {
      u = su;
      v = sv;
    }
    auto residual = [&](double x, double y, double* r) {
      EyePath e;
      trace_eye(sc.geo, sc.pupil_r, sc.cam_o, sc.R_oh * sc.cam.ray(x, y), e);
      if (!e.plane) return false;
      r[0] = e.inner.y - m.y;
      r[1] = e.inner.z - m.z;
      return true;
    };
    if (!solve_pixel(residual, u, v, 1e-10)) {
      u = su;
      v = sv;
      if (!solve_pixel(residual, u, v, 1e-10)) continue;
    }
    xs.push_back(u);
    ys.push_back(v);
    if (open_at(sc, u, v)) ++visible;
  }
  if (xs.size() >= kEdge * 9 / 10) {
    const Outline pp = polygon(xs, ys);
    t.pupil_x = pp.cx;
    t.pupil_y = pp.cy;
    t.pupil_area = pp.area;
    t.pupil_edge_visible = static_cast<double>(visible) / kEdge;
  }
  if (ux.size() >= kEdge * 9 / 10) {
    const Outline pp = polygon(ux, uy);
    t.pupil_unrefracted_x = pp.cx;
    t.pupil_unrefracted_y = pp.cy;
  }
  // The limbus, on the outer surface: projected straight.
  {
    std::vector<double> lx, ly;
    for (int i = 0; i < kEdge; ++i) {
      const double phi = kTwoPi * i / kEdge;
      double su, sv;
      if (sc.cam.project(sc.R_ho * V3{sc.geo.limbus_x, sc.geo.limbus_r * std::cos(phi), sc.geo.limbus_r * std::sin(phi)} + sc.shift, su, sv)) {
        lx.push_back(su);
        ly.push_back(sv);
      }
    }
    if (lx.size() == kEdge) {
      const Outline pp = polygon(lx, ly);
      t.iris_x = pp.cx;
      t.iris_y = pp.cy;
      t.iris_diameter = 2 * std::sqrt(pp.area / kPi);
    }
  }
  // The corners of the eye: where the lids' margins meet, at their ends.
  for (const double s_end : {0.0, 1.0}) {
    double cu = kNaN, cv = kNaN;
    if (!sc.cam.project(sc.geo.lid_r * sc.lid_dir(Lids::alpha_of(s_end), sc.lids.upper(s_end)), cu, cv)) continue;
    (s_end == 0.0 ? t.corner_temporal_x : t.corner_nasal_x) = cu;
    (s_end == 0.0 ? t.corner_temporal_y : t.corner_nasal_y) = cv;
  }
  // The Purkinje images.
  t.leds = sc.nleds;
  for (int j = 0; j < sc.nleds; ++j) {
    if (!(sc.leds[static_cast<std::size_t>(j)].reach > 0)) continue;  // the eye is behind its axis: none of its light arrives
    for (int k = 0; k < 4; ++k) {
      PurkinjeImage& pi = t.purkinje[static_cast<std::size_t>(j)][static_cast<std::size_t>(k)];
      double x = 0, y = 0;
      bool through_pupil = solve_purkinje(sc, k, j, x, y);
      // P3 and P4 behind the iris (part of P3's disc can still show at the pupil's edge): where
      // they are, hidden.
      if (!through_pupil && (k < 2 || !solve_purkinje(sc, k, j, x, y, sc.no_iris()))) continue;
      pi.found = true;
      pi.x = x;
      pi.y = y;
      pi.reflectance = purkinje_weight(sc, k, x, y, through_pupil ? sc.pupil_r : sc.no_iris()) * sc.leds[static_cast<std::size_t>(j)].reach;
      pi.visible = through_pupil && x >= -0.5 && y >= -0.5 && x <= sc.width - 0.5 && y <= sc.height - 0.5 && open_at(sc, x, y);
    }
  }
  // The lid margins at the pupil's column.
  if (std::isfinite(t.pupil_x)) {
    for (int lid = 0; lid < 2; ++lid) {
      double best = kNaN, best_s = 2;
      double pu = kNaN, pv = kNaN, ps = 0;
      constexpr int kSteps = 2000;
      for (int i = 0; i <= kSteps; ++i) {
        const double s_ = 0.0005 + 0.999 * i / kSteps;
        const double eps = lid == 0 ? sc.lids.upper(s_) : sc.lids.lower(s_);
        double cu, cv;
        if (!sc.cam.project(sc.geo.lid_r * sc.lid_dir(Lids::alpha_of(s_), eps), cu, cv)) {
          pu = kNaN;
          continue;
        }
        if (std::isfinite(pu) && (pu - t.pupil_x) * (cu - t.pupil_x) <= 0 && pu != cu) {
          const double f = (t.pupil_x - pu) / (cu - pu);
          if (std::abs(ps - 0.5) < best_s) {
            best_s = std::abs(ps - 0.5);
            best = pv + f * (cv - pv);
          }
        }
        pu = cu;
        pv = cv;
        ps = s_;
      }
      (lid == 0 ? t.upper_lid_y : t.lower_lid_y) = best;
    }
  }
  // The lids' middles (halfway between the corners), as seen from the eye's center.
  t.upper_lid_deg = sc.lids.upper(0.5);
  t.lower_lid_deg = sc.lids.lower(0.5);
  {
    const V3 pc = sc.R_ho * V3{sc.geo.entrance_pupil_x, 0, 0} + sc.shift;
    t.mm_per_px = dot(pc - sc.cam.pos, sc.cam.fwd) / sc.cam.f;
  }
  return t;
}

// ---- The simple model (RENDERED-EYE-SPEC 12) ----

namespace {

/// A conic in full-sensor pixels, a u² + b uv + c v² + d u + e v + f, negative inside, and its
/// bounding box (empty if it isn't an ellipse).
struct Conic {
  double a = 0, b = 0, c = 0, d = 0, e = 0, f = 0;
  double u0 = 0, u1 = -1, v0 = 0, v1 = -1;
  [[nodiscard]] double at(double u, double v) const { return (a * u + b * v + d) * u + (c * v + e) * v + f; }
  [[nodiscard]] bool near(double u, double v) const { return u >= u0 - 1 && u <= u1 + 1 && v >= v0 - 1 && v <= v1 + 1; }
  /// How much of the pixel at (u, v) is inside, from its distance to the edge (to first order).
  [[nodiscard]] double cover(double u, double v) const {
    const double q = at(u, v);
    const double gu = 2 * a * u + b * v + d, gv = b * u + 2 * c * v + e;
    const double g2 = gu * gu + gv * gv;
    if (q * q >= g2) return q < 0 ? 1.0 : 0.0;  // a pixel or more from the edge
    return std::clamp(0.5 - q / std::sqrt(g2), 0.0, 1.0);
  }
};

/// The conic of the symmetric matrix S over (u, v, 1), with its bounding box: a line l touches it
/// when lᵀ adj(S) l = 0, and u = t is the line (1, 0, −t).
Conic conic_of(const double (&S)[3][3]) {
  Conic k;
  k.a = S[0][0];
  k.b = 2 * S[0][1];
  k.c = S[1][1];
  k.d = 2 * S[0][2];
  k.e = 2 * S[1][2];
  k.f = S[2][2];
  const double A00 = S[1][1] * S[2][2] - S[1][2] * S[1][2], A11 = S[0][0] * S[2][2] - S[0][2] * S[0][2];
  const double A22 = S[0][0] * S[1][1] - S[0][1] * S[0][1];
  const double A02 = S[0][1] * S[1][2] - S[1][1] * S[0][2], A12 = S[0][1] * S[0][2] - S[0][0] * S[1][2];
  auto range = [&](double aii, double ai2, double& lo, double& hi) {
    const double disc = ai2 * ai2 - aii * A22;
    if (disc < 0) return false;
    lo = (ai2 - std::sqrt(disc)) / A22;
    hi = (ai2 + std::sqrt(disc)) / A22;
    if (lo > hi) std::swap(lo, hi);
    return true;
  };
  if (!(A22 > 0) || !range(A00, A02, k.u0, k.u1) || !range(A11, A12, k.v0, k.v1)) {
    k.u0 = k.v0 = 0;
    k.u1 = k.v1 = -1;
  }
  return k;
}

/// The image of the circle of radius r around c, in the plane of the unit vectors e1 and e2 (head
/// frame): its points c + r (cos φ e1 + sin φ e2) map to the pixels H (cos φ, sin φ, 1), so the
/// conic is H⁻ᵀ diag(1, 1, −1) H⁻¹, negative inside.
Conic circle_image(const Camera& cam, V3 c, V3 e1, V3 e2, double r) {
  const V3 m0 = cam.f * cam.right + cam.cx * cam.fwd, m1 = cam.f * cam.down + cam.cy * cam.fwd, m2 = cam.fwd;
  auto image = [&](V3 v) { return V3{dot(m0, v), dot(m1, v), dot(m2, v)}; };
  const V3 h0 = image(r * e1), h1 = image(r * e2), h2 = image(c - cam.pos);
  const double det = dot(h0, cross(h1, h2));
  if (!(std::abs(det) > 1e-300)) return {};
  const V3 rows[3] = {(1.0 / det) * cross(h1, h2), (1.0 / det) * cross(h2, h0), (1.0 / det) * cross(h0, h1)};
  auto comp = [](V3 v, int i) { return i == 0 ? v.x : i == 1 ? v.y : v.z; };
  double S[3][3];
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) {
      S[i][j] = comp(rows[0], i) * comp(rows[0], j) + comp(rows[1], i) * comp(rows[1], j) - comp(rows[2], i) * comp(rows[2], j);
    }
  }
  return conic_of(S);
}

/// The silhouette of the sphere of radius r around the eye's center: the pixels whose rays m meet
/// it, (pos · m)² ≥ (m · m)(|pos|² − r²), with m linear in (u, v, 1).
Conic sphere_image(const Camera& cam, double r) {
  const V3 n[3] = {(1.0 / cam.f) * cam.right, (1.0 / cam.f) * cam.down,
                   cam.fwd - (cam.cx / cam.f) * cam.right - (cam.cy / cam.f) * cam.down};
  const double k = dot(cam.pos, cam.pos) - r * r;
  double S[3][3];
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) S[i][j] = k * dot(n[i], n[j]) - dot(n[i], cam.pos) * dot(n[j], cam.pos);
  }
  return conic_of(S);
}

/// The rows of the lids' margins at the columns [x0, x1) of the sensor, NaN beyond the eye's
/// corners: each margin projected at 96 points and joined by straight lines. `top` ends up the
/// smaller row of the two.
void lid_rows(const Scene& sc, int x0, int x1, float* top, float* bottom) {
  constexpr int kSteps = 96;
  const auto n = static_cast<std::size_t>(x1 - x0);
  std::fill(top, top + n, std::numeric_limits<float>::quiet_NaN());
  std::fill(bottom, bottom + n, std::numeric_limits<float>::quiet_NaN());
  for (int lid = 0; lid < 2; ++lid) {
    float* rows = lid == 0 ? top : bottom;
    double pu = kNaN, pv = kNaN;
    for (int i = 0; i <= kSteps; ++i) {
      const double s = static_cast<double>(i) / kSteps;
      double u = 0, v = 0;
      if (!sc.cam.project(sc.geo.lid_r * sc.lid_dir(Lids::alpha_of(s), lid == 0 ? sc.lids.upper(s) : sc.lids.lower(s)), u, v)) {
        pu = kNaN;
        continue;
      }
      if (std::isfinite(pu)) {
        const double lo = std::min(pu, u), hi = std::max(pu, u);
        const int xa = std::max(x0, static_cast<int>(std::ceil(lo))), xb = std::min(x1 - 1, static_cast<int>(std::floor(hi)));
        for (int x = xa; x <= xb; ++x) {
          float& r = rows[x - x0];
          if (std::isnan(r)) r = static_cast<float>(hi > lo ? pv + (v - pv) * (x - pu) / (u - pu) : v);
        }
      }
      pu = u;
      pv = v;
    }
  }
  for (std::size_t i = 0; i < n; ++i) {
    if (std::isnan(top[i]) || std::isnan(bottom[i])) {
      top[i] = bottom[i] = std::numeric_limits<float>::quiet_NaN();
    } else if (top[i] > bottom[i]) {
      std::swap(top[i], bottom[i]);
    }
  }
}

/// The flat gray levels (before exposure) of what the simple model draws, from the scene's own
/// lights, as the ray tracer shades them on average.
struct Levels {
  double skin = 0, sclera = 0, canthus = 0, iris = 0, pupil = 0;
};
Levels levels_of(const Scene& sc) {
  Levels l;
  for (const double eps : {sc.lids.upper_mid + 8, sc.lids.lower_mid - 8}) {  // the lids above and below, facing out
    l.skin += 0.5 * kAlbedoSkin * sc.irradiance(sc.geo.lid_r * sc.lid_dir(0.0, eps), sc.orbit_axis(), false);
  }
  for (int i = 0; i < 4; ++i) {  // the sclera around the limbus, 45° from the optical axis
    const double phi = kTwoPi * i / 4;
    const V3 n{std::cos(45 * kRadPerDeg), std::sin(45 * kRadPerDeg) * std::cos(phi), std::sin(45 * kRadPerDeg) * std::sin(phi)};
    l.sclera += 0.25 * sc.look.sclera_albedo * sc.irradiance(sc.geo.sclera_r * n, n, true);
  }
  double albedo = 0, lit = 0;
  for (int a = 0; a < 32; ++a) {
    for (int r = 0; r < 8; ++r) albedo += sc.iris->at(kTwoPi * a / 32, (r + 0.5) / 8) / 256;
  }
  for (int a = 0; a < 8; ++a) {  // around the iris's middle
    const double phi = kTwoPi * a / 8, rho = 0.5 * (sc.pupil_r + sc.geo.iris_r);
    lit += sc.irradiance(V3{sc.geo.iris_x, rho * std::cos(phi), rho * std::sin(phi)}, V3{1, 0, 0}, true) / 8;
  }
  constexpr double kIn = 0.97;  // what gets through the cornea's front (Fresnel)
  l.iris = albedo * lit * kIn;
  l.pupil = sc.fundus * kIn;
  l.canthus = sc.canthus;
  return l;
}

/// A Purkinje image as the simple model draws it: where the solver puts it, the LED's disc as its
/// surface mirrors it (radius R, focal length R / 2), and its radiance.
struct Spot {
  double u = 0, v = 0, radius = 0, radiance = 0;
};
std::vector<Spot> spots_of(const Scene& sc) {
  std::vector<Spot> out;
  const double kRadius[4] = {sc.geo.r1, sc.geo.r2, sc.geo.r3, sc.geo.r4};
  const double depth = dot(sc.R_ho * V3{sc.geo.c1 + sc.geo.r1, 0, 0} + sc.shift - sc.cam.pos, sc.cam.fwd);  // the corneal apex's
  for (int j = 0; j < sc.nleds; ++j) {
    const Light& l = sc.leds[static_cast<std::size_t>(j)];
    if (!(l.reach > 0)) continue;
    for (int k = 0; k < 4; ++k) {
      double u = 0, v = 0;
      if (!solve_purkinje(sc, k, j, u, v, sc.pupil_r, false)) continue;
      const double w = purkinje_weight(sc, k, u, v, sc.pupil_r);
      if (!(w > 0)) continue;
      const double mm = std::sqrt(l.r2) * 0.5 * kRadius[k] / norm(l.o - V3{sc.geo.c1, 0, 0});
      out.push_back({u, v, mm * sc.cam.f / depth, w * l.radiance});
    }
  }
  return out;
}

/// One eye's part of the image: its columns of the region (frame columns), and what's drawn there.
struct SimplePart {
  const Scene* sc = nullptr;
  int x0 = 0, x1 = 0;
};

/// The simple model's frame: per pixel, the lids' opening, then the globe's silhouette, the iris and
/// the pupil (the limbus and the pupil's circles projected straight), each a flat gray with an
/// antialiased edge; then exposure and noise; then the Purkinje images as spots. On the caller's
/// thread: each camera has its own.
void render_simple(Frame& frame, const RenderedEyeParams& p, int camera, const std::vector<SimplePart>& parts, const Rect& roi,
                   std::uint64_t noise_seed) {
  const int w = roi.width, h = roi.height;
  struct Drawn {
    SimplePart part;
    std::vector<float> top, bottom;
    int open_x0 = 0, open_x1 = 0;                 // the columns with an opening
    double open_top = kInf, open_bottom = -kInf;  // and its rows
    Conic globe, iris, pupil;
    Levels level;
    std::vector<Spot> spots;
  };
  std::vector<Drawn> drawn;
  for (const SimplePart& part : parts) {
    if (part.x0 >= part.x1) continue;
    Drawn d;
    d.part = part;
    const Scene& sc = *part.sc;
    d.top.resize(static_cast<std::size_t>(part.x1 - part.x0));
    d.bottom.resize(d.top.size());
    lid_rows(sc, roi.x + part.x0, roi.x + part.x1, d.top.data(), d.bottom.data());
    d.open_x0 = part.x1;
    d.open_x1 = part.x0;
    for (int x = part.x0; x < part.x1; ++x) {
      const auto i = static_cast<std::size_t>(x - part.x0);
      if (std::isnan(d.top[i])) continue;
      d.open_x0 = std::min(d.open_x0, x);
      d.open_x1 = std::max(d.open_x1, x + 1);
      d.open_top = std::min(d.open_top, static_cast<double>(d.top[i]));
      d.open_bottom = std::max(d.open_bottom, static_cast<double>(d.bottom[i]));
    }
    const V3 e1 = sc.R_ho * V3{0, 1, 0}, e2 = sc.R_ho * V3{0, 0, 1};
    d.globe = sphere_image(sc.cam, sc.geo.sclera_r);
    d.iris = circle_image(sc.cam, sc.R_ho * V3{sc.geo.limbus_x, 0, 0} + sc.shift, e1, e2, sc.geo.limbus_r);
    d.pupil = circle_image(sc.cam, sc.R_ho * V3{sc.geo.iris_x, 0, 0} + sc.shift, e1, e2, sc.pupil_r);
    d.level = levels_of(sc);
    d.spots = spots_of(sc);
    drawn.push_back(std::move(d));
  }
  const auto& cam = p.cameras[static_cast<std::size_t>(std::clamp(camera, 0, kRenderedMaxCameras - 1))];
  const double gain = std::pow(10.0, cam.gain_db / 20.0);
  const auto scale = static_cast<float>(cam.exposure_ms / 0.8 * gain);
  const auto sigma = static_cast<float>(p.noise * gain);
  const auto& table = noise_table();
  const std::size_t offset0 = static_cast<std::size_t>(mix(noise_seed + 0x5bd1e995ULL)) & (kNoiseSize - 1);
  // How open the lids are at a pixel: 0 closed, 1 open, between along the margins.
  auto open_at_pixel = [](const Drawn& d, int x, double sy) {
    const float t = d.top[static_cast<std::size_t>(x - d.part.x0)], b = d.bottom[static_cast<std::size_t>(x - d.part.x0)];
    if (!(sy > t - 0.5 && sy < b + 0.5)) return 0.0;  // NaN beyond the corners: closed
    return std::min({sy - t + 0.5, b - sy + 0.5, 1.0});
  };
  // A conic's columns on row v: where a u² + (b v + d) u + (c v² + e v + f) < 0.
  auto span = [](const Conic& k, double v, double& lo, double& hi) {
    if (!(k.a > 0) || v < k.v0 - 0.5 || v > k.v1 + 0.5) return false;
    const double B = k.b * v + k.d, C = (k.c * v + k.e) * v + k.f;
    const double disc = B * B - 4 * k.a * C;
    if (!(disc > 0)) return false;
    lo = (-B - std::sqrt(disc)) / (2 * k.a);
    hi = (-B + std::sqrt(disc)) / (2 * k.a);
    return true;
  };
  thread_local std::vector<float> lum, eye, open;
  lum.resize(static_cast<std::size_t>(w));
  eye.resize(lum.size());
  open.resize(lum.size());
  for (int y = 0; y < h; ++y) {
    const double sy = roi.y + y;
    for (const Drawn& d : drawn) {
      std::fill(lum.begin() + d.part.x0, lum.begin() + d.part.x1, static_cast<float>(d.level.skin));
      if (sy < d.open_top - 0.5 || sy > d.open_bottom + 0.5) continue;
      // The lids: how open each column is on this row (0 closed: past a margin by half a pixel).
      const int xa = d.open_x0, xb = d.open_x1 - 1;
      const auto syf = static_cast<float>(sy);
      for (int x = xa; x <= xb; ++x) {
        const auto i = static_cast<std::size_t>(x - d.part.x0);
        const float o = std::min(std::min(syf - d.top[i] + 0.5f, d.bottom[i] - syf + 0.5f), 1.0f);
        open[static_cast<std::size_t>(x)] = std::max(o, 0.0f);
      }
      // The eye under them: the canthus, then the globe, the iris and the pupil. Deep inside a conic
      // (inside on this row and the next ones, a pixel in from the ends) its level; near its edge
      // what it covers.
      std::fill(eye.begin() + xa, eye.begin() + xb + 1, static_cast<float>(d.level.canthus));
      for (const auto& [k, level] : {std::pair<const Conic*, double>{&d.globe, d.level.sclera}, {&d.iris, d.level.iris},
                                     {&d.pupil, d.level.pupil}}) {
        double lo[3], hi[3];
        bool any = false, all = true;
        double outer_lo = kInf, outer_hi = -kInf, inner_lo = -kInf, inner_hi = kInf;
        for (int r = 0; r < 3; ++r) {
          if (span(*k, sy + r - 1, lo[r], hi[r])) {
            any = true;
            outer_lo = std::min(outer_lo, lo[r]);
            outer_hi = std::max(outer_hi, hi[r]);
            inner_lo = std::max(inner_lo, lo[r]);
            inner_hi = std::min(inner_hi, hi[r]);
          } else {
            all = false;
          }
        }
        if (!any) continue;
        const int ca = std::max(xa, static_cast<int>(std::floor(outer_lo - 1.5)) - roi.x);
        const int cb = std::min(xb, static_cast<int>(std::ceil(outer_hi + 1.5)) - roi.x);
        // Deep inside: [ia, ib].
        int ia = cb + 1, ib = cb;
        if (all && inner_hi - inner_lo > 2) {
          ia = std::max(ca, static_cast<int>(std::ceil(inner_lo + 1)) - roi.x);
          ib = std::min(cb, static_cast<int>(std::floor(inner_hi - 1)) - roi.x);
          if (ia > ib) ia = cb + 1, ib = cb;
        }
        const auto lv = static_cast<float>(level);
        auto edge = [&](int from, int to) {
          for (int x = from; x <= to; ++x) {
            float& e = eye[static_cast<std::size_t>(x)];
            e += (lv - e) * static_cast<float>(k->cover(roi.x + x, sy));
          }
        };
        edge(ca, std::min(ia - 1, cb));
        if (ia <= ib) std::fill(eye.begin() + ia, eye.begin() + ib + 1, lv);
        edge(std::max(ib + 1, ia), cb);
      }
      for (int x = xa; x <= xb; ++x) {
        const auto i = static_cast<std::size_t>(x);
        lum[i] += (eye[i] - lum[i]) * open[i];
      }
    }
    // Exposure and noise, as the ray tracer's sensor.
    std::uint8_t* row = frame.mutable_row(y);
    const std::size_t base = (offset0 + static_cast<std::size_t>(y) * static_cast<std::size_t>(w)) & (kNoiseSize - 1);
    const int run = static_cast<int>(std::min<std::size_t>(static_cast<std::size_t>(w), kNoiseSize - base));
    const float* n0 = table.data() + base;
    const float* l = lum.data();
    for (int x = 0; x < run; ++x) row[x] = static_cast<std::uint8_t>(std::min(std::max(l[x] * scale + sigma * n0[x] + 0.5f, 0.0f), 255.0f));
    for (int x = run; x < w; ++x) {
      row[x] = static_cast<std::uint8_t>(std::min(std::max(l[x] * scale + sigma * table[static_cast<std::size_t>(x - run)] + 0.5f, 0.0f), 255.0f));
    }
  }
  // The Purkinje images, over the eye where the lids are open: a disc a pixel or more across, else
  // the LED's light spread by the optics' blur.
  const double blur = std::max(p.optics_blur, 0.5);
  for (const Drawn& d : drawn) {
    for (const Spot& s : d.spots) {
      const bool disc = s.radius >= 1.0;
      const double reach = disc ? s.radius + 1.0 : 3.0 * blur + s.radius;
      const double peak = disc ? s.radiance : s.radiance * s.radius * s.radius / (2 * blur * blur);
      const int xa = std::max(d.part.x0, static_cast<int>(std::floor(s.u - reach)) - roi.x);
      const int xb = std::min(d.part.x1 - 1, static_cast<int>(std::ceil(s.u + reach)) - roi.x);
      const int ya = std::max(0, static_cast<int>(std::floor(s.v - reach)) - roi.y);
      const int yb = std::min(h - 1, static_cast<int>(std::ceil(s.v + reach)) - roi.y);
      for (int y = ya; y <= yb; ++y) {
        std::uint8_t* row = frame.mutable_row(y);
        const double sy = roi.y + y;
        for (int x = xa; x <= xb; ++x) {
          const double lids = open_at_pixel(d, x, sy);
          if (lids <= 0) continue;
          const double dist = std::hypot(roi.x + x - s.u, sy - s.v);
          const double light = disc ? peak * std::clamp(s.radius + 0.5 - dist, 0.0, 1.0)
                                    : peak * std::exp(-dist * dist / (2 * blur * blur));
          row[x] = static_cast<std::uint8_t>(std::clamp(row[x] + light * lids * scale + 0.5, 0.0, 255.0));
        }
      }
    }
  }
}

}  // namespace

void render_rendered_eye(Frame& frame, const RenderedEyeParams& p, int camera, const RenderedEyeState& s, const Rect& roi,
                         std::uint64_t noise_seed) {
  render_rendered_camera(frame, p, camera, {s, s}, roi, noise_seed);
}

void render_rendered_camera(Frame& frame, const RenderedEyeParams& p, int camera,
                            const std::array<RenderedEyeState, kEyeCount>& states, const Rect& roi, std::uint64_t noise_seed) {
  // Each eye the camera sees is a scene of its own, on its columns of the sensor.
  struct Part {
    Scene sc;
    int x0, x1;  // full-sensor columns
    std::shared_ptr<const HeadMap> map;  // the head at this part's columns of the region
  };
  std::vector<Part> parts;
  for (const auto& view : rendered_eyes_of(p, camera)) {
    parts.push_back({make_scene(p, camera, view.eye, states[static_cast<std::size_t>(index(view.eye))]), view.x0, view.x1, nullptr});
  }
  // A camera that sees no eye (the rig's, which sees something else) shows the sensor's noise on black.
  const bool dark = parts.empty() && p.given;
  if (parts.empty() && !dark) parts.push_back({make_scene(p, camera, first_eye(p, camera), states[0]), 0, rendered_camera_width(p, camera), nullptr});
  if (p.model == RenderedModel::Simple) {
    std::vector<SimplePart> simple;
    for (const Part& part : parts) {
      simple.push_back({&part.sc, std::clamp(part.x0 - roi.x, 0, roi.width), std::clamp(part.x1 - roi.x, 0, roi.width)});
    }
    render_simple(frame, p, camera, simple, roi, noise_seed);
    return;
  }
  // The part of a column of the sensor (a pixel's rays all use its column's scene).
  auto part_of = [&](int sx) -> Part& {
    for (Part& part : parts) {
      if (sx >= part.x0 && sx < part.x1) return part;
    }
    return parts.back();
  };
  auto scene = [&](int sx) -> const Scene& { return part_of(sx).sc; };
  const int w = roi.width, h = roi.height;
  const int threads = p.threads > 0 ? p.threads : Workers::instance().size();
  if (!dark) {
    // The head each part sees, at its columns of the region: from the maps kept since a frame before.
    std::vector<int> first(parts.size(), std::numeric_limits<int>::max()), last(parts.size(), -1);
    for (int x = 0; x < w; ++x) {
      const auto k = static_cast<std::size_t>(&part_of(roi.x + x) - parts.data());
      first[k] = std::min(first[k], roi.x + x);
      last[k] = std::max(last[k], roi.x + x);
    }
    for (std::size_t k = 0; k < parts.size(); ++k) {
      if (last[k] >= first[k]) parts[k].map = head_map(parts[k].sc.head, Rect{first[k], roi.y, last[k] - first[k] + 1, h}, threads);
    }
  }
  const std::size_t n = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
  // Buffers kept per calling thread (one per camera). Named through references: a thread_local
  // named inside the lambdas would be the worker's own.
  struct Buffers {
    std::vector<float> rad, tmp;
    std::vector<std::uint64_t> ids;
    std::vector<std::uint8_t> flag;
  };
  thread_local Buffers buffers;
  auto& rad = buffers.rad;
  auto& tmp = buffers.tmp;
  auto& ids = buffers.ids;
  auto& flag = buffers.flag;
  rad.resize(n);  // the first pass writes every pixel, unless the camera sees no eye
  ids.resize(n);
  if (dark) rad.assign(n, 0.0f);

  // One ray per pixel.
  if (!dark) parallel_rows(h, threads, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      for (int x = 0; x < w; ++x) {
        const Part& part = part_of(roi.x + x);
        const Sample smp = shade(part.sc, roi.x + x, roi.y + y, part.map->at(roi.x + x, roi.y + y));
        const std::size_t i = static_cast<std::size_t>(y) * w + x;
        rad[i] = static_cast<float>(smp.radiance);
        ids[i] = smp.id;
      }
    }
  });

  // Edges and small reflections: more rays.
  const int ns = std::clamp(p.samples, 1, 8);
  if (ns > 1 && !dark) {
    std::vector<Rect> windows;
    for (const Part& part : parts) {
      const Scene& sc = part.sc;
      for (int j = 0; j < sc.nleds; ++j) {
        for (int k = 0; k < 4; ++k) {
          double u = 0, v = 0;
          if (solve_purkinje(sc, k, j, u, v) || (k >= 2 && solve_purkinje(sc, k, j, u, v, sc.no_iris()))) {
            windows.push_back(Rect{static_cast<int>(std::floor(u)) - 5 - roi.x, static_cast<int>(std::floor(v)) - 5 - roi.y, 12, 12});
          }
        }
      }
    }
    // Two pixels are an edge when they hit different things, but not the head's skin where it joins (kJoin).
    auto differ = [](std::uint64_t a, std::uint64_t b) {
      auto skin = [](std::uint64_t id) { return id <= kJoin; };
      return a != b && !((a == kJoin && skin(b)) || (b == kJoin && skin(a)));
    };
    // Decide from the first pass only, then render: the result doesn't depend on the order. 1: an edge or a small reflection; 2: one
    // whose whole neighborhood is in the lids' opening too, where the lids' margins can't pass between its rays: they skip the lids.
    auto classify = [&](int x, int y, bool window) -> std::uint8_t {
      const std::uint64_t id = ids[static_cast<std::size_t>(y) * w + x];
      bool edge = window, eye = (id & kCategoryMask) >= kCanthus;
      for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
          if (y + dy < 0 || y + dy >= h || x + dx < 0 || x + dx >= w) {
            eye = false;  // what is beyond the region is not known
            continue;
          }
          const std::uint64_t other = ids[static_cast<std::size_t>(y + dy) * w + x + dx];
          edge = edge || differ(id, other);
          eye = eye && (other & kCategoryMask) >= kCanthus;
        }
      }
      return edge ? (eye ? 2 : 1) : 0;
    };
    flag.assign(n, 0);
    parallel_rows(h, threads, [&](int y0, int y1) {
      for (int y = y0; y < y1; ++y) {
        for (int x = 0; x < w; ++x) {
          const std::uint64_t* here = &ids[static_cast<std::size_t>(y) * w + x];
          const std::uint64_t id = *here;
          // Most pixels are among their like.
          if (x > 0 && x + 1 < w && y > 0 && y + 1 < h && here[-1] == id && here[1] == id && here[-w] == id && here[-w - 1] == id &&
              here[-w + 1] == id && here[w] == id && here[w - 1] == id && here[w + 1] == id) {
            continue;
          }
          flag[static_cast<std::size_t>(y) * w + x] = classify(x, y, false);
        }
      }
    });
    for (const Rect& r : windows) {
      for (int y = std::max(r.y, 0); y < std::min(r.y + r.height, h); ++y) {
        for (int x = std::max(r.x, 0); x < std::min(r.x + r.width, w); ++x) {
          std::uint8_t& f = flag[static_cast<std::size_t>(y) * w + x];
          if (!f) f = classify(x, y, true);
        }
      }
    }
    parallel_rows(h, threads, [&](int y0, int y1) {
      for (int y = y0; y < y1; ++y) {
        for (int x = 0; x < w; ++x) {
          const std::size_t i = static_cast<std::size_t>(y) * w + x;
          if (!flag[i]) continue;
          const Scene& sc = scene(roi.x + x);
          double sum = 0;
          for (int sy = 0; sy < ns; ++sy) {
            for (int sx = 0; sx < ns; ++sx) {
              const double u = roi.x + x + (sx + 0.5) / ns - 0.5, v = roi.y + y + (sy + 0.5) / ns - 0.5;
              sum += (flag[i] == 2 ? shade_eye(sc, sc.cam.ray(u, v)) : shade(sc, u, v)).radiance;
            }
          }
          rad[i] = static_cast<float>(sum / (ns * ns));
        }
      }
    });
  }

  // Lashes, in front of everything: each covers part of a pixel (the most any of its segments
  // does), and lashes over each other combine, front to back in a fixed order. Each eye's on its
  // own columns.
  for (const Part& part : parts) {
    const Scene& sc = part.sc;
    if (sc.lash_ranges.empty()) continue;
    const int cx0 = std::max(part.x0 - roi.x, 0), cx1 = std::min(part.x1 - roi.x, w) - 1;
    if (cx0 > cx1) continue;
    parallel_rows(h, threads, [&](int y0, int y1) {
      std::vector<double> through(static_cast<std::size_t>(w)), light(static_cast<std::size_t>(w)), cover(static_cast<std::size_t>(w));
      for (int y = y0; y < y1; ++y) {
        const int sy = roi.y + y;
        std::fill(through.begin(), through.end(), 1.0);
        std::fill(light.begin(), light.end(), 0.0);
        int row_lo = w, row_hi = -1;  // the columns anything covers on this row
        for (const LashRange& r : sc.lash_ranges) {
          if (sy < r.ymin || sy > r.ymax) continue;
          // The columns this lash's segments reach on this row.
          std::array<int, kLashSegments> first_col{}, last_col{};
          std::array<std::size_t, kLashSegments> which{};
          int reaching = 0, xa = w, xb = -1;
          for (std::size_t k = r.first; k < r.last; ++k) {
            int sa, sb;
            if (!sc.lashes[k].row_span(sy, sa, sb)) continue;
            which[static_cast<std::size_t>(reaching)] = k;
            first_col[static_cast<std::size_t>(reaching)] = std::max(sa - roi.x, cx0);
            last_col[static_cast<std::size_t>(reaching)] = std::min(sb - roi.x, cx1);
            xa = std::min(xa, first_col[static_cast<std::size_t>(reaching)]);
            xb = std::max(xb, last_col[static_cast<std::size_t>(reaching)]);
            ++reaching;
          }
          if (xa > xb) continue;
          row_lo = std::min(row_lo, xa);
          row_hi = std::max(row_hi, xb);
          std::fill(cover.begin() + xa, cover.begin() + xb + 1, 0.0);
          for (int q = 0; q < reaching; ++q) {
            const Segment& seg = sc.lashes[which[static_cast<std::size_t>(q)]];
            for (int x = first_col[static_cast<std::size_t>(q)]; x <= last_col[static_cast<std::size_t>(q)]; ++x) {
              cover[static_cast<std::size_t>(x)] = std::max(cover[static_cast<std::size_t>(x)], Scene::segment_cover(seg, roi.x + x, sy));
            }
          }
          const double radiance = sc.lashes[r.first].radiance;
          for (int x = xa; x <= xb; ++x) {
            const double c = cover[static_cast<std::size_t>(x)];
            if (c <= 0) continue;
            light[static_cast<std::size_t>(x)] += through[static_cast<std::size_t>(x)] * c * radiance;
            through[static_cast<std::size_t>(x)] *= 1.0 - c;
          }
        }
        for (int x = row_lo; x <= row_hi; ++x) {
          const double t = through[static_cast<std::size_t>(x)];
          if (t >= 1.0) continue;
          const std::size_t i = static_cast<std::size_t>(y) * w + x;
          rad[i] = static_cast<float>(t * rad[i] + light[static_cast<std::size_t>(x)]);
        }
      }
    });
  }

  // The optics' blur.
  if (p.optics_blur > 0.05) {
    const int radius = static_cast<int>(std::ceil(3.0 * p.optics_blur));
    std::vector<float> k(static_cast<std::size_t>(2 * radius + 1));
    double sum = 0;
    for (int i = -radius; i <= radius; ++i) sum += k[static_cast<std::size_t>(i + radius)] = static_cast<float>(std::exp(-i * i / (2.0 * p.optics_blur * p.optics_blur)));
    for (auto& x : k) x = static_cast<float>(x / sum);
    // A row at a time, each tap over the whole row (the sums in the same order as a pixel at a time, so the same bytes).
    tmp.assign(n, 0.0f);
    parallel_rows(h, threads, [&](int y0, int y1) {
      std::vector<float> padded(static_cast<std::size_t>(w + 2 * radius));
      for (int y = y0; y < y1; ++y) {
        const float* in = &rad[static_cast<std::size_t>(y) * w];
        float* out = &tmp[static_cast<std::size_t>(y) * w];
        for (int x = 0; x < w + 2 * radius; ++x) padded[static_cast<std::size_t>(x)] = in[std::clamp(x - radius, 0, w - 1)];
        for (int i = 0; i <= 2 * radius; ++i) {
          const float ki = k[static_cast<std::size_t>(i)];
          const float* src = &padded[static_cast<std::size_t>(i)];
          for (int x = 0; x < w; ++x) out[x] += ki * src[x];
        }
      }
    });
    parallel_rows(h, threads, [&](int y0, int y1) {
      for (int y = y0; y < y1; ++y) {
        float* out = &rad[static_cast<std::size_t>(y) * w];
        std::fill(out, out + w, 0.0f);
        for (int i = 0; i <= 2 * radius; ++i) {
          const float ki = k[static_cast<std::size_t>(i)];
          const float* src = &tmp[static_cast<std::size_t>(std::clamp(y + i - radius, 0, h - 1)) * w];
          for (int x = 0; x < w; ++x) out[x] += ki * src[x];
        }
      }
    });
  }

  // The sensor: exposure, gain, noise, 8 bits.
  const auto& cam = p.cameras[static_cast<std::size_t>(std::clamp(camera, 0, kRenderedMaxCameras - 1))];
  const double gain = std::pow(10.0, cam.gain_db / 20.0);
  const auto scale = static_cast<float>(cam.exposure_ms / 0.8 * gain);
  const auto sigma = static_cast<float>(p.noise * gain);
  const auto& table = noise_table();
  const std::size_t offset0 = static_cast<std::size_t>(mix(noise_seed + 0x5bd1e995ULL)) & (kNoiseSize - 1);
  parallel_rows(h, threads, [&](int y0, int y1) {
    std::vector<float> noise(static_cast<std::size_t>(w));  // the table's numbers for a row
    for (int y = y0; y < y1; ++y) {
      std::uint8_t* row = frame.mutable_row(y);
      const float* in = &rad[static_cast<std::size_t>(y) * w];
      const std::size_t first = (offset0 + static_cast<std::size_t>(y) * w) & (kNoiseSize - 1);
      const std::size_t until_wrap = std::min(static_cast<std::size_t>(w), kNoiseSize - first);
      std::memcpy(noise.data(), &table[first], until_wrap * sizeof(float));
      std::memcpy(noise.data() + until_wrap, table.data(), (static_cast<std::size_t>(w) - until_wrap) * sizeof(float));
      for (int x = 0; x < w; ++x) {
        float v = in[x] * scale;
        if (sigma > 0.0f) v += sigma * noise[static_cast<std::size_t>(x)];
        row[x] = static_cast<std::uint8_t>(std::clamp(v + 0.5f, 0.0f, 255.0f));
      }
    }
  });
}

Rect rendered_roi(const RenderedEyeParams& p, int camera) {
  const Rect& r = p.cameras[static_cast<std::size_t>(std::clamp(camera, 0, kRenderedMaxCameras - 1))].roi;
  const int sw = rendered_camera_width(p, camera), sh = rendered_camera_height(p, camera);
  if (r.width <= 0 || r.height <= 0) return Rect{0, 0, sw, sh};
  constexpr int kMin = 16;
  const int w = std::clamp(r.width, kMin, sw);
  const int h = std::clamp(r.height, kMin, sh);
  const int x = std::clamp(r.x, 0, sw - w);
  const int y = std::clamp(r.y, 0, sh - h);
  return Rect{x, y, w, h};
}

namespace {
/// The frame period of `cameras` cameras: 1 / frame_rate, never shorter than the longest exposure.
double period_of(const RenderedEyeParams& p, int cameras) {
  double period = 1.0 / p.frame_rate;
  for (int c = 0; c < std::min(cameras, kRenderedMaxCameras); ++c) period = std::max(period, p.cameras[static_cast<std::size_t>(c)].exposure_ms / 1000.0);
  return period;
}
}  // namespace

double rendered_period(const RenderedEyeParams& p) { return period_of(p, rendered_camera_count(p)); }

// ---- The source ----

RenderedEyeSource::RenderedEyeSource(RenderedEyeParams params, int cameras)
    : params_(params), cameras_(cameras > 0 ? std::min(cameras, kRenderedMaxCameras) : rendered_camera_count(params)) {}

void RenderedEyeSource::hand_rig() {
  if (!settings_) return;
  const auto snap = settings_->snapshot();
  const Rig& rig = snap->rig();
  const int n = static_cast<int>(rig.cameras.size());
  if (n < 1 || n > kRenderedMaxCameras) {
    throw std::runtime_error("the rig has " + std::to_string(n) + " cameras, the rendered eyes draw 1 to " + std::to_string(kRenderedMaxCameras));
  }
  if (rig.shared.lights.size() > static_cast<std::size_t>(kRenderedMaxLights)) {
    throw std::runtime_error("the rig has " + std::to_string(rig.shared.lights.size()) + " lights, the rendered eyes draw at most " +
                             std::to_string(kRenderedMaxLights) + " (every camera draws all of them): remove some in the rig");
  }
  std::lock_guard lock(params_mutex_);
  refresh_params();
  params_.given = true;
  params_.given_cameras = n;
  for (int c = 0; c < n; ++c) {
    auto& cam = params_.cameras[static_cast<std::size_t>(c)];
    pose_camera(cam, rig.cameras[static_cast<std::size_t>(c)], true);
    cam.sees_left = cam.sees_right = false;
    const int i = settings_->index_of(camera_sees_path(c));
    const auto* sees = i >= 0 ? std::get_if<std::string>(&snap->value(i)) : nullptr;
    const std::string view = sees ? *sees : std::string();
    cam.sees_left = view == "left eye" || view == "both eyes";
    cam.sees_right = view == "right eye" || view == "both eyes";
  }
  params_.given_lights = static_cast<int>(rig.shared.lights.size());
  for (int j = 0; j < params_.given_lights; ++j) {
    const RigLight& l = rig.shared.lights[static_cast<std::size_t>(j)];
    params_.light[static_cast<std::size_t>(j)] = l;
  }
}

void RenderedEyeSource::open() { hand_rig(); }

RenderedEyeParams RenderedEyeSource::params() const {
  std::lock_guard lock(params_mutex_);
  refresh_params();
  return params_;
}

int RenderedEyeSource::camera_count(const RenderedEyeParams& p) const { return p.given ? p.given_cameras : cameras_; }

std::vector<CameraInfo> RenderedEyeSource::cameras() const {
  const RenderedEyeParams p = params();
  const int n = camera_count(p);
  const double rate = 1.0 / period_of(p, n);
  std::vector<CameraInfo> out;
  for (int c = 0; c < n; ++c) {
    const auto eyes = rendered_eyes_of(p, c);
    std::string name = "rendered ";
    if (eyes.empty()) name += "camera " + std::to_string(c);
    else if (eyes.size() > 1) name += "both eyes";
    else name += to_string(eyes[0].eye);
    if (p.rig == RenderedCameraRig::ThreePerEye && !p.given) name += " " + std::to_string(c % 3 + 1);
    if (p.rig == RenderedCameraRig::Five && !p.given && c > 0) name += c <= 2 ? " close-up" : " side";
    out.push_back({name, FrameRole::Eye, rendered_camera_width(p, c), rendered_camera_height(p, c), rate, false, CameraClock::Simulated});
  }
  return out;
}

std::optional<CameraReport> RenderedEyeSource::report(int camera) const {
  const auto cams = cameras();
  if (camera < 0 || camera >= static_cast<int>(cams.size())) return std::nullopt;
  const RenderedEyeParams p = params();
  const auto& cam = p.cameras[static_cast<std::size_t>(camera)];
  CameraReport r;
  r.device = cams[static_cast<std::size_t>(camera)].name;
  r.sensor_width = rendered_camera_width(p, camera);
  r.sensor_height = rendered_camera_height(p, camera);
  r.roi = rendered_roi(p, camera);
  r.exposure_ms = cam.exposure_ms;
  r.gain_db = cam.gain_db;
  r.note = simulated_camera_note(cam.roi, r.roi, p.frame_rate, 1.0 / period_of(p, camera_count(p)));
  return r;
}

Capabilities RenderedEyeSource::capabilities() const {
  Capabilities c;
  c.hardware_timestamps = true;
  c.movable_roi = true;
  c.exposure_control = true;
  return c;
}

std::vector<EyeRegion> RenderedEyeSource::views() const {
  const RenderedEyeParams p = params();
  std::vector<EyeRegion> out;
  for (Eye e : kEyes) {
    for (int c = 0; c < rendered_camera_count(p); ++c) {
      const auto eyes = rendered_eyes_of(p, c);
      for (const auto& v : eyes) {
        if (v.eye != e) continue;
        EyeRegion r;
        r.camera = c;
        r.eye = e;
        if (eyes.size() > 1) {
          // Its half of the sensor, within what the camera sends.
          const Rect roi = rendered_roi(p, c);
          const int x0 = std::max(v.x0, roi.x), x1 = std::min(v.x1, roi.x + roi.width);
          if (x1 > x0) r.region = Rect{x0, roi.y, x1 - x0, roi.height};
        }
        out.push_back(r);
      }
    }
  }
  return out;
}

std::array<EyeRegion, kEyeCount> RenderedEyeSource::eye_mapping() const {
  std::array<EyeRegion, kEyeCount> m{};
  for (const auto& v : views()) {
    auto& r = m[static_cast<std::size_t>(index(v.eye))];
    if (r.camera < 0) r = v;
  }
  return m;
}

void RenderedEyeSource::declare_settings(Settings& settings) {
  settings_ = &settings;
  const RenderedEyeParams& d = params_;
  const std::string p = settings_prefix();
  // The simulated world (the PI, 2026-11-25): the interface keeps these in the Rig, folded, grouped by these sections; a camera's own
  // controls (region, exposure, gain) are the device's.
  Settings::AsSimulation simulation;
  Settings::section("Setup");
  settings.declare_choice(p + "model", to_string(d.model), {"ray traced", "simple"},
                          "How the eyes are drawn. ray traced: refraction through the cornea, the iris's texture, "
                          "shading, lashes and P1 to P4 (milliseconds a frame). simple: the same eyes, rigs, lights "
                          "and truth as flat shapes: the globe, the iris and the pupil projected straight (no "
                          "cornea), the lids, P1 to P4 as spots; fast enough for several cameras at hundreds of Hz.");
  settings.declare_int(p + "width", d.width, 64, 2048, "px", "Sensor width of a camera whose rig entry gives none (rig.camera<N>.sensor_width 0).", Live::Idle);
  settings.declare_int(p + "height", d.height, 64, 2048, "px", "Sensor height of a camera whose rig entry gives none.", Live::Idle);
  GroupDesc sensor;
  sensor.path = p + "sensor";
  sensor.kind = GroupKind::Size;
  sensor.label = "Sensor";
  sensor.help = "The sensor of a camera whose rig entry gives none, in pixels.";
  sensor.parts = {{"width", p + "width"}, {"height", p + "height"}};
  settings.declare_group(std::move(sensor));
  settings.declare_double(p + "ipd", d.ipd, 40, 80, "mm",
                          "Distance between the subject's eyes' centers of rotation. The rig's cameras and lights stay where the rig puts them, so a wider "
                          "or narrower subject sits differently in them.", Live::Idle);
  // The subject in the rig (PLUGINS-SPEC 8.12): the cameras and lights stay where the rig puts them.
  Settings::section("Subject's head");
  settings.declare_double(p + "head_x", d.head_x, -50, 50, "mm", "The subject's head, forward of where the rig expects it.");
  settings.declare_double(p + "head_y", d.head_y, -50, 50, "mm", "To the subject's right of where the rig expects it (y +; to the left, negative).");
  settings.declare_double(p + "head_z", d.head_z, -50, 50, "mm", "Below where the rig expects it (z +; above, negative).");
  {
    GroupDesc head;  // one row (UI-SPEC 13.3)
    head.path = p + "head";
    head.kind = GroupKind::Point;
    head.label = "Subject's head";
    head.help = "Where the subject's head sits from where the rig expects it, mm: forward, to the left, up.";
    head.parts = {{"x", p + "head_x"}, {"y", p + "head_y"}, {"z", p + "head_z"}};
    settings.declare_group(std::move(head));
  }
  settings.declare_double(p + "head_roll", d.head_roll, -30, 30, "deg",
                          "The subject's head rolled (right ear down +): one eye higher than the other.");
  settings.declare_double(p + "eyes_wider", d.eyes_wider, -20, 20, "mm",
                          "How much farther apart the subject's eyes are than ipd, where the rig expects them.");
  Settings::section("Image");
  settings.declare_double(p + "noise", d.noise, 0, 30, "gray level", "Standard deviation of the sensor noise.");
  // Not named `blur`: that is the steps' smoothing before a threshold, a kernel's radius in whole px (PLUGINS-SPEC 8.15).
  settings.declare_double(p + "optics_blur", d.optics_blur, 0, 5, "px",
                          "Blur of the camera's optics: a Gaussian of this σ, in pixels (a filter on the image, so in px, not mm).");
  settings.declare_int(p + "samples", d.samples, 1, 8, "",
                       "Rays per side of a pixel at edges (the pupil's, the lids', the reflections'): 4 gives 16.");
  {
    ParamDesc threads;
    threads.path = p + "threads";
    threads.type = ParamType::Int;
    threads.default_value = std::int64_t{d.threads};
    threads.min = 0;
    threads.max = 256;
    threads.help = "Threads that render (0: all cores).";
    threads.named = {{std::int64_t{0}, "All cores"}};
    settings.declare(std::move(threads));
  }
  Settings::section("Subject's eye");
  settings.declare_double(p + "motion", d.motion, 0, 3, "", "Scale of the eye movements (0 = still).");
  settings.declare_double(p + "torsion", d.torsion, 0, 20, "deg", "Amplitude of torsion about the line of sight.");
  settings.declare_bool(p + "listing", d.listing, "The eye follows Listing's law (torsion at oblique positions).");
  settings.declare_double(p + "pupil_diameter", d.pupil_diameter, 0.2, 12, "mm",
                          "The real pupil's diameter (seen through the cornea it looks 13 % bigger for Le Grand's eye; a mouse's is about 1 mm, a cat's about 10).");
  settings.declare_double(p + "pupil_variation", d.pupil_variation, 0, 0.5, "",
                          "Slow changes of the pupil's size, a fraction of its diameter.");
  settings.declare_double(p + "kappa", d.kappa, -80, 80, "deg", "The line of sight is this far nasal of the optical axis (a lateral-eyed animal's is tens of degrees).");
  settings.declare_double(p + "reach_ratio", d.reach_ratio, 0.5, 1.5, "",
                          "The pupil's reach up and down over its reach aside: 1 is one center of rotation; below 1 the eye "
                          "turns about two axes, the horizontal one deeper, and the globe moves with the visual axis.");
  settings.declare_double(p + "upper_lid", d.upper_lid, -20, 45, "deg",
                          "Height of the upper lid's margin, straight-ahead gaze, seen from the eye's center.");
  settings.declare_double(p + "lower_lid", d.lower_lid, -45, 10, "deg", "Height of the lower lid's margin.");
  settings.declare_double(p + "lid_follow", d.lid_follow, 0, 1.5, "",
                          "How much the upper lid follows the eye up and down (the lower lid follows 0.3 times as much).");
  settings.declare_double(p + "blinks", d.blinks, 0, 60, "per minute", "Blinks.");
  Settings::section("Look");
  settings.declare_bool(p + "lashes", d.lashes, "Draw eyelashes.");
  settings.declare_bool(p + "mascara", d.mascara,
                        "Thick, dark lashes, as with mascara: to test the steps that look at the lids.");
  settings.declare_double(p + "sclera_albedo", d.look.sclera_albedo, 0.02, 1.0, "",
                          "How bright the sclera is (the human's white of the eye 0.74): a pigmented sclera is darker.");
  settings.declare_double(p + "iris_albedo", d.look.iris_albedo, 0.1, 3.0, "", "The iris's brightness, times the human texture's: a dark iris is below 1.");
  settings.declare_double(p + "iris_contrast", d.look.iris_contrast, 0.0, 3.0, "",
                          "The iris texture's contrast, times the human texture's: a flat dark iris is below 1, a coarse fibrous one above.");
  settings.declare_int(p + "upper_lashes", d.look.upper_lashes, 0, 300, "", "How many lashes on the upper lid (0: none).");
  settings.declare_int(p + "lower_lashes", d.look.lower_lashes, 0, 150, "", "How many lashes on the lower lid (0: none).");
  settings.declare_double(p + "lash_length", d.look.lash_length, 0.0, 3.0, "", "The lashes' length, times the human's at the eye's scale.");
  settings.declare_double(p + "fur", d.look.fur, 0.0, 1.0, "", "0: the human's smooth skin around the eye; toward 1: fur, streaks of hair along the orbit's rays.");
  {
    ParamDesc seed;  // a number that names an iris: typed (UI-SPEC 13.3)
    seed.path = p + "iris_seed";
    seed.type = ParamType::Int;
    seed.default_value = std::int64_t{d.iris_seed};
    seed.min = 0;
    seed.max = 1000000;
    seed.help = "Which iris pattern (each number is another iris).";
    seed.typed = true;
    settings.declare(std::move(seed));
  }
  Settings::section("Light");
  settings.declare_double(p + "led_power", d.led_power, 0, 20, "",
                          "Brightness of the LEDs (1: the sclera at about 190 gray levels at 0.8 ms).");
  settings.declare_double(p + "led_radius", d.led_radius, 0.1, 20, "mm",
                          "Radius of each light's disc (the lights are the rig's).");
}

// Rendering takes milliseconds per frame: above what the computer can render, frames are dropped (offline processing gets them all).
std::optional<NumberLimits> RenderedEyeSource::frame_rate_limits() const { return NumberLimits{1, 2000, params_.frame_rate}; }

// The cameras' own controls are the standards (D538), the device's: where the cameras are, their lenses and the lights are the rig's.
std::optional<CameraControls> RenderedEyeSource::camera_controls(int camera) const {
  if (camera < 0 || camera >= kRenderedMaxCameras) return std::nullopt;
  const auto& cam = params_.cameras[static_cast<std::size_t>(camera)];
  CameraControls c;
  c.window = CameraWindow{{0, 100000, cam.roi.x}, {0, 100000, cam.roi.y}, {0, 100000, cam.roi.width}, {0, 100000, cam.roi.height}};
  c.exposure_ms = NumberLimits{0.02, 20, cam.exposure_ms};
  c.gain_db = NumberLimits{0, 24, cam.gain_db};
  return c;
}

void RenderedEyeSource::refresh_params() const {
  if (!settings_) return;
  const auto snap = settings_->snapshot();
  if (snap->version() == seen_version_) return;
  seen_version_ = snap->version();
  auto idx = [&](const std::string& path) { return settings_->index_of(path); };
  auto get_d = [&](const std::string& path, double& out) {
    if (const int i = idx(path); i >= 0) out = std::get<double>(snap->value(i));
  };
  auto get_i = [&](const std::string& path, int& out) {
    if (const int i = idx(path); i >= 0) out = static_cast<int>(std::get<std::int64_t>(snap->value(i)));
  };
  auto get_b = [&](const std::string& path, bool& out) {
    if (const int i = idx(path); i >= 0) out = std::get<bool>(snap->value(i));
  };
  auto get_s = [&](const std::string& path) -> std::string {
    const int i = idx(path);
    return i >= 0 ? std::get<std::string>(snap->value(i)) : std::string{};
  };
  const std::string p = settings_prefix();
  const std::string model = get_s(p + "model");
  for (auto m : {RenderedModel::RayTraced, RenderedModel::Simple}) {
    if (model == to_string(m)) params_.model = m;
  }
  // The kind of eye drawn is the subject's (subject.population, and its edited copy): chosen once, in Settings · Eye model, for what is
  // calibrated and what is drawn (the PI, 2026-11-25). A profile of a rendered source says which it is.
  if (const std::string name = get_s(kSubjectPopulation); !name.empty()) {
    const std::string key = name + '|' + get_s(kSubjectPopulationEdited);
    if (key != population_key_) {
      population_key_ = key;
      params_.population = name;
      params_.geometry = EyeSurfaces::from_population(population_of(*snap));
    }
  }
  params_.frame_rate = read_frame_rate(*snap, id(), params_.frame_rate);
  get_i(p + "width", params_.width);
  get_i(p + "height", params_.height);
  get_d(p + "ipd", params_.ipd);
  get_d(p + "head_x", params_.head_x);
  get_d(p + "head_y", params_.head_y);
  get_d(p + "head_z", params_.head_z);
  get_d(p + "head_roll", params_.head_roll);
  get_d(p + "eyes_wider", params_.eyes_wider);
  get_d(p + "noise", params_.noise);
  get_d(p + "optics_blur", params_.optics_blur);
  get_i(p + "samples", params_.samples);
  get_i(p + "threads", params_.threads);
  get_d(p + "motion", params_.motion);
  get_d(kRigScreenDistance, params_.look_distance_mm);  // the free movement converges on the screen
  get_d(p + "torsion", params_.torsion);
  get_b(p + "listing", params_.listing);
  get_d(p + "pupil_diameter", params_.pupil_diameter);
  get_d(p + "pupil_variation", params_.pupil_variation);
  get_d(p + "kappa", params_.kappa);
  get_d(p + "reach_ratio", params_.reach_ratio);
  get_d(p + "upper_lid", params_.upper_lid);
  get_d(p + "lower_lid", params_.lower_lid);
  get_d(p + "lid_follow", params_.lid_follow);
  get_d(p + "blinks", params_.blinks);
  get_b(p + "lashes", params_.lashes);
  get_b(p + "mascara", params_.mascara);
  get_d(p + "sclera_albedo", params_.look.sclera_albedo);
  get_d(p + "iris_albedo", params_.look.iris_albedo);
  get_d(p + "iris_contrast", params_.look.iris_contrast);
  get_i(p + "upper_lashes", params_.look.upper_lashes);
  get_i(p + "lower_lashes", params_.look.lower_lashes);
  get_d(p + "lash_length", params_.look.lash_length);
  get_d(p + "fur", params_.look.fur);
  get_i(p + "iris_seed", params_.iris_seed);
  get_d(p + "led_power", params_.led_power);
  get_d(p + "led_radius", params_.led_radius);
  for (int c = 0; c < kRenderedMaxCameras; ++c) {
    auto& cam = params_.cameras[static_cast<std::size_t>(c)];
    CameraValues v;
    v.roi = cam.roi;
    v.exposure_ms = cam.exposure_ms;
    v.gain_db = cam.gain_db;
    read_camera_values(*snap, id(), c, v);
    cam.roi = v.roi;
    cam.exposure_ms = v.exposure_ms;
    cam.gain_db = v.gain_db;
  }
}

void RenderedEyeSource::start(Pacing pacing) {
  FrameSource::start(pacing);
  {
    std::lock_guard lock(params_mutex_);
    seen_version_ = 0;  // read them all again
    refresh_params();
  }
  {
    std::lock_guard lock(kept_mutex_);
    for (auto& k : kept_) k.clear();
  }
  stopping_ = false;
  {
    std::lock_guard lock(rig_mutex_);
    rig_frames_.clear();
    taken_ = {};
    rendering_ = {};
    returned_at_ = {};
    anchor_k_ = 0;
    anchor_t_ = 0.0;
    period_ = 0.0;
  }
  t0_ = now() + 0.01;
  subject_.restart();  // the frames' times start again
}

void RenderedEyeSource::stop() {
  stopping_ = true;
  std::lock_guard lock(rig_mutex_);  // a camera waiting for the others sees it
  rig_changed_.notify_all();
}

std::array<RenderedEyeState, kEyeCount> RenderedEyeSource::states_at(double t, const RenderedEyeParams& p) const {
  const std::array<Eye, kEyeCount> eyes{Eye::Left, Eye::Right};
  const EyePlaces places{rendered_subject_eye(p, eyes[0]), rendered_subject_eye(p, eyes[1])};
  const auto looking = subject_.gaze(t, places);
  std::array<RenderedEyeState, kEyeCount> out;
  for (std::size_t e = 0; e < out.size(); ++e) {
    if (!looking) {
      out[e] = rendered_eye_state(eyes[e], t, p);
      continue;
    }
    // At the target, each eye from its own place: its direction in the head's frame, the head
    // rolled (head_roll) against the rig the target is on.
    Target at = (*looking)[e];
    if (p.head_roll != 0.0) {
      const V3 h = axis_angle(V3{1, 0, 0}, -p.head_roll * kRadPerDeg) * fick_dir(at.h, at.v);
      angles_of_direction({.x = h.x, .y = h.y, .z = h.z}, at.h, at.v);
    }
    out[e] = rendered_eye_looking(eyes[e], t, at.h, at.v, p);
  }
  return out;
}

namespace {
bool camera_in_rig(const RenderedEyeParams& p, int camera) { return camera >= 0 && camera < rendered_camera_count(p); }
}  // namespace

std::optional<RenderedEyeState> RenderedEyeSource::state(int camera, Eye eye, std::uint64_t frame_number) const {
  if (camera < 0 || camera >= kRenderedMaxCameras) return std::nullopt;
  std::lock_guard lock(kept_mutex_);
  for (const auto& k : kept_[static_cast<std::size_t>(camera)]) {
    if (k.frame_number == frame_number) return k.states[static_cast<std::size_t>(index(eye))];
  }
  return std::nullopt;
}

std::optional<RenderedEyeTruth> RenderedEyeSource::truth(int camera, Eye eye, std::uint64_t frame_number) const {
  if (camera < 0 || camera >= kRenderedMaxCameras) return std::nullopt;
  std::optional<Kept> found;
  {
    std::lock_guard lock(kept_mutex_);
    for (const auto& k : kept_[static_cast<std::size_t>(camera)]) {
      if (k.frame_number == frame_number) found = k;
    }
  }
  if (!found) return std::nullopt;
  return rendered_eye_truth(found->params, camera, eye, found->states[static_cast<std::size_t>(index(eye))]);
}

std::optional<RenderedEyeState> RenderedEyeSource::state(int camera, std::uint64_t frame_number) const {
  return state(camera, first_eye(params(), camera), frame_number);
}

std::optional<RenderedEyeTruth> RenderedEyeSource::truth(int camera, std::uint64_t frame_number) const {
  return truth(camera, first_eye(params(), camera), frame_number);
}

bool RenderedEyeSource::grab_full_frame(int camera, Frame& frame) {
  // Idle, before any Start: the rig is handed now, the first time a picture is wanted (and again at each Start).
  if (settings_) {
    bool handed = false;
    {
      std::lock_guard lock(params_mutex_);
      handed = params_.given;
    }
    if (!handed) {
      try {
        hand_rig();
      } catch (const std::exception&) {
        return false;
      }
    }
  }
  const RenderedEyeParams p = params();
  if (!camera_in_rig(p, camera)) return false;
  const double t = std::max(0.0, now() - t0_.load());
  const Rect sensor{0, 0, rendered_camera_width(p, camera), rendered_camera_height(p, camera)};
  frame.resize(sensor.width, sensor.height);
  render_rendered_camera(frame, p, camera, states_at(t, p), sensor, 1);
  auto& info = frame.mutable_info();
  info.camera = camera;
  info.role = FrameRole::Eye;
  info.roi = sensor;
  info.source_position = -1;
  info.exposure_ms = p.cameras[static_cast<std::size_t>(camera)].exposure_ms;  // what it simulates
  info.gain_db = p.cameras[static_cast<std::size_t>(camera)].gain_db;
  return true;
}

namespace {
// Like a camera with an SDK buffer (as the synthetic source): a late grab gets the buffered frame;
// when the buffer overflows, frames are lost and the number jumps.
constexpr double kRigBuffer = 0.05;
// How long the rig waits for a camera still on the frame before its newest that isn't rendering
// it (away in the tracker): far longer than the tracker is away between frames, so a camera that
// has stopped holds the rig once, this long, and is then left behind.
constexpr double kRigStall = 0.25;
// The rig's frames remembered: every camera's last frame is among them unless one has stopped.
constexpr std::size_t kRigFramesKept = 512;
}  // namespace

std::optional<RenderedEyeSource::RigFrame> RenderedEyeSource::take_frame(int camera, const RenderedEyeParams& p) {
  const auto c = static_cast<std::size_t>(camera);
  const bool real_time = pacing_ == Pacing::RealTime;
  const int cameras = rendered_camera_count(p);
  const double t0 = t0_.load();
  std::unique_lock lock(rig_mutex_);
  auto time_of = [&](std::uint64_t n) {
    return anchor_t_ + (static_cast<double>(n) - static_cast<double>(anchor_k_)) * period_;
  };
  RigFrame f;
  for (;;) {
    if (stopping_) return std::nullopt;
    const auto next = !taken_[c] ? rig_frames_.begin()
                                 : std::upper_bound(rig_frames_.begin(), rig_frames_.end(), *taken_[c],
                                                    [](std::uint64_t n, const RigFrame& r) { return n < r.number; });
    if (next != rig_frames_.end()) {
      // The rig took frames since this camera's last: it takes the next.
      f = *next;
      if (real_time && std::next(next) != rig_frames_.end() && now() - (t0 + next->time) > kRigBuffer) {
        // A camera the rig didn't wait for (it was away): its buffer lost that one; the rig's newest.
        f = rig_frames_.back();
      } else if (const std::uint64_t want = taken_[c] ? *taken_[c] + 1 : 0; !real_time && next->number != want) {
        // Offline every frame, even those the rig no longer remembers (this camera far behind).
        f = {want, time_of(want), std::nullopt};
      }
      break;
    }
    // This camera is the first to need a new frame: it decides the rig's next. In real time it
    // first waits for the cameras still on the frame before the newest, so that the rig keeps
    // only frames all its cameras take: cameras triggered together lose the same frames. One
    // rendering it comes soon; one away in the tracker is waited for kRigStall at most.
    if (real_time && rig_frames_.size() >= 2) {
      const std::uint64_t behind = rig_frames_[rig_frames_.size() - 2].number;
      bool wait = false;
      double until = std::numeric_limits<double>::infinity();
      for (int o = 0; o < cameras; ++o) {
        const auto oc = static_cast<std::size_t>(o);
        if (o == camera || taken_[oc] != behind) continue;
        if (rendering_[oc]) {
          wait = true;
        } else if (const double give_up = returned_at_[oc] + kRigStall; now() < give_up) {
          wait = true;
          until = std::min(until, give_up);
        }
      }
      if (wait) {
        if (std::isinf(until)) {
          rig_changed_.wait(lock);
        } else {
          rig_changed_.wait_for(lock, std::chrono::duration<double>(until - now()));
        }
        continue;
      }
    }
    const std::uint64_t first = rig_frames_.empty() ? 0 : rig_frames_.back().number + 1;
    const double period = rendered_period(p);
    if (period != period_) {
      if (period_ > 0) {
        anchor_t_ = time_of(first);
        anchor_k_ = first;
      }
      period_ = period;
    }
    std::uint64_t n = first;
    if (real_time) {
      // Late past the buffer: the rig lost frames, every camera the same ones.
      const double late = now() - (t0 + time_of(n));
      if (late > kRigBuffer) n += static_cast<std::uint64_t>((late - kRigBuffer) / period) + 1;
    }
    rig_frames_.push_back({n, time_of(n), std::nullopt});
    while (rig_frames_.size() > kRigFramesKept) rig_frames_.pop_front();
    f = rig_frames_.back();
    break;
  }
  taken_[c] = f.number;
  rendering_[c] = true;
  lock.unlock();
  rig_changed_.notify_all();
  return f;
}

std::array<RenderedEyeState, kEyeCount> RenderedEyeSource::rig_states(const RigFrame& f, const RenderedEyeParams& p) {
  std::lock_guard lock(rig_mutex_);
  const auto it = std::lower_bound(rig_frames_.begin(), rig_frames_.end(), f.number,
                                   [](const RigFrame& r, std::uint64_t n) { return r.number < n; });
  if (it == rig_frames_.end() || it->number != f.number) return states_at(f.time, p);  // no longer remembered
  if (!it->states) it->states = states_at(f.time, p);
  return *it->states;
}

bool RenderedEyeSource::grab(int camera, Frame& frame) {
  if (stopping_) return false;
  const RenderedEyeParams p = params();
  if (!camera_in_rig(p, camera)) return false;
  const auto c = static_cast<std::size_t>(camera);
  const std::optional<RigFrame> f = take_frame(camera, p);
  if (!f) return false;
  struct Returned {  // however it returns, the camera has stopped rendering its frame
    RenderedEyeSource& s;
    std::size_t c;
    ~Returned() {
      {
        std::lock_guard lock(s.rig_mutex_);
        s.rendering_[c] = false;
        s.returned_at_[c] = now();
      }
      s.rig_changed_.notify_all();
    }
  } returned{*this, c};
  if (pacing_ == Pacing::RealTime) {
    sleep_until(t0_.load() + f->time);
    if (stopping_) return false;
  }
  const Rect roi = rendered_roi(p, camera);
  frame.resize(roi.width, roi.height);
  const auto states = rig_states(*f, p);
  render_rendered_camera(frame, p, camera, states, roi, f->number * kRenderedMaxCameras + static_cast<std::uint64_t>(camera));
  {
    std::lock_guard lock(kept_mutex_);
    auto& kept = kept_[c];
    kept.push_back({f->number, states, p});
    while (kept.size() > 512) kept.pop_front();
  }
  auto& info = frame.mutable_info();
  info.camera = camera;
  info.role = FrameRole::Eye;
  info.frame_number = f->number;
  info.hw_timestamp = f->time;
  info.host_timestamp = now();
  subject_.frame_at(f->time);
  info.roi = roi;
  info.source_position = -1;
  info.exposure_ms = p.cameras[c].exposure_ms;  // what it simulates
  info.gain_db = p.cameras[c].gain_db;
  return true;
}

}  // namespace oi
