// An eye population (PLUGINS-SPEC 8.5.4, docs/eye-population.md): a named distribution over eyes in the terms
// of the 3D eye model (8.5.3): one scale, and every part of the eye a fraction of it, each with a mean and a width; the
// globe's radius R (the sclera's sphere about the eye's rest center, without the cornea) follows from them; kappa; the vertical-to-horizontal reach ratio of the eye's two centers; the
// eyes' distance. The fit's priors are its means and widths; before a calibration the eye is its mean; a
// source that draws eyes draws them from it. A profile selects one by name (`subject.population`).
#pragma once

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/eye_model.hpp"
#include "openiris/settings.hpp"

namespace oi {

/// A mean and a width (a standard deviation; 0 holds it).
struct PopulationValue {
  double mean = 0.0;
  double sd = 0.0;
};

/// Fractions are in units of the scale (`radius_mm`), measured from the eye's rest center (the center the vertical turns are about,
/// `Eye3D::rest_center`). The globe is the sclera's sphere about it, without the cornea; the limbus is where the cornea's sphere meets it,
/// the ring of the iris's width, and the plane of that ring holds the iris, the pupil a small offset behind it: so the cornea's center and
/// radius, the iris's width and that offset are the numbers, and the limbus's plane, the pupil's distance and the globe's radius follow
/// (`shape()`, `globe_radius_mm()`). The scale is the globe's radius for the entries the program ships, to the digits they have.
struct EyePopulation {
  std::string name;
  std::string description;
  std::string based_on;             ///< The population an edited one was copied from (empty: it is one of the program's).
  double radius_mm = 12.0;          ///< The scale: the mean; the width is `radius_sd_rel` of it. Everything else follows it.
  double radius_sd_rel = 0.04;
  PopulationValue cornea_offset;    ///< The cornea's center from the rest center, over the scale.
  PopulationValue cornea_radius;    ///< The cornea's radius, over the scale.
  PopulationValue iris_radius;      ///< The iris's radius (white to white, half; the limbus's), over the scale. Not fitted; its width is how well it
                                    ///< tells the eye's distance by hand (8.8.1).
  PopulationValue pupil_offset;     ///< How far behind the limbus's plane the pupil as the camera sees it is (the cornea's image of the iris,
                                    ///< the entrance pupil), over the scale.
  PopulationValue reach_ratio;      ///< The pupil's reach up and down over its reach aside; no unit.
  PopulationValue pupil_min;        ///< The smallest and the largest the real pupil's diameter gets, over R (shown in mm): where the
  PopulationValue pupil_max;        ///< rendered pupil is bounded and the pupil step looks for it (the width is 0 where none is known).
  double kappa_h_deg = 5.0;         ///< Nasal, the line of sight from the pupil's axis.
  double kappa_v_deg = 0.0;
  double kappa_sd_deg = 2.0;        ///< Each component's width.
  /// The direction the orbit (the lids and the face around the eye) opens in the head, degrees from straight ahead, temporal + (h) and up + (v):
  /// 0, 0 for the human, whose orbit opens ahead; a mouse's pupil looks about 64 deg to the side while its lids open ahead of it otherwise. A head
  /// parameter that varies by species; no width.
  double orbit_h_deg = 0.0, orbit_v_deg = 0.0;
  PopulationValue eye_distance;     ///< Between the eyeballs' centers, over R.
  /// The lens, for the fourth Purkinje image (P4: the lens's posterior surface is its mirror; DPI-SPEC 9): lengths over R along the axis,
  /// the front surface `lens_depth` behind the cornea's apex, the surfaces' radii positive, the two refractive indices (no unit; no
  /// width where none is known). The surfaces need not close into a lens: rays through the pupil only need both radii above the largest
  /// pupil's. The cornea's center is `D - cornea_radius` and the posterior surface's `D - (lens_depth + lens_thickness - lens_back_radius)`
  /// from the rest center, D the apex's distance from it (`shape().apex_mm()`).
  struct Optics {
    PopulationValue lens_depth, lens_thickness, lens_front_radius, lens_back_radius, lens_index, cortex_index;
  } optics;

  /// A part in millimeters, and its width: a fraction times the radius, so changing the radius moves every part with it (what a
  /// person edits is millimeters, degrees and ratios; what is kept is fractions of the radius, PLUGINS-SPEC 8.5.4).
  [[nodiscard]] double mm(const PopulationValue& v) const { return v.mean * radius_mm; }
  [[nodiscard]] double sd_mm(const PopulationValue& v) const { return v.sd * radius_mm; }
  void set_mm(PopulationValue& v, double value_mm) const { v.mean = value_mm / radius_mm; }
  void set_sd_mm(PopulationValue& v, double value_mm) const { v.sd = value_mm / radius_mm; }
  /// The mean eye's shape (mm) from the cornea, the iris and the pupil's offset (`EyeShape::from_cornea`), its iris's width (mm), the limbus's
  /// plane (the iris's: its distance from the rest center), the globe's radius R (the sclera's sphere through the limbus's ring), and the eyes'
  /// distance (mm).
  [[nodiscard]] EyeShape shape() const;
  [[nodiscard]] double iris_mm() const { return 2.0 * iris_radius.mean * radius_mm; }
  [[nodiscard]] double limbus_depth_mm() const { return EyeShape::limbus_depth_mm(mm(cornea_offset), mm(cornea_radius), iris_mm()); }
  [[nodiscard]] double globe_radius_mm() const { return EyeShape::globe_radius_mm(mm(cornea_offset), mm(cornea_radius), iris_mm()); }
  /// Eye `eye`'s (0 left, 1 right) typical eye: this population's mean shape, iris, kappa and reach ratio, where a calibration starts it and
  /// what the readers take before one (place and camera are the caller's).
  [[nodiscard]] Eye3D typical_eye(int eye) const;
  [[nodiscard]] double eye_distance_mm() const { return eye_distance.mean * radius_mm; }
  /// Eye `eye`'s (0 left, 1 right) kappa, nasal: the left eye's to the right (+ in Fick's h), the right's to the left.
  [[nodiscard]] double kappa_h_of(int eye) const { return eye == 0 ? kappa_h_deg : -kappa_h_deg; }

  /// From the entry's JSON (PLUGINS-SPEC 8.5.4); throws std::runtime_error naming what's missing or off.
  static EyePopulation from_json(const nlohmann::json& j);
  [[nodiscard]] nlohmann::json to_json() const;
};

/// The populations the program knows: the core's (the adult `human`, the schematic `le-grand` eye that the rendered
/// eyes are drawn from) and the plugins'.
class EyePopulations {
 public:
  static EyePopulations& instance();
  /// Adds one, or throws std::runtime_error when its name is taken.
  void add(EyePopulation population);
  [[nodiscard]] const EyePopulation* find(const std::string& name) const;
  [[nodiscard]] std::vector<std::string> names() const;
  /// The one most people want: the adult human.
  [[nodiscard]] const EyePopulation& human() const;

 private:
  EyePopulations();
  std::vector<EyePopulation> list_;
};

/// The setting that names the subject's population: one the program knows, or "edited": the entry kept in `subject.population_edited`
/// (JSON, as PLUGINS-SPEC 8.5.4 has it), a copy of one a person changed in Settings, Eye model, and saved with the profile.
inline constexpr const char* kSubjectPopulation = "subject.population";
inline constexpr const char* kSubjectPopulationEdited = "subject.population_edited";
inline constexpr const char* kEditedPopulation = "edited";
/// A copy of `base` to edit: named after it, saying what it was copied from.
[[nodiscard]] EyePopulation edited_copy_of(const EyePopulation& base);
/// Declares `subject.population`, a choice among the populations known now.
void declare_subject(Settings& settings);
/// The population the snapshot selects (the human when it names none that is known, or the edited one can't be read).
[[nodiscard]] EyePopulation population_of(const SettingsSnapshot& snapshot);

}  // namespace oi
