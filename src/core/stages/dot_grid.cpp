// The printed target for calibrating the cameras (PLUGINS-SPEC 8.14 (d)): the old OpenIris's
// DotGrid (CameraCalibrationTarget.cs), without OpenCV.
#include "openiris/dot_grid.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <string>

#include <nlohmann/json.hpp>

namespace oi {

namespace {

constexpr std::array<TargetGrid, 3> kGrids{{
    {"A", 1.0, 0.5, 31, 1},
    {"B", 1.5, 0.75, 21, 2},
    {"C", 0.75, 0.375, 41, 3},
}};

using Index = std::array<int, 2>;  // column, row

Index add(const Index& a, const Index& b) { return {a[0] + b[0], a[1] + b[1]}; }
Index sub(const Index& a, const Index& b) { return {a[0] - b[0], a[1] - b[1]}; }
Index scale(const Index& a, int s) { return {a[0] * s, a[1] * s}; }
int dot(const Index& a, const Index& b) { return a[0] * b[0] + a[1] * b[1]; }

/// Solves the 3 × 3 system m·x = v (Cramer's rule); zeros when singular.
std::array<double, 3> solve3(const std::array<std::array<double, 3>, 3>& m, const std::array<double, 3>& v) {
  auto det = [](const std::array<std::array<double, 3>, 3>& a) {
    return a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
           a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
  };
  const double d = det(m);
  std::array<double, 3> out{};
  if (d == 0) return out;
  for (int c = 0; c < 3; ++c) {
    auto mc = m;
    for (int r = 0; r < 3; ++r) mc[static_cast<std::size_t>(r)][static_cast<std::size_t>(c)] = v[static_cast<std::size_t>(r)];
    out[static_cast<std::size_t>(c)] = det(mc) / d;
  }
  return out;
}

/// Least squares: position = o + column·a + row·b.
struct Affine {
  Point o, a, b;
};
Affine fit_affine(const std::vector<Point>& positions, const std::vector<Index>& indices, const std::vector<std::size_t>& use) {
  std::array<std::array<double, 3>, 3> m{};
  std::array<double, 3> vx{}, vy{};
  for (const std::size_t i : use) {
    const std::array<double, 3> row{1.0, static_cast<double>(indices[i][0]), static_cast<double>(indices[i][1])};
    for (std::size_t j = 0; j < 3; ++j) {
      for (std::size_t k = 0; k < 3; ++k) m[j][k] += row[j] * row[k];
      vx[j] += row[j] * positions[i].x;
      vy[j] += row[j] * positions[i].y;
    }
  }
  const auto sx = solve3(m, vx), sy = solve3(m, vy);
  return {{sx[0], sy[0]}, {sx[1], sy[1]}, {sx[2], sy[2]}};
}

/// The affine fit's position at `at`, from the dots near it, so distortion and perspective don't move it.
Point affine_at(const std::vector<Point>& positions, const std::vector<Index>& indices, const Index& at) {
  std::vector<std::size_t> near;
  for (std::size_t i = 0; i < indices.size(); ++i) {
    if (std::abs(indices[i][0] - at[0]) <= 4 && std::abs(indices[i][1] - at[1]) <= 4) near.push_back(i);
  }
  if (near.size() < 6) {
    near.clear();
    for (std::size_t i = 0; i < indices.size(); ++i) near.push_back(i);
  }
  const Affine f = fit_affine(positions, indices, near);
  return {f.o.x + f.a.x * at[0] + f.b.x * at[1], f.o.y + f.a.y * at[0] + f.b.y * at[1]};
}

double length(const Point& p) { return std::hypot(p.x, p.y); }

/// Dark round blobs: a local threshold, the blobs, then each one's center weighted by how dark its
/// pixels are against the background around it.
std::vector<Point> find_dots(const std::uint8_t* gray, int width, int height, int stride) {
  const auto w = static_cast<std::size_t>(width), h = static_cast<std::size_t>(height);
  // Smoothed a little ([1 2 1] / 4 each way), against the noise.
  std::vector<float> tmp(w * h), smooth(w * h);
  for (int y = 0; y < height; ++y) {
    const std::uint8_t* row = gray + static_cast<std::ptrdiff_t>(y) * stride;
    for (int x = 0; x < width; ++x) {
      const int l = std::max(0, x - 1), r = std::min(width - 1, x + 1);
      tmp[static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x)] = 0.25f * row[l] + 0.5f * row[x] + 0.25f * row[r];
    }
  }
  for (int y = 0; y < height; ++y) {
    const int u = std::max(0, y - 1), d = std::min(height - 1, y + 1);
    for (int x = 0; x < width; ++x) {
      const auto at = [&](int yy) { return tmp[static_cast<std::size_t>(yy) * w + static_cast<std::size_t>(x)]; };
      smooth[static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x)] = 0.25f * at(u) + 0.5f * at(y) + 0.25f * at(d);
    }
  }
  // Darker than the mean of the block about it by 10 levels: a dot's pixel. The block an eighth of
  // the image's smaller side, odd, at least 15 px.
  const int block = std::max(15, std::min(width, height) / 8) | 1;
  const int half = block / 2;
  std::vector<double> integral((w + 1) * (h + 1), 0.0);
  for (std::size_t y = 0; y < h; ++y) {
    double run = 0;
    for (std::size_t x = 0; x < w; ++x) {
      run += smooth[y * w + x];
      integral[(y + 1) * (w + 1) + x + 1] = integral[y * (w + 1) + x + 1] + run;
    }
  }
  std::vector<std::uint8_t> dark(w * h, 0);
  for (int y = 0; y < height; ++y) {
    const int y0 = std::max(0, y - half), y1 = std::min(height, y + half + 1);
    for (int x = 0; x < width; ++x) {
      const int x0 = std::max(0, x - half), x1 = std::min(width, x + half + 1);
      const auto i = [&](int yy, int xx) { return integral[static_cast<std::size_t>(yy) * (w + 1) + static_cast<std::size_t>(xx)]; };
      const double mean = (i(y1, x1) - i(y0, x1) - i(y1, x0) + i(y0, x0)) / ((y1 - y0) * (x1 - x0));
      const std::size_t k = static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x);
      dark[k] = smooth[k] <= mean - 10.0 ? 1 : 0;
    }
  }
  // The blobs (8-connected): their size and box. Round: about as wide as tall, filling about π/4 of
  // their box (a disc); not cut by the image's edge.
  struct Blob {
    int x0, y0, x1, y1;
    int area;
  };
  std::vector<Blob> blobs;
  std::vector<int> stack;
  for (std::size_t start = 0; start < w * h; ++start) {
    if (dark[start] != 1) continue;
    Blob b{width, height, -1, -1, 0};
    stack.assign(1, static_cast<int>(start));
    dark[start] = 2;
    while (!stack.empty()) {
      const int k = stack.back();
      stack.pop_back();
      const int x = k % width, y = k / width;
      b.x0 = std::min(b.x0, x), b.y0 = std::min(b.y0, y), b.x1 = std::max(b.x1, x), b.y1 = std::max(b.y1, y);
      ++b.area;
      for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
          const int nx = x + dx, ny = y + dy;
          if (nx < 0 || ny < 0 || nx >= width || ny >= height) continue;
          const std::size_t n = static_cast<std::size_t>(ny) * w + static_cast<std::size_t>(nx);
          if (dark[n] != 1) continue;
          dark[n] = 2;
          stack.push_back(static_cast<int>(n));
        }
      }
    }
    if (b.area < 6 || b.x0 == 0 || b.y0 == 0 || b.x1 == width - 1 || b.y1 == height - 1) continue;
    const int bw = b.x1 - b.x0 + 1, bh = b.y1 - b.y0 + 1;
    const double fill = static_cast<double>(b.area) / (bw * bh);
    if (std::max(bw, bh) > 1.6 * std::min(bw, bh) || fill < 0.5) continue;
    blobs.push_back(b);
  }
  std::vector<Point> centers;
  if (blobs.empty()) return centers;
  // The dots are all about the same size: specks and merged blobs left out.
  std::vector<int> areas;
  for (const Blob& b : blobs) areas.push_back(b.area);
  std::nth_element(areas.begin(), areas.begin() + static_cast<std::ptrdiff_t>(areas.size() / 2), areas.end());
  const double median = areas[areas.size() / 2];
  for (const Blob& b : blobs) {
    if (b.area < median / 3 || b.area > median * 3) continue;
    const int margin = std::max(2, (b.x1 - b.x0 + 1) / 4);
    const int x0 = std::max(0, b.x0 - margin), y0 = std::max(0, b.y0 - margin);
    const int x1 = std::min(width - 1, b.x1 + margin), y1 = std::min(height - 1, b.y1 + margin);
    const auto px = [&](int x, int y) { return static_cast<double>(gray[static_cast<std::ptrdiff_t>(y) * stride + x]); };
    // The background: the mean of the box's border.
    double border = 0;
    int n = 0;
    for (int x = x0; x <= x1; ++x) border += px(x, y0) + px(x, y1), n += 2;
    for (int y = y0; y <= y1; ++y) border += px(x0, y) + px(x1, y), n += 2;
    const double background = border / n;
    double sw = 0, sx = 0, sy = 0;
    for (int y = y0; y <= y1; ++y) {
      for (int x = x0; x <= x1; ++x) {
        const double wgt = background - px(x, y);
        if (wgt <= 0) continue;
        sw += wgt, sx += wgt * x, sy += wgt * y;
      }
    }
    if (sw > 0) centers.push_back({sx / sw, sy / sw});
  }
  return centers;
}

/// The dots as a lattice: its two directions from each dot's nearest neighbor, then numbered by
/// walking from the dot nearest the middle to its neighbors, each step predicted from the last.
class Lattice {
 public:
  explicit Lattice(const std::vector<Point>& points) : points_(points) {
    double minx = 1e300, maxx = -1e300, miny = 1e300, maxy = -1e300;
    for (const Point& p : points) minx = std::min(minx, p.x), maxx = std::max(maxx, p.x), miny = std::min(miny, p.y), maxy = std::max(maxy, p.y);
    // Cells about the pitch, from the dots' spread.
    cell_ = std::max(4.0, std::sqrt(std::max(1.0, (maxx - minx) * (maxy - miny)) / static_cast<double>(points.size())));
    for (std::size_t i = 0; i < points.size(); ++i) cells_[cell_of(points[i])].push_back(i);
  }

  std::map<Index, std::size_t> walk() const {
    const auto [a, b] = main_steps();
    std::map<Index, std::size_t> index_of;
    std::vector<bool> taken(points_.size(), false);
    double mx = 0, my = 0;
    for (const Point& p : points_) mx += p.x, my += p.y;
    mx /= static_cast<double>(points_.size()), my /= static_cast<double>(points_.size());
    std::size_t seed = 0;
    double best = 1e300;
    for (std::size_t i = 0; i < points_.size(); ++i) {
      if (const double d = sq(points_[i].x - mx) + sq(points_[i].y - my); d < best) best = d, seed = i;
    }
    index_of[{0, 0}] = seed;
    taken[seed] = true;
    std::deque<Index> queue{{0, 0}};
    constexpr std::array<Index, 4> kSteps{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
    while (!queue.empty()) {
      const Index at = queue.front();
      queue.pop_front();
      const Point p = points_[index_of.at(at)];
      for (const Index& s : kSteps) {
        const Index next = add(at, s);
        if (index_of.contains(next)) continue;
        // The step from the dot behind, if there is one; else the lattice's directions.
        Point step;
        if (const auto behind = index_of.find(sub(at, s)); behind != index_of.end()) {
          step = {p.x - points_[behind->second].x, p.y - points_[behind->second].y};
        } else {
          step = {a.x * s[0] + b.x * s[1], a.y * s[0] + b.y * s[1]};
        }
        const int found = nearest({p.x + step.x, p.y + step.y}, 0.3 * length(step));
        if (found < 0 || taken[static_cast<std::size_t>(found)]) continue;
        index_of[next] = static_cast<std::size_t>(found);
        taken[static_cast<std::size_t>(found)] = true;
        queue.push_back(next);
      }
    }
    return index_of;
  }

 private:
  /// The lattice's two directions: the four-fold mean angle of the steps to the nearest neighbors,
  /// their median length.
  [[nodiscard]] std::pair<Point, Point> main_steps() const {
    double sc = 0, ss = 0;
    std::vector<double> distances;
    for (std::size_t i = 0; i < points_.size(); ++i) {
      const int j = nearest(points_[i], 2 * cell_, static_cast<int>(i));
      if (j < 0) continue;
      const double dx = points_[static_cast<std::size_t>(j)].x - points_[i].x, dy = points_[static_cast<std::size_t>(j)].y - points_[i].y;
      const double angle = std::atan2(dy, dx);
      sc += std::cos(4 * angle), ss += std::sin(4 * angle);
      distances.push_back(std::hypot(dx, dy));
    }
    if (distances.empty()) return {{cell_, 0.0}, {0.0, cell_}};
    std::nth_element(distances.begin(), distances.begin() + static_cast<std::ptrdiff_t>(distances.size() / 2), distances.end());
    const double pitch = distances[distances.size() / 2];
    const double phi = std::atan2(ss, sc) / 4;
    return {{pitch * std::cos(phi), pitch * std::sin(phi)}, {-pitch * std::sin(phi), pitch * std::cos(phi)}};
  }

  [[nodiscard]] int nearest(const Point& q, double max_distance, int exclude = -1) const {
    const int reach = static_cast<int>(std::ceil(max_distance / cell_));
    const Index c = cell_of(q);
    int best = -1;
    double best_d = max_distance * max_distance;
    for (int x = c[0] - reach; x <= c[0] + reach; ++x) {
      for (int y = c[1] - reach; y <= c[1] + reach; ++y) {
        const auto it = cells_.find({x, y});
        if (it == cells_.end()) continue;
        for (const std::size_t i : it->second) {
          if (static_cast<int>(i) == exclude) continue;
          if (const double d = sq(points_[i].x - q.x) + sq(points_[i].y - q.y); d < best_d) best_d = d, best = static_cast<int>(i);
        }
      }
    }
    return best;
  }

  [[nodiscard]] Index cell_of(const Point& p) const {
    return {static_cast<int>(std::floor(p.x / cell_)), static_cast<int>(std::floor(p.y / cell_))};
  }
  static double sq(double x) { return x * x; }

  const std::vector<Point>& points_;
  std::map<Index, std::vector<std::size_t>> cells_;
  double cell_ = 4.0;
};

/// One of the printed grids' fiducials: missing dots h, h + k·u (printed right) and h + k·v (printed
/// up), each with dots all around, so the edge of the view doesn't count. Only when exactly one fits.
struct Fiducial {
  Index h, u, v;
  int grid, eye;
};
std::optional<Fiducial> find_fiducial(const std::set<Index>& occupied) {
  constexpr std::array<Index, 4> kSteps{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
  int minx = 1 << 30, maxx = -(1 << 30), miny = 1 << 30, maxy = -(1 << 30);
  for (const Index& i : occupied) minx = std::min(minx, i[0]), maxx = std::max(maxx, i[0]), miny = std::min(miny, i[1]), maxy = std::max(maxy, i[1]);
  std::vector<Fiducial> found;
  std::vector<Index> holes;
  for (int x = minx; x <= maxx; ++x) {
    for (int y = miny; y <= maxy; ++y) {
      const Index h{x, y};
      if (occupied.contains(h)) continue;
      for (const Index& u : kSteps) {
        if (occupied.contains(add(h, u))) continue;
        for (const Index& v : {Index{-u[1], u[0]}, Index{u[1], -u[0]}}) {
          for (std::size_t g = 0; g < kGrids.size(); ++g) {
            for (const int eye : {0, 1}) {
              holes.assign(1, h);
              for (int k = 1; k <= kGrids[g].right_arm(eye); ++k) holes.push_back(add(h, scale(u, k)));
              for (int k = 1; k <= kGrids[g].up_arm; ++k) holes.push_back(add(h, scale(v, k)));
              bool fits = std::none_of(holes.begin(), holes.end(), [&](const Index& i) { return occupied.contains(i); });
              for (std::size_t k = 0; fits && k < holes.size(); ++k) {
                for (const Index& s : kSteps) {
                  const Index n = add(holes[k], s);
                  if (std::find(holes.begin(), holes.end(), n) == holes.end() && !occupied.contains(n)) {
                    fits = false;
                    break;
                  }
                }
              }
              if (fits) found.push_back({h, u, v, static_cast<int>(g), eye});
            }
          }
        }
      }
    }
  }
  if (found.size() != 1) return std::nullopt;
  return found[0];
}

}  // namespace

std::span<const TargetGrid> printed_grids() { return kGrids; }

int printed_grid(const char* name) {
  for (std::size_t g = 0; g < kGrids.size(); ++g) {
    if (name != nullptr && std::strcmp(kGrids[g].name, name) == 0) return static_cast<int>(g);
  }
  return -1;
}

bool find_dot_grid(const std::uint8_t* gray, int width, int height, int stride, double x0, double y0, DotGridFound& out) {
  out = DotGridFound{};
  if (gray == nullptr || width < 8 || height < 8 || stride < width) return false;
  const std::vector<Point> centers = find_dots(gray, width, height, stride);
  if (centers.size() < 12) return false;
  const std::map<Index, std::size_t> assigned = Lattice(centers).walk();
  if (assigned.size() < 12) return false;
  std::vector<Index> indices;
  std::vector<Point> positions;
  std::set<Index> occupied;
  for (const auto& [i, k] : assigned) {
    indices.push_back(i);
    positions.push_back(centers[k]);
    occupied.insert(i);
  }
  std::vector<std::size_t> all(indices.size());
  for (std::size_t i = 0; i < all.size(); ++i) all[i] = i;
  const Affine steps = fit_affine(positions, indices, all);
  out.pitch_px = (length(steps.a) + length(steps.b)) / 2;
  if (const auto f = find_fiducial(occupied)) {
    for (Index& i : indices) {
      const Index d = sub(i, f->h);
      i = {dot(d, f->u), -dot(d, f->v)};
    }
    // Printed right and up in the image (y down): right × up is negative unless it's mirrored.
    const Point right{steps.a.x * f->u[0] + steps.b.x * f->u[1], steps.a.y * f->u[0] + steps.b.y * f->u[1]};
    const Point up{steps.a.x * f->v[0] + steps.b.x * f->v[1], steps.a.y * f->v[0] + steps.b.y * f->v[1]};
    out.mirrored = right.x * up.y - right.y * up.x > 0;
    out.fiducial = true;
    out.grid = f->grid;
    out.eye = f->eye;
  }
  out.center = affine_at(positions, indices, {0, 0});
  out.center.x += x0;
  out.center.y += y0;
  for (Point& p : positions) p.x += x0, p.y += y0;
  out.dots = std::move(positions);
  out.at = std::move(indices);
  return true;
}

nlohmann::json to_json(const DotGridFound& g) {
  nlohmann::json dots = nlohmann::json::array();
  for (std::size_t i = 0; i < g.dots.size(); ++i) dots.push_back({g.dots[i].x, g.dots[i].y, g.at[i][0], g.at[i][1]});
  return {{"grid", g.grid >= 0 ? nlohmann::json(kGrids[static_cast<std::size_t>(g.grid)].name) : nlohmann::json()},
          {"eye", g.eye == 0 ? nlohmann::json("left") : g.eye == 1 ? nlohmann::json("right") : nlohmann::json()},
          {"fiducial", g.fiducial},
          {"mirrored", g.mirrored},
          {"center", {g.center.x, g.center.y}},
          {"pitch_px", g.pitch_px},
          {"dots", std::move(dots)}};
}

bool from_json(const nlohmann::json& j, DotGridFound& g) {
  g = DotGridFound{};
  if (!j.is_object() || !j.contains("dots") || !j["dots"].is_array()) return false;
  try {
    for (const auto& d : j["dots"]) {
      if (!d.is_array() || d.size() != 4) return false;
      g.dots.push_back({d[0].get<double>(), d[1].get<double>()});
      g.at.push_back({d[2].get<int>(), d[3].get<int>()});
    }
    if (const auto& name = j.value("grid", nlohmann::json()); name.is_string()) g.grid = printed_grid(name.get<std::string>().c_str());
    const std::string eye = j.value("eye", nlohmann::json()).is_string() ? j["eye"].get<std::string>() : "";
    g.eye = eye == "left" ? 0 : eye == "right" ? 1 : -1;
    g.fiducial = j.value("fiducial", false) && g.grid >= 0 && g.eye >= 0;
    g.mirrored = j.value("mirrored", false);
    if (const auto& c = j.value("center", nlohmann::json()); c.is_array() && c.size() == 2) g.center = {c[0].get<double>(), c[1].get<double>()};
    g.pitch_px = j.value("pitch_px", 0.0);
  } catch (const nlohmann::json::exception&) {
    return false;
  }
  return true;
}

}  // namespace oi
