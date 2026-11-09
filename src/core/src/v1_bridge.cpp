#include "openiris/v1_bridge.hpp"

#include <algorithm>
#include <cmath>

#include "openiris/head_angles.hpp"

namespace oi {

namespace {

void fill_eye(const SampleBlock& b, int view, EyeResult& r) {
  const ViewInfo& vi = b.info.views[static_cast<std::size_t>(view)];
  r.tracked = vi.tracked;
  r.camera = vi.camera;
  r.region = vi.region;
  r.frame_number = vi.frame_number;
  r.hw_timestamp = vi.hw_timestamp;
  if (vi.corners.set) {
    // A quadrilateral view, and the same as a square, for drawing.
    const Corners& c = vi.corners;
    r.view.resampled = true;
    r.view.corners = c.xy;
    r.view.cx = (c.x(0) + c.x(1) + c.x(2) + c.x(3)) / 4;
    r.view.cy = (c.y(0) + c.y(1) + c.y(2) + c.y(3)) / 4;
    r.view.size = std::hypot(c.x(1) - c.x(0), c.y(1) - c.y(0));
    r.view.angle = std::atan2(c.y(1) - c.y(0), c.x(1) - c.x(0));
  }
  r.view.pixels = vi.display_pixels;

  if (const auto c = b.read<out::PupilApproxCenter>(view)) {
    r.pupil_approx.status = c.status();
    r.pupil_approx.quality = c.header->quality;
    r.pupil_approx.cx = c->center.x;
    r.pupil_approx.cy = c->center.y;
  }
  if (const auto z = b.read<out::PupilApproxSize>(view)) {
    r.pupil_approx.area = z->area;
    r.pupil_approx.diameter = z->diameter;
  }
  if (const auto c = b.read<out::PupilCenter>(view)) {
    r.pupil.status = c.status();
    r.pupil.quality = c.header->quality;
    r.pupil.cx = c->center.x;
    r.pupil.cy = c->center.y;
  }
  if (const auto z = b.read<out::PupilSize>(view)) {
    r.pupil.area = z->area;
    r.pupil.diameter = z->diameter;
  }
  if (const auto c = b.read<out::PupilContour>(view)) {
    r.pupil.angles = std::clamp(c->contour.count, 0, kMaxRadialAngles);
    std::copy_n(c->contour.radii.begin(), r.pupil.angles, r.pupil.radii.begin());
  }
  if (const auto g = b.read<out::GlintsPoints>(view)) {
    r.glints.status = g.status();
    r.glints.count = std::clamp(g->glints.count, 0, kMaxGlints);
    for (int k = 0; k < r.glints.count; ++k) {
      const auto& from = g->glints.items[static_cast<std::size_t>(k)];
      Glint& to = r.glints.items[static_cast<std::size_t>(k)];
      to.x = from.position.x;
      to.y = from.position.y;
      to.size = from.size;
      to.source = from.source;
      to.purkinje = from.purkinje >= 0 ? from.purkinje + 1 : 0;
    }
  }
  if (const auto c = b.read<out::IrisCenter>(view)) {
    r.iris.status = c.status();
    r.iris.cx = c->center.x;
    r.iris.cy = c->center.y;
  }
  if (const auto e = b.read<out::IrisEllipse>(view)) r.iris.radius = e->ellipse.major / 2;
  if (const auto o = b.read<out::EyelidsOutline>(view)) {
    r.eyelids.status = o.status();
    r.eyelids.count = std::clamp(o->outline.count, 0, kMaxEyelidPoints);
    for (int i = 0; i < r.eyelids.count; ++i) {
      const Point& p = o->outline.points[static_cast<std::size_t>(i)];
      r.eyelids.outline[static_cast<std::size_t>(2 * i)] = static_cast<float>(p.x);
      r.eyelids.outline[static_cast<std::size_t>(2 * i + 1)] = static_cast<float>(p.y);
    }
    r.eyelids.width = o->width;
    r.eyelids.opening = o->height;
  }
}

}  // namespace

void fill_v1_sample(const SampleBlock& b, Sample& s) {
  const SampleInfo& in = b.info;
  s.sequence = in.sequence;
  s.frame_number = in.frame_number;
  s.source_position = in.source_position;
  s.hw_timestamp = in.hw_timestamp;
  s.times = in.times;
  s.settings_version = in.settings_version;

  const SampleLayout& layout = b.layout();
  for (int e = 0; e < kEyeCount; ++e) {
    EyeResult& r = s.eyes[static_cast<std::size_t>(e)];
    r = EyeResult{};
    r.eye = kEyes[static_cast<std::size_t>(e)];
    const int view = layout.view_of(r.eye);
    if (view >= 0) fill_eye(b, view, r);
    if (const auto g = b.read<out::GazeAngles>(e)) {
      r.gaze.status = g.status();
      r.gaze.h = g->h;
      r.gaze.v = g->v;
    }
  }

  s.head = HeadMeasure{};
  if (const auto o = b.read<out::HeadOrientation>()) {
    s.head.status = o.status();
    ypr_from_head_euler(o->euler, s.head.yaw, s.head.pitch, s.head.roll);
  }
  if (const auto p = b.read<out::HeadPosition>()) camera_from_head_position(p->position, s.head.x, s.head.y, s.head.z);
  if (const auto rel = b.read<out::HeadRelative>(); rel && rel.good()) {
    ypr_from_head_euler(rel->euler, s.head.rel_yaw, s.head.rel_pitch, s.head.rel_roll);
  }

  s.face = FaceMeasure{};
  if (const auto f = b.read<out::FaceDetection>()) {
    s.face.status = f.status();
    s.face.camera = std::isnan(f->camera) ? -1 : static_cast<int>(f->camera);
    s.face.score = f->score;
    s.face.count = std::clamp(f->outline.count, 0, kMaxFacePoints);
    for (int i = 0; i < s.face.count; ++i) {
      const Point& p = f->outline.points[static_cast<std::size_t>(i)];
      s.face.outline[static_cast<std::size_t>(2 * i)] = static_cast<float>(p.x);
      s.face.outline[static_cast<std::size_t>(2 * i + 1)] = static_cast<float>(p.y);
    }
    s.face.region_cx = f->search_center.x;
    s.face.region_cy = f->search_center.y;
    s.face.region_size = f->search_size;
    s.face.region_angle = std::isnan(f->search_angle) ? 0.0 : f->search_angle;
    s.face.process_ms = f->process_time;
  }
}

}  // namespace oi
