#include "openiris/eye_population.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>

#include "openiris/app_folders.hpp"
#include "openiris/log.hpp"

namespace oi {

namespace {
using Json = nlohmann::json;

PopulationValue value_of(const Json& j, const char* key, bool needs_sd = true) {
  const auto it = j.find(key);
  if (it == j.end() || !it->is_object() || !it->contains("mean") || !(*it)["mean"].is_number() ||
      (needs_sd && !(it->contains("sd") && (*it)["sd"].is_number()))) {
    throw std::runtime_error(std::string("an eye population needs \"") + key + "\" with a mean" + (needs_sd ? " and an sd" : ""));
  }
  return {(*it)["mean"].get<double>(), it->value("sd", 0.0)};
}

Json value_json(const PopulationValue& v) { return {{"mean", v.mean}, {"sd", v.sd}}; }

}  // namespace

EyeShape EyePopulation::shape() const {
  return EyeShape::from_cornea(mm(cornea_offset), mm(cornea_radius), iris_mm(), mm(pupil_offset));
}

Eye3D EyePopulation::typical_eye(int eye) const {
  Eye3D e;
  e.shape = shape();
  e.iris_mm = iris_mm();
  e.kappa_h = kappa_h_of(eye);
  e.kappa_v = kappa_v_deg;
  e.reach_ratio = reach_ratio.mean;
  return e;
}

EyePopulation EyePopulation::from_json(const Json& j) {
  if (!j.is_object() || !j.contains("name") || !j["name"].is_string() || j["name"].get<std::string>().empty()) {
    throw std::runtime_error("an eye population needs a \"name\"");
  }
  EyePopulation p;
  p.name = j["name"].get<std::string>();
  p.description = j.value("description", std::string());
  p.based_on = j.value("based_on", std::string());
  const auto radius = j.find("radius");
  if (radius == j.end() || !radius->is_object() || !radius->contains("mean_mm") || !radius->contains("sd_rel")) {
    throw std::runtime_error("an eye population needs \"radius\" with mean_mm and sd_rel");
  }
  p.radius_mm = (*radius)["mean_mm"].get<double>();
  p.radius_sd_rel = (*radius)["sd_rel"].get<double>();
  p.cornea_offset = value_of(j, "cornea_offset");
  p.cornea_radius = value_of(j, "cornea_radius");
  p.iris_radius = value_of(j, "iris_radius");
  p.pupil_offset = value_of(j, "pupil_offset");
  p.reach_ratio = value_of(j, "reach_ratio");
  p.pupil_min = value_of(j, "pupil_min", false);
  p.pupil_max = value_of(j, "pupil_max", false);
  const auto kappa = j.find("kappa_deg");
  if (kappa == j.end() || !kappa->is_object() || !kappa->contains("h") || !kappa->contains("v") || !kappa->contains("sd")) {
    throw std::runtime_error("an eye population needs \"kappa_deg\" with h, v and sd");
  }
  const auto orbit = j.find("orbit_deg");
  if (orbit == j.end() || !orbit->is_object() || !orbit->contains("h") || !orbit->contains("v") || !(*orbit)["h"].is_number() || !(*orbit)["v"].is_number()) {
    throw std::runtime_error("an eye population needs \"orbit_deg\" with h and v: the direction its orbit opens in the head (0, 0 straight ahead)");
  }
  p.orbit_h_deg = (*orbit)["h"].get<double>();
  p.orbit_v_deg = (*orbit)["v"].get<double>();
  p.kappa_h_deg = (*kappa)["h"].get<double>();
  p.kappa_v_deg = (*kappa)["v"].get<double>();
  p.kappa_sd_deg = (*kappa)["sd"].get<double>();
  p.eye_distance = value_of(j, "eye_distance");
  const auto optics = j.find("optics");
  if (optics == j.end() || !optics->is_object()) throw std::runtime_error("an eye population needs \"optics\": the lens, for P4");
  p.optics.lens_depth = value_of(*optics, "lens_depth");
  p.optics.lens_thickness = value_of(*optics, "lens_thickness");
  p.optics.lens_front_radius = value_of(*optics, "lens_front_radius");
  p.optics.lens_back_radius = value_of(*optics, "lens_back_radius");
  p.optics.lens_index = value_of(*optics, "lens_index", false);
  p.optics.cortex_index = value_of(*optics, "cortex_index", false);
  // Rays through the largest pupil must meet both surfaces: their radii above the pupil's (and no negative lens).
  const double pupil_radius = 0.5 * p.pupil_max.mean;
  if (!(p.optics.lens_depth.mean >= 0) || !(p.optics.lens_thickness.mean > 0) || !(p.optics.lens_front_radius.mean > pupil_radius) ||
      !(p.optics.lens_back_radius.mean > pupil_radius) || !(p.optics.lens_index.mean > 1.0) || !(p.optics.cortex_index.mean > 1.0)) {
    throw std::runtime_error("an eye population's lens: a depth and a thickness, both radii above the largest pupil's, indices above 1");
  }
  if (!(p.radius_mm > 0) || !(p.reach_ratio.mean > 0)) throw std::runtime_error("an eye population's radius and reach ratio must be above 0");
  // The cornea's sphere is wider than the iris (it has a limbus), and the pupil is within the eye's size: otherwise there is no eye.
  const EyeShape shape = p.shape();
  if (!shape.plausible() || !EyeShape::pupil_in_range(shape.pupil_distance_mm, p.radius_mm)) {
    throw std::runtime_error("an eye population's cornea and iris: the iris must be narrower than the cornea's sphere, and the pupil within the "
                             "eye's size (its distance a share of the scale)");
  }
  return p;
}

Json EyePopulation::to_json() const {
  return {{"name", name},
          {"description", description},
          {"based_on", based_on},
          {"radius", {{"mean_mm", radius_mm}, {"sd_rel", radius_sd_rel}}},
          {"reach_ratio", value_json(reach_ratio)},
          {"pupil_min", value_json(pupil_min)},
          {"pupil_max", value_json(pupil_max)},
          {"cornea_offset", value_json(cornea_offset)},
          {"cornea_radius", value_json(cornea_radius)},
          {"iris_radius", value_json(iris_radius)},
          {"pupil_offset", value_json(pupil_offset)},
          {"kappa_deg", {{"h", kappa_h_deg}, {"v", kappa_v_deg}, {"sd", kappa_sd_deg}}},
          {"orbit_deg", {{"h", orbit_h_deg}, {"v", orbit_v_deg}}},
          {"eye_distance", value_json(eye_distance)},
          {"optics", {{"lens_depth", value_json(optics.lens_depth)},
                      {"lens_thickness", value_json(optics.lens_thickness)},
                      {"lens_front_radius", value_json(optics.lens_front_radius)},
                      {"lens_back_radius", value_json(optics.lens_back_radius)},
                      {"lens_index", value_json(optics.lens_index)},
                      {"cortex_index", value_json(optics.cortex_index)}}}};
}

namespace {
constexpr int kDatabaseVersion = 2;
/// The populations of one database file (`{"openiris2_eye_models": 1, "populations": [...]}`); false, saying why, when it isn't one.
bool read_database(const std::filesystem::path& file, std::vector<EyePopulation>& out, std::string& why) {
  try {
    std::ifstream in(file);
    const Json j = Json::parse(in);
    if (!j.is_object() || j.value("openiris2_eye_models", 0) != kDatabaseVersion || !j.contains("populations") || !j["populations"].is_array()) {
      why = "not an eye model database of this version (\"openiris2_eye_models\": " + std::to_string(kDatabaseVersion) +
            " and a list of \"populations\"; version 2 has the pupil's offset behind the limbus's plane in place of the pupil's distance, and its "
            "scale is the globe's radius, not half the axial length)";
      return false;
    }
    for (const auto& entry : j["populations"]) out.push_back(EyePopulation::from_json(entry));
    return true;
  } catch (const std::exception& e) {
    why = e.what();
    return false;
  }
}
}  // namespace

EyePopulations::EyePopulations() {
  namespace fs = std::filesystem;
  // The eye model databases the program ships and the plugins bring (app_folders.cpp): every `*.json` of every folder, the first
  // of a name winning.
  for (const fs::path& folder : population_folders()) {
    std::error_code ec;
    if (!fs::is_directory(folder, ec)) continue;
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(folder, ec)) {
      if (entry.is_regular_file(ec) && entry.path().extension() == ".json") files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    for (const fs::path& file : files) {
      std::vector<EyePopulation> found;
      std::string why;
      if (!read_database(file, found, why)) {
        log_warning("populations", file.string() + " is left out: " + why);
        continue;
      }
      for (auto& p : found) {
        if (this->find(p.name)) continue;  // the first of a name wins
        list_.push_back(std::move(p));
      }
    }
  }
  if (!find("human")) {
    throw std::runtime_error("no eye model database found: the program's populations folder (eye-models.json) is missing");
  }
  // The human is first, the default.
  std::stable_partition(list_.begin(), list_.end(), [](const EyePopulation& p) { return p.name == "human"; });
}

EyePopulations& EyePopulations::instance() {
  static EyePopulations populations;
  return populations;
}

void EyePopulations::add(EyePopulation population) {
  if (find(population.name)) throw std::runtime_error("an eye population named \"" + population.name + "\" is already there");
  list_.push_back(std::move(population));
}

const EyePopulation* EyePopulations::find(const std::string& name) const {
  for (const auto& p : list_) {
    if (p.name == name) return &p;
  }
  return nullptr;
}

std::vector<std::string> EyePopulations::names() const {
  std::vector<std::string> out;
  for (const auto& p : list_) out.push_back(p.name);
  return out;
}

const EyePopulation& EyePopulations::human() const { return list_.front(); }

void declare_subject(Settings& settings) {
  std::vector<std::string> names = EyePopulations::instance().names();
  names.emplace_back(kEditedPopulation);
  settings.declare_choice(kSubjectPopulation, "human", names,
                          "The kind of eye the subject has: where a calibration starts the eye and how far it may move each of its "
                          "parts (docs/eye-population.md); \"edited\" is a copy changed in Settings, Eye model. Sources that draw eyes "
                          "say which they drew.",
                          Live::Tracking);
  ParamDesc edited;  // the Eye model tab changes it; the profile keeps it
  edited.path = kSubjectPopulationEdited;
  edited.type = ParamType::Text;
  edited.default_value = std::string();
  edited.help = "The edited eye population, as JSON (the Eye model tab changes it).";
  edited.live = Live::Tracking;
  edited.internal = true;
  settings.declare(std::move(edited));
}

EyePopulation edited_copy_of(const EyePopulation& base) {
  EyePopulation p = base;
  p.based_on = base.based_on.empty() ? base.name : base.based_on;
  p.name = p.based_on + " (edited)";
  return p;
}

EyePopulation population_of(const SettingsSnapshot& snapshot) {
  auto& all = EyePopulations::instance();
  if (const int i = snapshot.index_of(kSubjectPopulation); i >= 0) {
    if (const auto* name = std::get_if<std::string>(&snapshot.value(i))) {
      if (*name == kEditedPopulation) {
        // The edited entry, as the profile kept it: read once while its text stays the same.
        if (const int k = snapshot.index_of(kSubjectPopulationEdited); k >= 0) {
          if (const auto* text = std::get_if<std::string>(&snapshot.value(k))) {
            struct Last {
              std::string text;
              EyePopulation population;
              bool ok = false;
            };
            static thread_local Last last;
            if (last.text != *text || (!last.ok && !text->empty())) {
              last.text = *text;
              try {
                last.population = EyePopulation::from_json(nlohmann::json::parse(*text));
                last.ok = true;
              } catch (const std::exception&) {
                last.ok = false;
              }
            }
            if (last.ok) return last.population;
          }
        }
        return all.human();
      }
      if (const EyePopulation* p = all.find(*name)) return *p;
    }
  }
  return all.human();
}

}  // namespace oi
