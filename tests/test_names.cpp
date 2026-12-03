// The names (PLUGINS-SPEC 25, D545): one model for the IDs of outputs and components and the addresses of their settings,
// checked here for everything this build registers (the tests run with every plugin on), with the same refusals when
// something registers. The points are those of D545's "The check", and a ninth that D546 adds: what a stable component may
// require.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "openiris/analysis.hpp"
#include "openiris/calibration.hpp"
#include "openiris/component_catalog.hpp"
#include "openiris/families.hpp"
#include "openiris/output_store.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/plugin.hpp"
#include "openiris/playback.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/source.hpp"
#include "openiris/standard_settings.hpp"
#include "openiris/synthetic.hpp"
#include "openiris/tracker.hpp"
#include "test_family.hpp"

using namespace oi;
using Catch::Matchers::ContainsSubstring;
namespace fs = std::filesystem;

namespace {

/// A kind's settings area, as its registry has it.
std::string area_of(const std::string& kind) {
  if (kind == CalibrationInfo::kKind) return CalibrationInfo::kArea;
  if (kind == AnalysisInfo::kKind) return AnalysisInfo::kArea;
  if (kind == SourceInfo::kKind) return SourceInfo::kArea;  // the sources and the file readers
  return StageInfo::kArea;  // both kinds of stage
}

std::vector<std::string> parts(const std::string& id) {
  std::vector<std::string> out(1);
  for (char c : id) {
    if (c == '.') {
      out.emplace_back();
    } else {
      out.back() += c;
    }
  }
  return out;
}

std::set<std::string> family_names() {
  std::set<std::string> names;
  for (const auto& f : FamilyRegistry::instance().all()) names.insert(f.name);
  return names;
}

/// A step that declares what `declare_` says: for the refusals.
class Declares : public Stage {
 public:
  explicit Declares(std::function<void(Declarations&)> what) : declare_(std::move(what)) {}
  void declare(Declarations& d) override {
    d.describe("For the names' tests", "For tests", "For a test.", "Declares what the test says.");
    (void)d.require<out::ImageEye>("The eye's image.");
    if (declare_) declare_(d);
  }
  void process(ViewContext&) override {}

 private:
  std::function<void(Declarations&)> declare_;
};

StageInfo stage(std::string family, std::string method, std::function<void(Declarations&)> declare = {}) {
  return {std::move(family), std::move(method), "For the names' tests.", [declare] { return std::make_unique<Declares>(declare); }, {}};
}

/// A calibration that declares what `declare_` says: for the refusals. No procedure, no fit.
class DeclaresCalibration : public Calibration {
 public:
  explicit DeclaresCalibration(std::function<void(Declarations&)> what) : declare_(std::move(what)) {}
  void declare(Declarations& d) override {
    d.describe("For the names' tests", "For tests", "For a test.", "Declares what the test says.");
    if (declare_) declare_(d);
  }
  [[nodiscard]] std::vector<ProcedureInfo> procedures(const SettingsSnapshot&) const override { return {}; }
  FitResult fit(const std::string&, const std::vector<TaggedSample>&, const Models&, const SettingsSnapshot&) override { return {}; }

 private:
  std::function<void(Declarations&)> declare_;
};

/// A source that declares what `declare_` says: for the refusals. Two cameras that give nothing.
class DeclaringSource : public FrameSource {
 public:
  explicit DeclaringSource(std::function<void(Settings&, const std::string& prefix)> what) : declare_(std::move(what)) {}
  [[nodiscard]] std::vector<CameraInfo> cameras() const override { return {{"A", FrameRole::Eye, 64, 48, 100.0}, {"B", FrameRole::Eye, 64, 48, 100.0}}; }
  [[nodiscard]] std::array<EyeRegion, kEyeCount> eye_mapping() const override { return {EyeRegion{0, {}, {}}, EyeRegion{1, {}, {}}}; }
  void declare_settings(Settings& s) override {
    if (declare_) declare_(s, settings_prefix());
  }
  bool grab(int, Frame&) override { return false; }

 private:
  std::function<void(Settings&, const std::string&)> declare_;
};

SourceInfo source(std::string family, std::string method, std::function<void(Settings&, const std::string&)> declare = {}) {
  SourceInfo s;
  s.family = std::move(family);
  s.method = std::move(method);
  s.description = "For the names' tests.";
  s.create = [declare](const Json&, int) { return std::make_unique<DeclaringSource>(declare); };
  return s;
}

/// Point 5 as a rule on any set of settings' addresses: each address cut at each of its dots, and the starts that are
/// addresses themselves ("<start> is the start of <address>"). Empty when none is.
std::vector<std::string> starts_of_others(const std::set<std::string>& paths) {
  std::vector<std::string> found;
  for (const auto& p : paths) {
    for (std::size_t dot = p.find('.'); dot != std::string::npos; dot = p.find('.', dot + 1)) {
      const std::string start = p.substr(0, dot);
      if (paths.count(start) != 0) found.push_back(start + " is the start of " + p);
    }
  }
  return found;
}

}  // namespace

TEST_CASE("names: the core's families are D545's, each with what it does; a plugin's are declared when it loads") {
  Tracker t;  // loads the plugins
  const auto all = FamilyRegistry::instance().all();
  // The core's, in the order of the functions of a frame.
  const std::vector<std::string> core = {"cameras", "image", "eyes", "face", "pupil_approx", "pupil", "glints", "p4",
                                         "iris",    "eyelids", "torsion", "eye", "head", "gaze", "target"};
  REQUIRE(all.size() >= core.size());
  for (std::size_t i = 0; i < core.size(); ++i) {
    INFO(core[i]);
    CHECK(all[i].name == core[i]);
    CHECK_FALSE(all[i].function.empty());
    CHECK(FamilyRegistry::instance().declared_by(core[i]) == "core");
  }
  // What a plugin adds (the tests run with every plugin on).
  CHECK(FamilyRegistry::instance().declared_by("saccades") == "events");
  CHECK(FamilyRegistry::instance().declared_by("blinks") == "events");
  CHECK(FamilyRegistry::instance().declared_by("nothing").empty());
  // The settings a family's members share: the pupil's two and the glints' one, at the family, the two thresholds promised.
  const auto pupil = FamilyRegistry::instance().find("pupil");
  REQUIRE(pupil);
  std::vector<std::string> shared;
  for (const auto& s : pupil->settings) shared.push_back(family_setting_path(*pupil, s));
  CHECK(shared == std::vector<std::string>{"pipeline.pupil.threshold", "pipeline.pupil.blur"});
  CHECK(pupil->settings[0].mark == Mark::Stable);
  CHECK(pupil->settings[1].mark == Mark::Changing);
  const auto glints = FamilyRegistry::instance().find("glints");
  REQUIRE(glints);
  REQUIRE(glints->settings.size() == 1);
  CHECK(family_setting_path(*glints, glints->settings[0]) == "pipeline.glints.threshold");
  CHECK(glints->settings[0].mark == Mark::Stable);
}

TEST_CASE("names: components.describe gives the families, and for each component its family, its method and the families of what it gives") {
  Tracker t;
  const Json described = t.commands().invoke("components.describe");
  std::map<std::string, Json> families;
  for (const auto& f : described.at("families")) families[f.at("name").get<std::string>()] = f;
  REQUIRE(families.count("pupil") == 1);
  CHECK(families["pupil"].at("function") == "measure the pupil");
  CHECK(families["pupil"].at("plugin") == "core");
  REQUIRE(families["pupil"].at("settings").size() == 2);
  CHECK(families["pupil"]["settings"][0].at("path") == "pipeline.pupil.threshold");
  CHECK(families["pupil"]["settings"][0].at("per_eye") == true);
  CHECK(families["pupil"]["settings"][0].at("mark") == "stable");
  CHECK(families["pupil"]["settings"][0].at("family") == "pupil");
  CHECK(families.at("p4").at("plugin") == "core");  // P4 is not a corneal glint: its own family
  CHECK(families.at("image").at("settings").empty());  // a family may have only outputs, and no settings
  std::map<std::string, Json> components;
  for (const auto& c : described.at("components")) components[c.at("id").get<std::string>()] = c;
  for (const auto& [id, c] : components) {
    INFO(id);
    CHECK(families.count(c.at("family").get<std::string>()) == 1);
    CHECK(c.contains("method"));
    for (const auto& f : c.at("gives_families")) CHECK(families.count(f.get<std::string>()) == 1);
    // The family of every output it gives, none left out: each output has a declared one (point 2).
    for (const auto& o : c.at("outputs")) {
      const std::string output = o.at("id");
      if (OutputCatalog::instance().find(output) == nullptr) continue;  // an event's type: no definition yet
      INFO(output);
      const Json& gives = c.at("gives_families");
      CHECK(std::find(gives.begin(), gives.end(), Json(output_family(output))) != gives.end());
    }
  }
  // A component gives outputs of any family (its own is its function): the gaze fit gives the eye's angles and gaze.
  const Json gives = components.at("oi.gaze.eye_model").at("gives_families");
  CHECK(std::find(gives.begin(), gives.end(), Json("eye")) != gives.end());
  CHECK(std::find(gives.begin(), gives.end(), Json("gaze")) != gives.end());
  CHECK(components.at("oi.pupil.centroid").at("gives_families") == Json::array({"pupil"}));
  CHECK(components.at("oi.pupil_approx.blob").at("family") == "pupil_approx");
  CHECK(components.at("oi.pupil_approx.blob").at("method") == "blob");
}

TEST_CASE("names 1: a component's ID is <who>.<family>.<method>, composed from what registered it; a plugin's may stop at its family") {
  Tracker t;
  const auto families = family_names();
  int seen = 0;
  for (const auto& c : describe_components()) {
    const std::string id = c.at("id"), plugin = c.at("plugin"), family = c.at("family"), method = c.at("method");
    INFO(id);
    ++seen;
    CHECK(id == component_id(plugin, family, method));
    const auto p = parts(id);
    REQUIRE((p.size() == 3 || p.size() == 2));
    for (const auto& part : p) CHECK(id_part(part));
    CHECK(p[0] == (plugin == "core" ? "oi" : plugin));  // the name of what registered it
    CHECK(families.count(p[1]) == 1);                   // a declared family
    if (plugin == "core") CHECK(p.size() == 3);         // the core names every method
    // A plugin has one at most with two parts in a family: two would be one ID, which names 3 refuses.
  }
  CHECK(seen >= 11);  // the core's alone
  // The IDs as D545 lists them, for the core's own (a calibration is one component, named by its method: D553).
  for (const char* id : {"oi.pupil.centroid", "oi.pupil_approx.blob", "oi.glints.blob", "oi.torsion.iris", "oi.eyelids.edges", "oi.head.fixed",
                         "oi.head.sensor", "oi.head.slip", "oi.head.reference_fit", "oi.gaze.eye_model", "oi.gaze.regression"}) {
    INFO(id);
    CHECK(describe_components(id).size() == 1);
  }
  // The core's sources (PLUGINS-SPEC 25.6): each a component of the family `cameras`, of the kind `source`.
  for (const char* id : {"oi.cameras.synthetic", "oi.cameras.rendered", "oi.cameras.samples", "oi.cameras.video", "oi.cameras.recording",
                         "oi.cameras.webcam", "oi.cameras.latency"}) {
    INFO(id);
    const Json described = describe_components(id);
    REQUIRE(described.size() == 1);
    CHECK(described[0].at("kind") == "source");
    CHECK(described[0].at("family") == "cameras");
    CHECK(described[0].at("plugin") == "core");
    CHECK(component_kind_of(id) == "source");
  }
  // And the plugins' (every shipped plugin is on in the tests; one that is not built here has none). A plugin's only source
  // has two parts: `spinnaker.cameras`, `varjo.cameras`, and `omlab.cameras`, a file reader and the source it opens.
  const std::map<std::string, std::vector<std::string>> of_plugins = {
      {"events", {"events.saccades.velocity", "events.blinks.status"}},
      {"sam", {"sam.iris.segment", "sam.head.skin", "sam.gaze.iris"}},
      {"smoothing", {"smoothing.gaze.smooth"}},
      {"webcam", {"webcam.face.mediapipe", "webcam.eyes.mediapipe", "webcam.iris.mediapipe"}},
      {"spinnaker", {"spinnaker.cameras"}},
      {"varjo", {"varjo.cameras"}},
      {"omlab", {"omlab.cameras"}}};
  for (const auto& m : plugin_modules()) {
    const auto it = of_plugins.find(m.name);
    if (it == of_plugins.end() || (m.status != "loaded" && m.status != "built in")) continue;
    for (const auto& id : it->second) {
      INFO(id);
      CHECK(describe_components(id).size() == 1);
    }
  }
  // The two-part ones are the plugins' sources: each has no method, and is its plugin's only one of its family.
  std::map<std::string, int> two_parts;
  for (const auto& c : describe_components()) {
    const std::string id = c.at("id"), plugin = c.at("plugin");
    if (parts(id).size() != 2) continue;
    INFO(id);
    CHECK(c.at("method") == "");
    CHECK(plugin != "core");
    CHECK(++two_parts[plugin + "." + c.at("family").get<std::string>()] == 1);
  }
}

TEST_CASE("names 1: a plugin has at most one component of a family with two parts, and another stands beside it with three") {
  load_plugins();
  // As a plugin registers (register_component is what every registry's add comes to): the core names every method.
  const char* kind = SourceInfo::kKind;
  const char* area = SourceInfo::kArea;
  CHECK(register_component(kind, area, "names_plugin", "cameras", "", {}) == "names_plugin.cameras");
  CHECK(component_kind_of("names_plugin.cameras") == "source");
  // A second with two parts in that family would be the same ID: refused, whatever its kind.
  CHECK_THROWS_WITH(register_component(kind, area, "names_plugin", "cameras", "", {}), ContainsSubstring("names_plugin.cameras") && ContainsSubstring("is taken"));
  CHECK_THROWS_WITH(register_component(StageInfo::kKind, StageInfo::kArea, "names_plugin", "cameras", "", {}), ContainsSubstring("taken by the source"));
  // Another of that family stands beside it with three parts, and one of another family has two parts of its own.
  CHECK(register_component(kind, area, "names_plugin", "cameras", "second", {}) == "names_plugin.cameras.second");
  CHECK(register_component(kind, area, "names_plugin", "head", "", {}) == "names_plugin.head");
  CHECK_THROWS_WITH(register_component(kind, area, "core", "cameras", "", {}), ContainsSubstring("has a method"));
  // Their addresses: the two-part one's is where the three-part one's begins. That is allowed (D545: another can stand
  // beside it with three parts); what is not is a setting's address that is the start of another's (point 5), so the first
  // can have no setting named like the second's method.
  CHECK(settings_address(area, "names_plugin.cameras") == "source.names_plugin.cameras.");
  CHECK(settings_address(area, "names_plugin.cameras.second") == "source.names_plugin.cameras.second.");
  CHECK(starts_of_others({"source.names_plugin.cameras.frame_rate", "source.names_plugin.cameras.second.frame_rate"}).empty());
  CHECK(starts_of_others({"source.names_plugin.cameras.second", "source.names_plugin.cameras.second.frame_rate"}) ==
        std::vector<std::string>{"source.names_plugin.cameras.second is the start of source.names_plugin.cameras.second.frame_rate"});
  FamilyRegistry::instance().forget("names_plugin");  // the IDs free again
  CHECK(component_kind_of("names_plugin.cameras").empty());
}

TEST_CASE("names 1 and 4: a source registers as any component, is told its ID, and is refused for a setting outside its address") {
  load_plugins();
  declare_test_family();
  auto& r = SourceRegistry::instance();
  // Its name: a family nobody declared, a part that is not lowercase letters, digits and underscores, the core with no method.
  CHECK_THROWS_WITH(r.add(source("no_such_family", "probe")), ContainsSubstring("the source oi.no_such_family.probe") && ContainsSubstring("not a declared family"));
  CHECK_THROWS_AS(r.add(source("test", "A Source")), NameRefused);
  CHECK_THROWS_WITH(r.add(source("test", "")), ContainsSubstring("has a method"));
  CHECK_FALSE(r.find("oi.no_such_family.probe").has_value());
  // One that follows the model: its ID composed, told to what the registry makes, and its address from it.
  r.add(source("test", "names_source", [](Settings& s, const std::string& prefix) { s.declare_bool(prefix + "flag", false, "For a test."); }));
  REQUIRE(r.find("oi.test.names_source").has_value());
  CHECK(component_kind_of("oi.test.names_source") == "source");
  auto made = r.create("oi.test.names_source", Json{{"type", "oi.test.names_source"}}, 0);
  REQUIRE(made);
  CHECK(made->id() == "oi.test.names_source");
  CHECK(made->settings_prefix() == "source.test.names_source.");
  Settings settings;
  declare_source_settings(settings, *made);
  CHECK(settings.index_of("source.test.names_source.flag") >= 0);
  // No two components share an ID, whatever their kinds: a step can't take a source's, nor a file reader.
  CHECK_THROWS_WITH(StageRegistry::instance().add(stage("test", "names_source")), ContainsSubstring("taken by the source"));
  CHECK_THROWS_WITH(FileReaderRegistry::instance().add({"test", "names_source", "A file (tests)", {}, {}, {}, {}}), ContainsSubstring("is taken"));
  // A source made by hand has no ID until it is told the one it is registered under; none is told an ID nothing registered.
  SyntheticEyeSource by_hand;
  CHECK(by_hand.id().empty());
  Settings untouched;
  CHECK_THROWS_WITH(declare_source_settings(untouched, by_hand), ContainsSubstring("told no ID"));
  CHECK(untouched.descriptors().empty());
  CHECK_THROWS_WITH(r.tell(by_hand, "oi.cameras.no_such"), ContainsSubstring("no source is registered as"));
  CHECK_THROWS_WITH(r.tell(by_hand, "oi.pupil.centroid"), ContainsSubstring("no source is registered as"));  // a step's ID is no source's
  r.tell(by_hand, "oi.cameras.synthetic");
  declare_source_settings(untouched, by_hand);
  CHECK(untouched.index_of("source.cameras.synthetic.noise") >= 0);
  // Point 4 for a source, checked each time its settings are declared (a source is made from a profile's source object or
  // a file, which a registration has not): one outside its address is refused, and nothing of it is declared.
  r.add(source("test", "names_elsewhere", [](Settings& s, const std::string&) { s.declare_bool("source.elsewhere.flag", false, "For a test."); }));
  auto elsewhere = r.create("oi.test.names_elsewhere", Json::object(), 0);
  REQUIRE(elsewhere);
  Settings clean;
  CHECK_THROWS_WITH(declare_source_settings(clean, *elsewhere),
                    ContainsSubstring("oi.test.names_elsewhere") && ContainsSubstring("source.elsewhere.flag") && ContainsSubstring("source.test.names_elsewhere."));
  CHECK(clean.descriptors().empty());
  // The check alone says the same and declares nothing anywhere else; it can be asked again.
  CHECK_THROWS_AS(check_source_settings(*elsewhere), NameRefused);
  CHECK_THROWS_AS(check_source_settings(*elsewhere), NameRefused);
  CHECK_NOTHROW(check_source_settings(*made));
  // components.describe says why such a source is refused, gives none of its settings, and describes the others.
  const Json refused = describe_components("oi.test.names_elsewhere");
  REQUIRE(refused.size() == 1);
  CHECK_THAT(refused[0].value("problem", ""), ContainsSubstring("source.elsewhere.flag"));
  CHECK(refused[0].at("settings").empty());
  const Json fine = describe_components("oi.test.names_source");
  REQUIRE(fine.size() == 1);
  CHECK_FALSE(fine[0].contains("problem"));
  CHECK(fine[0].at("settings").size() == 1);
  CHECK(describe_components().size() > 10);
  // In another source's address, or a step's: refused the same way. The tracker refuses to use it, and keeps its source.
  r.add(source("test", "names_in_anothers", [](Settings& s, const std::string&) { s.declare_bool("source.cameras.synthetic.extra", false, "For a test."); }));
  Tracker t;
  CHECK_THROWS_AS(t.commands().invoke("source.set", {{"type", "oi.test.names_in_anothers"}}), CommandError);  // before anything changed
  CHECK(t.source()->id() == "oi.cameras.synthetic");
  CHECK(t.settings().index_of("source.cameras.synthetic.extra") < 0);
  // A family's shared setting, read as its record declares it, is not outside (as for a step).
  r.add(source("test", "names_reads_shared", [](Settings& s, const std::string& prefix) {
    (void)shared_eye_setting<double>(s, "pupil", "threshold");
    s.declare_bool(prefix + "flag", false, "For a test.");
  }));
  auto shared = r.create("oi.test.names_reads_shared", Json::object(), 0);
  REQUIRE(shared);
  CHECK_NOTHROW(declare_source_settings(clean, *shared));
}

TEST_CASE("names 1: a component whose name does not follow the model is refused when it registers") {
  load_plugins();
  declare_test_family();
  auto& r = StageRegistry::instance();
  // A family nobody declared.
  CHECK_THROWS_WITH(r.add(stage("no_such_family", "probe")), ContainsSubstring("oi.no_such_family.probe") && ContainsSubstring("not a declared family"));
  // Each part is lowercase letters, digits and underscores.
  CHECK_THROWS_AS(r.add(stage("test", "Probe")), NameRefused);
  CHECK_THROWS_AS(r.add(stage("test", "a.b")), NameRefused);
  CHECK_THROWS_AS(r.add(stage("test", "a-b")), NameRefused);
  CHECK_THROWS_AS(r.add(stage("", "probe")), NameRefused);
  // The core names every method (a test registers as the core does).
  CHECK_THROWS_WITH(r.add(stage("test", "")), ContainsSubstring("has a method"));
  // Nothing was registered by the refusals.
  CHECK(r.create("oi.no_such_family.probe") == nullptr);
  CHECK(component_kind_of("oi.test.Probe").empty());
  // One that follows it is: its ID composed, and told to what the registry makes.
  r.add(stage("test", "named_right"));
  const auto made = r.create("oi.test.named_right");
  REQUIRE(made);
  CHECK(made->id() == "oi.test.named_right");
  CHECK(r.plugin_of("oi.test.named_right") == "core");
  CHECK(component_kind_of("oi.test.named_right") == "eye_stage");
}

TEST_CASE("names 2: an output's ID is <library>/<family> or <library>/<family>/<what>, its family declared") {
  Tracker t;  // loads the plugins: their outputs register with them
  const auto families = family_names();
  auto slashed = [](const std::string& id) {
    std::vector<std::string> out(1);
    for (char c : id) {
      if (c == '/') {
        out.emplace_back();
      } else {
        out.back() += c;
      }
    }
    return out;
  };
  int two = 0, three = 0;
  for (const OutputDef* def : OutputCatalog::instance().all()) {
    INFO(def->id);
    const auto p = slashed(def->id);
    REQUIRE((p.size() == 2 || p.size() == 3));
    for (const auto& part : p) CHECK(id_part(part));
    CHECK(output_id_formed(def->id));
    CHECK(output_family(def->id) == p[1]);
    (p.size() == 2 ? two : three) += 1;
    // Its family is declared, for what this build defines: the core's and the plugins'. (A definition read back from data
    // has the family of the build that made it; none is in the catalog when this case runs alone.)
    const std::string source = OutputCatalog::instance().source_of(*def);
    if (source == "core" || plugin_known(source)) {
      CHECK(families.count(p[1]) == 1);
      CHECK(output_id_problem(def->id).empty());
    }
    // The oi/ library is the core's.
    if (p[0] == "oi") CHECK(source == "core");
  }
  CHECK(two >= 2);     // oi/glints, oi/target: a family's one output in a library
  CHECK(three >= 40);  // every other of the core's
  // What an output is comes from its definition, never from its ID (rule 7): one family has measures and a model, another
  // the pictures, and the eyes' regions are in the family that finds the eyes.
  auto kind_of = [](const char* id) {
    const OutputDef* def = OutputCatalog::instance().find(id);
    REQUIRE(def != nullptr);
    return def->kind;
  };
  CHECK(kind_of("oi/eye/angles") == OutputKind::Measure);
  CHECK(kind_of("oi/eye/model") == OutputKind::Model);
  CHECK(kind_of("oi/head/model") == OutputKind::Model);
  CHECK(kind_of("oi/head/reference") == OutputKind::Model);
  CHECK(kind_of("oi/torsion/reference") == OutputKind::Model);
  CHECK(kind_of("oi/gaze/regression_model") == OutputKind::Model);
  CHECK(kind_of("oi/gaze/embedding_model") == OutputKind::Model);
  CHECK(kind_of("oi/image/eye") == OutputKind::Image);
  CHECK(kind_of("oi/image/color") == OutputKind::Image);
  CHECK(kind_of("oi/image/face") == OutputKind::Image);
  CHECK(kind_of("oi/torsion/iris_pattern") == OutputKind::Image);
  CHECK(kind_of("oi/eyes/regions") == OutputKind::Region);
  CHECK(kind_of("oi/eyes/embedding") == OutputKind::Measure);
  // MediaPipe's library is compiled into the core and is no plugin's (D508).
  CHECK(OutputCatalog::instance().source_of(*OutputCatalog::instance().find("mediapipe/face/detection")) == "core");
  CHECK(OutputCatalog::instance().source_of(*OutputCatalog::instance().find("mediapipe/face/landmarks")) == "core");
  // The core's P4 (D590 moved it in): its own family, the fourth image in the eye model's fit.
  CHECK(kind_of("oi/p4") == OutputKind::Measure);
  CHECK(kind_of("oi/p4/minus_p1") == OutputKind::Measure);
  CHECK(kind_of("oi/p4/predicted") == OutputKind::Measure);
  // A plugin's, in a family of the core's (sam's skin is the head's), when it is loaded.
  for (const char* id : {"sam/head/skin", "sam/gaze/iris_model", "omlab/face/blend_shapes",
                         "omlab/gaze/look_at"}) {
    const std::string library = slashed(id)[0];
    const auto modules = plugin_modules();
    const bool loaded = std::any_of(modules.begin(), modules.end(), [&](const PluginModule& m) {
      return m.name == library && m.on && (m.status == "loaded" || m.status == "built in");
    });
    INFO(id);
    if (loaded) CHECK(OutputCatalog::instance().find(id) != nullptr);
  }
}

TEST_CASE("names 2: an output whose ID does not follow the model is refused when it registers") {
  declare_test_family();
  auto& catalog = OutputCatalog::instance();
  auto def = [](const std::string& id) {
    OutputDef d = out::PupilCenter::make();
    d.id = id;
    return d;
  };
  // The form: two or three parts between slashes, each lowercase letters, digits and underscores. Whoever brings it, a
  // definition read back from data too.
  for (const char* id : {"one_part", "names_test/test/a/b", "names_test//a", "/test/a", "names_test/test/", "names_test/Test/a",
                         "names_test/test/a-b", "names_test/test/a b", "names_test.test.a", "names_test/test/a.b", ""}) {
    INFO("\"" << id << "\"");
    CHECK_FALSE(output_id_formed(id));
    CHECK_THROWS_WITH(catalog.add({def(id)}, "a module"), ContainsSubstring("not an output's ID"));
    CHECK_THROWS_AS(catalog.intern(def(id), "a module"), OutputClash);
    CHECK_THROWS_WITH(catalog.add_carried({def(id)}, "a recording"), ContainsSubstring("not an output's ID"));
    CHECK(catalog.find(id) == nullptr);
  }
  // Its family: a declared one.
  REQUIRE(FamilyRegistry::instance().declared_by("no_such_family").empty());
  CHECK_THROWS_WITH(catalog.add({def("names_test/no_such_family/a")}, "a module"),
                    ContainsSubstring("names_test/no_such_family/a") && ContainsSubstring("not a declared family"));
  CHECK_THROWS_WITH(catalog.intern(def("names_test/no_such_family"), "a module"), ContainsSubstring("not a declared family"));
  // All or none: one refused keeps the others it came with out.
  CHECK_THROWS_AS(catalog.add({def("names_test/test/kept_out"), def("names_test/no_such_family/a")}, "a module"), OutputClash);
  CHECK(catalog.find("names_test/test/kept_out") == nullptr);
  CHECK(catalog.find("names_test/no_such_family/a") == nullptr);
  CHECK(catalog.find("names_test/no_such_family") == nullptr);
  // What follows it registers: with three parts, and with two (a family's one output in a library).
  catalog.add({def("names_test/test/a"), def("names_test/test")}, "a module");
  REQUIRE(catalog.find("names_test/test/a") != nullptr);
  REQUIRE(catalog.find("names_test/test") != nullptr);
  CHECK(output_family("names_test/test/a") == "test");
  CHECK(output_family("names_test/test") == "test");
  // Before a module's body has declared its families, its definitions are checked for the rest (check()): the form and
  // a clash are refused then, a family not declared yet is not, and nothing is registered.
  CHECK_THROWS_WITH(catalog.check({def("names_test/test/a.b")}, "a module"), ContainsSubstring("not an output's ID"));
  OutputDef other = out::PupilSize::make();
  other.id = "names_test/test/a";
  CHECK_THROWS_WITH(catalog.check({other}, "another module"), ContainsSubstring("names_test/test/a is defined differently by a module"));
  CHECK_NOTHROW(catalog.check({def("names_test/no_such_family/later"), def("names_test/test/a")}, "a module"));
  CHECK(catalog.find("names_test/no_such_family/later") == nullptr);
  // A definition read back from data (a recording's, a calibration record's, a remote engine's) has the family the build
  // that made it declared: a plugin's that is not loaded here is not asked for, so the data reads without it.
  catalog.add_carried({def("names_test/no_such_family/a")}, "a recording");
  REQUIRE(catalog.find("names_test/no_such_family/a") != nullptr);
  CHECK(catalog.source_of(*catalog.find("names_test/no_such_family/a")) == "a recording");
  CHECK_NOTHROW(catalog.add_carried({def("names_test/no_such_family/a")}, "another recording"));
  // That it was read back first does not let a module define it without its family: what defines it is still asked.
  CHECK_THROWS_WITH(catalog.add({def("names_test/no_such_family/a")}, "a module"), ContainsSubstring("not a declared family"));
  CHECK_THROWS_WITH(catalog.intern(def("names_test/no_such_family/a"), "a module"), ContainsSubstring("not a declared family"));
}

TEST_CASE("names 3: no two components share an ID, whatever their kinds, and no component ID is an output's") {
  Tracker t;
  std::set<std::string> ids;
  for (const auto& c : describe_components()) {
    const std::string id = c.at("id");
    INFO(id);
    CHECK(ids.insert(id).second);
    CHECK(OutputCatalog::instance().find(id) == nullptr);
    CHECK(id.find('/') == std::string::npos);  // slashes are data, dots are code and settings
  }
  for (const OutputDef* def : OutputCatalog::instance().all()) CHECK(ids.count(def->id) == 0);
  // Refused when it registers: the same ID again, in its own kind or in another (a profile's steps are one namespace).
  declare_test_family();
  StageRegistry::instance().add(stage("test", "only_once"));
  CHECK_THROWS_WITH(StageRegistry::instance().add(stage("test", "only_once")), ContainsSubstring("oi.test.only_once") && ContainsSubstring("is taken"));
  struct Quiet : FrameSetStage {
    void declare(Declarations& d) override { d.describe("Quiet", "For tests", "For a test.", ""); }
    void process(FrameSetContext&) override {}
  };
  CHECK_THROWS_WITH(FrameSetStageRegistry::instance().add({"test", "only_once", "For tests.", [] { return std::make_unique<Quiet>(); }, {}}),
                    ContainsSubstring("taken by the eye_stage"));
  CHECK(FrameSetStageRegistry::instance().create("oi.test.only_once") == nullptr);
  // No output can have a component's ID: an output's has slashes and no dot (point 2), so one named like a component is
  // refused for its form, whichever registers first.
  OutputDef named = out::PupilCenter::make();
  named.id = "oi.test.only_once";
  CHECK_FALSE(output_id_formed(named.id));
  CHECK_THROWS_WITH(OutputCatalog::instance().intern(named, "core"), ContainsSubstring("not an output's ID"));
  CHECK_THROWS_AS(OutputCatalog::instance().add({named}, "core"), OutputClash);
  CHECK(OutputCatalog::instance().find("oi.test.only_once") == nullptr);
  for (const auto& c : describe_components()) CHECK_FALSE(output_id_formed(c.at("id").get<std::string>()));
}

TEST_CASE("names 4: every setting a component declares is under its own address, or is a declared shared setting of a family") {
  Tracker t;
  int own = 0, shared = 0;
  for (const auto& c : describe_components()) {
    const std::string id = c.at("id");
    const std::string address = settings_address(area_of(c.at("kind")), id);
    for (const auto& s : c.at("settings")) {
      const std::string path = s.at("path");
      INFO(id << " declares " << path);
      if (path.rfind(address, 0) == 0) {
        ++own;
        CHECK_FALSE(s.contains("family"));
        continue;
      }
      // Not its own: a family's, declared from the family's record.
      REQUIRE(s.contains("family"));
      const auto family = FamilyRegistry::instance().find(s.at("family").get<std::string>());
      REQUIRE(family);
      CHECK(std::any_of(family->settings.begin(), family->settings.end(), [&](const FamilySetting& f) { return family_setting_path(*family, f) == path; }));
      ++shared;
    }
  }
  CHECK(own > 60);
  CHECK(shared >= 5);  // the pupil's two, read by two steps, and the glints' threshold
  // No source of this build is refused for where its settings are (the tests' own, which another case registers to be
  // refused, apart).
  int sources = 0;
  for (const auto& c : describe_components()) {
    if (c.at("kind") != SourceInfo::kKind || c.at("family") == "test") continue;
    INFO(c.at("id"));
    ++sources;
    CHECK_FALSE(c.contains("problem"));
  }
  CHECK(sources >= 7);  // the core's
  // The address leaves the core's `oi` out and keeps a plugin's name; a second copy of a step has its own.
  CHECK(settings_address("pipeline", "oi.pupil.centroid") == "pipeline.pupil.centroid.");
  CHECK(settings_address("pipeline", "smoothing.gaze.smooth") == "pipeline.smoothing.gaze.smooth.");
  CHECK(settings_address("pipeline", "oi.glints.blob-2") == "pipeline.glints.blob-2.");
  CHECK(settings_address("calibration", "oi.gaze.eye_model") == "calibration.gaze.eye_model.");
  CHECK(settings_address("source", "spinnaker.cameras") == "source.spinnaker.cameras.");
  // What moved with D545: the eight only the pupil's centroid declares are its own; the first pass reads the family's three.
  const Json centroid = describe_components("oi.pupil.centroid")[0];
  std::set<std::string> paths;
  for (const auto& s : centroid.at("settings")) paths.insert(s.at("path").get<std::string>());
  for (const char* leaf : {"edge_tolerance", "angles", "harmonics", "harmonics_spread", "harmonics_decay", "use_lids", "lid_margin", "glint_level"}) {
    INFO(leaf);
    CHECK(paths.count(std::string("pipeline.pupil.centroid.") + leaf) == 1);
    CHECK(paths.count(std::string("pipeline.pupil.") + leaf) == 0);
  }
  for (const char* leaf : {"threshold", "blur"}) CHECK(paths.count(std::string("pipeline.pupil.") + leaf) == 1);
  CHECK(paths.count("pipeline.pupil.min_radius") == 0);  // the smallest pupil is the subject's kind of eye's (D595)
  const Json first_pass = describe_components("oi.pupil_approx.blob")[0];
  std::set<std::string> approx;
  for (const auto& s : first_pass.at("settings")) approx.insert(s.at("path").get<std::string>());
  CHECK(approx == std::set<std::string>{"pipeline.pupil.threshold", "pipeline.pupil.blur", "pipeline.pupil_approx.blob.step"});
}

TEST_CASE("names 4: a component that declares a setting outside its address is refused when it registers") {
  load_plugins();
  declare_test_family();
  auto& r = StageRegistry::instance();
  // Elsewhere, and no family's.
  CHECK_THROWS_WITH(r.add(stage("test", "elsewhere", [](Declarations& d) { d.settings().declare_bool("pipeline.elsewhere.flag", false, "For a test."); })),
                    ContainsSubstring("oi.test.elsewhere") && ContainsSubstring("pipeline.elsewhere.flag") && ContainsSubstring("pipeline.test.elsewhere."));
  // At a family, but not one the family's record declares.
  CHECK_THROWS_WITH(r.add(stage("test", "made_up", [](Declarations& d) {
                      ParamDesc p;
                      p.path = "pipeline.pupil.made_up";
                      p.family = "pupil";
                      d.settings().declare(p);
                    })),
                    ContainsSubstring("pipeline.pupil.made_up") && ContainsSubstring("declares no such setting"));
  // A family's own setting, at its address, declared by hand another way than the record (one for both eyes, another type).
  CHECK_THROWS_WITH(r.add(stage("test", "by_hand", [](Declarations& d) {
                      ParamDesc p;
                      p.path = "pipeline.pupil.threshold";
                      p.family = "pupil";
                      p.type = ParamType::Double;
                      p.default_value = 60.0;
                      d.settings().declare(p);  // not per eye
                    })),
                    ContainsSubstring("another way than its family"));
  CHECK_THROWS_AS(r.add(stage("test", "other_type", [](Declarations& d) {
                    ParamDesc p;
                    p.path = "pipeline.pupil.threshold";
                    p.family = "pupil";
                    p.type = ParamType::Int;
                    p.default_value = std::int64_t{60};
                    (void)d.settings().declare_per_eye(p);
                  })),
                  NameRefused);
  // In another step's address.
  CHECK_THROWS_AS(r.add(stage("test", "in_anothers", [](Declarations& d) { d.settings().declare_bool("pipeline.pupil.centroid.extra", false, "For a test."); })),
                  NameRefused);
  CHECK(r.create("oi.test.elsewhere") == nullptr);
  CHECK(r.create("oi.test.made_up") == nullptr);
  // Its own, and a family's shared ones read as the family declares them: registered. A step of another family may read them.
  r.add(stage("test", "reads_shared", [](Declarations& d) {
    (void)shared_eye_setting<double>(d.settings(), "pupil", "threshold");
    (void)shared_eye_setting<double>(d.settings(), "glints", "threshold");
    d.settings().declare_bool(d.prefix() + "flag", false, "For a test.");
  }));
  CHECK(r.create("oi.test.reads_shared") != nullptr);
  // A shared setting is read as declared: one that the family has not, or the other way (per eye or not), is refused.
  Settings s;
  CHECK_THROWS_AS(shared_eye_setting<double>(s, "pupil", "no_such"), NameRefused);
  CHECK_THROWS_AS(shared_setting<double>(s, "pupil", "threshold"), NameRefused);  // it is per eye
  CHECK_THROWS_AS(shared_eye_setting<double>(s, "no_such_family", "threshold"), NameRefused);
  // Declared from the record: its address, its family, its mark.
  const EyeParam<double> threshold = shared_eye_setting<double>(s, "pupil", "threshold");
  CHECK(threshold.index[0] == s.index_of("pipeline.pupil.threshold.left"));
  CHECK(s.descriptors().at(static_cast<std::size_t>(threshold.index[0])).family == "pupil");
  CHECK(s.mark_of("pipeline.pupil.threshold") == Mark::Stable);
  // settings_problems says the same of settings however they were declared.
  ParamDesc outside;
  outside.path = "pipeline.somewhere.else";
  CHECK(settings_problems("oi.test.x", "pipeline.test.x.", {outside}).size() == 1);
  outside.path = "pipeline.test.x.mine";
  CHECK(settings_problems("oi.test.x", "pipeline.test.x.", {outside}).empty());
}

TEST_CASE("names 9: a component marked stable that requires an output that is not stable is refused when it registers") {
  load_plugins();
  declare_test_family();
  auto& r = StageRegistry::instance();
  // The test's step requires the eye's image, which is stable. Marked stable, it may require no output that is not (D546).
  REQUIRE(mark_of(out::ImageEye::def()) == Mark::Stable);
  REQUIRE(mark_of(out::PupilEllipse::def()) == Mark::Changing);
  auto requires_the_ellipse = [](Declarations& d) {
    d.mark(Mark::Stable);
    (void)d.require<out::PupilEllipse>("For a test.");
  };
  CHECK_THROWS_WITH(r.add(stage("test", "needs_changing", requires_the_ellipse)),
                    ContainsSubstring("oi.test.needs_changing") && ContainsSubstring("requires oi/pupil/ellipse") &&
                        ContainsSubstring("requires only stable outputs"));
  CHECK(r.create("oi.test.needs_changing") == nullptr);
  // The mark after what it requires is the same.
  CHECK_THROWS_AS(r.add(stage("test", "marked_last", [](Declarations& d) {
                    (void)d.require<out::PupilEllipse>("For a test.");
                    d.mark(Mark::Stable);
                  })),
                  NameRefused);
  // One read from the frames before counts when it is required.
  CHECK_THROWS_AS(r.add(stage("test", "needs_past", [](Declarations& d) {
                    d.mark(Mark::Stable);
                    d.reads_past(100.0, "For a test.");
                    (void)d.reads_from_past<out::PupilEllipse>("For a test.", true);
                  })),
                  NameRefused);
  CHECK(r.create("oi.test.marked_last") == nullptr);
  CHECK(r.create("oi.test.needs_past") == nullptr);
  // A calibration is refused the same way: every kind's registry comes to the same check.
  auto& calibrations = CalibrationRegistry::instance();
  CHECK_THROWS_WITH(calibrations.add({"test", "calibration_needs_changing", "For the names' tests.",
                                      [requires_the_ellipse] { return std::make_unique<DeclaresCalibration>(requires_the_ellipse); }}),
                    ContainsSubstring("the calibration oi.test.calibration_needs_changing") && ContainsSubstring("requires oi/pupil/ellipse"));
  CHECK(calibrations.create("oi.test.calibration_needs_changing") == nullptr);
  // A procedure has a mark of its own, refused the same way: for a procedure of a calibration that is not stable,
  auto with_procedure = [](Mark component, std::vector<DeclaredItem> reads) {
    return [component, reads](Declarations& d) {
      d.mark(component);
      (void)d.require<out::PupilCenter>("For a test.");
      d.procedure({"grid", "For a test", "For a test.", reads, {}});
      d.mark_procedure("grid", Mark::Stable);
    };
  };
  auto calibration = [](std::string method, std::function<void(Declarations&)> declare) {
    return CalibrationInfo{"test", std::move(method), "For the names' tests.", [declare] { return std::make_unique<DeclaresCalibration>(declare); }};
  };
  CHECK_THROWS_WITH(calibrations.add(calibration("procedure_of_changing", with_procedure(Mark::Changing, {{"oi/pupil/center", "For a test."}}))),
                    ContainsSubstring("oi.test.procedure_of_changing's procedure grid") && ContainsSubstring("is not: a procedure is promised under a stable component"));
  // for one that needs an output that is not stable (what keeps "From eye movements" out: it needs the pupil's ellipse),
  CHECK_THROWS_WITH(calibrations.add(calibration("procedure_needs_changing",
                                                 with_procedure(Mark::Stable, {{"oi/pupil/center", "For a test."}, {"oi/pupil/ellipse", "For a test."}}))),
                    ContainsSubstring("procedure grid is marked stable and needs oi/pupil/ellipse"));
  // and for one that lists an input no output has: a procedure names its inputs by ID, and a wrong one does not pass.
  CHECK_THROWS_WITH(calibrations.add(calibration("procedure_names_none",
                                                 with_procedure(Mark::Stable, {{"oi/pupil/center", "For a test."}, {"oi/pupil/centre", "For a test.", false}}))),
                    ContainsSubstring("lists oi/pupil/centre, which is no output"));
  for (const char* id : {"oi.test.procedure_of_changing", "oi.test.procedure_needs_changing", "oi.test.procedure_names_none"}) CHECK(calibrations.create(id) == nullptr);
  // A procedure that was not declared can't be marked.
  CHECK_THROWS_WITH(calibrations.add(calibration("marks_no_procedure", [](Declarations& d) { d.mark_procedure("grid", Mark::Stable); })),
                    ContainsSubstring("marks the procedure \"grid\", which it has not declared"));
  // A changing component requires what it likes.
  r.add(stage("test", "changing_needs", [](Declarations& d) { (void)d.require<out::PupilEllipse>("For a test."); }));
  CHECK(r.create("oi.test.changing_needs") != nullptr);
  // promise_problems says the same of any declaration, one line for each such input. (No stable step is registered here: the
  // registry is the process's, and the core's stable components are counted in test_interfaces.cpp.)
  Settings s;
  Declarations d(s, "pipeline.test.x.", "oi.test.x", 0);
  (void)d.require<out::PupilEllipse>("For a test.");
  (void)d.require<out::PupilContour>("For a test.");
  (void)d.require<out::PupilCenter>("For a test.");
  CHECK(promise_problems("oi.test.x", d.declaration()).empty());  // not marked
  d.mark(Mark::Stable);
  CHECK(promise_problems("oi.test.x", d.declaration()).size() == 2);
  // What it reads when it is there is not asked, and a stable output may be required.
  Declarations fine(s, "pipeline.test.y.", "oi.test.y", 0);
  fine.mark(Mark::Stable);
  (void)fine.can_use<out::PupilEllipse>("For a test.");
  (void)fine.reads_from_past<out::PupilContour>("For a test.");
  (void)fine.require<out::PupilCenter>("For a test.");
  (void)fine.require<out::ImageEye>("For a test.");
  CHECK(promise_problems("oi.test.y", fine.declaration()).empty());
  // Nor is what a stable procedure can do without; and marking the component marks no procedure.
  fine.procedure({"grid", "For a test", "For a test.", {{"oi/pupil/center", "For a test."}, {"oi/pupil/ellipse", "For a test.", false}}, {}});
  fine.procedure({"movements", "For a test", "For a test.", {{"oi/pupil/ellipse", "For a test."}}, {}});
  CHECK(fine.declaration().procedures[0].mark == Mark::Changing);
  fine.mark_procedure("grid", Mark::Stable);
  CHECK(fine.declaration().procedures[0].mark == Mark::Stable);
  CHECK(fine.declaration().procedures[1].mark == Mark::Changing);
  CHECK(promise_problems("oi.test.y", fine.declaration()).empty());
  fine.mark_procedure("movements", Mark::Stable);
  CHECK(promise_problems("oi.test.y", fine.declaration()).size() == 1);
}

TEST_CASE("names 5: no setting's address is the start of another's, the eye's suffix apart") {
  Tracker t;
  // Every setting there is to declare: the engine's own and the profile's steps', every component's of this build (each on
  // settings of its own), and every family's shared ones.
  std::set<std::string> paths;
  for (const auto& d : t.settings().descriptors()) paths.insert(d.base.empty() ? d.path : d.base);
  for (const auto& c : describe_components()) {
    for (const auto& s : c.at("settings")) paths.insert(s.at("path").get<std::string>());  // a per-eye one once, without the eye
  }
  for (const auto& f : FamilyRegistry::instance().all()) {
    for (const auto& s : f.settings) paths.insert(family_setting_path(f, s));
  }
  CHECK(paths.size() > 300);
  // The sources' are among them (PLUGINS-SPEC 25.6): every source that can be made here, the plugins' with two parts too.
  CHECK(paths.count("source.cameras.rendered.noise") == 1);
  CHECK(paths.count("source.cameras.webcam.camera0.device") == 1);
  // Each address cut at each of its dots: no such start is an address itself.
  for (const auto& found : starts_of_others(paths)) FAIL_CHECK(found);
  // The rule itself, on addresses made up: the eye's suffix is not in them (a per-eye setting is taken once).
  CHECK(starts_of_others({"pipeline.a.b", "pipeline.a.c", "pipeline.a.bc"}).empty());
  CHECK(starts_of_others({"pipeline.a.b", "pipeline.a.b.c"}).size() == 1);
}

TEST_CASE("names 6: no plugin is named like a family, and no area's own setting is") {
  Tracker t;
  const auto families = family_names();
  for (const auto& m : plugin_modules()) {
    INFO(m.name);
    CHECK(families.count(m.name) == 0);
  }
  int count = 0;
  const ShippedPlugin* shipped = shipped_plugins(count);
  for (int i = 0; i < count; ++i) {
    INFO(shipped[i].name);
    CHECK(families.count(shipped[i].name) == 0);
  }
  CHECK(families.count("oi") == 0);
  // An area's own setting (the engine's, at <area>.<name>): not a component's and not a family's. One named like a family
  // would sit where that family's shared settings are.
  std::set<std::string> of_components;
  for (const auto& c : describe_components()) {
    for (const auto& s : c.at("settings")) of_components.insert(s.at("path").get<std::string>());
  }
  int own = 0;
  for (const auto& d : t.settings().descriptors()) {
    const std::string path = d.base.empty() ? d.path : d.base;
    if (!d.family.empty() || of_components.count(path) != 0) continue;
    const auto p = parts(path);
    if (p.size() < 2 || (p[0] != "pipeline" && p[0] != "calibration" && p[0] != "analysis" && p[0] != "source")) continue;
    INFO(path);
    ++own;
    CHECK(families.count(p[1]) == 0);
  }
  CHECK(own >= 1);  // calibration.target_eyes, which was named like the family `eyes`
  CHECK(t.settings().index_of("calibration.target_eyes") >= 0);
  // The source in use is a component, so its settings are a component's and not the area's own: under `source.cameras.`,
  // the family, then its method.
  CHECK(of_components.count("source.cameras.synthetic.noise") == 1);
  CHECK(t.settings().index_of("source.cameras.synthetic.noise") >= 0);
  // Refused when declared: a family named like a plugin, shipped or loaded.
  CHECK_THROWS_WITH(FamilyRegistry::instance().declare({"smoothing", "something (tests)", {}}), ContainsSubstring("which is a plugin's name"));
  CHECK(FamilyRegistry::instance().declared_by("smoothing").empty());
  CHECK_THROWS_AS(FamilyRegistry::instance().declare({"Not_A_Name", "something (tests)", {}}), NameRefused);
  CHECK_THROWS_AS(FamilyRegistry::instance().declare({"oi", "something (tests)", {}}), NameRefused);
  // And a family whose shared setting would not sit at <area>.<family>.<name>: its area and its name are one part each.
  Family odd{"odd_family", "something (tests)", {}};
  odd.settings.emplace_back();
  odd.settings[0].area = "pipeline";
  odd.settings[0].desc.path = "in.a.step";
  CHECK_THROWS_WITH(FamilyRegistry::instance().declare(odd), ContainsSubstring("pipeline.odd_family.in.a.step"));
  odd.settings[0].area = "pipeline.pupil";
  odd.settings[0].desc.path = "name";
  CHECK_THROWS_AS(FamilyRegistry::instance().declare(odd), NameRefused);
  CHECK(FamilyRegistry::instance().declared_by("odd_family").empty());
}

TEST_CASE("names 7: a family declared twice is the same record, or the second is refused, naming both") {
  load_plugins();
  auto& r = FamilyRegistry::instance();
  // The same record again: nothing new, whoever declares it (another test of this program may have declared it before).
  declare_test_family();
  const std::size_t before = r.all().size();
  const std::string by = r.declared_by("test");
  CHECK_FALSE(by.empty());
  declare_test_family();
  CHECK(r.all().size() == before);
  CHECK(r.declared_by("test") == by);  // the first to declare it stays the one that did
  r.declare(*r.find("pupil"));  // with its settings
  CHECK(r.all().size() == before);
  // Another record under a name taken: refused, naming both, and the first stays.
  CHECK_THROWS_WITH(r.declare({"pupil", "something else", {}}),
                    ContainsSubstring("the family \"pupil\" is declared differently") && ContainsSubstring("measure the pupil") && ContainsSubstring("something else"));
  CHECK(r.find("pupil")->function == "measure the pupil");
  // The same name and words with other shared settings is another record too.
  Family other = *r.find("glints");
  other.settings[0].desc.units = "px";
  CHECK_THROWS_AS(r.declare(other), NameRefused);
  CHECK(r.find("glints")->settings[0].desc.units == "gray level");
}

#if defined(OPENIRIS_TEST_PLUGINS_DIR)
TEST_CASE("names 1, 2, 6, 7: a module whose names do not follow the model is refused, and its components are taken out") {
  load_plugins();
  const fs::path dir = OPENIRIS_TEST_PLUGINS_DIR;
  const std::string ext = OPENIRIS_MODULE_SUFFIX;
  // Registers a stage and an analysis of the family it declares, then a stage of a family nobody declared: refused in the
  // middle. What it registered before is taken out, the IDs free again, and the family it declared forgotten.
  const PluginModule partial = load_plugin_module(dir / ("openiris-test_partial" + ext));
  INFO(partial.reason);
  CHECK(partial.status == "refused");
  CHECK_THAT(partial.reason, ContainsSubstring("test_partial.no_such_family.stage") && ContainsSubstring("not a declared family"));
  CHECK(StageRegistry::instance().create("test_partial.test.module_stage") == nullptr);
  CHECK(AnalysisRegistry::instance().create("test_partial.test.module_analysis") == nullptr);
  CHECK(component_kind_of("test_partial.test.module_stage").empty());
  CHECK(component_kind_of("test_partial.test.module_analysis").empty());
  CHECK(FamilyRegistry::instance().declared_by("test") != "test_partial");
  for (const auto& c : describe_components()) CHECK(c.at("plugin") != "test_partial");
  // An output of its own in a family nobody declared (point 2), which none of its components gives: its body runs whole,
  // then its outputs register and it is refused. Its components are taken out, and the output is not in the catalog.
  const PluginModule nofamily = load_plugin_module(dir / ("openiris-test_nofamily" + ext));
  INFO(nofamily.reason);
  CHECK(nofamily.status == "refused");
  CHECK_THAT(nofamily.reason, ContainsSubstring("test_nofamily defines test/no_such_family/score") && ContainsSubstring("not a declared family"));
  CHECK(OutputCatalog::instance().find("test/no_such_family/score") == nullptr);
  CHECK(StageRegistry::instance().create("test_nofamily.test.module_stage") == nullptr);
  CHECK(AnalysisRegistry::instance().create("test_nofamily.test.module_analysis") == nullptr);
  CHECK(component_kind_of("test_nofamily.test.module_stage").empty());
  CHECK(FamilyRegistry::instance().declared_by("test") != "test_nofamily");
  for (const auto& c : describe_components()) CHECK(c.at("plugin") != "test_nofamily");
  // Named like the core: what it registered would be stamped and named as the core's. Refused before it registers.
  const PluginModule core_name = load_plugin_module(dir / ("openiris-test_core_name" + ext));
  INFO(core_name.reason);
  CHECK(core_name.name == "oi");
  CHECK(core_name.status == "refused");
  CHECK_THAT(core_name.reason, ContainsSubstring("the core's name"));
  CHECK(StageRegistry::instance().create("oi.test.module_stage") == nullptr);
  // Declares `pupil` with other words: refused, the reason naming both.
  const PluginModule clash = load_plugin_module(dir / ("openiris-test_family" + ext));
  INFO(clash.reason);
  CHECK(clash.status == "refused");
  CHECK_THAT(clash.reason, ContainsSubstring("the family \"pupil\" is declared differently by core") && ContainsSubstring("test_family"));
  CHECK(FamilyRegistry::instance().find("pupil")->function == "measure the pupil");
  CHECK(StageRegistry::instance().create("test_family.test.module_stage") == nullptr);
  // Its source went with its other components (a source is a component: PLUGINS-SPEC 25.6).
  CHECK_FALSE(SourceRegistry::instance().find("test_family.cameras").has_value());
  CHECK(component_kind_of("test_family.cameras").empty());
  // Named like the family `gaze`: its settings would sit where the core's gaze components' are. Refused before it registers.
  const PluginModule named = load_plugin_module(dir / ("openiris-test_named" + ext));
  INFO(named.reason);
  CHECK(named.name == "gaze");
  CHECK(named.status == "refused");
  CHECK_THAT(named.reason, ContainsSubstring("named like the family \"gaze\""));
  CHECK(StageRegistry::instance().create("gaze.test.module_stage") == nullptr);
  CHECK(FamilyRegistry::instance().declared_by("gaze") == "core");
  // One that follows the model declares the tests' family again (the same record) and registers under its own name.
  const PluginModule good = load_plugin_module(dir / ("openiris-test_good" + ext));
  INFO(good.reason);
  REQUIRE((good.status == "loaded" || good.reason.find("already loaded") != std::string::npos));
  CHECK(StageRegistry::instance().create("test_good.test.module_stage") != nullptr);
  CHECK_FALSE(FamilyRegistry::instance().declared_by("test").empty());
  const Json described = describe_components("test_good.test.module_stage");
  REQUIRE(described.size() == 1);
  CHECK(described[0].at("plugin") == "test_good");
  CHECK(described[0].at("settings")[0].at("path") == "pipeline.test_good.test.module_stage.calls");
}
#endif

TEST_CASE("names 8: a setting named like a standard of its component's kind is declared from it") {
  Tracker t;
  // The sources' standards (D538): the frame rate, the trigger (D585), and for each camera its device, window, size, exposure and gain. A
  // source's setting at one of those places is the core's declaration, says which, and is stable.
  const std::vector<std::string> of_camera = {"device", "roi.x", "roi.y", "roi.width", "roi.height", "size.width", "size.height", "exposure", "gain"};
  int of_sources = 0, extras = 0;
  for (const auto& c : describe_components()) {
    if (c.at("kind") != SourceInfo::kKind) continue;
    const std::string address = settings_address(SourceInfo::kArea, c.at("id").get<std::string>());
    for (const auto& s : c.at("settings")) {
      const std::string path = s.at("path");
      if (path.rfind(address, 0) != 0) continue;
      std::string leaf = path.substr(address.size()), standard;
      if (leaf == "frame_rate") {
        standard = "source.frame_rate";
      } else if (leaf == "trigger") {  // a source that can trigger its cameras together (D585)
        standard = "source.trigger";
      } else if (leaf.rfind("camera", 0) == 0) {
        const auto dot = leaf.find('.');
        const std::string number = dot == std::string::npos ? std::string() : leaf.substr(6, dot - 6);
        const std::string rest = dot == std::string::npos ? std::string() : leaf.substr(dot + 1);
        const bool a_camera = !number.empty() && number.find_first_not_of("0123456789") == std::string::npos;
        if (a_camera && std::find(of_camera.begin(), of_camera.end(), rest) != of_camera.end()) standard = "camera." + rest;
      }
      INFO(path);
      if (standard.empty()) {
        ++extras;  // its own: a serial number, a simulated world
        CHECK(s.value("standard", "").empty());
        continue;
      }
      ++of_sources;
      CHECK(s.value("standard", "") == standard);
      CHECK(s.at("mark") == "stable");  // what the core declares as common is what it promises
    }
  }
  CHECK(of_sources >= 30);  // the synthetic and the rendered eyes' cameras, the sample videos' rate, the webcam
  CHECK(extras >= 40);      // the simulators' worlds
  // The calibrations' standards (D538): the grid of targets.
  const std::vector<std::string> grid = {"targets", "amplitude", "aspect", "settle", "collect"};
  int seen = 0;
  for (const auto& c : describe_components()) {
    if (c.at("kind") != CalibrationInfo::kKind) continue;
    const std::string address = settings_address(CalibrationInfo::kArea, c.at("id").get<std::string>());
    for (const auto& s : c.at("settings")) {
      const std::string path = s.at("path");
      if (path.rfind(address, 0) != 0) continue;
      const std::string leaf = path.substr(address.size());
      if (std::find(grid.begin(), grid.end(), leaf) == grid.end()) continue;
      INFO(path);
      ++seen;
      CHECK(s.value("standard", "") == "calibration." + leaf);
      CHECK(s.at("mark") == "stable");  // what the core declares as common is what it promises
    }
  }
  CHECK(seen >= 10);  // the eye model's and the regression's: five each
}
