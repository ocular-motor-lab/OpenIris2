#include "openiris/gaze_second_stage.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>

#include "openiris/eye_model.hpp"
#include "openiris/measures.hpp"
#include "openiris/regression.hpp"

namespace oi::second_stage {

namespace {

using Json = nlohmann::json;

constexpr int kRangeSteps = 21;  // the calibrated range, sampled this finely in each of h and v for the largest correction

/// The penalties tried: from none to so strong that the correction is nothing (the ridge shrinks every term toward no
/// correction; with no signal the targets left out choose the strongest).
std::vector<double> penalties() {
  std::vector<double> out;
  for (int k = 0; k <= 18; ++k) out.push_back(1e-4 * std::pow(10.0, k / 2.0));
  return out;
}

int term_count(Order order, bool pupil) { return (order == Order::Quadratic ? 5 : 2) + (pupil ? 1 : 0); }

/// The features of a gaze (the model's own, deg) and a pupil's size (mm; NaN: no term of it).
void features(Order order, bool pupil, double reference_mm, double h, double v, double size_mm, std::vector<double>& out) {
  const double x = h / kScaleDeg, y = v / kScaleDeg;
  out = {x, y};
  if (order == Order::Quadratic) {
    out.push_back(x * y);
    out.push_back(x * x);
    out.push_back(y * y);
  }
  if (pupil) out.push_back(std::isfinite(size_mm) ? (size_mm - reference_mm) / kScaleMm : 0.0);
}

double number(const Json& j, const char* key) {
  const auto it = j.find(key);
  return it != j.end() && it->is_number() ? it->get<double>() : kNaN;
}

}  // namespace

Order order_of(const std::string& name) {
  if (name == "linear") return Order::Linear;
  if (name == "quadratic") return Order::Quadratic;
  return Order::Off;
}

const char* order_name(Order order) {
  switch (order) {
    case Order::Linear: return "linear";
    case Order::Quadratic: return "quadratic";
    case Order::Off: break;
  }
  return "off";
}

std::vector<std::string> Fit::terms() const {
  std::vector<std::string> t{"h", "v"};
  if (order == Order::Quadratic) {
    t.emplace_back("h·v");
    t.emplace_back("h²");
    t.emplace_back("v²");
  }
  if (uses_pupil) t.emplace_back("pupil");
  return t;
}

void Fit::correction(double h, double v, double pupil_mm, double& dh, double& dv) const {
  dh = dv = 0.0;
  if (!applied) return;
  std::vector<double> f;
  features(order, uses_pupil, pupil_reference_mm, std::clamp(h, h_min, h_max), std::clamp(v, v_min, v_max),
           std::isfinite(pupil_mm) ? std::clamp(pupil_mm, pupil_min, pupil_max) : pupil_mm, f);
  for (std::size_t k = 0; k < f.size() && k < coef_h.size(); ++k) {
    dh += coef_h[k] * f[k];
    dv += coef_v[k] * f[k];
  }
}

Json Fit::to_json() const {
  Json j = {{"order", order_name(order)}, {"applied", applied}};
  if (!fitted) {
    j["why"] = why;
    return j;
  }
  if (!applied) j["why"] = why;  // fitted and scored, not kept: its numbers stay, to read
  j["lambda"] = lambda;
  j["lambda_given"] = lambda_given;
  j["terms"] = terms();
  j["scale_deg"] = kScaleDeg;
  j["pupil_scale_mm"] = kScaleMm;
  j["pupil_reference_mm"] = uses_pupil ? Json(pupil_reference_mm) : Json();
  j["coef_h"] = coef_h;
  j["coef_v"] = coef_v;
  // What the model's gaze covered at the targets: the map is held at its edge beyond.
  j["range"] = {{"h", {h_min, h_max}}, {"v", {v_min, v_max}}, {"pupil_mm", uses_pupil ? Json::array({pupil_min, pupil_max}) : Json()}};
  j["targets"] = targets;
  j["rms_deg"] = {{"model", model_rms}, {"fitted", fitted_rms}, {"held_out", held_out_rms}};
  j["max_correction_deg"] = max_correction_deg;
  j["large"] = large;
  Json each = Json::array();
  for (const Target& t : per_target) {
    each.push_back({{"h", t.target_h}, {"v", t.target_v}, {"model_h", t.model_h}, {"model_v", t.model_v},
                    {"correction_h", t.correction_h}, {"correction_v", t.correction_v},
                    {"model_deg", t.model_deg}, {"fitted_deg", t.fitted_deg}, {"held_out_deg", t.held_out_deg}});
  }
  j["per_target"] = std::move(each);
  return j;
}

bool Fit::from_json(const Json& j, Fit& out) {
  if (!j.is_object() || !j.value("applied", false)) return false;
  Fit f;
  f.order = order_of(j.value("order", std::string("off")));
  if (f.order == Order::Off) return false;
  f.applied = true;
  f.lambda = number(j, "lambda");
  f.lambda_given = j.value("lambda_given", false);
  const Json pupil_reference = j.value("pupil_reference_mm", Json());
  f.uses_pupil = pupil_reference.is_number();
  if (f.uses_pupil) f.pupil_reference_mm = pupil_reference.get<double>();
  if (!j.contains("range") || !j.contains("coef_h") || !j.contains("coef_v")) return false;
  const Json& r = j["range"];
  if (!r.contains("h") || !r.contains("v") || !r["h"].is_array() || !r["v"].is_array() || r["h"].size() != 2 || r["v"].size() != 2) return false;
  f.h_min = r["h"][0].get<double>();
  f.h_max = r["h"][1].get<double>();
  f.v_min = r["v"][0].get<double>();
  f.v_max = r["v"][1].get<double>();
  if (f.uses_pupil) {
    if (!r.contains("pupil_mm") || !r["pupil_mm"].is_array() || r["pupil_mm"].size() != 2) return false;
    f.pupil_min = r["pupil_mm"][0].get<double>();
    f.pupil_max = r["pupil_mm"][1].get<double>();
  }
  f.coef_h = j["coef_h"].get<std::vector<double>>();
  f.coef_v = j["coef_v"].get<std::vector<double>>();
  if (static_cast<int>(f.coef_h.size()) != term_count(f.order, f.uses_pupil) || f.coef_h.size() != f.coef_v.size()) return false;
  if (const auto it = j.find("rms_deg"); it != j.end() && it->is_object()) {
    f.model_rms = number(*it, "model");
    f.fitted_rms = number(*it, "fitted");
    f.held_out_rms = number(*it, "held_out");
  }
  f.max_correction_deg = number(j, "max_correction_deg");
  f.large = j.value("large", false);
  f.targets = j.value("targets", 0);
  out = std::move(f);
  return true;
}

Fit fit(const std::vector<Row>& all, Order order, double lambda, double pupil_reference_mm, double large_deg) {
  Fit f;
  f.order = order;
  f.lambda_given = lambda > 0;
  if (order == Order::Off) {
    f.why = "off";
    return f;
  }
  f.uses_pupil = std::isfinite(pupil_reference_mm);
  f.pupil_reference_mm = f.uses_pupil ? pupil_reference_mm : 0.0;

  // The observations that say something: a gaze, a target and, with the pupil's size a term, that size.
  std::vector<Row> rows;
  for (const Row& r : all) {
    if (!std::isfinite(r.model_h) || !std::isfinite(r.model_v) || !std::isfinite(r.target_h) || !std::isfinite(r.target_v)) continue;
    if (f.uses_pupil && !std::isfinite(r.pupil_mm)) continue;
    if (!(r.weight > 0)) continue;
    rows.push_back(r);
  }
  std::set<int> ids;
  for (const Row& r : rows) ids.insert(r.target);
  f.targets = static_cast<int>(ids.size());
  const int terms = term_count(order, f.uses_pupil);
  if (f.targets <= terms) {
    f.why = "too few targets: " + std::to_string(f.targets) + " seen, a " + order_name(order) + " map of " + std::to_string(terms) +
            " terms needs more than that";
    return f;
  }

  // What the targets covered: the map is held at its edge beyond it.
  f.h_min = f.h_max = rows.front().model_h;
  f.v_min = f.v_max = rows.front().model_v;
  f.pupil_min = f.pupil_max = f.uses_pupil ? rows.front().pupil_mm : 0.0;
  for (const Row& r : rows) {
    f.h_min = std::min(f.h_min, r.model_h);
    f.h_max = std::max(f.h_max, r.model_h);
    f.v_min = std::min(f.v_min, r.model_v);
    f.v_max = std::max(f.v_max, r.model_v);
    if (f.uses_pupil) {
      f.pupil_min = std::min(f.pupil_min, r.pupil_mm);
      f.pupil_max = std::max(f.pupil_max, r.pupil_mm);
    }
  }

  // The ridge: the residual on the features, every term shrunk toward no correction (no free constant, no standardizing: zero
  // is zero), λ by leaving each target out (by observation, since a target's three observations differ by the pupil's size).
  std::vector<RegressionRow> regression;
  std::vector<double> x;
  for (const Row& r : rows) {
    features(order, f.uses_pupil, pupil_reference_mm, r.model_h, r.model_v, r.pupil_mm, x);
    regression.push_back({.x = x, .w = r.weight, .h = r.target_h - r.model_h, .v = r.target_v - r.model_v, .group = r.target});
  }
  RegressionOptions options;
  options.intercept = false;
  options.standardize = false;
  options.loo_by_row = true;
  options.lambdas = lambda > 0 ? std::vector<double>{lambda} : penalties();
  const RegressionFit full = fit_regression(regression, options);
  if (!full.ok) {
    f.why = "nothing could be fitted: " + full.why;
    return f;
  }
  f.lambda = full.lambda;
  f.coef_h = full.coef_h;
  f.coef_v = full.coef_v;
  f.fitted = true;
  f.applied = true;  // for the scoring below (correction() adds nothing otherwise); the rule at the end decides

  // Per target: the model's own error, the stage's on the targets it was fitted on, and on the target left out: fitted on the
  // others, λ chosen among them (the choice is scored too, so a map that only fits the grid shows as it is).
  struct Sums {
    double w = 0, model = 0, fitted = 0, held_out = 0;
    double th = 0, tv = 0, mh = 0, mv = 0, ch = 0, cv = 0;
    bool held = true;
  };
  std::map<int, Sums> per;
  for (const int id : ids) {
    std::vector<RegressionRow> others;
    for (std::size_t i = 0; i < rows.size(); ++i) {
      if (rows[i].target != id) others.push_back(regression[i]);
    }
    const RegressionFit inner = fit_regression(others, options);
    // The stage fitted on the others, as it would be applied: held at the range the others covered.
    Fit without;
    without.order = order;
    without.fitted = without.applied = inner.ok;
    without.uses_pupil = f.uses_pupil;
    without.pupil_reference_mm = f.pupil_reference_mm;
    if (inner.ok) {
      without.coef_h = inner.coef_h;
      without.coef_v = inner.coef_v;
      bool seen = false;
      for (const Row& r : rows) {
        if (r.target == id) continue;
        if (!seen) {
          without.h_min = without.h_max = r.model_h;
          without.v_min = without.v_max = r.model_v;
          without.pupil_min = without.pupil_max = f.uses_pupil ? r.pupil_mm : 0.0;
          seen = true;
        }
        without.h_min = std::min(without.h_min, r.model_h);
        without.h_max = std::max(without.h_max, r.model_h);
        without.v_min = std::min(without.v_min, r.model_v);
        without.v_max = std::max(without.v_max, r.model_v);
        if (f.uses_pupil) {
          without.pupil_min = std::min(without.pupil_min, r.pupil_mm);
          without.pupil_max = std::max(without.pupil_max, r.pupil_mm);
        }
      }
    }
    Sums& s = per[id];
    for (std::size_t i = 0; i < rows.size(); ++i) {
      const Row& r = rows[i];
      if (r.target != id) continue;
      double dh = 0, dv = 0;
      f.correction(r.model_h, r.model_v, r.pupil_mm, dh, dv);
      const double model = fick_angle_between(r.target_h, r.target_v, r.model_h, r.model_v);
      const double fitted = fick_angle_between(r.target_h, r.target_v, r.model_h + dh, r.model_v + dv);
      s.w += r.weight;
      s.model += r.weight * model * model;
      s.fitted += r.weight * fitted * fitted;
      s.th += r.weight * r.target_h;
      s.tv += r.weight * r.target_v;
      s.mh += r.weight * r.model_h;
      s.mv += r.weight * r.model_v;
      s.ch += r.weight * dh;
      s.cv += r.weight * dv;
      if (!inner.ok) {
        s.held = false;
        continue;
      }
      double ih = 0, iv = 0;
      without.correction(r.model_h, r.model_v, r.pupil_mm, ih, iv);
      const double held = fick_angle_between(r.target_h, r.target_v, r.model_h + ih, r.model_v + iv);
      s.held_out += r.weight * held * held;
    }
  }
  double m2 = 0, f2 = 0, o2 = 0;
  int held_targets = 0;
  for (const auto& [id, s] : per) {
    Fit::Target t;
    t.target_h = s.th / s.w;
    t.target_v = s.tv / s.w;
    t.model_h = s.mh / s.w;
    t.model_v = s.mv / s.w;
    t.correction_h = s.ch / s.w;
    t.correction_v = s.cv / s.w;
    t.model_deg = std::sqrt(s.model / s.w);
    t.fitted_deg = std::sqrt(s.fitted / s.w);
    t.held_out_deg = s.held ? std::sqrt(s.held_out / s.w) : kNaN;
    m2 += t.model_deg * t.model_deg;
    f2 += t.fitted_deg * t.fitted_deg;
    if (s.held) {
      o2 += t.held_out_deg * t.held_out_deg;
      ++held_targets;
    }
    f.per_target.push_back(t);
  }
  const double n = static_cast<double>(per.size());
  f.model_rms = std::sqrt(m2 / n);
  f.fitted_rms = std::sqrt(f2 / n);
  f.held_out_rms = held_targets > 0 ? std::sqrt(o2 / held_targets) : kNaN;

  // The largest the stage adds anywhere in the calibrated range (and at the pupil's smallest and largest size): how wrong the model is.
  const std::vector<double> sizes = f.uses_pupil ? std::vector<double>{f.pupil_min, f.pupil_reference_mm, f.pupil_max} : std::vector<double>{kNaN};
  for (const double size : sizes) {
    for (int i = 0; i < kRangeSteps; ++i) {
      for (int k = 0; k < kRangeSteps; ++k) {
        const double h = f.h_min + (f.h_max - f.h_min) * i / (kRangeSteps - 1);
        const double v = f.v_min + (f.v_max - f.v_min) * k / (kRangeSteps - 1);
        double dh = 0, dv = 0;
        f.correction(h, v, size, dh, dv);
        f.max_correction_deg = std::max(f.max_correction_deg, std::hypot(dh, dv));
      }
    }
  }
  // The rule: kept for this eye only if it beat the model's own gaze on the targets left out by the margin; else the gaze is the model's, and
  // everything fitted stays in the record to read.
  if (!std::isfinite(f.held_out_rms)) {
    f.applied = false;
    f.why = "not kept: it could not be scored on targets left out";
  } else if (!(f.held_out_rms <= (1.0 - kKeepMargin) * f.model_rms)) {
    char buf[200];
    std::snprintf(buf, sizeof buf, "not kept: %.2f° on the targets left out against the model's %.2f° (it must be at least %.0f %% better)",
                  f.held_out_rms, f.model_rms, 100.0 * kKeepMargin);
    f.applied = false;
    f.why = buf;
  }
  f.large = f.applied && f.max_correction_deg > large_deg;
  return f;
}

}  // namespace oi::second_stage
