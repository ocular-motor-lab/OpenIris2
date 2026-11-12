#include <catch2/catch_test_macros.hpp>

#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/settings.hpp"

using namespace oi;

TEST_CASE("settings validate type and range") {
  Settings s;
  s.declare_double("a.x", 1.0, 0.0, 10.0, "px", "x");
  s.declare_int("a.n", 3, 1, 5, "", "n");
  s.declare_choice("a.mode", "fast", {"fast", "slow"}, "mode");
  s.declare_text("a.name", "abc", "name");

  REQUIRE(s.set("a.x", 5.0).empty());
  REQUIRE_FALSE(s.set("a.x", 11.0).empty());
  REQUIRE(s.set("a.x", std::int64_t{2}).empty());  // ints accepted for doubles
  REQUIRE(s.set("a.n", 4.0).empty());              // whole doubles accepted for ints
  REQUIRE_FALSE(s.set("a.n", 4.5).empty());
  REQUIRE_FALSE(s.set("a.mode", std::string("medium")).empty());
  REQUIRE(s.set("a.name", std::string("anything")).empty());
  REQUIRE_FALSE(s.set("a.unknown", 1.0).empty());

  auto snap = s.snapshot();
  REQUIRE(snap->get(s.param<double>("a.x")) == 2.0);
  REQUIRE(snap->get(s.param<int>("a.n")) == 4);
}

TEST_CASE("snapshots are immutable and versioned") {
  Settings s;
  s.declare_double("a.x", 1.0, 0.0, 10.0, "", "");
  auto before = s.snapshot();
  s.set("a.x", 3.0);
  auto after = s.snapshot();
  REQUIRE(before->get(s.param<double>("a.x")) == 1.0);
  REQUIRE(after->get(s.param<double>("a.x")) == 3.0);
  REQUIRE(after->version() > before->version());
}

TEST_CASE("static settings change only when the gate allows it") {
  Settings s;
  s.declare_double("a.rate", 100, 1, 1000, "Hz", "", /*dynamic=*/false);
  bool tracking = true;
  s.set_static_gate([&] { return !tracking; });
  REQUIRE_FALSE(s.set("a.rate", 200.0).empty());
  tracking = false;
  REQUIRE(s.set("a.rate", 200.0).empty());
}

TEST_CASE("interactive edits log the start and final value, not every step") {
  Settings s;
  s.declare_double("a.x", 1.0, 0.0, 10.0, "", "");
  std::vector<std::string> log;
  s.set_event_sink([&](const std::string& m) { log.push_back(m); });
  s.set_logging(true);
  s.begin_edit("a.x");
  for (double v = 1.0; v <= 5.0; v += 0.5) s.set("a.x", v, ChangeOrigin::Ui);
  s.end_edit("a.x");
  REQUIRE(log.size() == 2);
  REQUIRE(log[0] == "edit started a.x");
  REQUIRE(log[1] == "edit finished a.x = 5");
}

TEST_CASE("remote changes are always logged") {
  Settings s;
  s.declare_double("a.x", 1.0, 0.0, 10.0, "", "");
  std::vector<std::string> log;
  s.set_event_sink([&](const std::string& m) { log.push_back(m); });
  s.set("a.x", 2.0, ChangeOrigin::Remote);
  REQUIRE(log.size() == 1);
}

TEST_CASE("settings round-trip through JSON") {
  Settings s;
  s.declare_double("a.x", 1.0, 0.0, 10.0, "", "");
  s.declare_bool("a.on", false, "");
  s.set("a.x", 7.0);
  s.set("a.on", true);
  auto j = s.to_json();
  Settings t;
  t.declare_double("a.x", 1.0, 0.0, 10.0, "", "");
  t.declare_bool("a.on", false, "");
  auto problems = t.load_json(j, ChangeOrigin::Profile);
  REQUIRE(problems.empty());
  REQUIRE(t.to_json() == j);
}

TEST_CASE("previews: primitives, shorthands, siblings made full paths, as JSON") {
  using Size = Preview::Size;
  Settings s;
  ParamDesc d;
  d.path = "p.softness";
  d.type = ParamType::Double;
  d.default_value = 8.0;
  d.min = 0;
  d.max = 50;
  d.preview = "edge-band";  // a shorthand: the band of this value around the sibling threshold
  const auto soft = s.declare_per_eye(d);
  const Preview band = s.descriptors()[static_cast<std::size_t>(soft[1])].preview;
  REQUIRE(band.kind == Preview::Kind::Tint);
  REQUIRE(band.test == Preview::Test::Band);
  REQUIRE(band.level == "p.threshold");  // a full path, by its base (both eyes)
  REQUIRE(band.width.empty());           // this setting
  REQUIRE(band == Preview::tint_band("threshold").resolved("p.softness"));
  REQUIRE(to_json(band) == nlohmann::json{{"tint", "band"}, {"level", "p.threshold"}, {"color", "#34D3EB96"}});

  ParamDesc r;
  r.path = "p.max_radius";
  r.type = ParamType::Double;
  r.default_value = 80.0;
  r.preview = Preview::range({"min_area", Size::Area}, {{}, Size::Radius}, "oi/pupil/center");
  const int max_radius = s.declare(r);
  const Preview range = s.descriptors()[static_cast<std::size_t>(max_radius)].preview;
  REQUIRE(range.kind == Preview::Kind::Range);
  REQUIRE(range.min == Preview::Circle{"p.min_area", Size::Area});
  REQUIRE(range.max == Preview::Circle{"", Size::Radius});
  REQUIRE(range == Preview("size-radius").resolved("p.max_radius"));
  REQUIRE(to_json(range) == nlohmann::json{{"range", {{"min", {{"setting", "p.min_area"}, {"size", "area"}}}, {"max", {{"size", "radius"}}}}},
                                           {"center", "oi/pupil/center"},
                                           {"color", "#4C8DFFFF"}});

  // Full paths stay as they are; every shorthand is a primitive.
  REQUIRE(Preview::tint_below("a.b").resolved("p.x").level == "a.b");
  REQUIRE(Preview("threshold-below") == Preview::tint_below());
  REQUIRE(Preview("threshold-above") == Preview::tint_above());
  REQUIRE(Preview("size-area") == Preview::range({{}, Size::Area}, {"max_radius", Size::Radius}, "oi/pupil/center"));
  REQUIRE(Preview("iris-diameter") == Preview::circle_of(Size::Diameter, "oi/pupil/center"));
  REQUIRE(Preview("").empty());
  REQUIRE(to_json(Preview()).is_null());
  REQUIRE_THROWS_AS(Preview("no-such-preview"), std::invalid_argument);
}

TEST_CASE("per-eye settings: two values, the base path sets both") {
  Settings s;
  ParamDesc d;
  d.path = "p.threshold";
  d.type = ParamType::Double;
  d.default_value = 60.0;
  d.min = 0;
  d.max = 255;
  d.role = ParamRole::Subject;
  d.preview = "threshold-below";
  const auto h = s.declare_per_eye_param<double>(d);
  REQUIRE(s.index_of("p.threshold") == -1);
  REQUIRE(s.index_of("p.threshold.left") == h.index[0]);
  REQUIRE(s.index_of("p.threshold.right") == h.index[1]);
  const auto descs = s.descriptors();
  REQUIRE(descs[static_cast<std::size_t>(h.index[1])].base == "p.threshold");
  REQUIRE(descs[static_cast<std::size_t>(h.index[1])].eye == 1);
  REQUIRE(descs[static_cast<std::size_t>(h.index[1])].role == ParamRole::Subject);

  REQUIRE(s.set("p.threshold.right", 70.0).empty());
  REQUIRE(s.snapshot()->get(h[0]) == 60.0);
  REQUIRE(s.snapshot()->get(h[1]) == 70.0);
  REQUIRE(s.set("p.threshold", 40.0).empty());  // both eyes
  REQUIRE(s.snapshot()->get(h[0]) == 40.0);
  REQUIRE(s.snapshot()->get(h[1]) == 40.0);
  REQUIRE_FALSE(s.set("p.threshold", 400.0).empty());  // still validated
  REQUIRE_FALSE(s.set("p.nothing", 1.0).empty());
  // Profiles and JSON: both forms load.
  REQUIRE(s.load_json(nlohmann::json{{"p.threshold", 30}, {"p.threshold.left", 20}}, ChangeOrigin::Profile).empty());
  REQUIRE(s.to_json()["p.threshold.right"] == 30.0);
}

TEST_CASE("settings: listeners hear each change, declarations and resets, and can read the settings") {
  Settings s;
  s.declare_double("a.x", 1.0, 0.0, 10.0, "px", "x");
  std::vector<SettingsChange> heard;
  const int id = s.on_change([&](const SettingsChange& c) {
    // Outside the settings' lock: reading them from a listener doesn't deadlock.
    CHECK(s.snapshot()->version() >= c.version);
    heard.push_back(c);
  });

  REQUIRE(s.set("a.x", 2.0, ChangeOrigin::Ui).empty());
  REQUIRE(heard.size() == 1);
  CHECK_FALSE(heard[0].schema);
  CHECK(heard[0].origin == ChangeOrigin::Ui);
  REQUIRE(heard[0].values.size() == 1);
  CHECK(heard[0].values[0].first == "a.x");
  CHECK(std::get<double>(heard[0].values[0].second) == 2.0);
  CHECK(heard[0].version == s.snapshot()->version());

  REQUIRE(s.set("a.x", 2.0).empty());       // no change: nothing to hear
  REQUIRE_FALSE(s.set("a.x", 99.0).empty());  // refused: nothing either
  CHECK(heard.size() == 1);

  const auto schema = s.snapshot()->schema();
  s.declare_bool("a.on", true, "on");
  REQUIRE(heard.size() == 2);
  CHECK(heard[1].schema);
  CHECK(s.snapshot()->schema() == schema + 1);
  s.declare_bool("a.on", true, "on");  // declared again: nothing new
  CHECK(heard.size() == 2);

  REQUIRE(s.set("a.on", false).empty());
  s.reset_to_defaults();
  REQUIRE(heard.size() == 4);
  CHECK(heard[3].origin == ChangeOrigin::Profile);
  CHECK(heard[3].values.size() == 2);  // a.x and a.on, in one change

  s.remove_change_listener(id);
  REQUIRE(s.set("a.x", 3.0).empty());
  CHECK(heard.size() == 4);
}

TEST_CASE("settings: a folder or a file says so, so an interface can offer its dialog") {
  Settings s;
  s.declare_folder("recording.folder", "/data", "Where.");
  s.declare_file("x.model_file", "", {"onnx"}, "Which network.");
  s.declare_text("recording.participant", "", "Who.");
  const auto descs = s.descriptors();
  auto desc = [&](const std::string& path) {
    for (const auto& d : descs) {
      if (d.path == path) return d;
    }
    FAIL("not declared: " << path);
    return ParamDesc{};
  };
  const auto folder = param_from_json(describe(desc("recording.folder")));
  CHECK(folder.type == ParamType::Text);
  CHECK(folder.path_kind == "folder");
  CHECK(folder.file_types.empty());
  const auto file = param_from_json(describe(desc("x.model_file")));
  CHECK(file.path_kind == "file");
  CHECK(file.file_types == std::vector<std::string>{"onnx"});
  const nlohmann::json text = describe(desc("recording.participant"));
  CHECK_FALSE(text.contains("path_kind"));
  CHECK_FALSE(text.contains("file_types"));
}

TEST_CASE("settings: a declaration goes to JSON and back") {
  ParamDesc d;
  d.path = "ui.zoom";
  d.label = "Zoom";
  d.type = ParamType::Int;
  d.default_value = std::int64_t{3};
  d.min = 1;
  d.max = 8;
  d.units = "x";
  d.help = "How much";
  d.dynamic = false;
  d.role = ParamRole::Subject;
  const nlohmann::json j = describe(d);
  CHECK(j["type"] == "int");
  CHECK(j["range"] == nlohmann::json::array({1.0, 8.0}));
  const ParamDesc back = param_from_json(j);
  CHECK(back.path == d.path);
  CHECK(back.label == d.label);
  CHECK(back.type == d.type);
  CHECK(back.default_value == d.default_value);
  CHECK(back.min == d.min);
  CHECK(back.max == d.max);
  CHECK(back.units == d.units);
  CHECK(back.help == d.help);
  CHECK(back.dynamic == d.dynamic);
  CHECK(back.role == d.role);

  ParamDesc c;
  c.path = "ui.order";
  c.type = ParamType::Choice;
  c.default_value = std::string("b");
  c.choices = {"a", "b"};
  const ParamDesc cb = param_from_json(describe(c));
  CHECK(cb.choices == c.choices);
  CHECK(cb.default_value == c.default_value);

  CHECK(cb.path_kind.empty());

  CHECK_THROWS_AS(param_from_json(nlohmann::json{{"path", "x"}}), std::invalid_argument);
  CHECK_THROWS_AS(param_from_json(nlohmann::json{{"path", "x"}, {"type", "colour"}}), std::invalid_argument);
}
