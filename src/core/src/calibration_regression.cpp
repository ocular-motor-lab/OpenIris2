// gaze.regression (PLUGINS-SPEC 8.6): gaze from any measured signals by regression. Its inputs are
// output fields named in settings (a preset, or a custom list), each required or optional; it
// fits ridge regressions per eye (or one for both eyes when every input covers both), choosing the
// order and penalty by left-out targets (regression.hpp); a declared invariance (a common shift of
// the eye image's points isn't gaze) enters as shifted copies of the frames; optional inputs get
// fallback models fitted without them; drift checks re-zero the map and say how far off it was.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "openiris/calibration.hpp"
#include "openiris/log.hpp"
#include "openiris/model_files.hpp"
#include "openiris/outputs.hpp"
#include "openiris/regression.hpp"

namespace oi {

using Json = nlohmann::json;

namespace {

constexpr double kDeg = 3.14159265358979323846 / 180.0;

// ---- Inputs: an output's field, by ID and path ----

struct InputSpec {
  std::string output;    ///< "oi/pupil/center"
  std::string field;     ///< "center", "glints[0].position", "values"
  bool optional = false; ///< A "can use" input: fallback models are fitted without it.
  bool position = false; ///< A position in the eye image: shifts with the image (the invariance).
};

/// "oi/pupil/center:center@, oi/glints/points:glints[0].position@?": `@` a position in the eye
/// image, `?` optional.
std::vector<InputSpec> parse_inputs(const std::string& text) {
  std::vector<InputSpec> out;
  std::stringstream ss(text);
  std::string item;
  while (std::getline(ss, item, ',')) {
    item.erase(0, item.find_first_not_of(" \t"));
    item.erase(item.find_last_not_of(" \t") + 1);
    if (item.empty()) continue;
    InputSpec in;
    while (!item.empty() && (item.back() == '?' || item.back() == '@')) {
      (item.back() == '?' ? in.optional : in.position) = true;
      item.pop_back();
    }
    const auto colon = item.find(':');
    in.output = item.substr(0, colon);
    in.field = colon == std::string::npos ? "" : item.substr(colon + 1);
    out.push_back(in);
  }
  return out;
}

std::string format_inputs(const std::vector<InputSpec>& inputs) {
  std::string s;
  for (const auto& in : inputs) {
    if (!s.empty()) s += ", ";
    s += in.output + ":" + in.field + (in.position ? "@" : "") + (in.optional ? "?" : "");
  }
  return s;
}

// ---- Presets ----

struct Preset {
  std::string name;
  std::vector<InputSpec> inputs;
  RegressionOptions options;
  double invariance_mm = 0;  ///< The declared shift's range; 0: none.
  int targets = 9;           ///< 9 (3 x 3), 13 (3 x 3 and 4 between) or 25 (5 x 5).
  double amplitude = 10;
  double settle = 0.6, collect = 0.8;
  bool weight_by_quality = true;
};

const std::vector<Preset>& presets() {
  static const std::vector<Preset> list = [] {
    std::vector<Preset> p;
    {
      Preset x;  // gaze.poly's: the pupil, second order when it helps
      x.name = "pupil";
      x.inputs = parse_inputs("oi/pupil/center:center@");
      p.push_back(x);
    }
    {
      Preset x;  // the pupil and the first glint: a camera or goggle slip isn't gaze
      x.name = "pupil and glint";
      x.inputs = parse_inputs("oi/pupil/center:center@, oi/glints/points:glints[0].position@?");
      x.invariance_mm = 3;
      p.push_back(x);
    }
    {
      Preset x;  // dual Purkinje: P4 - P1, already unchanged by a shift of the image
      x.name = "dpi";
      x.inputs = parse_inputs("dpi/p4_p1:p4_p1");
      x.amplitude = 8;  // P4 hides behind the iris beyond about ±10 deg
      p.push_back(x);
    }
    {
      Preset x;  // SaccadeJS's method (gaze.ridge): linear, λ 3, no intercept, frames weighted
      x.name = "embedding";
      x.inputs = parse_inputs("oi/eyes/embedding:values");
      x.options.orders = {1};
      x.options.lambdas = {3};
      x.options.intercept = false;
      x.options.standardize = false;
      x.options.weight_eps = 1e-7;
      x.targets = 13;
      x.settle = 1.0;
      x.collect = 0.5;
      p.push_back(x);
    }
    return p;
  }();
  return list;
}

const Preset* find_preset(const std::string& name) {
  for (const auto& p : presets()) {
    if (p.name == name) return &p;
  }
  return nullptr;
}

const char* group_key(int g) { return g == 0 ? "left" : g == 1 ? "right" : "both"; }

// ---- Reading an input from a sample, through the layout's field table ----

struct ResolvedInput {
  const FieldColumn* status = nullptr;
  const FieldColumn* quality = nullptr;
  std::vector<const FieldColumn*> columns;  ///< Its numbers (a point: x then y; a vector: one array).
};

/// The columns of every input for one group (an eye's instances, or the frame set's).
struct Resolved {
  const SampleLayout* layout = nullptr;
  std::array<std::vector<ResolvedInput>, 3> groups;  // left, right, both
};

bool starts_with(const std::string& s, const std::string& p) { return s.compare(0, p.size(), p) == 0; }

void resolve(const SampleLayout& layout, const std::vector<InputSpec>& inputs, Resolved& out) {
  out.layout = &layout;
  for (int g = 0; g < 3; ++g) {
    auto& group = out.groups[static_cast<std::size_t>(g)];
    group.assign(inputs.size(), {});
    for (std::size_t k = 0; k < inputs.size(); ++k) {
      const OutputDef* def = find_output_def(inputs[k].output);
      if (!def) continue;
      int instance = 0;
      if (def->scope == Scope::View) {
        if (g == 2) continue;
        instance = layout.view_of(static_cast<Eye>(g));
      } else if (def->scope == Scope::Eye) {
        if (g == 2) continue;
        instance = g;
      }
      if (instance < 0) continue;
      for (const FieldColumn& c : layout.field_table()) {
        if (c.output != def || c.instance != instance) continue;
        if (c.path == "status") group[k].status = &c;
        else if (c.path == "quality") group[k].quality = &c;
        else if (starts_with(c.path, inputs[k].field + ".") && !c.path.ends_with(".count")) group[k].columns.push_back(&c);
        else if (c.path == inputs[k].field) group[k].columns.push_back(&c);
      }
    }
  }
}

/// Reads input k for a group: false if missing or not good. Appends its numbers to `x`.
bool read_input(const SampleBlock& s, const ResolvedInput& in, std::vector<double>& x, double& quality) {
  if (!in.status || in.columns.empty()) return false;
  if (read_number(s, *in.status) != static_cast<double>(Status::Good)) return false;
  if (in.quality) {
    const double q = read_number(s, *in.quality);
    if (!std::isnan(q)) quality *= std::clamp(q, 0.0, 1.0);
  }
  for (const FieldColumn* c : in.columns) {
    for (int i = 0; i < c->length; ++i) {
      const double v = read_number(s, *c, i);
      if (std::isnan(v)) {
        if (c->length > 1) break;  // the end of a vector's values in use
        return false;
      }
      x.push_back(v);
    }
  }
  return true;
}

// ---- The model ----

struct Variant {
  std::vector<int> inputs;  ///< Indices of the inputs it uses.
  RegressionFit fit;
  std::vector<int> sizes;   ///< Numbers per input used.
};

Json fit_to_json(const Variant& v) {
  const RegressionFit& f = v.fit;
  return {{"inputs", v.inputs},
          {"sizes", v.sizes},
          {"order", f.order},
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

Variant variant_from_json(const Json& j) {
  Variant v;
  v.inputs = j.value("inputs", std::vector<int>{});
  v.sizes = j.value("sizes", std::vector<int>{});
  RegressionFit& f = v.fit;
  f.order = j.value("order", 1);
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
         static_cast<int>(f.coef_h.size()) == regression_features(f.inputs, f.order);
  return v;
}

class GazeRegression : public CalibrationPlugin {
 public:
  [[nodiscard]] std::string name() const override { return "gaze.regression"; }

  void declare(Declarations& d) override {
    d.describe("Gaze (regression)",
               "Where the subject looks, from any measured signals (the pupil, glints, P4 - P1, a webcam network's "
               "numbers), after they look at targets. Pick a preset; it chooses its model itself and reports its error "
               "on targets left out of the fit.",
               "PLUGINS-SPEC 8.6. Ridge regression per eye (or one for both eyes when every input covers both) on the "
               "inputs' standardized numbers, unpenalized intercept; linear and second order both fitted, and the order "
               "and lambda kept are those that best predict left-out targets. A common shift of the eye image's "
               "points is declared not to change gaze (shifted copies of every frame, invariance mm). Optional inputs "
               "get fallback models fitted without them. Drift checks re-zero the map and report how far off it was.");
    Settings& s = d.settings();
    const std::string p = "calibration.regression.";
    std::vector<std::string> names;
    for (const auto& x : presets()) names.push_back(x.name);
    names.push_back("custom");
    preset_ = Param<std::string>{s.declare_choice(p + "preset", "pupil", names,
                                                  "What goes in: pupil; pupil and glint (a slip of the camera isn't gaze); "
                                                  "dpi (P4 - P1); embedding (a webcam network, SaccadeJS's method); custom "
                                                  "(the inputs setting).",
                                                  false)};
    inputs_text_ = Param<std::string>{s.declare_text(
        p + "inputs", "oi/pupil/center:center@",
        "With the custom preset: the inputs, comma separated, as output:field, @ for a position in the eye image "
        "(it shifts with the image), ? for optional. Example: oi/pupil/center:center@, dpi/p4_p1:p4_p1?",
        false)};
    order_ = Param<std::string>{s.declare_choice(p + "order", "preset", {"preset", "choose", "linear", "second"},
                                                 "The model: chosen by left-out targets, or fixed.")};
    lambda_ = Param<double>{s.declare_double(p + "lambda", 0, 0, 1e6, "",
                                             "Ridge penalty on standardized inputs (0: the preset's, or chosen by "
                                             "left-out targets).")};
    targets_ = Param<std::string>{s.declare_choice(p + "targets", "preset", {"preset", "9", "13", "25"},
                                                   "How many targets: 3 x 3, 3 x 3 and 4 between, or 5 x 5.")};
    amplitude_ = Param<double>{s.declare_double(p + "amplitude", 0, 0, 40, "deg",
                                                "How far the outer targets are from the center (0: the preset's).")};
    settle_ = Param<double>{s.declare_double(p + "settle", 0, 0, 5, "s",
                                             "After a target appears, before collecting (0: the preset's).")};
    collect_ = Param<double>{s.declare_double(p + "collect", 0, 0, 10, "s", "Collected per target (0: the preset's).")};
    invariance_ = Param<double>{s.declare_double(p + "invariance", -1, -1, 20, "mm",
                                                 "A shift of the eye in the image by up to this much isn't gaze: camera or "
                                                 "goggle slip, a head drifting in a chin rest (-1: the preset's; 0: off). "
                                                 "Needs two or more positions among the inputs.")};
    mm_per_px_ = Param<double>{s.declare_double(p + "mm_per_px", 0.05, 0.001, 1, "mm/px",
                                                "The image's scale at the eye, for the invariance's range.")};
    weighting_ = Param<std::string>{s.declare_choice(p + "weighting", "quality", {"quality", "uniform"},
                                                     "Weight each frame by its inputs' quality, or count every frame the same.")};
    distance_ = Param<double>{s.declare_double("calibration.display.distance", 600, 100, 5000, "mm",
                                               "From the subject's eyes to the screen.")};

    // The inputs follow the settings in effect now (they change only while idle).
    const auto snap = s.snapshot();
    const std::string preset = std::get<std::string>(snap->value(preset_.index));
    inputs_ = preset == "custom" || !find_preset(preset) ? parse_inputs(std::get<std::string>(snap->value(inputs_text_.index)))
                                                          : find_preset(preset)->inputs;
    binocular_ = !inputs_.empty();
    for (const auto& in : inputs_) {
      const OutputDef* def = find_output_def(in.output);
      if (!def) {
        log_warning("gaze.regression", "no output \"" + in.output + "\" in this build: input left out");
        continue;
      }
      if (def->scope != Scope::Frame) binocular_ = false;
      d.require_output(*def, !in.optional, std::string(in.optional ? "Optional: " : "") + in.field);
    }
    d.reads_model("oi/model/gaze_regression", "The fitted maps, their inputs, and the drift checks.");
    if (binocular_) {
      both_angles_ = d.provide<out::GazeBinocularAngles>("Both eyes together, deg.");
      both_screen_ = d.provide<out::GazeBinocularScreenPoint>("On the screen, mm from its center.");
    } else {
      angles_ = d.provide<out::GazeAngles>("Per eye, deg.");
      screen_ = d.provide<out::GazeScreenPoint>("Per eye, on the screen, mm from its center.");
    }
    std::vector<DeclaredItem> reads;
    for (const auto& in : inputs_) reads.push_back({in.output, "At each target.", !in.optional});
    reads.push_back({"targets", "Where each target was."});
    d.procedure({"grid", "Fit gaze", "Targets on a grid; the subject looks at each until it moves.", reads,
                 {{"oi/model/gaze_regression", "The maps, and their errors on left-out targets."}}});
    d.procedure({"drift", "Drift check", "One target at the center: re-zeroes the map and records how far off it was.",
                 reads, {{"oi/model/gaze_regression", "The new offset, and the check."}}});
  }

  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot& s) const override {
    const Preset base = effective(s);
    ProcedureInfo grid;
    grid.id = "grid";
    const double a = base.amplitude;
    grid.targets = grid_targets(base.targets == 25 ? 5 : 3, a);
    if (base.targets == 13) {
      for (double h : {-a / 2, a / 2}) {
        for (double v : {a / 2, -a / 2}) grid.targets.push_back({h, v});
      }
    }
    grid.name = "Fit gaze, " + std::to_string(grid.targets.size()) + " targets";
    grid.description = "Look at each target until it moves.";
    grid.settle_seconds = base.settle;
    grid.collect_seconds = base.collect;
    ProcedureInfo drift;
    drift.id = "drift";
    drift.name = "Drift check";
    drift.description = "Look at the dot in the center.";
    drift.targets = {Target{0, 0}};
    drift.settle_seconds = base.settle;
    drift.collect_seconds = std::max(0.5, base.collect);
    return {grid, drift};
  }

  FitResult fit(const std::string& procedure, const std::vector<TaggedSample>& samples, const ModelStore& models,
                const SettingsSnapshot& s) override {
    if (procedure == "drift") return drift_check(samples, models, s);
    FitResult result;
    if (samples.empty()) {
      result.message = "nothing collected";
      return result;
    }
    const Preset base = effective(s);
    Resolved res;
    resolve(samples.front().sample->layout(), inputs_, res);
    const double r_px = base.invariance_mm > 0 ? base.invariance_mm / s.get(mm_per_px_) : 0.0;
    int position_inputs = 0;
    for (const auto& in : inputs_) position_inputs += in.position ? 1 : 0;

    Model m;
    m.id = "oi/model/gaze_regression";
    m.source = "fitted";
    m.by = "gaze.regression";
    m.values = {{"preset", s.get(preset_)}, {"inputs", inputs_json(samples.front().sample->layout())},
                {"invariance", {{"mm", base.invariance_mm}, {"px", r_px}, {"applied", r_px > 0 && position_inputs >= 2}}},
                {"groups", Json::object()}, {"drift", Json::array()}};
    m.quality = Json::object();
    std::string summary;
    bool any = false;
    for (const int g : groups()) {
      // The variants: every input, then without each optional one, then without them all.
      std::vector<std::vector<int>> sets;
      std::vector<int> all, required;
      for (int k = 0; k < static_cast<int>(inputs_.size()); ++k) {
        all.push_back(k);
        if (!inputs_[static_cast<std::size_t>(k)].optional) required.push_back(k);
      }
      sets.push_back(all);
      int optionals = 0;
      for (int k : all) {
        if (!inputs_[static_cast<std::size_t>(k)].optional) continue;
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
        Variant v;
        v.inputs = set;
        const auto rows = rows_for(samples, res.groups[static_cast<std::size_t>(g)], set, base, r_px, v.sizes);
        if (rows.empty()) {
          why = "no frames with every input";
          continue;
        }
        v.fit = fit_regression(rows, options_for(base, s));
        if (!v.fit.ok) {
          why = v.fit.why;
          continue;
        }
        variants.push_back(fit_to_json(v));
      }
      if (variants.empty() || variants[0]["inputs"].size() != all.size()) {
        summary += std::string(summary.empty() ? "" : "; ") + group_key(g) + ": " + (why.empty() ? "not fitted" : why);
        if (variants.empty()) continue;
      }
      any = true;
      const Json& full = variants[0];
      m.values["groups"][group_key(g)] = {{"variants", variants}, {"offset", {0.0, 0.0}}};
      m.quality[std::string(group_key(g)) + "_left_out_deg"] = full["loo_deg"];
      char buf[160];
      const double loo = full["loo_deg"].is_number() ? full["loo_deg"].get<double>() : kNaN;
      std::snprintf(buf, sizeof buf, "%s %.2f° on left-out targets (%s, λ %g)", group_key(g), loo,
                    full["order"].get<int>() == 2 ? "second order" : "linear", full["lambda"].get<double>());
      summary += std::string(summary.empty() ? "" : "; ") + buf;
    }
    result.ok = any;
    result.message = summary;
    if (any) result.models.push_back(std::move(m));
    return result;
  }

  void apply(SampleBlock& s, const ModelStore& models, const SettingsSnapshot& settings) override {
    const auto model = models.get("oi/model/gaze_regression");
    if (model.get() != decoded_.get()) decode(model);
    if (!valid_) return;
    if (res_.layout != &s.layout()) resolve(s.layout(), inputs_, res_);
    const double distance = settings.get(distance_);
    for (const int g : groups()) {
      Decoded& dg = decoded_groups_[static_cast<std::size_t>(g)];
      if (dg.variants.empty()) continue;
      const auto& inputs = res_.groups[static_cast<std::size_t>(g)];
      // Which inputs are there, and their numbers (kept apart, so a variant can take its own).
      bool required_missing = false;
      unsigned present = 0;
      double quality = 1;
      for (std::size_t k = 0; k < inputs.size(); ++k) {
        auto& buf = values_[k];
        buf.clear();
        if (read_input(s, inputs[k], buf, quality)) {
          present |= 1u << k;
        } else if (!inputs_[k].optional) {
          required_missing = true;
        }
      }
      const Variant* use = nullptr;
      if (!required_missing) {
        for (const auto& v : dg.variants) {  // the first variant whose inputs are all there: the full one first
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
      // A fallback model's quality: how much worse it predicted left-out targets than the full one.
      double q = 1.0;
      if (use != &dg.variants.front()) {
        const double full = dg.variants.front().fit.loo_error, mine = use->fit.loo_error;
        q = std::isnan(full) || std::isnan(mine) || mine <= 0 ? 0.5 : std::min(1.0, full / mine);
      }
      write(s, g, Status::Good, h, v, q, distance);
    }
  }

 private:
  struct Decoded {
    std::vector<Variant> variants;
    std::array<double, 2> offset{0, 0};
  };

  [[nodiscard]] std::vector<int> groups() const { return binocular_ ? std::vector<int>{2} : std::vector<int>{0, 1}; }

  /// The preset in use, with the settings that override it.
  [[nodiscard]] Preset effective(const SettingsSnapshot& s) const {
    const Preset* p = find_preset(s.get(preset_));
    Preset out = p ? *p : Preset{};
    if (!p) out.name = "custom";
    out.inputs = inputs_;
    const std::string t = s.get(targets_);
    if (t != "preset") out.targets = std::stoi(t);
    if (s.get(amplitude_) > 0) out.amplitude = s.get(amplitude_);
    if (s.get(settle_) > 0) out.settle = s.get(settle_);
    if (s.get(collect_) > 0) out.collect = s.get(collect_);
    if (s.get(invariance_) >= 0) out.invariance_mm = s.get(invariance_);
    out.weight_by_quality = s.get(weighting_) == "quality";
    return out;
  }

  [[nodiscard]] RegressionOptions options_for(const Preset& base, const SettingsSnapshot& s) const {
    RegressionOptions o = base.options;
    const std::string order = s.get(order_);
    if (order == "choose") o.orders = {1, 2};
    if (order == "linear") o.orders = {1};
    if (order == "second") o.orders = {2};
    if (s.get(lambda_) > 0) o.lambdas = {s.get(lambda_)};
    return o;
  }

  /// The rows of one group for a set of inputs: one per frame with every input of the set good,
  /// frames far from their target's median dropped, and shifted copies for the invariance.
  std::vector<RegressionRow> rows_for(const std::vector<TaggedSample>& samples, const std::vector<ResolvedInput>& inputs,
                                      const std::vector<int>& set, const Preset& base, double r_px,
                                      std::vector<int>& sizes) const {
    std::vector<RegressionRow> rows;
    std::vector<std::vector<int>> position_cols;  // per row layout: the x columns of position inputs
    std::vector<double> buf;
    sizes.assign(set.size(), -1);
    for (const auto& t : samples) {
      RegressionRow r;
      double q = 1;
      bool ok = true;
      for (std::size_t j = 0; j < set.size() && ok; ++j) {
        buf.clear();
        ok = read_input(*t.sample, inputs[static_cast<std::size_t>(set[j])], buf, q);
        if (!ok) break;
        if (sizes[j] < 0) sizes[j] = static_cast<int>(buf.size());
        if (static_cast<int>(buf.size()) != sizes[j]) ok = false;
        r.x.insert(r.x.end(), buf.begin(), buf.end());
      }
      if (!ok) continue;
      r.w = base.weight_by_quality ? q : 1.0;
      r.h = t.at.h;
      r.v = t.at.v;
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
    // The invariance: copies shifted by ±r px, with every position input of the eye moving together.
    std::vector<std::size_t> xs;  // the x column of each position input (y follows)
    std::size_t col = 0;
    for (std::size_t j = 0; j < set.size(); ++j) {
      if (inputs_[static_cast<std::size_t>(set[j])].position && sizes[j] == 2) xs.push_back(col);
      col += static_cast<std::size_t>(sizes[j]);
    }
    if (r_px > 0 && xs.size() >= 2) {
      const std::size_t original = rows.size();
      for (std::size_t i = 0; i < original; ++i) {
        for (double dx : {-r_px, 0.0, r_px}) {
          for (double dy : {-r_px, 0.0, r_px}) {
            if (dx == 0 && dy == 0) continue;
            RegressionRow c = rows[i];
            for (auto x : xs) {
              c.x[x] += dx;
              c.x[x + 1] += dy;
            }
            rows.push_back(std::move(c));
          }
        }
      }
    }
    return rows;
  }

  /// The inputs, as the model records them: output, field, its definition's hash, flags, and the
  /// model files (SHA-256) of the plugin that produced it.
  [[nodiscard]] Json inputs_json(const SampleLayout& layout) const {
    Json out = Json::array();
    for (const auto& in : inputs_) {
      const OutputDef* def = find_output_def(in.output);
      Json j = {{"output", in.output}, {"field", in.field}, {"optional", in.optional}, {"position", in.position},
                {"hash", def ? def->hash : 0}};
      if (def) {
        if (const auto* e = layout.entry(def->index); e && e->producer >= 0) {
          const std::string producer = layout.producers()[static_cast<std::size_t>(e->producer)];
          j["producer"] = producer;
          Json files = Json::array();
          for (const auto& f : model_files()) {
            if (f.plugin == producer) files.push_back(f.sha256);
          }
          if (!files.empty()) j["model_files"] = files;
        }
      }
      out.push_back(j);
    }
    return out;
  }

  void decode(const std::shared_ptr<const Model>& model) {
    decoded_ = model;
    valid_ = false;
    for (auto& g : decoded_groups_) g = {};
    if (!model) return;
    const Json& v = model->values;
    // The inputs must be the ones fitted on: the same outputs, unchanged definitions, the same networks.
    const Json recorded = v.value("inputs", Json::array());
    if (recorded.size() != inputs_.size()) {
      log_warning("gaze.regression", "the model was fitted on other inputs: not applied; calibrate again");
      return;
    }
    for (std::size_t k = 0; k < inputs_.size(); ++k) {
      const Json& r = recorded[k];
      const OutputDef* def = find_output_def(inputs_[k].output);
      if (r.value("output", "") != inputs_[k].output || r.value("field", "") != inputs_[k].field || !def ||
          r.value("hash", std::uint64_t{0}) != def->hash) {
        log_warning("gaze.regression", "input " + inputs_[k].output + " isn't what the model was fitted on: not applied");
        return;
      }
      if (r.contains("model_files") && r.contains("producer")) {
        const std::string producer = r["producer"].get<std::string>();
        for (const auto& sha_json : r["model_files"]) {
          const std::string sha = sha_json.get<std::string>();
          bool found = false;
          for (const auto& f : model_files()) found = found || (f.plugin == producer && f.sha256 == sha);
          if (!found) {
            log_warning("gaze.regression", "the network behind " + inputs_[k].output +
                                               " changed since the calibration: not applied; calibrate again");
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
        Variant var = variant_from_json(vj);
        if (var.fit.ok) d.variants.push_back(std::move(var));
      }
      const auto off = gj.value("offset", std::vector<double>{0, 0});
      if (off.size() == 2) d.offset = {off[0], off[1]};
      for (const auto& var : d.variants) max_values = std::max(max_values, static_cast<std::size_t>(var.fit.inputs));
    }
    // Buffers sized now, so apply() doesn't allocate.
    values_.assign(inputs_.size(), {});
    for (auto& b : values_) b.reserve(max_values + 2);
    x_.reserve(max_values + 2);
    work_.assign(static_cast<std::size_t>(regression_features(static_cast<int>(max_values), 2)) + max_values + 2, 0.0);
    for (const auto& d : decoded_groups_) valid_ = valid_ || !d.variants.empty();
  }

  void write(SampleBlock& s, int g, Status status, double h, double v, double quality, double distance) {
    const double sx = distance * std::tan(h * kDeg), sy = distance * std::tan(v * kDeg);
    if (g == 2) {
      s.set(both_angles_, 0, {.h = h, .v = v}, status, quality);
      auto& p = s.write(both_screen_, 0, status, quality);
      p.point = {sx, sy};
    } else {
      s.set(angles_, g, {.h = h, .v = v}, status, quality);
      auto& p = s.write(screen_, g, status, quality);
      p.point = {sx, sy};
      p.point_px = {kNaN, kNaN};
    }
  }

  /// One target at the center: the offset that puts the map's mean on it, and how far off it was.
  FitResult drift_check(const std::vector<TaggedSample>& samples, const ModelStore& models, const SettingsSnapshot& s) {
    FitResult result;
    const auto current = models.get("oi/model/gaze_regression");
    if (!current) {
      result.message = "calibrate first: a drift check corrects an existing calibration";
      return result;
    }
    if (current.get() != decoded_.get()) decode(current);
    if (!valid_ || samples.empty()) {
      result.message = "the calibration can't be applied to these inputs";
      return result;
    }
    Resolved res;
    resolve(samples.front().sample->layout(), inputs_, res);
    Model m = *current;
    m.wall_time = wall_time_now();
    std::string summary;
    bool checked = false;
    for (const int g : groups()) {
      Decoded& dg = decoded_groups_[static_cast<std::size_t>(g)];
      if (dg.variants.empty()) continue;
      const Variant& full = dg.variants.front();
      double sh = 0, sv = 0;
      int n = 0;
      double target_h = 0, target_v = 0;
      for (const auto& t : samples) {
        std::vector<double> x, buf;
        double q = 1;
        bool ok = true;
        for (std::size_t j = 0; j < full.inputs.size() && ok; ++j) {
          buf.clear();
          ok = read_input(*t.sample, res.groups[static_cast<std::size_t>(g)][static_cast<std::size_t>(full.inputs[j])], buf, q);
          x.insert(x.end(), buf.begin(), buf.end());
        }
        if (!ok || static_cast<int>(x.size()) != full.fit.inputs) continue;
        double h = 0, v = 0;
        full.fit.predict(x.data(), h, v, work_);
        sh += h;
        sv += v;
        target_h = t.at.h;
        target_v = t.at.v;
        ++n;
      }
      if (n < 3) {
        summary += std::string(summary.empty() ? "" : "; ") + group_key(g) + ": too few frames";
        continue;
      }
      const double mh = sh / n, mv = sv / n;
      const double error = std::hypot(mh + dg.offset[0] - target_h, mv + dg.offset[1] - target_v);
      dg.offset = {target_h - mh, target_v - mv};
      m.values["groups"][group_key(g)]["offset"] = {dg.offset[0], dg.offset[1]};
      m.values["drift"].push_back({{"time", m.wall_time}, {"group", group_key(g)}, {"error_deg", error},
                                   {"offset_deg", {dg.offset[0], dg.offset[1]}}});
      m.quality[std::string(group_key(g)) + "_drift_deg"] = error;
      checked = true;
      char buf[96];
      std::snprintf(buf, sizeof buf, "%s was %.2f° off", group_key(g), error);
      summary += std::string(summary.empty() ? "" : "; ") + buf;
    }
    result.ok = checked;
    result.message = summary.empty() ? "nothing to check" : "drift check: " + summary + "; re-zeroed";
    if (result.ok) {
      m.source = "fitted";
      m.by = "gaze.regression: drift check";
      result.models.push_back(std::move(m));
    }
    return result;
  }

  Param<std::string> preset_, inputs_text_, order_, targets_, weighting_;
  Param<double> lambda_, amplitude_, settle_, collect_, invariance_, mm_per_px_, distance_;
  std::vector<InputSpec> inputs_;
  bool binocular_ = false;
  Out<out::GazeAngles> angles_;
  Out<out::GazeScreenPoint> screen_;
  Out<out::GazeBinocularAngles> both_angles_;
  Out<out::GazeBinocularScreenPoint> both_screen_;
  std::shared_ptr<const Model> decoded_;
  bool valid_ = false;
  std::array<Decoded, 3> decoded_groups_{};
  Resolved res_;
  std::vector<std::vector<double>> values_;
  std::vector<double> x_, work_;
};

}  // namespace

std::string regression_inputs_text(const std::string& preset) {
  const Preset* p = find_preset(preset);
  return p ? format_inputs(p->inputs) : std::string();
}

void register_regression_calibration() {
  CalibrationRegistry::instance().add({"gaze.regression",
                                       "Gaze by regression from any measured signals (pupil, glints, P4 - P1, an "
                                       "embedding), presets included.",
                                       [] { return std::make_unique<GazeRegression>(); }});
}

}  // namespace oi
