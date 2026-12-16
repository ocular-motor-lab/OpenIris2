// The iris pattern (PLUGINS-SPEC 8.5.1): the iris read on rings around the pupil, on the eye through
// the eye model and its cornea (which bends the light from the iris), and matched
// against another by normalized cross-correlation, then in wedges whose own shifts give the turn
// with the distortion around the iris fitted out. The torsion step reads it on every frame; the eye
// model's fit from eye movements reads it on many frames at once.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "openiris/eye_model.hpp"
#include "openiris/geometry.hpp"

namespace oi {

class Frame;

/// An 8-bit gray image, its pixel (0, 0) at full-sensor (x0, y0).
struct GrayView {
  const std::uint8_t* data = nullptr;
  int width = 0, height = 0, stride = 0;
  int x0 = 0, y0 = 0;
  /// A frame's luminance, where its region of interest is on the sensor.
  [[nodiscard]] static GrayView of(const Frame& frame);
  /// Bilinear gray level at full-sensor (x, y); NaN outside.
  [[nodiscard]] float at(double x, double y) const;
};

/// A disc left out of the pattern (a glint and its halo): its center, full-sensor px, and its radius
/// squared.
struct IrisMask {
  double x = 0, y = 0, r2 = 0;
};

class IrisPattern {
 public:
  static constexpr int kWedges = 12;
  static constexpr int kMaxShift = 180;  ///< samples: 45° at 0.25° a sample
  /// Each ring's samples are clipped at this many of its spreads (read).
  static constexpr float kClip = 1.5f;


  /// `rings` × `angles` samples.
  void resize(int rings, int angles);
  [[nodiscard]] int rings() const { return rings_; }
  [[nodiscard]] int angles() const { return angles_; }
  [[nodiscard]] std::size_t size() const { return static_cast<std::size_t>(rings_) * static_cast<std::size_t>(angles_); }

  /// Reads the iris of `eye` (its camera in the frame `eye` is given in) on `image` into `out`
  /// (rings × angles, innermost ring first, NaN where it isn't seen): around the pupil seen at
  /// `pupil` (its radius `pupil_r`, px: its ellipse's longest half-axis, which the oblique view
  /// doesn't shorten), on the iris's tissue, from 15 % to 70 % of the way from the
  /// pupil's edge to the iris's root (Daugman's sheet: each ring on the same tissue whatever the
  /// pupil's size), on the real iris's plane, the eye turned as Listing's law says for its pupil's
  /// axis (alpha fixed in it), the pupil's axis and the rings seen through the cornea. False when
  /// the pupil's size isn't known. Each ring's fine
  /// structure: minus its moving average over 30°, in units of its spread, clipped at 1.5. False
  /// when the pupil's axis or the rings can't be placed. `gray`, when given (a debug image,
  /// PLUGINS-SPEC 10): each ring's gray levels as read, before its filtering (rings × angles, NaN
  /// where nothing counted).
  bool read(const Eye3D& eye, const GrayView& image, const Point& pupil, double pupil_r, const std::vector<IrisMask>& masks,
            float* out, float* gray = nullptr);
  /// The pupil's frame last read (its axis, left and up): a shift found is a turn about the axis
  /// from it.
  [[nodiscard]] const Quaternion& pupil_frame() const { return pupil_frame_; }
  /// Where the ring of radius `rho` (mm on the plane read) meets angle `a` (rad, from the pupil's
  /// left toward its up) in the image, as last read.
  [[nodiscard]] Point ring_point(double rho, double a) const;
  [[nodiscard]] double inner() const { return inner_; }
  [[nodiscard]] double outer() const { return outer_; }

  /// `pattern` against `reference` (both read the same size): the shift (samples, refined) and the
  /// peak correlation over the whole iris within ±`max_shift` samples; then, from each wedge's own
  /// shift near that peak, the turn with the distortion around the iris fitted out. Returns the
  /// samples the peak rests on.
  int correlate(const float* pattern, const float* reference, int max_shift, double step, double& shift, double& peak);
  /// Each wedge's weight in the last fit (0: it didn't count).
  [[nodiscard]] const std::array<double, kWedges>& wedge_weights() const { return wedge_weight_; }
  /// The distortion around the iris the last fit let free, deg: once around (cos, sin) and twice
  /// around (cos, sin), the angle from the pupil's left toward its up; NaN when the wedges gave no
  /// fit. What the eye model doesn't account for: once around, the rings' center against the
  /// reference's, relative to the iris (either frame's pupil center measured off), twice around, the
  /// view's foreshortening or a cornea that isn't a sphere.
  [[nodiscard]] const std::array<double, 4>& distortion() const { return distortion_; }

 private:
  struct Sums {
    double c = 0, r = 0, cc = 0, rr = 0, cr = 0;
    int n = 0;
    void add(const Sums& o) { c += o.c, r += o.r, cc += o.cc, rr += o.rr, cr += o.cr, n += o.n; }
    [[nodiscard]] double ncc() const;
  };
  void filter_ring(float* out);
  double fit_wedges(int max_shift, int center, double step);
  [[nodiscard]] static std::size_t at(int w, int s, int max_shift) {
    return static_cast<std::size_t>(w * (2 * max_shift + 1) + s + max_shift);
  }

  int rings_ = 0, angles_ = 0;
  std::vector<float> raw_, scratch_, sum_;
  std::vector<int> count_;
  std::vector<Sums> wsums_;
  std::array<double, kWedges> wedge_weight_{};
  std::array<double, 4> distortion_{};
  std::array<double, 2 * kMaxShift + 1> ncc_{};
  // The plane last read: its center `d` (mm), its left `u` and up `w`, the eye and camera.
  Eye3D eye_;
  Vec3 d_{}, u_{}, w_{};
  Quaternion pupil_frame_{.w = 1.0, .x = 0.0, .y = 0.0, .z = 0.0};
  double inner_ = 0, outer_ = 0;
  // Where the rings show through the cornea, on a grid of radii and angles, interpolated between.
  std::vector<Point> grid_;
};

}  // namespace oi
