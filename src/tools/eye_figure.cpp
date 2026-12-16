// The eye model's figure for the documentation (PLUGINS-SPEC 8.5.3, docs/images/eye-model.svg),
// drawn from the code's own numbers so it stays true to eye_model.hpp: run
// `openiris2-render --eye-model-figure docs/images/eye-model.svg` again when the model changes.
//
// Left, the default eye from above, each part with its number as EyeShape, eye_outline,
// cornea_cap_rad, typical_corners and the typical alpha give them. Right, a ray-traced rendered eye
// (RENDERED-EYE-SPEC: Le Grand's full eye, the cornea refracting) with the default eye model of
// the same eye drawn over it through the same camera (Camera::project, eye_project, eye_glint), and
// how far apart they are: what the model leaves out shows, nothing is adjusted to hide it.
#include "eye_figure.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "openiris/eye_model.hpp"
#include "openiris/frame.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/rig.hpp"

namespace oi {
namespace {

// ---- A gray PNG, deflated with the fixed Huffman codes (RFC 1951 3.2.6), for the frame in the SVG ----

class BitWriter {
 public:
  /// `count` bits of `value`, least significant first (extra bits, headers).
  void bits(std::uint32_t value, int count) {
    for (int i = 0; i < count; ++i) {
      if (used_ == 0) out.push_back(0);
      if ((value >> i) & 1U) out.back() = static_cast<std::uint8_t>(out.back() | (1U << used_));
      used_ = (used_ + 1) & 7;
    }
  }
  /// A Huffman code: most significant bit first.
  void code(std::uint32_t value, int length) {
    for (int i = length - 1; i >= 0; --i) bits((value >> i) & 1U, 1);
  }
  std::vector<std::uint8_t> out;

 private:
  int used_ = 0;  // bits used of the last byte
};

void literal(BitWriter& w, int symbol) {
  if (symbol < 144) {
    w.code(static_cast<std::uint32_t>(0x30 + symbol), 8);
  } else if (symbol < 256) {
    w.code(static_cast<std::uint32_t>(0x190 + symbol - 144), 9);
  } else if (symbol < 280) {
    w.code(static_cast<std::uint32_t>(symbol - 256), 7);
  } else {
    w.code(static_cast<std::uint32_t>(0xC0 + symbol - 280), 8);
  }
}

void copy(BitWriter& w, int length, int distance) {
  static constexpr std::array<int, 29> kLength{3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                               31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
  static constexpr std::array<int, 29> kLengthExtra{0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                    2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
  static constexpr std::array<int, 30> kDistance{1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                                 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
  static constexpr std::array<int, 30> kDistanceExtra{0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                                      6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
  std::size_t i = kLength.size() - 1;
  while (kLength[i] > length) --i;
  literal(w, 257 + static_cast<int>(i));
  w.bits(static_cast<std::uint32_t>(length - kLength[i]), kLengthExtra[i]);
  std::size_t j = kDistance.size() - 1;
  while (kDistance[j] > distance) --j;
  w.code(static_cast<std::uint32_t>(j), 5);
  w.bits(static_cast<std::uint32_t>(distance - kDistance[j]), kDistanceExtra[j]);
}

/// One fixed-code block: the longest earlier match (hash chains, a 32 KiB window), else a literal.
std::vector<std::uint8_t> deflate(const std::vector<std::uint8_t>& in) {
  constexpr int kHashBits = 15, kChain = 64, kWindow = 32768, kMax = 258;
  BitWriter w;
  w.bits(1, 1);  // the last block
  w.bits(1, 2);  // fixed codes
  const std::size_t n = in.size();
  std::vector<int> head(std::size_t{1} << kHashBits, -1), prev(n, -1);
  auto hash = [&](std::size_t i) {
    return static_cast<std::size_t>((in[i] << 10) ^ (in[i + 1] << 5) ^ in[i + 2]) & ((std::size_t{1} << kHashBits) - 1);
  };
  auto insert = [&](std::size_t i) {
    if (i + 2 >= n) return;
    const std::size_t h = hash(i);
    prev[i] = head[h];
    head[h] = static_cast<int>(i);
  };
  std::size_t i = 0;
  while (i < n) {
    int best = 0, distance = 0;
    if (i + 2 < n) {
      const int most = static_cast<int>(std::min<std::size_t>(kMax, n - i));
      int at = head[hash(i)];
      for (int k = 0; k < kChain && at >= 0 && static_cast<int>(i) - at <= kWindow; ++k, at = prev[static_cast<std::size_t>(at)]) {
        int length = 0;
        while (length < most && in[static_cast<std::size_t>(at + length)] == in[i + static_cast<std::size_t>(length)]) ++length;
        if (length > best) {
          best = length;
          distance = static_cast<int>(i) - at;
          if (length == most) break;
        }
      }
    }
    if (best >= 3) {
      copy(w, best, distance);
      for (int k = 0; k < best; ++k) insert(i + static_cast<std::size_t>(k));
      i += static_cast<std::size_t>(best);
    } else {
      literal(w, in[i]);
      insert(i);
      ++i;
    }
  }
  literal(w, 256);  // the block's end
  return w.out;
}

std::uint32_t crc32(const std::uint8_t* p, std::size_t n, std::uint32_t c = 0xFFFFFFFFU) {
  static const std::array<std::uint32_t, 256> table = [] {
    std::array<std::uint32_t, 256> t{};
    for (std::uint32_t k = 0; k < 256; ++k) {
      std::uint32_t v = k;
      for (int b = 0; b < 8; ++b) v = (v & 1U) ? 0xEDB88320U ^ (v >> 1) : v >> 1;
      t[k] = v;
    }
    return t;
  }();
  for (std::size_t i = 0; i < n; ++i) c = table[(c ^ p[i]) & 0xFFU] ^ (c >> 8);
  return c;
}

void put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
  for (int s = 24; s >= 0; s -= 8) out.push_back(static_cast<std::uint8_t>(v >> s));
}

void chunk(std::vector<std::uint8_t>& png, const char* type, const std::vector<std::uint8_t>& data) {
  put32(png, static_cast<std::uint32_t>(data.size()));
  std::vector<std::uint8_t> body(type, type + 4);
  body.insert(body.end(), data.begin(), data.end());
  png.insert(png.end(), body.begin(), body.end());
  put32(png, crc32(body.data(), body.size()) ^ 0xFFFFFFFFU);
}

/// An 8-bit gray PNG of `frame`: each row with the filter that leaves the smallest residuals.
std::vector<std::uint8_t> png_of(const Frame& frame) {
  const int w = frame.width(), h = frame.height();
  std::vector<std::uint8_t> raw, above(static_cast<std::size_t>(w), 0), best, trial(static_cast<std::size_t>(w));
  raw.reserve(static_cast<std::size_t>(h) * static_cast<std::size_t>(w + 1));
  for (int y = 0; y < h; ++y) {
    const std::uint8_t* row = frame.row(y);
    long best_sum = -1;
    int best_filter = 0;
    for (int f = 0; f <= 4; ++f) {
      long sum = 0;
      for (int x = 0; x < w; ++x) {
        const int a = x > 0 ? row[x - 1] : 0, b = above[static_cast<std::size_t>(x)], c = x > 0 ? above[static_cast<std::size_t>(x - 1)] : 0;
        int predicted = 0;
        if (f == 1) predicted = a;
        if (f == 2) predicted = b;
        if (f == 3) predicted = (a + b) / 2;
        if (f == 4) {
          const int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
          predicted = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
        }
        const auto v = static_cast<std::uint8_t>(row[x] - predicted);
        trial[static_cast<std::size_t>(x)] = v;
        sum += std::abs(static_cast<int>(static_cast<std::int8_t>(v)));
      }
      if (best_sum < 0 || sum < best_sum) {
        best_sum = sum;
        best_filter = f;
        best = trial;
      }
    }
    raw.push_back(static_cast<std::uint8_t>(best_filter));
    raw.insert(raw.end(), best.begin(), best.end());
    std::copy_n(row, w, above.begin());
  }
  std::vector<std::uint8_t> z{0x78, 0x01};  // zlib: deflate, a 32 KiB window
  const auto d = deflate(raw);
  z.insert(z.end(), d.begin(), d.end());
  std::uint32_t a = 1, b = 0;
  for (std::uint8_t v : raw) {
    a = (a + v) % 65521U;
    b = (b + a) % 65521U;
  }
  put32(z, (b << 16) | a);
  std::vector<std::uint8_t> png{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  std::vector<std::uint8_t> header;
  put32(header, static_cast<std::uint32_t>(w));
  put32(header, static_cast<std::uint32_t>(h));
  header.insert(header.end(), {8, 0, 0, 0, 0});  // 8 bits of gray, deflate, filtered, not interlaced
  chunk(png, "IHDR", header);
  chunk(png, "IDAT", z);
  chunk(png, "IEND", {});
  return png;
}

std::string base64(const std::vector<std::uint8_t>& in) {
  static const char* const k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((in.size() + 2) / 3 * 4);
  for (std::size_t i = 0; i < in.size(); i += 3) {
    const std::uint32_t v = (static_cast<std::uint32_t>(in[i]) << 16) | (i + 1 < in.size() ? in[i + 1] << 8 : 0) |
                            (i + 2 < in.size() ? in[i + 2] : 0);
    out += k[(v >> 18) & 63];
    out += k[(v >> 12) & 63];
    out += i + 1 < in.size() ? k[(v >> 6) & 63] : '=';
    out += i + 2 < in.size() ? k[v & 63] : '=';
  }
  return out;
}

// ---- SVG ----

std::string format(const char* fmt, ...) {
  va_list args;
  va_start(args, fmt);
  va_list again;
  va_copy(again, args);
  const int n = std::vsnprintf(nullptr, 0, fmt, args);
  va_end(args);
  std::string s(static_cast<std::size_t>(std::max(n, 0)) + 1, '\0');
  std::vsnprintf(s.data(), s.size(), fmt, again);
  va_end(again);
  s.resize(static_cast<std::size_t>(std::max(n, 0)));
  return s;
}

std::string escape(const std::string& text) {
  std::string out;
  for (char c : text) {
    if (c == '&') out += "&amp;";
    else if (c == '<') out += "&lt;";
    else if (c == '>') out += "&gt;";
    else out += c;
  }
  return out;
}

struct P2 {
  double x = 0, y = 0;
};

struct Svg {
  std::string s;
  void line(P2 a, P2 b, const char* color, double width, const char* dash = nullptr) {
    s += format(R"(<line x1="%.1f" y1="%.1f" x2="%.1f" y2="%.1f" stroke="%s" stroke-width="%.2f"%s/>)", a.x, a.y, b.x, b.y, color,
                width, dash ? format(R"( stroke-dasharray="%s")", dash).c_str() : "");
    s += "\n";
  }
  void path(const std::vector<P2>& pts, const char* color, double width, const char* dash = nullptr, bool closed = false) {
    if (pts.size() < 2) return;
    s += R"(<path d=")";
    for (std::size_t i = 0; i < pts.size(); ++i) s += format("%s%.1f %.1f ", i == 0 ? "M" : "L", pts[i].x, pts[i].y);
    if (closed) s += "Z";
    s += format(R"(" fill="none" stroke="%s" stroke-width="%.2f" stroke-linejoin="round"%s/>)", color, width,
                dash ? format(R"( stroke-dasharray="%s")", dash).c_str() : "");
    s += "\n";
  }
  void dot(P2 c, double r, const char* fill, const char* stroke = "none", double width = 0) {
    s += format(R"(<circle cx="%.1f" cy="%.1f" r="%.1f" fill="%s" stroke="%s" stroke-width="%.2f"/>)", c.x, c.y, r, fill, stroke, width);
    s += "\n";
  }
  /// Text, one line per entry, `anchor` start, middle or end; `size` px.
  void text(P2 at, const std::vector<std::string>& lines, const char* color, double size = 13, const char* anchor = "start",
            bool bold = false) {
    s += format(R"(<text x="%.1f" y="%.1f" font-size="%.1f" fill="%s" text-anchor="%s"%s>)", at.x, at.y, size, color, anchor,
                bold ? R"( font-weight="600")" : "");
    for (std::size_t i = 0; i < lines.size(); ++i) {
      s += format(R"(<tspan x="%.1f" dy="%.1f">)", at.x, i == 0 ? 0.0 : size * 1.25) + escape(lines[i]) + "</tspan>";
    }
    s += "</text>\n";
  }
  /// A plus, a cross (`turned`), or a diamond (`diamond`), with a white halo so it shows on the image.
  void mark(P2 c, double r, const char* color, bool turned, bool diamond = false) {
    for (int pass = 0; pass < 2; ++pass) {
      const char* stroke = pass == 0 ? "white" : color;
      const double width = pass == 0 ? 4.0 : 2.0;
      if (diamond) {
        path({{c.x, c.y - r}, {c.x + r, c.y}, {c.x, c.y + r}, {c.x - r, c.y}}, stroke, width, nullptr, true);
      } else if (turned) {
        const double d = r * 0.75;
        line({c.x - d, c.y - d}, {c.x + d, c.y + d}, stroke, width);
        line({c.x - d, c.y + d}, {c.x + d, c.y - d}, stroke, width);
      } else {
        line({c.x - r, c.y}, {c.x + r, c.y}, stroke, width);
        line({c.x, c.y - r}, {c.x, c.y + r}, stroke, width);
      }
    }
  }
};

// The parts' colors, the same in both panels.
constexpr const char* kGlobe = "#1f6fb4";
constexpr const char* kCornea = "#e8710a";
constexpr const char* kIris = "#1e9e4a";
constexpr const char* kPupil = "#8e44ad";
constexpr const char* kSight = "#d62728";
constexpr const char* kAxis = "#555555";
constexpr const char* kLids = "#b8860b";
constexpr const char* kGlint = "#e0218a";
constexpr const char* kInk = "#222222";
constexpr const char* kDim = "#666666";

/// "below" or "above" for a vertical angle, "nasal" or "temporal" for a horizontal one of the right
/// eye (its nose to the subject's left: h < 0).
const char* vertical_word(double v) { return v < 0 ? "below" : "above"; }
const char* horizontal_word(double h) { return h < 0 ? "nasal" : "temporal"; }

}  // namespace

int write_eye_model_figure(const std::string& path) {
  // ---- The eye, as the code has it: the default eye model's numbers, the right eye ----
  constexpr int kRight = 1;
  const EyeShape shape;
  const double iris_mm = kTypicalIrisMm;
  const EyeOutline outline = eye_outline(shape, iris_mm);
  const double cap = cornea_cap_rad(shape, iris_mm);  // the cornea's normal at the limbus: where the glints end
  const double arc_cap = std::asin(outline.limbus_radius_mm / shape.cornea_radius_mm);  // the vertex sphere drawn, out to the limbus's ring
  const EyeCorners corners = typical_corners(kRight, shape);
  const double alpha_h = typical_alpha_h_deg(kRight);

  // Two rows, 1000 px wide, so the text stays readable at a page's width: A on top, B under it.
  Svg svg;
  constexpr double kWidth = 1000, kHeight = 1160;
  svg.s += format(R"(<svg xmlns="http://www.w3.org/2000/svg" width="%.0f" height="%.0f" viewBox="0 0 %.0f %.0f" )"
                  R"(font-family="Helvetica, Arial, sans-serif">)",
                  kWidth, kHeight, kWidth, kHeight);
  svg.s += "\n";
  svg.s += format(R"(<rect width="%.0f" height="%.0f" fill="white"/>)", kWidth, kHeight) + "\n";

  // ---- A: the eye from above, looking straight ahead (a section through its center) ----
  // The page: forward to the right, the subject's left up (the right eye's nose up), 15 px a mm.
  const double s = 15.0;
  const P2 origin{420, 365};
  auto at = [&](const Vec3& v) { return P2{origin.x + s * v.x, origin.y + s * v.y}; };  // y is the subject's right: down the page
  Eye3D eye;
  eye.shape = shape;
  eye.alpha_h = alpha_h;
  eye.iris_mm = iris_mm;
  const Vec3 ahead = fick_direction(0, 0);
  const Vec3 axis = pupil_axis_of(eye, ahead, 0.0);
  const Vec3 u = unit(Vec3{.x = axis.x, .y = axis.y, .z = 0.0});
  const Vec3 n{.x = u.y, .y = -u.x, .z = 0.0};  // across the axis, toward the nose (the right eye's: the subject's left, -y)
  auto on = [&](const Vec3& c, double r, double t) { return c + r * (std::cos(t) * u + std::sin(t) * n); };  // around the axis
  auto arc = [&](const Vec3& c, double r, double from, double to, const Vec3& e1, const Vec3& e2) {
    std::vector<P2> pts;
    const int steps = std::max(8, static_cast<int>(std::abs(to - from) / kRadPerDeg / 2));
    for (int i = 0; i <= steps; ++i) {
      const double t = from + (to - from) * i / steps;
      pts.push_back(at(c + r * (std::cos(t) * e1 + std::sin(t) * e2)));
    }
    return pts;
  };
  const Vec3 x_axis{.x = 1, .y = 0, .z = 0}, y_axis{.x = 0, .y = 1, .z = 0};
  const Vec3 center{.x = 0, .y = 0, .z = 0};
  const Vec3 cornea_center = shape.cornea_offset_mm * u;
  const Vec3 pupil = shape.pupil_distance_mm * u;
  const Vec3 apex = shape.apex_mm() * u;
  const Vec3 limbus_n = outline.limbus_depth_mm * u + outline.limbus_radius_mm * n;  // the limbus, nasal side
  const Vec3 limbus_t = outline.limbus_depth_mm * u - outline.limbus_radius_mm * n;
  const double limbus_angle = std::atan2(outline.limbus_radius_mm, outline.limbus_depth_mm);
  const Vec3 inner = corners.radius_mm * fick_direction(corners.inner_h, corners.inner_v);
  const Vec3 outer = corners.radius_mm * fick_direction(corners.outer_h, corners.outer_v);
  constexpr double kReach = 21.5;  // mm: how far the axis and the line of sight are drawn

  svg.text({24, 32}, {"A   The eye model from above: the right eye looking straight ahead"}, kInk, 17, "start", true);
  svg.text({24, 52}, {"A section through the center of rotation, the default eye's numbers as the code has them (eye_model.hpp)."}, kDim,
           13);
  // The lids' sphere, from corner to corner across the front.
  svg.path(arc(center, corners.radius_mm, std::atan2(outer.y, outer.x), std::atan2(inner.y, inner.x), x_axis, y_axis), kLids, 1.6,
           "2 4");
  // The pupil's sphere, whole.
  svg.path(arc(center, shape.pupil_distance_mm, 0, 2 * kPi, u, n), kPupil, 1.2, "5 4");
  // The cornea's sphere: its cap solid, to the limbus; the rest faint.
  svg.path(arc(cornea_center, shape.cornea_radius_mm, arc_cap, 2 * kPi - arc_cap, u, n), kCornea, 0.9, "2 3");
  svg.path(arc(cornea_center, shape.cornea_radius_mm, -arc_cap, arc_cap, u, n), kCornea, 2.6);
  // The globe: the sclera's sphere, behind the limbus.
  svg.path(arc(center, outline.globe_radius_mm, limbus_angle, 2 * kPi - limbus_angle, u, n), kGlobe, 2.6);
  // The iris, limbus to limbus.
  svg.line(at(limbus_t), at(limbus_n), kIris, 3.0);
  // The optical axis and the line of sight (gaze) from the center of rotation, and alpha between.
  svg.line(at(-13.0 * u), at(kReach * u), kAxis, 1.3, "7 3 1.5 3");
  svg.line(at(center), at(kReach * ahead), kSight, 2.0);
  svg.path({at((kReach - 0.9) * ahead + 0.45 * y_axis), at((kReach + 0.3) * ahead), at((kReach - 0.9) * ahead - 0.45 * y_axis)}, kSight,
           2.0);
  const double axis_a = std::atan2(u.y, u.x);
  svg.path(arc(center, 18.0, axis_a, 0.0, x_axis, y_axis), kSight, 1.2);
  // The cap's angle at the cornea's center.
  svg.line(at(cornea_center), at(limbus_t), kCornea, 0.9, "3 2");
  svg.path(arc(cornea_center, 2.6, -arc_cap, 0.0, u, n), kCornea, 1.2);
  // Points: the entrance pupil, the cornea's center and apex, the limbus, the corners.
  svg.dot(at(pupil), 4.2, kPupil);
  svg.dot(at(cornea_center), 3.2, kCornea);
  svg.dot(at(apex), 3.2, kCornea);
  svg.dot(at(limbus_n), 3.2, kIris);
  svg.dot(at(limbus_t), 3.2, kIris);
  svg.mark(at(inner), 6, kLids, false, true);
  svg.mark(at(outer), 6, kLids, false, true);
  // The center of rotation.
  svg.dot(at(center), 6.5, "white", kGlobe, 2.0);
  svg.line({at(center).x - 9, at(center).y}, {at(center).x + 9, at(center).y}, kGlobe, 1.6);
  svg.line({at(center).x, at(center).y - 9}, {at(center).x, at(center).y + 9}, kGlobe, 1.6);

  // Labels: the left column right-aligned at x 236, the right column from x 660, each with a leader
  // to its part.
  auto label = [&](const Vec3& part, double y, const std::vector<std::string>& lines, const char* color, bool left) {
    const P2 a = at(part);
    const P2 text_at{left ? 236.0 : 660.0, y};
    svg.line(a, {left ? text_at.x + 6 : text_at.x - 6, y - 4}, "#9a9a9a", 0.8);
    svg.text(text_at, lines, color, 13, left ? "end" : "start");
  };
  label(on(center, outline.globe_radius_mm, 2.35), 150,
        {"globe: the sclera's sphere", format("through the limbus, r %.2f mm", outline.globe_radius_mm), "(eye_outline)"}, kGlobe, true);
  label(center, 400, {"center of rotation", "(Eye3D.center): the eye", "turns about it as Listing's", "law says"}, kGlobe, true);
  label(on(center, shape.pupil_distance_mm, 3.75), 520,
        {format("the pupil's sphere, r %.1f mm", shape.pupil_distance_mm), "(pupil_distance_mm): the", "entrance pupil turns on it;",
         "the eye's size, a grid fits it"},
        kPupil, true);
  label(inner, 100,
        {format("lids' sphere, r %.1f mm (the apex's): corners", corners.radius_mm),
         format("%.0f° %s and %.0f° %s, %.0f° %s and %.0f° %s", std::abs(corners.inner_h), horizontal_word(corners.inner_h),
                std::abs(corners.inner_v), vertical_word(corners.inner_v), std::abs(corners.outer_h), horizontal_word(corners.outer_h),
                std::abs(corners.outer_v), vertical_word(corners.outer_v)),
         "(typical_corners): the eyelids lie on it"},
        kLids, false);
  label(on(cornea_center, shape.cornea_radius_mm, 0.5), 180,
        {format("cornea: r %.1f mm at its apex (cornea_radius_mm), drawn", shape.cornea_radius_mm),
         format("as that sphere, its center %.1f mm in front (cornea_offset_mm);", shape.cornea_offset_mm), "the glints, by the law of reflection on its",
         "aspheric surface (Q -0.26, D619)"},
        kCornea, false);
  label(pupil, 260,
        {format("entrance pupil, %.1f mm in front: the pupil as", shape.pupil_distance_mm), "the cornea shows it, through the camera's",
         format("pinhole (torsion: the iris %.2f mm in front, through it)", real_pupil_distance_mm(shape))},
        kPupil, false);
  label(apex, 327, {format("apex, %.1f mm in front (apex_mm)", shape.apex_mm())}, kCornea, false);
  svg.text({at((kReach + 0.3) * ahead).x + 8, at(kReach * ahead).y + 4}, {"line of sight (gaze)"}, kSight, 13);
  svg.text({at(kReach * u).x + 8, at(kReach * u).y + 8}, {"pupil's axis"}, kAxis, 13);
  label(18.0 * (std::cos(axis_a / 2) * x_axis + std::sin(axis_a / 2) * y_axis), 440,
        {format("alpha %.1f° %s (alpha_h): the line of sight", std::abs(alpha_h), horizontal_word(alpha_h)),
         "minus the model's axis (the optical axis), a turn fixed in the eye"},
        kSight, false);
  label(on(cornea_center, 2.6, -arc_cap / 2), 500,
        {format("the cornea's cap: %.1f° from its center, out to the", arc_cap / kRadPerDeg),
         format("limbus; no glint beyond (its normal %.1f° off the axis,", cap / kRadPerDeg), "cornea_cap_rad)"},
        kCornea, false);
  label(limbus_t, 560,
        {format("limbus: the iris %.1f mm wide, white to white", iris_mm),
         format("(iris_mm), %.2f mm in front (eye_outline):", outline.limbus_depth_mm), "what shows the iris as it looks"},
        kIris, false);
  // Which way is which, and a scale.
  svg.text({24, 628}, {"nasal ↑   temporal ↓   forward →"}, kDim, 13);
  const double bar = 300;
  svg.line({bar, 624}, {bar + 5 * s, 624}, kInk, 2.0);
  svg.line({bar, 619}, {bar, 629}, kInk, 1.4);
  svg.line({bar + 5 * s, 619}, {bar + 5 * s, 629}, kInk, 1.4);
  svg.text({bar + 2.5 * s, 614}, {"5 mm"}, kInk, 12, "middle");
  svg.line({24, 650}, {kWidth - 24, 650}, "#dddddd", 1.0);

  // ---- B: through the camera, over a rendered eye ----
  RenderedEyeParams p;
  p.noise = 0.0;
  p.motion = 0.0;
  p.torsion = 0.0;
  p.blinks = 0.0;
  int camera = -1;
  for (int c = 0; c < rendered_camera_count(p); ++c) {
    const auto eyes = rendered_eyes_of(p, c);
    if (eyes.size() == 1 && eyes[0].eye == Eye::Right) camera = c;
  }
  if (camera < 0) {
    std::fprintf(stderr, "no camera sees the right eye alone\n");
    return 1;
  }
  constexpr double kGazeH = 20.0, kGazeV = 10.0;
  const RenderedEyeState state = rendered_eye_looking(Eye::Right, 0.0, kGazeH, kGazeV, p);
  FramePool pool(1, p.width, p.height);
  FrameRef ref = pool.acquire();
  Frame& frame = *ref.writable();
  frame.resize(p.width, p.height);
  render_rendered_eye(frame, p, camera, state, Rect{0, 0, p.width, p.height}, 0);
  const RenderedEyeTruth truth = rendered_eye_truth(p, camera, Eye::Right, state);
  const std::vector<std::uint8_t> png = png_of(frame);

  // The same eye as the eye model has it: the default eye at the rendered eye's center, through the
  // rendered camera as the rig gives it, its nearest light the rig's.
  const CameraRig rig = rendered_camera_rig(p, camera);
  Eye3D model;
  model.rest_center = rendered_subject_eye(p, Eye::Right);
  model.shape = shape;
  model.alpha_h = alpha_h;
  model.iris_mm = iris_mm;
  model.camera = rig_camera(rig);
  Vec3 light = model.camera.position();
  std::size_t lights = 0;
  if (const RigShared shared = rendered_rig_shared(p); !shared.lights.empty()) {
    lights = shared.lights.size();
    double nearest = 1e300;
    for (const RigLight& l : shared.lights) {
      const Vec3 v{.x = l.x, .y = l.y, .z = l.z};
      if (norm(v - model.rest_center) < nearest) nearest = norm(v - model.rest_center), light = v;
    }
  }
  const Vec3 line = fick_direction(kGazeH, kGazeV);
  const Vec3 a = pupil_axis_of(model, line, 0.0);

  const double top = 672;
  svg.text({24, top + 20}, {"B   Through the camera: a rendered eye with the eye model drawn over it"}, kInk, 17, "start", true);
  {
    double az = 0, el = 0, d = 0;
    camera_seen_from(model.camera, model.rest_center, az, el, d);
    svg.text({24, top + 40},
             {format("The right eye looking %.0f° right and %.0f° up, ray traced (RENDERED-EYE-SPEC, %s): the camera %.0f mm away, %.0f° %s, %s;",
                     kGazeH, kGazeV, to_string(p.setup), d, std::abs(el), vertical_word(el), rig.mirror ? "through a mirror" : "directly"),
              format("the rig's %zu light%s, the nearest makes the glint. The default eye model at the rendered eye's center, not fitted.",
                     lights, lights == 1 ? "" : "s")},
             kDim, 13);
  }
  const P2 box{24, top + 82};
  const double k = 540.0 / p.width;  // the frame drawn 540 px wide
  svg.s += format(R"(<image x="%.1f" y="%.1f" width="%.1f" height="%.1f" href="data:image/png;base64,)", box.x, box.y, k * p.width,
                  k * p.height);
  svg.s += base64(png) + R"("/>)" + "\n";
  auto image = [&](double x, double y) { return P2{box.x + k * x, box.y + k * y}; };
  auto pixel = [&](P2 q) { return P2{(q.x - box.x) / k, (q.y - box.y) / k}; };
  bool all_seen = true;
  auto seen = [&](const Vec3& v) {
    double x = kNaN, y = kNaN;
    all_seen = model.camera.project(v, x, y) && all_seen;
    return image(x, y);
  };
  auto circle = [&](const Vec3& c, double r, const Vec3& normal) {  // a circle in 3D, through the lens
    const Vec3 e1 = unit(cross(normal, std::abs(normal.z) < 0.9 ? Vec3{.x = 0, .y = 0, .z = 1} : Vec3{.x = 1, .y = 0, .z = 0}));
    const Vec3 e2 = cross(normal, e1);
    std::vector<P2> pts;
    for (int i = 0; i <= 120; ++i) {
      const double t = 2 * kPi * i / 120;
      pts.push_back(seen(c + r * (std::cos(t) * e1 + std::sin(t) * e2)));
    }
    return pts;
  };
  // The globe's outline: where the camera's rays graze the sclera's sphere.
  {
    const Vec3 globe = eye_center_at(model, a);  // where the globe is at this gaze
    const Vec3 to_camera = model.camera.position() - globe;
    const double d = norm(to_camera), r = outline.globe_radius_mm;
    const Vec3 w = to_camera / d;
    svg.path(circle(globe + (r * r / d) * w, r * std::sqrt(1 - r * r / (d * d)), w), kGlobe, 1.8, "8 5");
  }
  // The limbus: the iris's edge, a circle across the pupil's axis, as the model has it.
  svg.path(circle(eye_on_axis(model, a, outline.limbus_depth_mm), outline.limbus_radius_mm, a), kIris, 2.2);
  // The pupil's axis and the line of sight from the center of rotation, on a white halo.
  const P2 c_px = seen(eye_center_at(model, a));
  for (int pass = 0; pass < 2; ++pass) {
    svg.line(c_px, seen(eye_on_axis(model, a, kReach)), pass == 0 ? "white" : kAxis, pass == 0 ? 3.6 : 1.5,
             pass == 0 ? nullptr : "7 3 1.5 3");
    svg.line(c_px, seen(eye_center_at(model, a) + kReach * line), pass == 0 ? "white" : kSight, pass == 0 ? 4.0 : 2.0);
  }
  // The center of rotation and the cornea's center where they show.
  svg.dot(c_px, 6, "white", kGlobe, 2.0);
  svg.mark(c_px, 5, kGlobe, false);
  svg.dot(seen(eye_on_axis(model, a, shape.cornea_offset_mm)), 3.5, kCornea, "white", 1.5);
  // The pupil: the model's entrance pupil (+), the rendered pupil seen through the cornea (×).
  double mx = kNaN, my = kNaN;
  all_seen = eye_project(model, line, 0.0, mx, my) && all_seen;
  svg.mark(image(mx, my), 8, kPupil, false);
  svg.mark(image(truth.pupil_x, truth.pupil_y), 8, kPupil, true);
  // The first glint: the light's reflection on the model's cornea (○), and the rendered P1 (×).
  double gx = kNaN, gy = kNaN;
  const bool glint = eye_glint(model, a, light, gx, gy);
  if (glint) svg.dot(image(gx, gy), 6, "none", kGlint, 2.2);
  const PurkinjeImage& p1 = truth.purkinje[0][0];
  if (p1.found) svg.mark(image(p1.x, p1.y), 6, kGlint, true);
  // The corners: the typical ones on the lids' sphere (◇), the rendered lids' (×).
  const P2 inner_px = pixel(seen(model.rest_center + inner)), outer_px = pixel(seen(model.rest_center + outer));
  svg.mark(image(inner_px.x, inner_px.y), 7, kLids, false, true);
  svg.mark(image(outer_px.x, outer_px.y), 7, kLids, false, true);
  svg.mark(image(truth.corner_nasal_x, truth.corner_nasal_y), 6, kLids, true);
  svg.mark(image(truth.corner_temporal_x, truth.corner_temporal_y), 6, kLids, true);
  if (!all_seen) {
    std::fprintf(stderr, "a part of the eye model doesn't show through the camera\n");
    return 1;
  }

  // What each mark is, and how far the model is from the rendered eye, beside the frame.
  struct Key {
    const char* color;
    int shape;  // 0 line, 1 dashed line, 2 plus, 3 cross, 4 ring, 5 diamond, 6 dash-dot
    std::string text;
  };
  const std::vector<Key> keys{
      {kGlobe, 1, "the globe's outline (the sclera's sphere)"},
      {kIris, 0, "the limbus: the iris's edge, as the model has it"},
      {kPupil, 2, "the entrance pupil, the model's"},
      {kPupil, 3, "the rendered pupil's center, through the cornea"},
      {kGlint, 4, "the glint: the light's reflection on the model's cornea"},
      {kGlint, 3, "the rendered P1"},
      {kLids, 5, "the corners, typical, on the lids' sphere"},
      {kLids, 3, "the rendered lids' corners"},
      {kSight, 0, "the line of sight, from the center of rotation"},
      {kAxis, 6, "the optical axis (alpha from the line of sight)"},
      {kGlobe, 7, "the center of rotation, where it shows"},
  };
  const double kx = box.x + k * p.width + 26;
  for (std::size_t i = 0; i < keys.size(); ++i) {
    const P2 q{kx, box.y + 14 + 21.0 * static_cast<double>(i)};
    const Key& key = keys[i];
    const P2 m{q.x + 11, q.y - 4};
    if (key.shape == 0) svg.line({m.x - 10, m.y}, {m.x + 10, m.y}, key.color, 2.2);
    if (key.shape == 1) svg.line({m.x - 10, m.y}, {m.x + 10, m.y}, key.color, 1.8, "6 3");
    if (key.shape == 6) svg.line({m.x - 10, m.y}, {m.x + 10, m.y}, key.color, 1.5, "5 2 1.5 2");
    if (key.shape == 2) svg.mark(m, 6, key.color, false);
    if (key.shape == 3) svg.mark(m, 6, key.color, true);
    if (key.shape == 4) svg.dot(m, 5, "none", key.color, 2.0);
    if (key.shape == 5) svg.mark(m, 6, key.color, false, true);
    if (key.shape == 7) {
      svg.dot(m, 6, "white", key.color, 2.0);
      svg.mark(m, 5, key.color, false);
    }
    svg.text({q.x + 28, q.y}, {key.text}, kInk, 13);
  }
  const double mm = truth.mm_per_px;
  auto apart = [&](double x1, double y1, double x2, double y2) {
    const double d = std::hypot(x1 - x2, y1 - y2);
    return format("%.1f px (%.2f mm)", d, d * mm);
  };
  const P2 c_image = pixel(c_px);
  svg.text({kx, box.y + 14 + 21.0 * static_cast<double>(keys.size()) + 18},
           {format("The model against the rendered eye (%.3f mm a pixel", mm), "at the pupil):",
            format("pupil %s: the pupil seen through", apart(mx, my, truth.pupil_x, truth.pupil_y).c_str()),
            "the cornea off its axis, which the model doesn't trace;",
            format("glint %s;", glint && p1.found ? apart(gx, gy, p1.x, p1.y).c_str() : "none"),
            format("corners %s and %s;", apart(inner_px.x, inner_px.y, truth.corner_nasal_x, truth.corner_nasal_y).c_str(),
                   apart(outer_px.x, outer_px.y, truth.corner_temporal_x, truth.corner_temporal_y).c_str()),
            format("center of rotation %s:", apart(c_image.x, c_image.y, truth.center_x, truth.center_y).c_str()),
            "the same eye through the same camera."},
           kInk, 13);
  svg.s += "</svg>\n";

  std::FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) {
    std::fprintf(stderr, "can't write %s\n", path.c_str());
    return 1;
  }
  std::fwrite(svg.s.data(), 1, svg.s.size(), f);
  std::fclose(f);
  std::printf("wrote %s (%zu KB; the frame's PNG %zu KB)\n", path.c_str(), svg.s.size() / 1024, png.size() / 1024);
  std::printf("pupil: model %.2f, %.2f px; rendered through the cornea %.2f, %.2f; without it %.2f, %.2f\n", mx, my, truth.pupil_x,
              truth.pupil_y, truth.pupil_unrefracted_x, truth.pupil_unrefracted_y);
  std::printf("glint: model %.2f, %.2f px; rendered P1 %.2f, %.2f\n", gx, gy, p1.x, p1.y);
  std::printf("corners: model inner %.2f, %.2f px, outer %.2f, %.2f; rendered nasal %.2f, %.2f, temporal %.2f, %.2f\n", inner_px.x,
              inner_px.y, outer_px.x, outer_px.y, truth.corner_nasal_x, truth.corner_nasal_y, truth.corner_temporal_x,
              truth.corner_temporal_y);
  std::printf("center of rotation: model %.2f, %.2f px; rendered %.2f, %.2f\n", c_image.x, c_image.y, truth.center_x, truth.center_y);
  std::printf("iris: rendered %.1f px wide at %.2f, %.2f; %.4f mm/px at the pupil\n", truth.iris_diameter, truth.iris_x, truth.iris_y, mm);
  return 0;
}

}  // namespace oi
