#include "openiris/calibration_estimate.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>

#include "openiris/eye_model.hpp"
#include "openiris/output_types.hpp"
#include "openiris/stats.hpp"

namespace oi {

namespace {

using Json = nlohmann::json;

/// A place, as the targets' angles say it: a key two looks at the same target share (the center is looked at twice, a monocular run
/// shows each place to each eye).
using PlaceKey = std::pair<long long, long long>;
PlaceKey place_key(const Target& t) {
  return {std::llround(t.h * 1e5), std::llround(t.v * 1e5)};
}

struct Pt {
  double x, y;
};

double cross(const Pt& o, const Pt& a, const Pt& b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); }

/// Whether `q` is inside the convex hull of `pts` (on its boundary too): a target between others, as against one beyond them.
bool in_hull(std::vector<Pt> pts, const Pt& q) {
  constexpr double kEps = 1e-9;
  if (pts.empty()) return false;
  std::sort(pts.begin(), pts.end(), [](const Pt& a, const Pt& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
  pts.erase(std::unique(pts.begin(), pts.end(), [](const Pt& a, const Pt& b) { return a.x == b.x && a.y == b.y; }), pts.end());
  if (pts.size() == 1) return std::hypot(pts[0].x - q.x, pts[0].y - q.y) < kEps;
  // Andrew's monotone chain, counter-clockwise.
  std::vector<Pt> hull(2 * pts.size());
  std::size_t k = 0;
  for (std::size_t i = 0; i < pts.size(); ++i) {
    while (k >= 2 && cross(hull[k - 2], hull[k - 1], pts[i]) <= kEps) --k;
    hull[k++] = pts[i];
  }
  for (std::size_t i = pts.size() - 1, t = k + 1; i-- > 0;) {
    while (k >= t && cross(hull[k - 2], hull[k - 1], pts[i]) <= kEps) --k;
    hull[k++] = pts[i];
  }
  hull.resize(k - 1);
  if (hull.size() == 2) {  // collinear: on the segment
    const Pt &a = hull[0], &b = hull[1];
    if (std::abs(cross(a, b, q)) > kEps) return false;
    return q.x >= std::min(a.x, b.x) - kEps && q.x <= std::max(a.x, b.x) + kEps && q.y >= std::min(a.y, b.y) - kEps &&
           q.y <= std::max(a.y, b.y) + kEps;
  }
  for (std::size_t i = 0; i < hull.size(); ++i) {
    if (cross(hull[i], hull[(i + 1) % hull.size()], q) < -kEps) return false;
  }
  return true;
}

/// What was left out together and scored: its frames' gazes, per key, by place.
struct Held {
  /// For each place (by key) and each of the calibration's keys: the frames' gaze angles.
  struct Gaze {
    std::vector<double> h, v;
  };
  std::map<PlaceKey, std::array<Gaze, ErrorEstimate::kKeys>> by_place;
};

double rms_of(const std::vector<double>& v) {
  if (v.empty()) return kNaN;
  double s = 0;
  for (const double x : v) s += x * x;
  return std::sqrt(s / static_cast<double>(v.size()));
}

std::string degrees(double v) {
  char b[32];
  std::snprintf(b, sizeof b, "%.2f\xC2\xB0", v);
  return b;
}

}  // namespace

double ErrorEstimate::headline_deg() const {
  double m = kNaN;
  for (const Total& t : total) {
    if (std::isfinite(t.rms_deg) && !(m >= t.rms_deg)) m = t.rms_deg;
  }
  return m;
}

std::string ErrorEstimate::label() const {
  if (!estimated) return {};
  if (method == "leave_one_pass_out") {
    return "left out each of the " + std::to_string(passes) + " passes in turn, fitted on the others: a new look at the places calibrated";
  }
  int beyond = 0;
  for (const Place& p : places) beyond += p.extrapolated ? 1 : 0;
  std::string out = "left out each target in turn, fitted on the others";
  if (beyond > 0) {
    out += ": " + std::to_string(beyond) + (beyond == 1 ? " target is" : " targets are") + " outside the others' places, so scored by extrapolation, and it reads high";
  }
  return out;
}

std::string ErrorEstimate::summary() const {
  if (!estimated) return "not estimated: " + why;
  std::string out = "estimated error";
  bool first = true;
  for (int k = 0; k < kKeys; ++k) {
    const Total& t = total[static_cast<std::size_t>(k)];
    if (!std::isfinite(t.rms_deg)) continue;
    out += (first ? " " : ", ") + degrees(t.rms_deg) + " " + kKeyNames[k];
    first = false;
  }
  double worst = kNaN;
  for (const Total& t : total) {
    if (std::isfinite(t.max_deg) && !(worst >= t.max_deg)) worst = t.max_deg;
  }
  if (std::isfinite(worst)) out += " (largest " + degrees(worst) + ")";
  out += ", " + label();
  if (!note.empty()) out += "; " + note;
  return out;
}

Json ErrorEstimate::to_json() const {
  Json j = {{"estimated", estimated}};
  if (!estimated) {
    j["why"] = why;
    return j;
  }
  auto number = [](double v) { return std::isfinite(v) ? Json(v) : Json(); };
  j["method"] = method;
  j["passes"] = passes;
  j["folds"] = folds;
  j["label"] = label();
  j["summary"] = summary();
  if (!note.empty()) j["note"] = note;
  Json rms = Json::object(), worst = Json::object(), count = Json::object();
  for (int k = 0; k < kKeys; ++k) {
    const Total& t = total[static_cast<std::size_t>(k)];
    if (t.targets == 0) continue;
    rms[kKeyNames[k]] = number(t.rms_deg);
    worst[kKeyNames[k]] = number(t.max_deg);
    count[kKeyNames[k]] = t.targets;
  }
  j["error_deg"] = rms;
  j["max_deg"] = worst;
  j["targets"] = count;
  Json each = Json::array();
  for (const Place& p : places) {
    Json e = {{"h", p.at.h}, {"v", p.at.v}, {"extrapolated", p.extrapolated}};
    for (int k = 0; k < kKeys; ++k) {
      if (total[static_cast<std::size_t>(k)].targets > 0) e[std::string(kKeyNames[k]) + "_deg"] = number(p.error_deg[static_cast<std::size_t>(k)]);
    }
    each.push_back(std::move(e));
  }
  j["per_target"] = std::move(each);
  if (!per_pass.empty()) {
    Json passes_json = Json::array();
    for (const Pass& p : per_pass) {
      Json e = {{"pass", p.pass}};
      for (int k = 0; k < kKeys; ++k) {
        if (total[static_cast<std::size_t>(k)].targets > 0) e[std::string(kKeyNames[k]) + "_deg"] = number(p.rms_deg[static_cast<std::size_t>(k)]);
      }
      passes_json.push_back(std::move(e));
    }
    j["per_pass"] = std::move(passes_json);
  }
  return j;
}

ErrorEstimate estimate_error(Calibration& calibration, const std::string& procedure, const std::vector<TaggedSample>& samples,
                             ModelStore& models, const SettingsSnapshot& settings, std::mutex* apply_lock) {
  ErrorEstimate est;
  // A procedure with no targets to leave out.
  for (const ProcedureInfo& p : calibration.procedures(settings)) {
    if (p.id != procedure) continue;
    if (p.by_hand) est.why = "placed by hand: no targets";
    if (p.refines) est.why = "refined from eye movements: no targets";
    if (!p.reference.empty()) est.why = "taught by another tracker's gaze: no targets";
    if (!est.why.empty()) return est;
  }
  // The places and passes the run had.
  std::map<PlaceKey, Target> places;  // from the point between the eyes
  int passes = 1;
  bool targets = false;
  for (const TaggedSample& t : samples) {
    if (t.target < 0 || !t.sample) continue;
    if (!t.placed.is_null()) {
      est.why = "placed by hand: no targets";
      return est;
    }
    targets = true;
    places.emplace(place_key(t.at), t.at);
    passes = std::max(passes, t.pass + 1);
  }
  if (!targets) {
    est.why = "no targets";
    return est;
  }
  if (places.size() < 2) {
    est.why = "one target";
    return est;
  }
  est.passes = passes;
  const bool by_pass = passes > 1;
  est.method = by_pass ? "leave_one_pass_out" : "leave_one_target_out";

  // The folds: what is left out together. By pass, each pass; else each place, with every look at it.
  std::vector<std::vector<std::size_t>> folds;
  {
    std::map<long long, std::vector<std::size_t>> by_key;
    std::map<PlaceKey, long long> place_index;
    for (const auto& [key, at] : places) place_index.emplace(key, static_cast<long long>(place_index.size()));
    for (std::size_t i = 0; i < samples.size(); ++i) {
      const TaggedSample& t = samples[i];
      if (t.target < 0 || !t.sample) continue;
      by_key[by_pass ? t.pass : place_index[place_key(t.at)]].push_back(i);
    }
    for (auto& [key, idx] : by_key) folds.push_back(std::move(idx));
  }
  est.folds = static_cast<int>(folds.size());

  // Per place and key, the errors from each fold that scored it: one fold for a place when leaving targets out, one per pass
  // otherwise.
  std::map<PlaceKey, std::array<std::vector<double>, ErrorEstimate::kKeys>> errors;
  std::vector<std::array<std::vector<double>, ErrorEstimate::kKeys>> pass_errors(by_pass ? static_cast<std::size_t>(passes) : 0);
  std::string failed;
  int failures = 0;
  for (std::size_t f = 0; f < folds.size(); ++f) {
    std::vector<bool> out(samples.size(), false);
    for (const std::size_t i : folds[f]) out[i] = true;
    // Fitted on the others, without the cameras' images: the torsion reference is not part of the gaze, and its frames cost.
    std::vector<TaggedSample> train;
    for (std::size_t i = 0; i < samples.size(); ++i) {
      if (out[i]) continue;
      train.push_back(samples[i]);
      train.back().cameras = nullptr;
    }
    const std::size_t pass_slot = by_pass ? static_cast<std::size_t>(samples[folds[f].front()].pass) : 0;
    std::set<PlaceKey> left;
    for (const TaggedSample& t : train) {
      if (t.target >= 0 && t.sample) left.insert(place_key(t.at));
    }
    FitResult fit;
    if (left.size() >= 2) fit = calibration.fit(procedure, train, Models(&models), settings);
    if (fit.ok) keep_unseen_eye(fit, seen_by(train), models);
    if (!fit.ok) {
      ++failures;
      if (failed.empty()) failed = left.size() < 2 ? "fewer than two targets left to fit on" : fit.message;
      continue;
    }
    ModelStore scratch;
    for (const Model& m : fit.models) scratch.set(m);
    // The frames left out, through the fit.
    Held held;
    const SampleBlock* previous = nullptr;
    for (const std::size_t i : folds[f]) {
      const TaggedSample& t = samples[i];
      if (t.sample.get() == previous) continue;  // a frame chosen on a file counts several times in a fit, once here
      previous = t.sample.get();
      auto b = SampleBlock::copy_of(*t.sample);
      {
        std::unique_lock<std::mutex> lock;
        if (apply_lock) lock = std::unique_lock<std::mutex>(*apply_lock);
        calibration.apply(*b, Models(&scratch), settings);
      }
      auto& gaze = held.by_place[place_key(t.at)];
      bool per_eye = false;
      for (const Eye eye : kEyes) {
        if (b->layout().view_of(eye) < 0 || !sees(t.seen_by, index(eye))) continue;
        if (const auto g = b->read<out::EyeAngles>(eye); g.good() && std::isfinite(g->h) && std::isfinite(g->v)) {
          gaze[static_cast<std::size_t>(index(eye))].h.push_back(g->h);
          gaze[static_cast<std::size_t>(index(eye))].v.push_back(g->v);
          per_eye = true;
        }
      }
      if (!per_eye && t.seen_by == TargetEyes::Both) {  // a calibration fitted on both eyes at once
        if (const auto g = b->read<out::GazeConjugateAngles>(); g.good() && std::isfinite(g->h) && std::isfinite(g->v)) {
          gaze[ErrorEstimate::kBoth].h.push_back(g->h);
          gaze[ErrorEstimate::kBoth].v.push_back(g->v);
        }
      }
    }
    // Each place's error: its target against the median of the frames collected there.
    std::map<PlaceKey, std::array<Target, ErrorEstimate::kKeys>> aimed;
    for (const std::size_t i : folds[f]) {
      const TaggedSample& t = samples[i];
      auto& a = aimed[place_key(t.at)];
      a[ErrorEstimate::kLeft] = t.eyes[0];
      a[ErrorEstimate::kRight] = t.eyes[1];
      a[ErrorEstimate::kBoth] = t.at;
    }
    for (const auto& [key, gaze] : held.by_place) {
      for (int k = 0; k < ErrorEstimate::kKeys; ++k) {
        const auto& g = gaze[static_cast<std::size_t>(k)];
        if (g.h.empty()) continue;
        const Target to = aimed[key][static_cast<std::size_t>(k)];
        const double e = fick_angle_between(to.h, to.v, median(g.h), median(g.v));
        errors[key][static_cast<std::size_t>(k)].push_back(e);
        if (by_pass) pass_errors[pass_slot][static_cast<std::size_t>(k)].push_back(e);
      }
    }
  }
  if (failures == est.folds) {
    est.method.clear();
    est.why = "a fit without " + std::string(by_pass ? "a pass" : "a target") + " said: " + failed;
    return est;
  }
  if (failures > 0) {
    est.note = std::to_string(failures) + " of " + std::to_string(est.folds) + " fits could not be made (" + failed + "): those are not scored";
  }
  est.estimated = true;

  // Each place once: the RMS of its errors (one per pass left out).
  for (const auto& [key, at] : places) {
    ErrorEstimate::Place p;
    p.at = at;
    if (!by_pass) {
      std::vector<Pt> others;
      for (const auto& [other, where] : places) {
        if (other != key) others.push_back({where.h, where.v});
      }
      p.extrapolated = !in_hull(others, {at.h, at.v});
    }
    if (const auto it = errors.find(key); it != errors.end()) {
      for (int k = 0; k < ErrorEstimate::kKeys; ++k) {
        p.error_deg[static_cast<std::size_t>(k)] = rms_of(it->second[static_cast<std::size_t>(k)]);
      }
    }
    est.places.push_back(p);
  }
  for (int k = 0; k < ErrorEstimate::kKeys; ++k) {
    std::vector<double> v;
    for (const auto& p : est.places) {
      if (std::isfinite(p.error_deg[static_cast<std::size_t>(k)])) v.push_back(p.error_deg[static_cast<std::size_t>(k)]);
    }
    ErrorEstimate::Total& t = est.total[static_cast<std::size_t>(k)];
    t.targets = static_cast<int>(v.size());
    if (v.empty()) continue;
    t.rms_deg = rms_of(v);
    t.max_deg = *std::max_element(v.begin(), v.end());
  }
  if (by_pass) {
    for (int p = 0; p < passes; ++p) {
      ErrorEstimate::Pass row;
      row.pass = p;
      for (int k = 0; k < ErrorEstimate::kKeys; ++k) {
        row.rms_deg[static_cast<std::size_t>(k)] = rms_of(pass_errors[static_cast<std::size_t>(p)][static_cast<std::size_t>(k)]);
      }
      est.per_pass.push_back(row);
    }
  }
  return est;
}

void attach_estimate(std::vector<Model>& models, const ErrorEstimate& estimate, const Model* previous) {
  if (models.empty()) return;
  Model& own = models.front();
  if (!own.quality.is_object()) own.quality = Json::object();
  if (estimate.estimated) {
    own.quality["estimate"] = estimate.to_json();
  } else if (!own.quality.contains("estimate")) {
    const bool kept = previous && previous->quality.is_object() && previous->quality.contains("estimate");
    own.quality["estimate"] = kept ? previous->quality["estimate"] : estimate.to_json();
  }
}

}  // namespace oi
