// The plugin catalog (PLUGINS-SPEC 2, 10): every plugin describes itself, and the outputs it names
// exist in docs/outputs/.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <set>
#include <vector>

#include "openiris/plugin_catalog.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
namespace fs = std::filesystem;

TEST_CASE("every plugin in the build describes what it reads and produces") {
  Tracker t;  // registers the built-in plugins
  const auto all = describe_plugins();
  REQUIRE(all.size() >= 5);
  for (const auto& p : all) {
    INFO(p["id"].get<std::string>());
    REQUIRE_FALSE(p["user"].get<std::string>().empty());
    REQUIRE_FALSE(p["developer"].get<std::string>().empty());
    REQUIRE_FALSE(p["inputs"].empty());
    // It produces something: outputs, or models its procedures fit (torsion.reference).
    bool fits = false;
    for (const auto& pr : p.value("procedures", Json::array())) fits = fits || !pr.value("outputs", Json::array()).empty();
    REQUIRE((!p["outputs"].empty() || fits));
  }
}

TEST_CASE("the core outputs plugins name are defined in docs/outputs/") {
  Tracker t;
  const fs::path outputs = fs::path(OPENIRIS_SOURCE_DIR) / "docs" / "outputs";
  for (const auto& p : describe_plugins()) {
    for (const char* side : {"inputs", "outputs"}) {
      for (const auto& port : p[side]) {
        const std::string id = port["id"];
        if (id.rfind("oi/", 0) != 0) continue;  // images, frames, events, views
        INFO(p["id"].get<std::string>() << " " << side << " " << id);
        REQUIRE(fs::exists(outputs / (id + ".json")));
      }
    }
  }
}

TEST_CASE("everything plugins read and produce is defined, events aside") {
  Tracker t;
  // In the core's library, or in a plugin's own (plugins/<name>/outputs, PLUGINS-SPEC 17).
  std::vector<fs::path> folders = {fs::path(OPENIRIS_SOURCE_DIR) / "docs" / "outputs"};
  for (const auto& e : fs::directory_iterator(fs::path(OPENIRIS_SOURCE_DIR) / "plugins")) {
    if (fs::is_directory(e.path() / "outputs")) folders.push_back(e.path() / "outputs");
  }
  auto defined = [&](const std::string& id) {
    return std::any_of(folders.begin(), folders.end(), [&](const fs::path& f) { return fs::exists(f / (id + ".json")); });
  };
  auto check = [&](const std::string& who, const Json& ports) {
    for (const auto& port : ports) {
      const std::string id = port["id"];
      if (id.rfind("event/", 0) == 0) continue;
      INFO(who << " " << id);
      CHECK(defined(id));
    }
  };
  for (const auto& p : describe_plugins()) {
    check(p["id"], p["inputs"]);
    check(p["id"], p["outputs"]);
    for (const auto& proc : p.value("procedures", Json::array())) {
      check(p["id"], proc["inputs"]);
      check(p["id"], proc["outputs"]);
    }
  }
}

TEST_CASE("a source describes what it produces, from what each camera sees") {
  Tracker t;  // synthetic eyes: two cameras, one eye each
  Json c = t.commands().invoke("source.describe");
  REQUIRE(c["cameras"].size() == 2);
  std::vector<std::string> ids;
  for (const auto& o : c["outputs"]) ids.push_back(o["id"]);
  CHECK(ids == std::vector<std::string>{"image", "oi/model/camera"});  // and the cameras' model
  // A camera set to see the face gives its whole frame; one that sees nothing gives nothing.
  t.commands().invoke("settings.set", {{"path", "cameras.0.sees"}, {"value", "face"}});
  t.commands().invoke("settings.set", {{"path", "cameras.1.sees"}, {"value", "nothing"}});
  c = t.source_contract();
  ids.clear();
  for (const auto& o : c["outputs"]) ids.push_back(o["id"]);
  CHECK(ids == std::vector<std::string>{"frame/face", "oi/model/camera"});
}

TEST_CASE("settings that are one thing are declared as groups; numbers that name something are typed (UI-SPEC 13.3)") {
  Tracker t;  // synthetic eyes, the pupil and glint steps
  const auto descs = t.settings().descriptors();
  auto group_of = [&](const std::string& path) -> const GroupDesc* {
    for (const auto& d : descs) {
      if (d.path == path) return d.group.get();
    }
    return nullptr;
  };
  const GroupDesc* region = group_of("eyes.left.height");
  REQUIRE(region);
  CHECK(region->path == "eyes.left");
  CHECK(region->kind == GroupKind::Rectangle);
  CHECK(region->eye_camera == 0);
  CHECK(region->named.at(0).words == "Automatic");
  const GroupDesc* size = group_of("pipeline.glints.blob.max_area");
  REQUIRE(size);
  CHECK(size->path == "pipeline.glints.blob.area");
  CHECK(size->kind == GroupKind::Range);
  CHECK(size->parts.front().second == "pipeline.glints.blob.min_area");
  const GroupDesc* roi = group_of("source.synthetic.camera1.roi.x");
  REQUIRE(roi);
  CHECK(roi->camera == 1);
  CHECK(roi->kind == GroupKind::Rectangle);
  for (const auto& d : descs) {
    if (d.path == "calibration.display.monitor") CHECK(d.typed);
    if (d.path == "pipeline.pupil.threshold.left") CHECK_FALSE(d.group);
  }
}

TEST_CASE("overlays: torsion draws only its spoke, and says nothing when it isn't measured") {
  // The PI, 2026-11-17: "just the horizontal line is fine"; "I don't need the torsion not
  // measured pill in the eye view" (PLUGINS-SPEC 10).
  Tracker t;
  bool found = false;
  for (const auto& p : describe_plugins()) {
    if (p.value("id", "") != "torsion.iris") continue;
    found = true;
    REQUIRE(p.contains("overlay"));
    REQUIRE(p["overlay"].size() == 1);
    const auto& m = p["overlay"][0];
    CHECK(m.value("mark", "") == "line");
    CHECK(m.value("field", "") == "spoke");
    CHECK_FALSE(m.contains("missing"));
    CHECK_FALSE(m.contains("value"));
  }
  CHECK(found);
}

TEST_CASE("models: a step fits a model as an output and reads one as an input, needed or only if there") {
  // The PI, 2026-11-18: "why is model special? model should be an output of another step too";
  // "it should be only inputs and outputs!" (PLUGINS-SPEC 3.3, 5).
  Tracker t;
  auto required = [](const std::string& step, const std::string& model) -> std::optional<bool> {
    for (const auto& p : describe_plugins()) {
      if (p.value("id", "") != step) continue;
      for (const auto& i : p.value("inputs", oi::Json::array())) {
        if (i.value("id", "") == model) return i.value("required", true);
      }
    }
    return std::nullopt;
  };
  auto fits = [](const std::string& step, const std::string& model) {
    for (const auto& p : describe_plugins()) {
      if (p.value("id", "") != step) continue;
      for (const auto& o : p.value("outputs", oi::Json::array())) {
        if (o.value("id", "") == model) return true;
      }
    }
    return false;
  };
  CHECK(required("pupil.centroid", "oi/model/eye") == false);  // else the settings' pixel size
  CHECK(required("head.sensor", "oi/model/head_reference") == false);  // else the tracker as it reads
  CHECK_FALSE(required("gaze.pupil", "oi/model/eye").has_value());  // the head model has the places
  CHECK(required("head.fixed", "oi/model/head") == false);     // else level at the origin
  CHECK(required("head.slip", "oi/model/head") == true);       // where the calibration found the eyes
  CHECK(required("head.slip", "oi/model/eye") == true);        // where each eye's center was then
  CHECK(required("gaze.pupil", "oi/model/head") == false);     // else a typical head's places
  CHECK(required("torsion.iris", "oi/model/torsion_reference") == false);  // else not measured
  // What a step fits is its output, not an input of its own.
  CHECK(fits("gaze.pupil", "oi/model/gaze_pupil"));
  CHECK_FALSE(required("gaze.pupil", "oi/model/gaze_pupil").has_value());
  CHECK(fits("gaze.eye_model", "oi/model/eye"));
  CHECK(fits("gaze.eye_model", "oi/model/gaze_correction"));
  CHECK(fits("head.reference", "oi/model/head_reference"));
  CHECK(fits("gaze.eye_model", "oi/model/head"));
  CHECK(fits("torsion.reference", "oi/model/torsion_reference"));
}

TEST_CASE("models: a step that reads one is connected to the step that fits it, which runs later") {
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  const Json steps = t.pipeline_list()["steps"];
  CHECK(steps["pupil.centroid"]["inputs"]["oi/model/eye"]["from"] == "gaze.eye_model");
  CHECK(steps["torsion.iris"]["inputs"]["oi/model/torsion_reference"]["from"] == "torsion.reference");
}

TEST_CASE("overlays: each mark draws a field of an output its step gives, of a type it can draw") {
  Tracker t;
  int marks = 0;
  std::set<std::string> kinds;
  for (const auto& p : describe_plugins()) {
    if (!p.contains("overlay")) continue;
    std::set<std::string> gives;
    for (const auto& o : p["outputs"]) gives.insert(o.value("id", ""));
    for (const auto& m : p["overlay"]) {
      ++marks;
      INFO(p["id"] << " " << m.dump());
      CHECK(gives.count(m.value("output", "")) == 1);
      const OutputDef* def = OutputCatalog::instance().find(m.value("output", ""));
      REQUIRE(def);
      const FieldDef* list = nullptr;
      const FieldDef* f = find_field(*def, m.value("field", ""), &list);
      REQUIRE(f);
      const std::string mark = m.value("mark", "");
      kinds.insert(mark);
      // A spot is on a point, or on each point of a polygon (torsion's wedges).
      if (mark == "spot") CHECK((f->type == FieldType::Point || (f->type == FieldType::Polygon && !list)));
      if (mark == "cross" || mark == "square") CHECK(f->type == FieldType::Point);
      if (mark == "contour") CHECK(f->type == FieldType::Radial);
      if (mark == "ellipse") CHECK(f->type == FieldType::Ellipse);
      if (mark == "outline" || mark == "line") CHECK(f->type == FieldType::Polygon);
      if (mark == "square") CHECK(m.contains("size"));  // its side
      if (m.contains("size")) {
        const FieldDef* size_list = nullptr;
        const FieldDef* size = find_field(*def, m.value("size", ""), &size_list);
        REQUIRE(size);
        if (f->type == FieldType::Polygon) {
          // Each point's size from the same place of a vector as long as the polygon.
          CHECK(size->type == FieldType::Vector);
          CHECK(size->capacity == f->capacity);
          CHECK(size_list == nullptr);
        } else {
          CHECK(size->type == FieldType::Number);
          CHECK(size_list == list);  // a list item's size is the same item's
        }
      }
      // Numbers of the output itself, not of a list's items: a square's turn, a number written
      // after the label, and the camera a frame's output is on (a view's is its view's camera).
      for (const char* key : {"angle", "value", "camera"}) {
        if (!m.contains(key)) continue;
        INFO(key);
        const FieldDef* in_list = nullptr;
        const FieldDef* n = find_field(*def, m.value(key, ""), &in_list);
        REQUIRE(n);
        CHECK(n->type == FieldType::Number);
        CHECK(in_list == nullptr);
      }
      if (m.contains("camera")) CHECK(def->scope == Scope::Frame);
    }
  }
  CHECK(marks >= 3);  // the pupil's outline and center, the glints
  CHECK(kinds.count("contour") == 1);
  // Fields by name, in a list too.
  const OutputDef* glints = OutputCatalog::instance().find("oi/glints");
  REQUIRE(glints);
  const FieldDef* list = nullptr;
  REQUIRE(find_field(*glints, "glints.position", &list));
  CHECK(list != nullptr);
  CHECK(find_field(*glints, "glints.nothing") == nullptr);
  CHECK(find_field(*glints, "nothing") == nullptr);
  CHECK(to_json(OverlayMark{.kind = OverlayMark::Kind::Spot, .output = "dpi/p4", .field = "p4", .size = "size",
                            .color = 0xFF5FD7FFu, .label = "P4"}) ==
        Json{{"mark", "spot"}, {"output", "dpi/p4"}, {"field", "p4"}, {"size", "size"}, {"color", "#FF5FD7FF"}, {"label", "P4"}});
  CHECK(to_json(OverlayMark{.kind = OverlayMark::Kind::Outline, .output = "oi/face/detection", .field = "outline",
                            .color = 0x34D399DCu, .label = "Face", .value = "score", .camera = "camera",
                            .missing = "No face"}) == Json{{"mark", "outline"},
                                                           {"output", "oi/face/detection"},
                                                           {"field", "outline"},
                                                           {"color", "#34D399DC"},
                                                           {"label", "Face"},
                                                           {"value", "score"},
                                                           {"camera", "camera"},
                                                           {"missing", "No face"}});
}

TEST_CASE("every plugin has a short line, for lists (UI-SPEC 13.4)") {
  Tracker t;
  for (const auto& p : describe_plugins()) {
    const std::string summary = p.value("summary", "");
    INFO(p["id"]);
    CHECK_FALSE(summary.empty());
    // At most 60 characters (UTF-8: count the characters, not the bytes).
    std::size_t chars = 0;
    for (unsigned char c : summary) chars += (c & 0xC0) != 0x80;
    CHECK(chars <= 60);
  }
}

TEST_CASE("plugins list their settings, per-eye ones once") {
  Tracker t;
  const auto pupil = describe_plugins("pupil.centroid");
  REQUIRE(pupil.size() == 1);
  REQUIRE(pupil[0]["kind"] == "eye_stage");
  int thresholds = 0;
  for (const auto& s : pupil[0]["settings"]) {
    if (s["path"] == "pipeline.pupil.threshold") {
      ++thresholds;
      REQUIRE(s["per_eye"] == true);
      REQUIRE(s.contains("preview"));  // a subject parameter
      REQUIRE(s["units"] == "gray level");
      // The pixels it selects, on the image smoothed as the steps smooth it.
      REQUIRE(s["preview"] ==
              nlohmann::json{{"tint", "below"}, {"blur", "pipeline.pupil.blur"}, {"color", "#4C8DFF82"}});
    }
    // Previews name the settings they read by their full path (UI-SPEC 8.2): the smoothing, a
    // subject parameter too, shows what the threshold selects on the image it smooths.
    if (s["path"] == "pipeline.pupil.blur") {
      REQUIRE(s["per_eye"] == true);
      REQUIRE(s["preview"] == nlohmann::json{{"tint", "below"},
                                             {"level", "pipeline.pupil.threshold"},
                                             {"blur", "pipeline.pupil.blur"},
                                             {"color", "#4C8DFF82"}});
    }
    if (s["path"] == "pipeline.pupil.min_radius") {
      REQUIRE(s["preview"]["circle"]["size"] == "radius");
      REQUIRE(s["preview"]["center"] == "oi/pupil/center");
    }
    if (s["path"] == "pipeline.pupil.angles") REQUIRE_FALSE(s.contains("preview"));
  }
  REQUIRE(thresholds == 1);
  REQUIRE(describe_plugins("no.such.plugin").empty());
}

TEST_CASE("plugins.describe works as a command") {
  Tracker t;
  const auto all = t.commands().invoke("plugins.describe");
  REQUIRE(all["plugins"].size() == describe_plugins().size());
  const auto one = t.commands().invoke("plugins.describe", {{"id", "saccades.velocity"}});
  REQUIRE(one["plugins"].size() == 1);
  REQUIRE(one["plugins"][0]["causal"] == true);
}

TEST_CASE("every kind of plugin is described, for the help") {
  Tracker t;
  const auto kinds = plugin_kinds();
  std::set<std::string> described;
  for (const auto& k : kinds) {
    INFO(k.dump());
    for (const char* key : {"kind", "name", "one", "short", "user", "developer"}) REQUIRE_FALSE(k.value(key, "").empty());
    described.insert(k["kind"].get<std::string>());
  }
  for (const auto& p : describe_plugins()) REQUIRE(described.count(p["kind"].get<std::string>()));
  REQUIRE(t.commands().invoke("plugins.describe")["kinds"] == kinds);
}
