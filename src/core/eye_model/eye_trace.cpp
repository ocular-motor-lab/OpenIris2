#include "openiris/eye_trace.hpp"

namespace oi::eye_trace {

namespace {

/// From the anterior cornea's inside, out into the air.
bool exit_anterior_cornea(const EyeSurfaces& g, Vec3& o, Vec3& d, double& w) {
  double t;
  if (!far_root(o, d, g.c1, g.r1, t)) return false;
  const Vec3 p = o + t * d;
  if (p.x < g.limbus_x) return false;
  const Vec3 n = (1.0 / g.r1) * (Vec3{.x = g.c1, .y = 0, .z = 0} - p);
  Vec3 out;
  double R;
  if (!refract(d, n, kNCornea, out, R)) return false;
  w *= 1.0 - R;
  o = p;
  d = out;
  return true;
}

/// From behind the iris plane (at the lens), back out through the pupil, the cornea and into the air.
bool exit_aqueous(const EyeSurfaces& g, double pupil_r, Vec3& o, Vec3& d, double& w) {
  if (d.x <= 0) return false;
  const double tp = (g.iris_x - o.x) / d.x;
  if (tp < -1e-9) return false;
  const Vec3 q = o + std::max(tp, 0.0) * d;
  if (q.y * q.y + q.z * q.z >= pupil_r * pupil_r) return false;  // the iris stops it
  double t;
  if (!far_root(q, d, g.c2, g.r2, t)) return false;
  const Vec3 p = q + t * d;
  if (p.x < g.iris_x) return false;
  const Vec3 n = (1.0 / g.r2) * (Vec3{.x = g.c2, .y = 0, .z = 0} - p);
  Vec3 out;
  double R;
  if (!refract(d, n, kNAqueous / kNCornea, out, R)) return false;
  w *= 1.0 - R;
  o = p;
  d = out;
  return exit_anterior_cornea(g, o, d, w);
}

}  // namespace

double fresnel(double ci, double n1, double n2) {
  const double eta = n1 / n2;
  const double s2 = eta * eta * (1.0 - ci * ci);
  if (s2 >= 1.0) return 1.0;
  const double ct = std::sqrt(1.0 - s2);
  const double rs = (eta * ci - ct) / (eta * ci + ct);
  const double rp = (ci - eta * ct) / (ci + eta * ct);
  return 0.5 * (rs * rs + rp * rp);
}

bool nearest_root(const Vec3& o, const Vec3& d, double cx, double r, double& t) {
  const Vec3 oc{.x = o.x - cx, .y = o.y, .z = o.z};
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

bool far_root(const Vec3& o, const Vec3& d, double cx, double r, double& t) {
  const Vec3 oc{.x = o.x - cx, .y = o.y, .z = o.z};
  const double b = dot(oc, d);
  const double disc = b * b - (dot(oc, oc) - r * r);
  if (disc < 0) return false;
  t = -b + std::sqrt(disc);
  return t > 1e-9;
}

bool refract(const Vec3& d, const Vec3& n, double eta, Vec3& out, double& R) {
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

Vec3 reflect(const Vec3& d, const Vec3& n) { return d - (2.0 * dot(d, n)) * n; }

void trace(const EyeSurfaces& g, double pupil_r, const Vec3& o, const Vec3& d, Path& e, int last) {
  double t = 0;
  const bool cornea = nearest_root(o, d, g.c1, g.r1, t) && o.x + t * d.x >= g.limbus_x;
  if (!cornea) {
    double ts;
    if (!nearest_root(o, d, 0.0, g.sclera_r, ts)) {
      e.hit = Hit::Canthus;
      return;
    }
    e.hit = Hit::Sclera;
    e.p = o + ts * d;
    e.n = (1.0 / g.sclera_r) * e.p;
    Vec3 unused;
    double R;
    (void)refract(d, e.n, 1.0 / kNTear, unused, R);
    e.sclera_reflection = true;
    e.sd = reflect(d, e.n);
    e.sw = R;
    return;
  }
  e.p = o + t * d;
  e.n = (1.0 / g.r1) * (e.p - Vec3{.x = g.c1, .y = 0, .z = 0});
  Vec3 d1;
  double R1;
  (void)refract(d, e.n, 1.0 / kNCornea, d1, R1);
  e.ok[0] = true;  // P1
  e.eo[0] = e.p;
  e.ed[0] = reflect(d, e.n);
  e.w[0] = R1;
  e.hit = Hit::Limbus;
  if (last < 1) return;
  double t2;
  if (!nearest_root(e.p, d1, g.c2, g.r2, t2)) return;
  const Vec3 p2 = e.p + t2 * d1;
  if (p2.x < g.iris_x) return;
  const Vec3 n2 = (1.0 / g.r2) * (p2 - Vec3{.x = g.c2, .y = 0, .z = 0});
  {  // P2: reflected at the posterior cornea, back out
    Vec3 o2 = p2, r = reflect(d1, n2);
    double w = (1.0 - R1);
    double R2;
    Vec3 unused;
    (void)refract(d1, n2, kNCornea / kNAqueous, unused, R2);
    w *= R2;
    if (exit_anterior_cornea(g, o2, r, w)) {
      e.ok[1] = true;
      e.eo[1] = o2;
      e.ed[1] = r;
      e.w[1] = w;
    }
  }
  Vec3 d2;
  double R2;
  if (!refract(d1, n2, kNCornea / kNAqueous, d2, R2)) return;
  if (d2.x >= 0) return;
  const double tp = (g.iris_x - p2.x) / d2.x;
  const Vec3 q = p2 + tp * d2;
  e.inner = q;
  e.plane = true;
  e.t_in = (1.0 - R1) * (1.0 - R2);
  const double rr = q.y * q.y + q.z * q.z;
  if (rr >= g.iris_r * g.iris_r) return;  // the chamber's angle: the limbus
  if (rr >= pupil_r * pupil_r) {
    e.hit = Hit::Iris;
    return;
  }
  e.hit = Hit::Pupil;
  if (last < 2) return;
  double t3;
  if (!nearest_root(q, d2, g.c3, g.r3, t3)) return;
  const Vec3 p3 = q + t3 * d2;
  const Vec3 n3 = (1.0 / g.r3) * (p3 - Vec3{.x = g.c3, .y = 0, .z = 0});
  Vec3 d3;
  double R3;
  const bool into_lens = refract(d2, n3, kNAqueous / g.n_lens, d3, R3);
  R3 = fresnel(-dot(d2, n3), kNAqueous, g.n_cortex);
  {  // P3: reflected at the anterior lens
    Vec3 o3 = p3, r = reflect(d2, n3);
    double w = e.t_in * R3;
    if (exit_aqueous(g, pupil_r, o3, r, w)) {
      e.ok[2] = true;
      e.eo[2] = o3;
      e.ed[2] = r;
      e.w[2] = w;
    }
  }
  if (last < 3 || !into_lens) return;
  double t4;
  if (!far_root(p3, d3, g.c4, g.r4, t4)) return;
  const Vec3 p4 = p3 + t4 * d3;
  const Vec3 n4 = (1.0 / g.r4) * (Vec3{.x = g.c4, .y = 0, .z = 0} - p4);  // facing the lens, where the ray comes from
  {  // P4: reflected at the posterior lens, back through the lens and out
    const double R4 = fresnel(-dot(d3, n4), g.n_cortex, kNVitreous);
    const Vec3 r = reflect(d3, n4);
    double w = e.t_in * (1.0 - R3) * R4;
    double t5;
    if (far_root(p4, r, g.c3, g.r3, t5)) {
      Vec3 o5 = p4 + t5 * r;
      const Vec3 n5 = (1.0 / g.r3) * (Vec3{.x = g.c3, .y = 0, .z = 0} - o5);
      Vec3 d5;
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

}  // namespace oi::eye_trace
