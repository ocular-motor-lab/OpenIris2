// The gaze calibrations by regression (PLUGINS-SPEC 8.6): the shared base (gaze_regression.hpp),
// and the core's thin component gaze.pupil (the pupil center; a glint when there is one). The others
// are their plugins': gaze.dpi in plugins/dpi, gaze.embedding (a webcam network's numbers) in
// plugins/webcam.
#include "openiris/eye_population.hpp"
#include "openiris/gaze_regression.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "openiris/euler.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/log.hpp"
#include "openiris/model_files.hpp"
#include "openiris/outputs.hpp"
#include "openiris/stats.hpp"

namespace oi {

using Json = nlohmann::json;

namespace {


const char* group_key(int g) { return g == 0 ? "left" : g == 1 ? "right" : "both"; }

/// The target as group `g` sees it: an eye's own direction to it (PLUGINS-SPEC 8.12), or, for both
/// eyes together, as shown, from the point between them.
const Target& target_of(const TaggedSample& t, int g) {
  return g >= 0 && g < kEyeCount ? t.eyes[static_cast<std::size_t>(g)] : t.at;
}

/// Whether group `g` saw the sample's target (PLUGINS-SPEC 20.4): an eye, when it was shown to it;
/// both eyes together, only when both saw it.
bool saw(const TaggedSample& t, int g) {
  return g >= 0 && g < kEyeCount ? sees(t.seen_by, g) : t.seen_by == TargetEyes::Both;
}

/// Whether group `g` saw any of the targets: none, it's left as it was (the core keeps an eye's).
bool saw_any(const std::vector<TaggedSample>& samples, int g) {
  return std::any_of(samples.begin(), samples.end(), [&](const TaggedSample& t) { return saw(t, g); });
}

/// Whether a component in the profile provides an output.
bool provided(const SampleLayout& layout, const OutputDef* def) {
  const auto* e = def ? layout.entry(def->index) : nullptr;
  return e && e->producer >= 0;
}

}  // namespace

// ---- The base ----

GazeRegression::GazeRegression(GazeRegressionSetup setup) : setup_(std::move(setup)) {}

int GazeRegression::tracked_view(const SampleBlock& s, int eye) {
  const int view = s.layout().view_of(static_cast<Eye>(eye));
  return view >= 0 && s.info.views[static_cast<std::size_t>(view)].tracked ? view : -1;
}

void GazeRegression::declare(Declarations& d) {
  declare_inputs(d);
  Settings& s = d.settings();
  const std::string p = d.prefix();
  if (setup_.terms_setting) {
    // Linear by default; more terms are options (PLUGINS-SPEC 8.10, decision 8).
    quadratic_ = Param<bool>{s.declare_bool(p + "quadratic", false,
                                            "Also each input squared: for a map that curves (more targets help).")};
    cubic_ = Param<bool>{s.declare_bool(p + "cubic", false,
                                        "Also each input cubed: for a map that curves more toward the edges. Needs more "
                                        "than 9 targets.")};
    interactions_ = Param<bool>{s.declare_bool(p + "interactions", false,
                                               "Also each pair of inputs multiplied: for a map whose horizontal part "
                                               "changes with the vertical (a camera seeing the eye at an angle).")};
  }
  lambda_ = Param<double>{s.declare_double(p + "lambda", setup_.lambda, 0, 1e6, "",
                                           "Ridge penalty (0: chosen by left-out targets).")};
  targets_path_ = p + "targets";
  // Of calibration_targets' counts, those its map can be fitted on: its terms (a constant, each input
  // and its square) and the left-out targets that choose the ridge penalty need more than 5.
  targets_ = Param<std::string>{s.declare_choice(targets_path_, std::to_string(setup_.targets), {"9", "13"},
                                                 "How many targets: 9 in a 3 x 3 grid, or 13, the 9 and one in the "
                                                 "middle of each quadrant. Fewer can't fit the map.")};
  amplitude_path_ = p + "amplitude";
  amplitude_ = Param<double>{s.declare_double(amplitude_path_, setup_.amplitude, 1, 40, "deg",
                                              "How far the outer targets are from the center, horizontally "
                                              "(vertically, that over the aspect ratio).")};
  aspect_path_ = p + "aspect";
  aspect_ = Param<std::string>{s.declare_choice(aspect_path_, "4:3", calibration_target_aspects(),
                                                "The targets' width to their height: 4:3 puts the top and bottom ones "
                                                "at three quarters of the sides' distance, as most screens are wider "
                                                "than tall.")};
  settle_ = Param<double>{s.declare_double(p + "settle", setup_.settle, 0.05, 5, "s",
                                           "After a target appears, before collecting.")};
  collect_ = Param<double>{s.declare_double(p + "collect", setup_.collect, 0.05, 10, "s", "Collected per target.")};
  if (setup_.invariance_mm > 0) {
    invariance_ = Param<double>{s.declare_double(p + "invariance", setup_.invariance_mm, 0, 20, "mm",
                                                 "A rule in the fit: all the eye image's points moving together by up "
                                                 "to this much isn't gaze (camera or goggle slip, a head drifting in a "
                                                 "chin rest). 0: off. Needs two points or more.")};
  }
  if (setup_.average_radius_mm > 0) {
    iris_ = d.can_use<out::IrisSize>("The iris's width in the image: the pixel size at the eye, for an average eye's map.");
  }
  if (setup_.teachable) {
    reference_ = d.can_use<out::EyeReference>(
        "Calibrate on the reference tracker: another tracker's gaze with each frame is the target (OMLAB-SPEC 5.1).");
    head_ = d.can_use<out::HeadCameraPose>("Calibrate on the reference tracker: frames with the head turned away from the camera are left out.");
    teach_head_ = Param<double>{s.declare_double(
        p + "reference_head", 20, 0, 90, "deg",
        "Calibrate on the reference tracker: frames with the head turned more than this from facing the camera are "
        "left out (the subject looking away from the screen). 0: every frame.")};
    teach_speed_ = Param<double>{s.declare_double(
        p + "reference_speed", 30, 0, 1000, "deg/s",
        "Calibrate on the reference tracker: frames where its gaze moves faster than this are left out (saccades, where "
        "another tracker may lag or smooth). 0: every frame.")};
  }
  weighting_ = Param<std::string>{s.declare_choice(p + "weighting", "quality", {"quality", "uniform"},
                                                   "Weight each frame by its inputs' quality, or count every frame the same.")};
  head_model_ = d.can_use<out::ModelHead>(
      "Where each eye is in the head (PLUGINS-SPEC 8.12, 8.14): for its point on the screen; else a typical head's.");
  head_position_ = d.can_use<out::HeadPosition>(
      "The head this frame (head.sensor): with the eyes' cameras on the world, the eyes move with it against the "
      "screen, for their points on it (PLUGINS-SPEC 8.12 part 4).");
  head_orientation_ = d.can_use<out::HeadOrientation>("The head's orientation this frame.");
  slip_ = d.can_use<out::HeadSlip>("The slip predicted for this frame (head.slip): the eyes moved against the screen.");
  model_ = d.provide_model(*setup_.model, "The maps, their inputs, and the drift found by one target.");
  d.reads_rig(
      "Each eye's camera: what it's fixed to (the eyes move with the head when it's on the world); and, before a "
      "grid, the pixel size at the eye and where the camera is, for an average eye's map and the shift rule's range "
      "(PLUGINS-SPEC 8.14).",
      true);
  if (setup_.binocular) {
    both_angles_ = d.provide<out::GazeConjugateAngles>("Both eyes together, deg.");
    both_screen_ = d.provide<out::GazeConjugateScreenPoint>("On the screen, mm from its center.");
  } else {
    angles_ = d.provide<out::EyeAngles>("Per eye, the eye in the head, deg.");
    gaze_ = d.provide<out::Gaze>("Per eye, in the world: the head's orientation and the eye's in the head composed.");
    screen_ = d.provide<out::GazeScreenPoint>("Per eye, on the screen, mm from its center, from its gaze in the world.");
    both_eyes_.declare(d, true);
  }
  std::vector<DeclaredItem> reads;
  for (const auto& in : setup_.inputs) reads.push_back({in.def->id, "At each target.", !in.optional});
  std::vector<DeclaredItem> one = reads;
  if (setup_.average_radius_mm > 0) one.push_back({"oi/iris/size", "The pixel size at the eye, for an average eye's map.", false});
  d.procedure({"one_point", "Drift correction",
               setup_.average_radius_mm > 0
                   ? "One target at the center. Before a grid: an average eye's map, placed on it. After one: re-zeroes "
                     "the map and records how far off it was (the drift)."
                   : "One target at the center, after a grid: re-zeroes the map and records how far off it was (the drift).",
               one, {{setup_.model->id, "The map placed, or re-zeroed with the drift."}}});
  d.procedure({"grid", "Start calibration", "Targets on a grid; the subject looks at each until it moves.", reads,
               {{setup_.model->id, "The maps, and their errors on left-out targets."}}});
  if (setup_.teachable) {
    std::vector<DeclaredItem> taught;
    for (const auto& in : setup_.inputs) taught.push_back({in.def->id, "Every frame.", !in.optional});
    taught.push_back({"oi/eye/reference", "Another tracker's gaze: each frame's target."});
    taught.push_back({"oi/head/camera_pose", "Frames with the head turned away from the camera left out.", false});
    d.procedure({"reference", "Calibrate on the reference tracker",
                 "On a recording that gives another tracker's gaze with each frame (OMLab Mobile's: ARKit's): the whole "
                 "file, as fast as possible; every frame's target is that gaze. As right as that tracker on average.",
                 taught, {{setup_.model->id, "The map, taught; its agreement with the reference on left-out stretches."}}});
  }
}

std::vector<ProcedureInfo> GazeRegression::procedures(const SettingsSnapshot& s) const {
  const int targets = std::stoi(s.get(targets_));
  const double a = s.get(amplitude_);
  ProcedureInfo grid;
  grid.id = "grid";
  grid.targets = calibration_targets(targets, a, aspect_ratio(s.get(aspect_)));
  grid.name = "Start calibration";  // the calibration (UI-SPEC 12): a grid of targets
  grid.description = "Look at each target until it moves.";
  grid.amplitude_setting = amplitude_path_;
  grid.aspect_setting = aspect_path_;
  grid.count_setting = targets_path_;
  grid.settle_seconds = s.get(settle_);
  grid.collect_seconds = s.get(collect_);
  ProcedureInfo one;
  one.id = "one_point";
  // One target at the center: an average eye's map placed while no map is in effect, then the drift
  // corrected, the map re-zeroed (UI-SPEC 12).
  one.name = kOneTargetCorrects;
  one.description = "Look at the center target: the map is re-zeroed, and it says how far off gaze was.";
  if (setup_.average_radius_mm > 0) {
    one.until_model = {setup_.model->id, kOneTargetCalibrates, "Look at the center target: an average eye's map is placed on it."};
  }
  one.targets = {Target{0, 0}};
  one.settle_seconds = s.get(settle_);
  one.collect_seconds = std::max(0.5, s.get(collect_));
  if (setup_.average_radius_mm <= 0) {
    // No average eye for a network's numbers: one target re-zeroes a grid's map.
    one.needs_model = setup_.model->id;
    one.needs = "Start calibration first (" + std::to_string(grid.targets.size()) + " targets): there's no average map to start from.";
  }
  if (!setup_.teachable) return {grid, one};  // the calibration first, then its drift correction (UI-SPEC 12)
  ProcedureInfo taught;
  taught.id = "reference";
  taught.name = "Calibrate on the reference tracker";
  taught.description = "No targets: the whole file plays once, as fast as possible, and each frame's target is the "
                       "reference tracker's gaze (an OMLab Mobile recording's ARKit). As right as that tracker on average.";
  taught.reference = out::EyeReference::kId;
  taught.settle_seconds = 0;
  taught.collect_seconds = 0;
  return {grid, one, taught};
}

std::vector<int> GazeRegression::groups() const {
  return setup_.binocular ? std::vector<int>{2} : std::vector<int>{0, 1};
}

RegressionOptions GazeRegression::options(const SettingsSnapshot& s) const {
  RegressionOptions o = setup_.options;
  if (setup_.terms_setting) o.terms = {.quadratic = s.get(quadratic_), .cubic = s.get(cubic_), .interactions = s.get(interactions_)};
  if (s.get(lambda_) > 0) o.lambdas = {s.get(lambda_)};
  return o;
}

/// The rows of one group for a set of inputs: one per frame whose target the group saw (PLUGINS-SPEC
/// 20.4) with every input of the set good, frames far from their target's median dropped.
std::vector<RegressionRow> GazeRegression::rows_for(const std::vector<TaggedSample>& samples, int group,
                                                    const std::vector<int>& set, bool by_quality,
                                                    std::vector<int>& sizes) const {
  std::vector<RegressionRow> rows;
  std::vector<double> buf;
  sizes.assign(set.size(), -1);
  for (const auto& t : samples) {
    if (!saw(t, group)) continue;
    RegressionRow r;
    double q = 1;
    bool ok = true;
    for (std::size_t j = 0; j < set.size() && ok; ++j) {
      buf.clear();
      ok = read(*t.sample, group, set[j], buf, q);
      if (!ok) break;
      if (sizes[j] < 0) sizes[j] = static_cast<int>(buf.size());
      if (static_cast<int>(buf.size()) != sizes[j]) ok = false;
      r.x.insert(r.x.end(), buf.begin(), buf.end());
    }
    if (!ok) continue;
    r.w = by_quality ? q : 1.0;
    r.h = target_of(t, group).h;
    r.v = target_of(t, group).v;
    r.group = t.target;
    rows.push_back(std::move(r));
  }
  if (rows.empty()) return rows;
  // Robust: drop frames far from their target's median (a saccade, a blink), with few inputs.
  const std::size_t n = rows.front().x.size();
  if (n <= 8) {
    std::map<int, std::vector<std::size_t>> by_group;
    for (std::size_t i = 0; i < rows.size(); ++i) by_group[rows[i].group].push_back(i);
    std::vector<bool> keep(rows.size(), true);
    for (const auto& [g, idx] : by_group) {
      if (idx.size() < 5) continue;
      for (std::size_t c = 0; c < n; ++c) {
        std::vector<double> col;
        for (auto i : idx) col.push_back(rows[i].x[c]);
        std::nth_element(col.begin(), col.begin() + static_cast<std::ptrdiff_t>(col.size() / 2), col.end());
        const double med = col[col.size() / 2];
        for (auto& v : col) v = std::abs(v - med);
        std::nth_element(col.begin(), col.begin() + static_cast<std::ptrdiff_t>(col.size() / 2), col.end());
        const double mad = std::max(col[col.size() / 2], 1e-9);
        for (auto i : idx) {
          if (std::abs(rows[i].x[c] - med) > 6 * 1.4826 * mad + 1e-6) keep[i] = false;
        }
      }
    }
    std::vector<RegressionRow> kept;
    for (std::size_t i = 0; i < rows.size(); ++i) {
      if (keep[i]) kept.push_back(std::move(rows[i]));
    }
    rows.swap(kept);
  }
  return rows;
}

std::vector<std::vector<double>> GazeRegression::shifts_for(const std::vector<int>& set, const std::vector<int>& sizes,
                                                            double r_px) const {
  std::vector<std::size_t> xs;  // the x column of each position input (y follows)
  std::size_t col = 0;
  for (std::size_t j = 0; j < set.size(); ++j) {
    if (setup_.inputs[static_cast<std::size_t>(set[j])].position && sizes[j] == 2) xs.push_back(col);
    col += static_cast<std::size_t>(std::max(0, sizes[j]));
  }
  std::vector<std::vector<double>> out;
  if (!(r_px > 0) || xs.size() < 2) return out;
  for (double dx : {-r_px, 0.0, r_px}) {
    for (double dy : {-r_px, 0.0, r_px}) {
      if (dx == 0 && dy == 0) continue;
      std::vector<double> shift(col, 0.0);
      for (auto x : xs) {
        shift[x] = dx;
        shift[x + 1] = dy;
      }
      out.push_back(std::move(shift));
    }
  }
  return out;
}

namespace {

Json fit_to_json(const std::vector<int>& inputs, const std::vector<int>& sizes, const RegressionFit& f) {
  return {{"inputs", inputs},
          {"sizes", sizes},
          {"terms", {{"quadratic", f.terms.quadratic}, {"cubic", f.terms.cubic}, {"interactions", f.terms.interactions}}},
          {"lambda", f.lambda},
          {"intercept", f.intercept},
          {"mean", f.mean},
          {"scale", f.scale},
          {"coef_h", f.coef_h},
          {"coef_v", f.coef_v},
          {"b_h", f.b_h},
          {"b_v", f.b_v},
          {"loo_deg", std::isnan(f.loo_error) ? Json() : Json(f.loo_error)},
          {"rms_deg", f.rms_error},
          {"frames", f.rows},
          {"targets", f.groups}};
}

RegressionFit fit_from_json(const Json& j) {
  RegressionFit f;
  if (j.contains("terms") && j["terms"].is_object()) {
    f.terms = {.quadratic = j["terms"].value("quadratic", false),
               .cubic = j["terms"].value("cubic", false),
               .interactions = j["terms"].value("interactions", false)};
  }
  f.lambda = j.value("lambda", 0.0);
  f.intercept = j.value("intercept", true);
  f.mean = j.value("mean", std::vector<double>{});
  f.scale = j.value("scale", std::vector<double>{});
  f.coef_h = j.value("coef_h", std::vector<double>{});
  f.coef_v = j.value("coef_v", std::vector<double>{});
  f.b_h = j.value("b_h", 0.0);
  f.b_v = j.value("b_v", 0.0);
  f.loo_error = j.contains("loo_deg") && j["loo_deg"].is_number() ? j["loo_deg"].get<double>() : kNaN;
  f.inputs = static_cast<int>(f.mean.size());
  f.ok = !f.coef_h.empty() && f.coef_h.size() == f.coef_v.size() &&
         static_cast<int>(f.coef_h.size()) == regression_features(f.inputs, f.terms);
  return f;
}

}  // namespace

FitResult GazeRegression::fit(const std::string& procedure, const std::vector<TaggedSample>& samples,
                              const Models& models, const SettingsSnapshot& s) {
  if (procedure == "one_point") return one_target(samples, models, s);
  if (procedure == "reference") return teach(samples, s);
  FitResult result;
  if (samples.empty()) {
    result.message = "nothing collected";
    return result;
  }
  const SampleLayout& layout = samples.front().sample->layout();
  // The inputs this profile provides; an optional one it doesn't is left out, not a fallback.
  std::vector<int> all, required;
  for (int k = 0; k < static_cast<int>(setup_.inputs.size()); ++k) {
    const auto& in = setup_.inputs[static_cast<std::size_t>(k)];
    if (in.optional && !provided(layout, in.def)) continue;
    all.push_back(k);
    if (!in.optional) required.push_back(k);
  }
  const double invariance_mm = setup_.invariance_mm > 0 ? s.get(invariance_) : 0.0;
  const auto rig = s.rig_ptr();
  // The invariance's range in the eye's image, at the pixel size the rig gives its camera.
  auto r_px_of = [&](int g) {
    EyeView view;
    if (!(invariance_mm > 0) || g >= kEyeCount || !eye_view_of(samples, *rig, g, view) || !(view.mm_per_px > 0)) return 0.0;
    return invariance_mm / view.mm_per_px;
  };
  int positions = 0;
  for (int k : all) positions += setup_.inputs[static_cast<std::size_t>(k)].position ? 1 : 0;
  const bool by_quality = s.get(weighting_) == "quality";
  const RegressionOptions opts = options(s);

  Model m;
  m.id = setup_.model->id;
  m.source = "fitted";
  m.by = name();
  m.values = {{"inputs", inputs_json(layout, all)},
              {"invariance",
               {{"mm", invariance_mm},
                {"applied", invariance_mm > 0 && positions >= 2},
                {"rule", "a penalty in the fit: all the eye image's points moving together, within this range, "
                         "doesn't change gaze"}}},
              {"groups", Json::object()},
              {"drift", Json::array()}};
  m.quality = Json::object();
  std::string summary;
  bool any = false;
  for (const int g : groups()) {
    if (!saw_any(samples, g)) {
      if (g >= kEyeCount) summary = "both: no target was seen by both eyes";
      continue;
    }
    // The fits: every input, then without each optional one, then without them all.
    std::vector<std::vector<int>> sets{all};
    int optionals = 0;
    for (int k : all) {
      if (!setup_.inputs[static_cast<std::size_t>(k)].optional) continue;
      ++optionals;
      std::vector<int> without;
      for (int j : all) {
        if (j != k) without.push_back(j);
      }
      sets.push_back(without);
    }
    if (optionals > 1) sets.push_back(required);
    Json variants = Json::array();
    std::string why;
    for (const auto& set : sets) {
      std::vector<int> sizes;
      const auto rows = rows_for(samples, g, set, by_quality, sizes);
      if (rows.empty()) {
        why = "no frames with every input";
        continue;
      }
      RegressionOptions set_opts = opts;
      set_opts.invariant_shifts = shifts_for(set, sizes, r_px_of(g));
      const RegressionFit f = fit_regression(rows, set_opts);
      if (!f.ok) {
        why = f.why;
        continue;
      }
      variants.push_back(fit_to_json(set, sizes, f));
    }
    if (variants.empty() || variants[0]["inputs"].size() != all.size()) {
      summary += std::string(summary.empty() ? "" : "; ") + group_key(g) + ": " + (why.empty() ? "not fitted" : why);
      if (variants.empty()) continue;
    }
    any = true;
    const Json& full = variants[0];
    // How far its targets went: beyond them the map extrapolates (the gaze basis, 8.8).
    GazeRange range;
    for (const auto& t : samples) {
      if (saw(t, g)) range.add(target_of(t, g).h, target_of(t, g).v);
    }
    m.values["groups"][group_key(g)] = {{"variants", variants},
                                        {"offset", {0.0, 0.0}},
                                        {"invariance_px", r_px_of(g)},
                                        {"range_deg", range.to_json()}};
    m.quality[std::string(group_key(g)) + "_left_out_deg"] = full["loo_deg"];
    char buf[160];
    const double loo = full["loo_deg"].is_number() ? full["loo_deg"].get<double>() : kNaN;
    const RegressionFit terms_of = fit_from_json(full);
    std::snprintf(buf, sizeof buf, "%s %.2f° on left-out targets (%s, λ %g)", group_key(g), loo,
                  regression_terms_text(terms_of.terms).c_str(), full["lambda"].get<double>());
    summary += std::string(summary.empty() ? "" : "; ") + buf;
  }
  result.ok = any;
  result.message = summary;
  if (any) result.models.push_back(std::move(m));
  return result;
}

/// The inputs used, as the model records them: name, output, its definition's hash, and the model
/// files (SHA-256) of the component that produced it (a network: a new one needs a new calibration).
Json GazeRegression::inputs_json(const SampleLayout& layout, const std::vector<int>& used) const {
  Json out = Json::array();
  for (int k : used) {
    const auto& in = setup_.inputs[static_cast<std::size_t>(k)];
    Json j = {{"name", in.name}, {"output", in.def->id}, {"hash", in.def->hash}};
    if (const auto* e = layout.entry(in.def->index); e && e->producer >= 0) {
      const std::string producer = layout.producers()[static_cast<std::size_t>(e->producer)];
      j["producer"] = producer;
      Json files = Json::array();
      for (const auto& f : model_files()) {
        if (f.component == producer) files.push_back(f.sha256);
      }
      if (!files.empty()) j["model_files"] = files;
    }
    out.push_back(j);
  }
  return out;
}

void GazeRegression::decode(const std::shared_ptr<const Model>& model) {
  decoded_ = model;
  valid_ = false;
  for (auto& g : decoded_groups_) g = {};
  average_ = false;
  taught_ = false;
  if (!model) return;
  const Json& v = model->values;
  average_ = v.value("default", false);
  taught_ = v.contains("taught");
  // The inputs must be the ones fitted on: unchanged definitions, the same networks.
  for (const auto& r : v.value("inputs", Json::array())) {
    const std::string input = r.value("name", "");
    const auto it = std::find_if(setup_.inputs.begin(), setup_.inputs.end(), [&](const auto& in) { return in.name == input; });
    if (it == setup_.inputs.end() || r.value("hash", std::uint64_t{0}) != it->def->hash) {
      log_warning(name(), "the model's input \"" + input + "\" isn't what this build reads: not applied; calibrate again");
      return;
    }
    if (r.contains("model_files") && r.contains("producer")) {
      const std::string producer = r["producer"].get<std::string>();
      for (const auto& sha_json : r["model_files"]) {
        const std::string sha = sha_json.get<std::string>();
        bool found = false;
        for (const auto& f : model_files()) found = found || (f.component == producer && f.sha256 == sha);
        if (!found) {
          log_warning(name(), "the network behind " + it->def->id + " changed since the calibration: not applied; calibrate again");
          return;
        }
      }
    }
  }
  std::size_t max_values = 0;
  for (const int g : groups()) {
    const char* key = group_key(g);
    if (!v.contains("groups") || !v["groups"].contains(key)) continue;
    const Json& gj = v["groups"][key];
    Decoded& d = decoded_groups_[static_cast<std::size_t>(g)];
    for (const auto& vj : gj.value("variants", Json::array())) {
      Variant var;
      var.inputs = vj.value("inputs", std::vector<int>{});
      var.sizes = vj.value("sizes", std::vector<int>{});
      var.fit = fit_from_json(vj);
      bool known = var.fit.ok && var.inputs.size() == var.sizes.size();
      for (int k : var.inputs) known = known && k >= 0 && k < static_cast<int>(setup_.inputs.size());
      if (known) d.variants.push_back(std::move(var));
    }
    const auto off = gj.value("offset", std::vector<double>{0, 0});
    if (off.size() == 2) d.offset = {off[0], off[1]};
    d.range = GazeRange::from_json(gj.value("range_deg", Json()));
    for (const auto& var : d.variants) max_values = std::max(max_values, static_cast<std::size_t>(var.fit.inputs));
  }
  // Buffers sized now, so apply() doesn't allocate.
  values_.assign(setup_.inputs.size(), {});
  for (auto& b : values_) b.reserve(max_values + 2);
  x_.reserve(max_values + 2);
  constexpr RegressionTerms kAll{.quadratic = true, .cubic = true, .interactions = true};
  work_.assign(static_cast<std::size_t>(regression_features(static_cast<int>(max_values), kAll)) + max_values + 2, 0.0);
  for (const auto& d : decoded_groups_) valid_ = valid_ || !d.variants.empty();
}

void GazeRegression::apply(SampleBlock& s, const Models& models, const SettingsSnapshot& settings) {
  const auto model = models.get(model_);
  if (model.get() != decoded_.get()) decode(model);
  if (!valid_) return;
  const double distance = target_distance(settings);
  place_eyes(s, models, settings);
  eyes_now_ = {};
  for (const int g : groups()) {
    const Decoded& dg = decoded_groups_[static_cast<std::size_t>(g)];
    if (dg.variants.empty()) continue;
    // Which inputs are there, and their numbers (kept apart, so a fit can take its own).
    unsigned present = 0;
    double quality = 1;
    for (std::size_t k = 0; k < setup_.inputs.size(); ++k) {
      values_[k].clear();
      if (read(s, g, static_cast<int>(k), values_[k], quality)) present |= 1u << k;
    }
    const Variant* use = nullptr;
    for (const auto& v : dg.variants) {  // the first fit whose inputs are all there: the full one first
      bool ok = true;
      for (std::size_t j = 0; j < v.inputs.size(); ++j) {
        const auto k = static_cast<std::size_t>(v.inputs[j]);
        if (!(present & (1u << k)) || static_cast<int>(values_[k].size()) != v.sizes[j]) ok = false;
      }
      if (ok) {
        use = &v;
        break;
      }
    }
    if (!use) {
      write(s, g, Status::NotMeasured, kNaN, kNaN, kNaN, distance);
      continue;
    }
    x_.clear();
    for (int k : use->inputs) x_.insert(x_.end(), values_[static_cast<std::size_t>(k)].begin(), values_[static_cast<std::size_t>(k)].end());
    double h = 0, v = 0;
    use->fit.predict(x_.data(), h, v, work_);
    h += dg.offset[0];
    v += dg.offset[1];
    // A fallback fit's quality: how much worse it predicted left-out targets than the full one,
    // and below 1 even when it did as well: it's without an input.
    double q = 1.0;
    if (use != &dg.variants.front()) {
      constexpr double kFallbackBest = 0.99;
      const double full = dg.variants.front().fit.loo_error, mine = use->fit.loo_error;
      q = std::isnan(full) || std::isnan(mine) || mine <= 0 ? 0.5 : std::min(kFallbackBest, full / mine);
    }
    write(s, g, Status::Good, h, v, q, distance,
          gaze_basis::of(average_, use != &dg.variants.front(), h, v, dg.range, taught_));
  }
  if (!setup_.binocular) both_eyes_.write(s, eyes_now_, head_now_);
}

void GazeRegression::place_eyes(const SampleBlock& s, const Models& models, const SettingsSnapshot& settings) {
  // Where the head model has the eyes (PLUGINS-SPEC 8.14), else a typical head's: the subject's kind of eye's.
  places_ = usual_eye_places(population_of(settings).eye_distance_mm());
  Pose found;
  if (const auto head = models.get(head_model_)) {
    for (int e = 0; e < kEyeCount; ++e) (void)model_eye_place(head->values, e, places_[static_cast<std::size_t>(e)]);
    found = calibrated_head(head->values);
  }
  // With the head this frame: the eyes whose camera is on the world move with it.
  auto rig = settings.rig_ptr();
  if (rig != on_world_rig_ || s.layout_ptr().get() != on_world_layout_) {
    on_world_rig_ = std::move(rig);
    on_world_layout_ = s.layout_ptr().get();
    for (int e = 0; e < kEyeCount; ++e) {
      const int view = s.layout().view_of(static_cast<Eye>(e));
      on_world_[static_cast<std::size_t>(e)] =
          view >= 0 && !on_world_rig_->camera(s.info.views[static_cast<std::size_t>(view)].camera).head_fixed;
    }
  }
  head_now_ = head_for_gaze(s, head_orientation_);
  const auto position = s.get(head_position_, 0);
  const auto orientation = s.get(head_orientation_, 0);
  if (position.good() && orientation.good()) {
    places_ = eyes_with_head_pose(places_, found, {.rotation = orientation->quaternion, .translation = position->position},
                                  on_world_);
  }
  // Then the slip: moved with the head when the cameras are on the world; where they were, on the head.
  if (const auto slip = s.get(slip_, 0); slip.good()) {
    places_ = eyes_in_world(places_, {.left_mm = slip->left, .up_mm = slip->up, .roll_deg = slip->roll,
                                      .cameras_on_head = slip->what == 1});
  }
}

void GazeRegression::write(SampleBlock& s, int g, Status status, double h, double v, double quality, double distance,
                           Label basis) {
  // The line of sight in the world (PLUGINS-SPEC 8.11): the head's orientation and the eye's (h, v, in the head)
  // composed; where it meets the screen straight ahead (gaze angles are Fick's, PLUGINS-SPEC 8.3): from the eye's place
  // (8.12), or for both eyes together from the point between them.
  double wh = kNaN, wv = kNaN, sx = kNaN, sy = kNaN;
  if (head_now_.ok && std::isfinite(h) && std::isfinite(v)) {
    angles_of_direction(rotate(head_now_.q, fick_direction(h, v)), wh, wv);
    if (g == 2) {
      const Vec3 between{.x = (places_[0].x + places_[1].x) / 2, .y = (places_[0].y + places_[1].y) / 2,
                         .z = (places_[0].z + places_[1].z) / 2};
      (void)eye_to_screen(wh, wv, between, distance, sx, sy);
    } else {
      (void)eye_to_screen(wh, wv, places_[static_cast<std::size_t>(g)], distance, sx, sy);
    }
  }
  if (g == 2) {
    if (status == Status::Good && !head_now_.ok) {
      s.write(both_angles_, 0, Status::NotMeasured);
    } else {
      s.set(both_angles_, 0, {.h = wh, .v = wv, .t = kNaN, .basis = basis}, status, quality);
    }
    auto& p = s.write(both_screen_, 0, status, quality);
    p.point = {sx, sy};
  } else {
    s.set(angles_, g, {.h = h, .v = v, .basis = basis}, status, quality);
    if (status == Status::Good) {
      write_gaze(s, gaze_, g, head_now_, fick_direction(h, v), quality);
    } else {
      s.write(gaze_, g, status, quality);
    }
    auto& p = s.write(screen_, g, status, quality);
    p.point = {sx, sy};
    p.point_px = {kNaN, kNaN};
    eyes_now_[static_cast<std::size_t>(g)] = {.status = status, .h = h, .v = v, .x = sx, .y = sy, .quality = quality,
                                              .basis = basis, .calibrated = s.layout().view_of(static_cast<Eye>(g)) >= 0};
  }
}

/// One target at the center (PLUGINS-SPEC 8.8): with a map in effect (a grid's, or an average eye's), the offset
/// that puts the map's mean on it, and how far off it was (the drift); with none, an average eye's map placed on it.
FitResult GazeRegression::one_target(const std::vector<TaggedSample>& samples, const Models& models,
                                     const SettingsSnapshot& s) {
  FitResult result;
  const auto current = models.get(model_);
  if (!current) {
    if (setup_.average_radius_mm > 0) return average_map(samples, models, s);
    result.message = "calibrate with a grid first: there's no average map to start from";
    return result;
  }
  if (current.get() != decoded_.get()) decode(current);
  if (!valid_ || samples.empty()) {
    result.message = "the calibration can't be applied to these inputs";
    return result;
  }
  Model m = *current;
  m.wall_time = wall_time_now();
  if (!m.quality.is_object()) m.quality = Json::object();
  std::string summary;
  bool checked = false;
  for (const int g : groups()) {
    Decoded& dg = decoded_groups_[static_cast<std::size_t>(g)];
    if (dg.variants.empty()) continue;
    if (!saw_any(samples, g)) continue;
    const Variant& full = dg.variants.front();
    double sh = 0, sv = 0, target_h = 0, target_v = 0;
    int n = 0;
    std::vector<double> x, buf;
    for (const auto& t : samples) {
      if (!saw(t, g)) continue;
      x.clear();
      double q = 1;
      bool ok = true;
      for (std::size_t j = 0; j < full.inputs.size() && ok; ++j) {
        buf.clear();
        ok = read(*t.sample, g, full.inputs[j], buf, q);
        x.insert(x.end(), buf.begin(), buf.end());
      }
      if (!ok || static_cast<int>(x.size()) != full.fit.inputs) continue;
      double h = 0, v = 0;
      full.fit.predict(x.data(), h, v, work_);
      sh += h;
      sv += v;
      target_h = target_of(t, g).h;
      target_v = target_of(t, g).v;
      ++n;
    }
    if (n < 3) {
      summary += std::string(summary.empty() ? "" : "; ") + group_key(g) + ": too few frames";
      continue;
    }
    const double mh = sh / n, mv = sv / n;
    const double error = fick_angle_between(mh + dg.offset[0], mv + dg.offset[1], target_h, target_v);
    dg.offset = {target_h - mh, target_v - mv};
    m.values["groups"][group_key(g)]["offset"] = {dg.offset[0], dg.offset[1]};
    m.values["drift"].push_back({{"time", m.wall_time}, {"group", group_key(g)}, {"error_deg", error},
                                 {"offset_deg", {dg.offset[0], dg.offset[1]}}});
    m.quality["drift_deg"][group_key(g)] = error;
    checked = true;
    char text[96];
    std::snprintf(text, sizeof text, "%s was %.2f° off", group_key(g), error);
    summary += std::string(summary.empty() ? "" : "; ") + text;
  }
  result.ok = checked;
  result.message = summary.empty() ? "nothing to check" : summary + "; re-zeroed";
  if (result.ok) {
    m.source = "fitted";
    m.by = name() + ": Drift correction";
    result.models.push_back(std::move(m));
  }
  return result;
}

namespace {

}  // namespace

/// Before a grid: an average eye's linear map (degrees per pixel at the view's pixel size, from its
/// camera's place), centered on the inputs at the target, of the point the setup's weights make from
/// them (input 0 alone; DPI's P4 − P1). It's an ordinary linear fit in the model, so apply() and one
/// target after it need nothing else; `default` marks it.
FitResult GazeRegression::average_map(const std::vector<TaggedSample>& samples, const Models& models,
                                      const SettingsSnapshot& s) {
  FitResult result;
  if (samples.empty()) {
    result.message = "nothing collected";
    return result;
  }
  const SampleLayout& layout = samples.front().sample->layout();
  std::vector<int> used;  // the inputs the average eye's point is made of, and their weights
  std::vector<double> weights;
  for (std::size_t k = 0; k < setup_.average_weights.size() && k < setup_.inputs.size(); ++k) {
    if (setup_.average_weights[k] == 0) continue;
    used.push_back(static_cast<int>(k));
    weights.push_back(setup_.average_weights[k]);
  }
  Model m;
  m.id = setup_.model->id;
  m.source = "fitted";
  m.by = name() + ": " + kOneTargetCalibrates;
  m.wall_time = wall_time_now();
  m.values = {{"default", true},
              {"average_eye", {{"radius_mm", setup_.average_radius_mm}}},
              {"inputs", inputs_json(layout, used)},
              {"groups", Json::object()},
              {"drift", Json::array()}};
  m.quality = {{"default", true}};
  const auto rig = s.rig_ptr();
  std::string summary;
  auto note = [&](const std::string& text) { summary += std::string(summary.empty() ? "" : "; ") + text; };
  bool any = false;
  for (const int g : groups()) {
    if (g >= kEyeCount) continue;  // a both-eyes input has no average eye
    if (!saw_any(samples, g)) continue;
    std::vector<std::vector<double>> columns(2 * used.size());  // each input's x and y
    std::vector<double> iris, buf, row;
    Target at{0, 0};
    for (const auto& t : samples) {
      if (!saw(t, g)) continue;
      row.clear();
      double q = 1;
      bool ok = true;
      for (int k : used) {
        buf.clear();
        ok = ok && read(*t.sample, g, k, buf, q) && buf.size() == 2;
        if (!ok) break;
        row.insert(row.end(), buf.begin(), buf.end());
      }
      if (ok) {
        for (std::size_t c = 0; c < row.size(); ++c) columns[c].push_back(row[c]);
        at = target_of(t, g);
      }
      const int view = tracked_view(*t.sample, g);
      if (view < 0) continue;
      const auto ir = t.sample->get(iris_, view);
      if (ir.good() && ir->diameter > 0) iris.push_back(ir->diameter);
    }
    if (used.empty() || columns[0].size() < 3) {
      note(std::string(group_key(g)) + ": too few frames");
      continue;
    }
    const bool from_iris = !iris.empty();
    EyeView view;
    (void)eye_view_of(samples, *rig, g, view);  // the defaults if the eye has no view
    // The subject's iris width, or the models' in effect (PLUGINS-SPEC 8.13).
    const double iris_mm = iris_width(models, g);
    const double mm_per_px = from_iris ? iris_mm / median(iris) : view.mm_per_px;
    std::array<double, 4> a{};
    if (!average_eye_map(view.camera_place, setup_.average_radius_mm, mm_per_px, a)) {
      note(std::string(group_key(g)) + ": the camera can't see the eye (check the rig's camera in Settings, Rig)");
      continue;
    }
    RegressionFit f;
    f.ok = true;
    f.inputs = static_cast<int>(columns.size());
    f.intercept = true;
    for (const auto& c : columns) f.mean.push_back(median(c));
    f.scale.assign(columns.size(), 1.0);
    for (double w : weights) {
      f.coef_h.insert(f.coef_h.end(), {w * a[0], w * a[1]});
      f.coef_v.insert(f.coef_v.end(), {w * a[2], w * a[3]});
    }
    f.loo_error = kNaN;
    f.rms_error = kNaN;
    f.rows = static_cast<int>(columns[0].size());
    f.groups = 1;
    m.values["groups"][group_key(g)] = {{"variants", Json::array({fit_to_json(used, std::vector<int>(used.size(), 2), f)})},
                                        {"offset", {at.h, at.v}},
                                        {"mm_per_px", mm_per_px},
                                        {"from_iris", from_iris}};
    // Scaled by the iris: the width it was made with, beside the pixel size (PLUGINS-SPEC 8.13).
    if (from_iris) m.values["groups"][group_key(g)]["iris_mm"] = iris_mm;
    any = true;
    char buf2[128];
    char from[48] = "";
    if (from_iris) std::snprintf(from, sizeof from, " (from the iris, %.1f mm wide)", iris_mm);
    std::snprintf(buf2, sizeof buf2, "%s: an average eye at %.4f mm/px%s", group_key(g), mm_per_px, from);
    note(buf2);
  }
  result.ok = any;
  result.message = summary;
  if (any) result.models.push_back(std::move(m));
  return result;
}

/// Taught by another tracker (OMLAB-SPEC 5.1): no targets; each frame's target is the reference
/// tracker's gaze in it. Frames are left out where the reference has none, where the head is turned
/// away from the camera (the subject not looking at the screen), and where the reference's gaze
/// moves fast (another tracker may lag or smooth a saccade). The left-out error is frame by frame,
/// each fifth of the file left out in turn: how well the map agrees with the reference, not how
/// accurate either is.
FitResult GazeRegression::teach(const std::vector<TaggedSample>& samples, const SettingsSnapshot& s) {
  FitResult result;
  if (samples.empty()) {
    result.message = "nothing collected";
    return result;
  }
  const SampleLayout& layout = samples.front().sample->layout();
  if (!provided(layout, &out::EyeReference::def())) {
    result.message = "nothing gives a reference tracker's gaze (oi/eye/reference)";
    return result;
  }
  std::vector<int> all;
  for (int k = 0; k < static_cast<int>(setup_.inputs.size()); ++k) {
    const auto& in = setup_.inputs[static_cast<std::size_t>(k)];
    if (in.optional && !provided(layout, in.def)) continue;
    all.push_back(k);
  }
  const double head_max = s.get(teach_head_), speed_max = s.get(teach_speed_);
  const bool by_quality = s.get(weighting_) == "quality";
  RegressionOptions opts = options(s);
  opts.loo_by_row = true;
  opts.invariant_shifts.clear();
  constexpr int kStretches = 5;
  const std::size_t n = samples.size();

  Model m;
  m.id = setup_.model->id;
  m.source = "fitted";
  m.by = name();
  m.values = {{"inputs", inputs_json(layout, all)}, {"groups", Json::object()}, {"drift", Json::array()}};
  m.quality = Json::object();
  std::string summary;
  bool any = false;
  Json counts = Json::object();
  for (const int g : groups()) {
    GazeRange range;  // how far the reference's gaze went, for this group
    // The reference's gaze at each frame, for this eye or both.
    std::vector<double> th(n, kNaN), tv(n, kNaN), t(n, kNaN);
    for (std::size_t i = 0; i < n; ++i) {
      const SampleBlock& b = *samples[i].sample;
      t[i] = b.info.hw_timestamp;
      if (g < 2) {
        const auto r = b.get(reference_, g);
        if (!r.good()) continue;
        th[i] = r->h;
        tv[i] = r->v;
      } else {  // both eyes: the mean of the two it gives (one eye missing: none)
        const auto l = b.get(reference_, 0), r = b.get(reference_, 1);
        if (!l.good() || !r.good()) continue;
        th[i] = (l->h + r->h) / 2;
        tv[i] = (l->v + r->v) / 2;
      }
    }
    int no_reference = 0, turned = 0, moving = 0, no_input = 0;
    std::vector<RegressionRow> rows;
    std::vector<int> sizes(all.size(), -1);
    std::vector<double> buf;
    for (std::size_t i = 0; i < n; ++i) {
      if (!std::isfinite(th[i]) || !std::isfinite(tv[i])) {
        ++no_reference;
        continue;
      }
      const SampleBlock& b = *samples[i].sample;
      if (head_max > 0) {
        // How far the head is turned from facing the camera: the angle its forward axis is turned.
        const auto hd = b.get(head_);
        if (hd.good()) {
          const Quaternion& q = hd->quaternion;
          const double r00 = 1 - 2 * (q.y * q.y + q.z * q.z);
          if (std::acos(std::clamp(r00, -1.0, 1.0)) / kRadPerDeg > head_max) {
            ++turned;
            continue;
          }
        }
      }
      if (speed_max > 0) {
        bool fast = false;
        for (const std::size_t j : {i - 1, i + 1}) {
          if (j >= n || !std::isfinite(th[j]) || !std::isfinite(tv[j])) continue;
          const double dt = std::abs(t[j] - t[i]);
          if (dt > 0 && std::hypot(th[j] - th[i], tv[j] - tv[i]) / dt > speed_max) fast = true;
        }
        if (fast) {
          ++moving;
          continue;
        }
      }
      RegressionRow row;
      double q = 1;
      bool ok = true;
      for (std::size_t j = 0; j < all.size() && ok; ++j) {
        buf.clear();
        ok = read(b, g, all[j], buf, q);
        if (!ok) break;
        if (sizes[j] < 0) sizes[j] = static_cast<int>(buf.size());
        ok = static_cast<int>(buf.size()) == sizes[j];
        row.x.insert(row.x.end(), buf.begin(), buf.end());
      }
      if (!ok) {
        ++no_input;
        continue;
      }
      row.w = by_quality ? q : 1.0;
      row.h = th[i];
      row.v = tv[i];
      row.group = static_cast<int>(i * kStretches / n);  // the stretch of the file it's in
      range.add(row.h, row.v);
      rows.push_back(std::move(row));
    }
    counts[group_key(g)] = {{"frames", rows.size()},           {"of", n},           {"no_reference", no_reference},
                            {"head_turned", turned},            {"moving", moving}, {"no_input", no_input}};
    const RegressionFit f = rows.size() >= 2 ? fit_regression(rows, opts) : RegressionFit{};
    if (!f.ok) {
      summary += std::string(summary.empty() ? "" : "; ") + group_key(g) + ": " +
                 (rows.size() < 2 ? "too few frames to fit (" + std::to_string(rows.size()) + ")" : f.why);
      continue;
    }
    any = true;
    m.values["groups"][group_key(g)] = {{"variants", Json::array({fit_to_json(all, sizes, f)})},
                                        {"offset", {0.0, 0.0}},
                                        {"invariance_px", 0.0},
                                        {"range_deg", range.to_json()}};
    m.quality[std::string(group_key(g)) + "_left_out_deg"] = std::isnan(f.loo_error) ? Json() : Json(f.loo_error);
    char line[200];
    std::snprintf(line, sizeof line, "%s %.2f° from the reference on left-out stretches (%zu of %zu frames)", group_key(g),
                  f.loo_error, rows.size(), n);
    summary += std::string(summary.empty() ? "" : "; ") + line;
  }
  m.values["taught"] = {{"by", out::EyeReference::kId},
                        {"left_out", "each fifth of the file in turn, frame by frame"},
                        {"head_deg", head_max},
                        {"speed_deg_s", speed_max},
                        {"frames", counts},
                        {"note", "agreement with the reference tracker, not accuracy: as right as that tracker on average"}};
  result.ok = any;
  result.message = summary;
  if (any) result.models.push_back(std::move(m));
  return result;
}

// ---- gaze.pupil: the pupil center, and a glint when there is one ----

namespace {

GazeRegressionSetup pupil_setup() {
  GazeRegressionSetup s;
  s.model = &out::ModelGazePupil::def();
  s.inputs = {{"pupil", &out::PupilCenter::def(), false, true}, {"glint", &out::Glints::def(), true, true}};
  s.invariance_mm = 3;  // a camera or goggle slip of up to 3 mm isn't gaze (with a glint)
  s.average_radius_mm = EyeShape{}.pupil_distance_mm;  // the default eye's: its entrance pupil turns on this sphere
  return s;
}

class GazePupil : public GazeRegression {
 public:
  GazePupil() : GazeRegression(pupil_setup()) {}
  [[nodiscard]] std::string name() const override { return "gaze.pupil"; }

 protected:
  void declare_inputs(Declarations& d) override {
    d.describe("Regression (pupil)", "Gaze from the pupil (and a glint), fitted on targets",
               "Where the subject looks, from the pupil (and a glint, when the profile finds glints: then a slip of "
               "the camera isn't taken for gaze), after they look at targets. Linear unless you ask for more terms; "
               "it reports its error on targets left out of the fit. Before a grid, one target gives an average "
               "eye's map; after one, it re-zeroes the map and says how far off it was (the drift).",
               "PLUGINS-SPEC 8.6, 8.10. Ridge regression per eye from the pupil center and the first glint "
               "(optional), unpenalized intercept, standardized; linear, with quadratic, cubic and interaction terms "
               "as options; lambda chosen by left-out targets. With a glint, a rule in the fit (invariance mm): the "
               "pupil and the glint moving together isn't gaze, a penalty on the fitted gaze changing under such "
               "shifts. A fallback fit without the glint is used when it's lost (quality below 1).");
    pupil_ = d.require<out::PupilCenter>("Per eye.");
    glints_ = d.can_use<out::Glints>("The first glint, when there is one.");
  }

  bool read(const SampleBlock& s, int group, int k, std::vector<double>& x, double& quality) const override {
    const int view = tracked_view(s, group);
    if (view < 0) return false;
    if (k == 0) {
      const auto c = s.get(pupil_, view);
      if (!good(c, quality)) return false;
      x.push_back(c->center.x);
      x.push_back(c->center.y);
      return true;
    }
    const auto g = s.get(glints_, view);
    if (!g || !good(g, quality) || g->glints.count < 1) return false;
    x.push_back(g->glints.items[0].position.x);
    x.push_back(g->glints.items[0].position.y);
    return true;
  }

 private:
  In<out::PupilCenter> pupil_;
  In<out::Glints> glints_;
};

}  // namespace

void register_regression_calibrations() {
  auto& r = CalibrationRegistry::instance();
  r.add({"gaze.pupil", "Gaze from the pupil (and a glint), by regression on targets.",
         [] { return std::make_unique<GazePupil>(); }});
}

}  // namespace oi
