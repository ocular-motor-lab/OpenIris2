// An eye population (PLUGINS-SPEC 8.5.4, docs/eye-population.md): a named distribution over eyes in the terms
// of the 3D eye model (8.5.3): one scale, and every part of the eye a fraction of it, each with a mean and a width; the
// globe's radius R (the sclera's sphere about the eye's rest center, without the cornea) follows from them; kappa; the vertical-to-horizontal reach ratio of the eye's two centers; the
// eyes' distance. The fit's priors are its means and widths; before a calibration the eye is its mean; a
// source that draws eyes draws them from it. A profile selects one by name (`subject.population`).
#pragma once

#include <cmath>
#include <filesystem>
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

/// P1 and P4 of a light far away as the eye's optics make them (paraxially; PLUGINS-SPEC 8.5.4): the images' places along the pupil's axis and how each
/// moves across it as the light's direction turns from the axis, and from them the two numbers P4 needs: how P4 − P1 follows the eye's turn and
/// how it follows the light. P1 is the cornea's front surface as a convex mirror, its image half the cornea's radius behind the apex; P4 is the lens's back
/// surface as a concave mirror, its image seen back out through the lens and the cornea. `EyePopulation::purkinje()` works them out from the
/// population's cornea and lens.
struct Purkinje {
  double p1_depth_mm = kNaN;     ///< Behind the cornea's apex.
  double p4_depth_mm = kNaN;
  double p1_gain_mm = kNaN;      ///< How far the image moves across the axis (mm) per radian the light's direction turns from it (the image's focal length).
  double p4_gain_mm = kNaN;      ///< Negative: P4 is inverted, it moves the other way.
  /// The eye turns by an angle with the light fixed: P4 − P1 moves this many mm per radian (the sphere P4 − P1 turns on, as the pupil
  /// turns on its own, `pupil_distance_mm`): P4's distance from the rest center less P1's, as the eye turns them on arcs of those radii, P4's
  /// moved back by what its image does for the light's angle from the axis, `p4_gain_mm`.
  double turn_radius_mm = kNaN;
  /// The light moves with the eye fixed: P4 moves this many times P1's offset from the cornea's center, the other way (P1 moves `p1_gain_mm` per
  /// radian, P4 `p4_gain_mm`, and the offset is the cornea's center's to P1).
  double against_p1 = kNaN;
  double eye_size_mm = kNaN;     ///< The pupil's distance in the eye these are of: they scale with the eye's size.
  /// The sphere P4 − P1 turns on in the same eye at the size of `shape` (an eye model fitted larger or smaller than the population's typical).
  [[nodiscard]] double turn_radius_for(const EyeShape& shape) const { return turn_radius_mm * shape.pupil_distance_mm / eye_size_mm; }
  /// Whether the lens gives a P4 at all (a lens that images the light nowhere has none).
  [[nodiscard]] bool valid() const { return std::isfinite(turn_radius_mm) && std::isfinite(against_p1) && eye_size_mm > 0; }
};

/// The numbers P1 and P4 depend on, in mm: the cornea's radius and its center's distance from the eye's rest center, and the lens (its front surface
/// `lens_depth_mm` behind the cornea's apex).
struct Optics {
  double cornea_radius_mm = kNaN, cornea_offset_mm = kNaN;
  double lens_depth_mm = kNaN, lens_thickness_mm = kNaN, lens_front_radius_mm = kNaN, lens_back_radius_mm = kNaN, lens_index = kNaN;
};
/// P1 and P4 through `o` (`EyePopulation::purkinje()` for a population's): all NaN when the lens does not image a distant light behind the cornea.
/// `eye_size_mm`: the pupil's distance in the eye these are of.
[[nodiscard]] Purkinje purkinje_of(const Optics& o, double eye_size_mm);

/// Fractions are in units of the scale (`radius_mm`), measured from the eye's rest center (the center the vertical turns are about,
/// `Eye3D::rest_center`). The globe is the sclera's sphere about it, without the cornea; the limbus is where the cornea's sphere meets it,
/// the ring of the iris's width, and the plane of that ring holds the iris, the pupil a small offset behind it. **The scale is the globe's radius R,
/// and only typing it changes it** (the PI, 2026-11-24: *"R should not change"* unless R is changed): the globe's radius, the cornea's radius, the iris's
/// width and the pupil's offset are the numbers; the cornea's center follows them (it puts the cornea's sphere through the ring on the globe,
/// `derive_cornea_center()`), and the limbus's plane and the pupil's distance follow in turn (`shape()`).
struct EyePopulation {
  std::string name;
  std::string description;
  std::string based_on;             ///< The population an edited one was copied from (empty: it is one of the program's).
  double radius_mm = 12.0;          ///< The scale, the globe's radius: the mean; the width is `radius_sd_rel` of it. Everything else follows it.
  double radius_sd_rel = 0.04;
  /// The cornea's center from the rest center, over the scale. Its `sd` is kept (how far a calibration may move it); its `mean` is derived from the
  /// scale, the cornea's radius and the iris's width, never set: `derive_cornea_center()` after a change to either of those (`set_mm` does it).
  PopulationValue cornea_offset;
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
  /// Where the pupil's center sits off the cornea's and lens's axis (the one P1 and P4 follow), seen from the cornea's center of curvature (deg; `Eye3D::pupil_decentration_h`):
  /// nasal (h) and above (v), a width for each. The human's from Wildenmann and Schaeffel 2013 (Ophthalmic Physiol Opt 33:634), a 4 mm pupil against the cornea's center:
  /// 0.14 to 0.18 mm nasal and 0.27 to 0.30 mm above, a spread of 0.2 and 0.3 mm, over the 4.7 mm from the pupil to the cornea's center. Fitted only with P4. The other
  /// species have none sourced: the human's.
  double pupil_decentration_h_deg = 2.0;
  double pupil_decentration_v_deg = 3.5;
  double pupil_decentration_sd_deg = 3.0;  ///< Each component's width.
  /// The direction the orbit (the lids and the face around the eye) opens in the head, degrees from straight ahead, temporal + (h) and up + (v):
  /// 0, 0 for the human, whose orbit opens ahead; a mouse's pupil looks about 64 deg to the side while its lids open ahead of it otherwise. A head
  /// parameter that varies by species; no width.
  double orbit_h_deg = 0.0, orbit_v_deg = 0.0;
  PopulationValue eye_distance;     ///< Between the eyeballs' centers, over R.
  /// The lens, for the fourth Purkinje image (P4: the lens's posterior surface is its mirror; P4-SPEC 9): lengths over R along the axis,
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
  /// Sets a part's mean from millimeters; the cornea's center, which follows the cornea's radius and the iris's width, is worked out again. Not for
  /// `cornea_offset`, which is derived.
  void set_mm(PopulationValue& v, double value_mm) {
    v.mean = value_mm / radius_mm;
    if (&v == &cornea_radius || &v == &iris_radius) derive_cornea_center();
  }
  /// The cornea's center that puts its sphere (`cornea_radius`) through the ring of the iris's width (`iris_radius`) on the globe's sphere about the rest center
  /// (radius 1, in units of the scale): sqrt(1 - w^2) - sqrt(rc^2 - w^2), w the iris's half width. NaN when the iris is as wide as the globe or the cornea's sphere.
  void derive_cornea_center();
  void set_sd_mm(PopulationValue& v, double value_mm) const { v.sd = value_mm / radius_mm; }
  /// The mean eye's shape (mm) from the cornea, the iris and the pupil's offset (`EyeShape::from_cornea`), its iris's width (mm), the limbus's
  /// plane (the iris's: its distance from the rest center), the globe's radius R (the sclera's sphere through the limbus's ring), and the eyes'
  /// distance (mm).
  [[nodiscard]] EyeShape shape() const;
  /// P1 and P4 through this population's cornea and lens (`optics`): all NaN when the lens does not image a distant light behind the cornea. The
  /// posterior cornea is Le Grand's (its radius and thickness) scaled with the anterior one's radius, the indices the rendered eyes' (1.3771, 1.3374, the
  /// lens's `lens_index`).
  [[nodiscard]] Purkinje purkinje() const;
  [[nodiscard]] double iris_mm() const { return 2.0 * iris_radius.mean * radius_mm; }
  [[nodiscard]] double limbus_depth_mm() const { return EyeShape::limbus_depth_mm(mm(cornea_offset), mm(cornea_radius), iris_mm()); }
  /// The globe's radius R: the scale, as typed.
  [[nodiscard]] double globe_radius_mm() const { return radius_mm; }
  /// Eye `eye`'s (0 left, 1 right) typical eye: this population's mean shape, iris, kappa and reach ratio, where a calibration starts it and
  /// what the readers take before one (place and camera are the caller's). Its pupil is on the axis: the decentration is a calibration's to fit, with P4,
  /// and held at 0 without it.
  [[nodiscard]] Eye3D typical_eye(int eye) const;
  [[nodiscard]] double eye_distance_mm() const { return eye_distance.mean * radius_mm; }
  /// Eye `eye`'s (0 left, 1 right) kappa, nasal: the left eye's to the right (+ in Fick's h), the right's to the left.
  [[nodiscard]] double kappa_h_of(int eye) const { return eye == 0 ? kappa_h_deg : -kappa_h_deg; }
  /// Eye `eye`'s pupil's decentration, nasal: as kappa's, the left eye's to the right, the right's to the left.
  [[nodiscard]] double pupil_decentration_h_of(int eye) const { return eye == 0 ? pupil_decentration_h_deg : -pupil_decentration_h_deg; }

  /// From the entry's JSON (PLUGINS-SPEC 8.5.4); throws std::runtime_error naming what's missing or off.
  static EyePopulation from_json(const nlohmann::json& j);
  [[nodiscard]] nlohmann::json to_json() const;
};

/// The populations of one database file (`{"openiris2_eye_models": 2, "populations": [...]}`, populations/README.md): the reader of the files the
/// program ships, a plugin brings, and the fixtures keep (tests/fixtures, docs/interfaces.md). Throws std::runtime_error, saying why, when the file
/// can't be read, is not a database of this version or has an entry that is not one.
[[nodiscard]] std::vector<EyePopulation> read_eye_model_database(const std::filesystem::path& file);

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
/// What names the population the snapshot selects, with its edited text when it is the edited one: the same while the population is the same, so a step that
/// works something out from it needs to again only when the key changes. Empty when the snapshot has no `subject.population`.
[[nodiscard]] std::string subject_population_key(const SettingsSnapshot& snapshot);

}  // namespace oi
