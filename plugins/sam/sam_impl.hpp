// iris_from_masks, a template on the two maps between the network's image and the camera's.
#pragma once

#include <algorithm>
#include <cmath>

namespace oi {
namespace sam {

template <class ToCamera, class ToImage>
IrisFit iris_from_masks(const float* iris, const float* sclera, int w, int h, double r_hint, ToCamera to_camera,
                        ToImage to_image) {
  IrisFit fit;
  Pt centroid;
  const std::vector<Pt> edge = mask_edge(iris, w, h, centroid, fit.area);
  if (edge.size() < 12) return fit;
  fit.centroid = to_camera(centroid);
  const double r = r_hint > 0 ? r_hint : 0.0;
  const double near = std::max(0.75, 0.06 * r), far = std::max(1.5, 0.14 * r);
  std::vector<Pt> limbus;
  limbus.reserve(edge.size());
  for (const Pt& e : edge) {
    const Pt p = to_camera(e);
    double ux = p.x - fit.centroid.x, uy = p.y - fit.centroid.y;
    const double n = std::hypot(ux, uy);
    if (n < 1e-9) continue;
    ux /= n;
    uy /= n;
    const Pt a = to_image(Pt{p.x + near * ux, p.y + near * uy});
    const Pt b = to_image(Pt{p.x + far * ux, p.y + far * uy});
    if (sample_bilinear(sclera, w, h, a.x, a.y) > 0 && sample_bilinear(sclera, w, h, b.x, b.y) > 0) limbus.push_back(p);
  }
  fit.limbus = static_cast<int>(limbus.size());
  fit.ok = robust_circle(limbus, fit.circle);
  fit.points = std::move(limbus);
  return fit;
}

}  // namespace sam
}  // namespace oi
