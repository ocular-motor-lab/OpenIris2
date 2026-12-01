// The component catalog (PLUGINS-SPEC 2, 10, 18.1): every component describes itself, and the outputs it names
// exist in docs/outputs/.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <set>
#include <vector>

#include "openiris/component_catalog.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
namespace fs = std::filesystem;

TEST_CASE("every component in the build describes what it reads and produces") {
  Tracker t;  // registers the core's components and the plugins'
  const auto all = describe_components();
  REQUIRE(all.size() >= 5);
  for (const auto& p : all) {
    INFO(p["id"].get<std::string>());
    REQUIRE_FALSE(p["user"].get<std::string>().empty());
    REQUIRE_FALSE(p["developer"].get<std::string>().empty());
    if (p["kind"] == "source") {
      // A source reads no output: it reads the cameras. What it gives, its cameras' images and its own outputs, is said
      // by one that can be made here; one that plays a person's files, or that only its tool makes, gives its name alone.
      CHECK(p["inputs"].empty());
      CHECK_FALSE(p.contains("problem"));
      if (p["camera_type"] == true) {
        REQUIRE_FALSE(p["outputs"].empty());
        CHECK(std::find(p["gives_families"].begin(), p["gives_families"].end(), Json("image")) != p["gives_families"].end());
      } else {
        CHECK(p["outputs"].empty());
        CHECK(p["settings"].empty());
      }
      continue;
    }
    REQUIRE_FALSE(p["inputs"].empty());
    // It produces something: outputs, or models its procedures fit.
    bool fits = false;
    for (const auto& pr : p.value("procedures", Json::array())) fits = fits || !pr.value("outputs", Json::array()).empty();
    REQUIRE((!p["outputs"].empty() || fits));
  }
}

TEST_CASE("the core outputs components name are defined in docs/outputs/") {
  Tracker t;
  const fs::path outputs = fs::path(OPENIRIS_SOURCE_DIR) / "docs" / "outputs";
  for (const auto& p : describe_components()) {
    for (const char* side : {"inputs", "outputs"}) {
      for (const auto& port : p[side]) {
        const std::string id = port["id"];
        if (id.rfind("oi/", 0) != 0) continue;  // another library's (a plugin's, MediaPipe's), or an event's type
        INFO(p["id"].get<std::string>() << " " << side << " " << id);
        REQUIRE(fs::exists(outputs / (id + ".json")));
      }
    }
  }
}

TEST_CASE("everything components read and produce is defined, events aside") {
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
  for (const auto& p : describe_components()) {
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
  CHECK(ids == std::vector<std::string>{"oi/image/eye"});
  // A camera set to see the face gives its whole frame; one that sees nothing gives nothing.
  t.commands().invoke("settings.set", {{"path", "rig.camera0.sees"}, {"value", "face"}});
  t.commands().invoke("settings.set", {{"path", "rig.camera1.sees"}, {"value", "nothing"}});
  c = t.source_contract();
  ids.clear();
  for (const auto& o : c["outputs"]) ids.push_back(o["id"]);
  CHECK(ids == std::vector<std::string>{"oi/image/face"});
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
  const GroupDesc* size = group_of("pipeline.glints.blob.max_diameter.left");
  REQUIRE(size);
  CHECK(size->path == "pipeline.glints.blob.size.left");
  CHECK(size->kind == GroupKind::Range);
  CHECK(size->parts.front().second == "pipeline.glints.blob.min_diameter.left");
  const GroupDesc* roi = group_of("source.cameras.synthetic.camera1.roi.x");
  REQUIRE(roi);
  CHECK(roi->camera == 1);
  CHECK(roi->kind == GroupKind::Rectangle);
  for (const auto& d : descs) {
    if (d.path == "rig.screen.monitor") CHECK(d.typed);
    if (d.path == "pipeline.pupil.threshold.left") CHECK_FALSE(d.group);
  }
}

TEST_CASE("overlays: torsion draws nothing on the eye, the eye model's grids turning with it") {
  // The PI, 2026-11-21: "the red torsion line can go. The cornea and sclera already shows the
  // torsion quite well"; 2026-11-17: "I don't need the torsion not measured pill in the eye view"
  // (PLUGINS-SPEC 10).
  Tracker t;
  bool found = false;
  for (const auto& p : describe_components()) {
    if (p.value("id", "") != "oi.torsion.iris") continue;
    found = true;
    CHECK(p.value("overlay", Json::array()).empty());
  }
  CHECK(found);
}

TEST_CASE("models: a step fits a model as an output and reads one as an input, needed or only if there") {
  // The PI, 2026-11-18: "why is model special? model should be an output of another step too";
  // "it should be only inputs and outputs!" (PLUGINS-SPEC 3.3, 5).
  Tracker t;
  auto required = [](const std::string& step, const std::string& model) -> std::optional<bool> {
    for (const auto& p : describe_components()) {
      if (p.value("id", "") != step) continue;
      for (const auto& i : p.value("inputs", oi::Json::array())) {
        if (i.value("id", "") == model) return i.value("required", true);
      }
    }
    return std::nullopt;
  };
  auto fits = [](const std::string& step, const std::string& model) {
    for (const auto& p : describe_components()) {
      if (p.value("id", "") != step) continue;
      for (const auto& o : p.value("outputs", oi::Json::array())) {
        if (o.value("id", "") == model) return true;
      }
    }
    return false;
  };
  CHECK(required("oi.pupil.centroid", "oi/eye/model") == false);  // else the settings' pixel size
  CHECK(required("oi.head.sensor", "oi/head/reference") == false);  // else the tracker as it reads
  CHECK_FALSE(required("oi.gaze.regression", "oi/eye/model").has_value());  // the head model has the places
  CHECK(required("oi.head.fixed", "oi/head/model") == false);     // else level at the origin
  CHECK(required("oi.head.slip", "oi/head/model") == true);       // where the calibration found the eyes
  CHECK(required("oi.head.slip", "oi/eye/model") == true);        // where each eye's center was then
  CHECK(required("oi.head.slip", "oi/pupil/center") == true);     // each eye's center from the pupil and the first glint
  CHECK(required("oi.head.slip", "oi/glints") == true);
  CHECK(required("oi.head.slip", "oi/eye/center") == false);      // unless a step gives it (the DPI plugin's)
  CHECK(required("oi.gaze.regression", "oi/head/model") == false);     // else a typical head's places
  CHECK(required("oi.torsion.iris", "oi/torsion/reference") == false);  // else not measured
  // What a step fits is its output, not an input of its own.
  CHECK(fits("oi.gaze.regression", "oi/gaze/regression_model"));
  CHECK_FALSE(required("oi.gaze.regression", "oi/gaze/regression_model").has_value());
  CHECK(fits("oi.gaze.eye_model", "oi/eye/model"));
  CHECK(fits("oi.head.reference_fit", "oi/head/reference"));
  CHECK(fits("oi.gaze.eye_model", "oi/head/model"));
  CHECK(fits("oi.gaze.eye_model", "oi/torsion/reference"));
}

TEST_CASE("models: a step that reads one is connected to the step that fits it, which runs later") {
  Tracker t;
  REQUIRE(t.load_profile("Realistic synthetic eyes, one camera per eye").empty());
  const Json steps = t.pipeline_list()["steps"];
  CHECK(steps["oi.pupil.centroid"]["inputs"]["oi/eye/model"]["from"] == "oi.gaze.eye_model");
  CHECK(steps["oi.torsion.iris"]["inputs"]["oi/torsion/reference"]["from"] == "oi.gaze.eye_model");
}

TEST_CASE("overlays: each mark draws a field of an output its step gives, of a type it can draw") {
  Tracker t;
  int marks = 0;
  std::set<std::string> kinds;
  for (const auto& p : describe_components()) {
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
      if (mark == "lights") {
        // Where the eye model puts each light's glint, worked out where it's drawn: the output is the glints it gives, the model one its step reads, the search radius
        // (mm, per eye) and the search a setting of its step's.
        CHECK(f->type == FieldType::Point);
        bool reads_model = false;
        for (const auto& o : p["inputs"]) reads_model = reads_model || o.value("id", "") == m.value("model", "");
        CHECK(reads_model);
        bool radius = false, search = false;
        for (const auto& st : p.value("settings", Json::array())) {
          radius = radius || (st.value("path", "") == m.value("radius", "") && st.value("per_eye", false) && st.value("units", "") == "mm");
          search = search || st.value("path", "") == m.value("mode", "");
        }
        CHECK(radius);
        CHECK(search);
      }
      // A layer is a check of the Overlays list and a part of a name in a comma-separated list: no comma, no slash.
      if (m.contains("layer")) {
        CHECK_FALSE(m.value("layer", "").empty());
        CHECK(m.value("layer", "").find_first_of(",/") == std::string::npos);
      }
      if (mark == "shape") {
        // The fitted pupil shape: a center, its radius, and the two vectors of harmonics.
        CHECK(f->type == FieldType::Point);
        CHECK(m.contains("size"));
        for (const char* key : {"cosines", "sines"}) {
          const FieldDef* terms = find_field(*def, m.value(key, ""));
          REQUIRE(terms);
          CHECK(terms->type == FieldType::Vector);
        }
      }
      if (mark == "ellipse") CHECK(f->type == FieldType::Ellipse);
      if (mark == "outline") CHECK(f->type == FieldType::Polygon);
      if (mark == "square") CHECK(m.contains("size"));  // its side
      if (mark == "eye") {
        // The 3D eye model, worked out where it's drawn: turned by a quaternion field; the model it
        // draws one its step fits or reads; whether it follows the head, a setting of its step's that's
        // on or off; its grid's spacing.
        CHECK(f->type == FieldType::Quaternion);
        bool has_model = false;
        for (const char* side : {"inputs", "outputs"}) {
          for (const auto& o : p[side]) has_model = has_model || o.value("id", "") == m.value("model", "");
        }
        CHECK(has_model);
        bool follows = false;
        for (const auto& st : p.value("settings", Json::array())) {
          follows = follows || (st.value("path", "") == m.value("follow", "") && st["default"].is_boolean());
        }
        CHECK(follows);
        CHECK(m.value("step", 0.0) > 0);
      }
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
  CHECK(to_json(OverlayMark{.kind = OverlayMark::Kind::Spot, .output = "dpi/p4", .field = "position", .size = "size",
                            .color = 0xFF5FD7FFu, .label = "P4"}) ==
        Json{{"mark", "spot"}, {"output", "dpi/p4"}, {"field", "position"}, {"size", "size"}, {"color", "#FF5FD7FF"}, {"label", "P4"}});
  CHECK(to_json(OverlayMark{.kind = OverlayMark::Kind::Outline, .output = "mediapipe/face/detection", .field = "outline",
                            .color = 0x34D399DCu, .label = "Face", .value = "score", .camera = "camera",
                            .missing = "No face"}) == Json{{"mark", "outline"},
                                                           {"output", "mediapipe/face/detection"},
                                                           {"field", "outline"},
                                                           {"color", "#34D399DC"},
                                                           {"label", "Face"},
                                                           {"value", "score"},
                                                           {"camera", "camera"},
                                                           {"missing", "No face"}});
}

TEST_CASE("every component has a short line, for lists (UI-SPEC 13.4)") {
  Tracker t;
  for (const auto& p : describe_components()) {
    const std::string summary = p.value("summary", "");
    INFO(p["id"]);
    CHECK_FALSE(summary.empty());
    // At most 60 characters (UTF-8: count the characters, not the bytes).
    std::size_t chars = 0;
    for (unsigned char c : summary) chars += (c & 0xC0) != 0x80;
    CHECK(chars <= 60);
  }
}

TEST_CASE("components list their settings, per-eye ones once") {
  Tracker t;
  const auto pupil = describe_components("oi.pupil.centroid");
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
    if (s["path"] == "pipeline.pupil.centroid.angles") REQUIRE_FALSE(s.contains("preview"));
  }
  REQUIRE(thresholds == 1);
  REQUIRE(describe_components("no.such.component").empty());
}

TEST_CASE("a component says what its settings in a folder of their own are") {
  Tracker t;
  // Every folder a component names holds two or more of its settings (a lone one gets no block).
  for (const auto& p : describe_components()) {
    if (!p.contains("setting_folders")) continue;
    for (const auto& [folder, note] : p["setting_folders"].items()) {
      const std::string where = p["id"].get<std::string>() + "." + folder + ".";
      int held = 0;
      for (const auto& s : p["settings"]) held += s["path"].get<std::string>().find(where) != std::string::npos ? 1 : 0;
      INFO(p["id"].get<std::string>() << " " << folder);
      REQUIRE(held >= 2);
      REQUIRE_FALSE(note.get<std::string>().empty());
    }
  }
  // The eye model's priors are no settings of its own: the subject's population and the rig's head tolerance give them.
  const auto eye = describe_components("oi.gaze.eye_model");
  REQUIRE(eye.size() == 1);
  for (const auto& s : eye[0]["settings"]) REQUIRE(s["path"].get<std::string>().find(".prior.") == std::string::npos);
}

TEST_CASE("components.describe works as a command") {
  Tracker t;
  const auto all = t.commands().invoke("components.describe");
  REQUIRE(all["components"].size() == describe_components().size());
  const auto one = t.commands().invoke("components.describe", {{"id", "events.saccades.velocity"}});
  REQUIRE(one["components"].size() == 1);
  REQUIRE(one["components"][0]["causal"] == true);
}

TEST_CASE("every kind of component is described, for the help") {
  Tracker t;
  const auto kinds = component_kinds();
  std::set<std::string> described;
  for (const auto& k : kinds) {
    INFO(k.dump());
    for (const char* key : {"kind", "name", "one", "short", "user", "developer"}) REQUIRE_FALSE(k.value(key, "").empty());
    described.insert(k["kind"].get<std::string>());
  }
  for (const auto& p : describe_components()) REQUIRE(described.count(p["kind"].get<std::string>()));
  REQUIRE(t.commands().invoke("components.describe")["kinds"] == kinds);
}
